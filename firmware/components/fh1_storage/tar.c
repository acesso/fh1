// A folder as a plain ustar stream and back (fh1_storage.h): files and folders only, names up to 99 bytes below the
// folder, no links. Used by the users' backups (their saves and settings travel with them).
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>
#include "fh1_storage.h"

#define BLOCK 512

static void octal(char *dst, size_t n, uint32_t v)
{
    snprintf(dst, n, "%0*lo", (int)n - 1, (unsigned long)v);
}

static bool header(FILE *out, const char *name, uint32_t size, char type)
{
    char h[BLOCK];
    memset(h, 0, sizeof(h));
    if (strlen(name) > 99) return false;
    memcpy(h, name, strlen(name));
    octal(h + 100, 8, type == '5' ? 0755 : 0644);
    octal(h + 108, 8, 0);
    octal(h + 116, 8, 0);
    octal(h + 124, 12, size);
    octal(h + 136, 12, 0);
    memset(h + 148, ' ', 8);
    h[156] = type;
    memcpy(h + 257, "ustar", 6);
    memcpy(h + 263, "00", 2);
    uint32_t sum = 0;
    for (int i = 0; i < BLOCK; i++) sum += (uint8_t)h[i];
    snprintf(h + 148, 8, "%06lo", (unsigned long)sum);
    return fwrite(h, BLOCK, 1, out) == 1;
}

// rel: the path below the root ("" at the root). Recursive: only the name below the root (under 100 bytes) is kept
// per level; the rest is used before going down and so can be shared.
static char s_path[448], s_full[448], s_dn[112];

static bool add_dir(FILE *out, const char *root, const char *rel, uint8_t *buf)
{
    snprintf(s_path, sizeof(s_path), "%s%s%s", root, rel[0] ? "/" : "", rel);
    DIR *d = opendir(s_path);
    if (!d) return false;
    bool ok = true;
    struct dirent *e;
    while (ok && (e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        const size_t rl = strlen(rel), nl = strlen(e->d_name);
        if (rl + 1 + nl >= 99) continue;                         // too long for a tar name
        char sub[100];
        memcpy(sub, rel, rl);
        size_t k = rl;
        if (rl) sub[k++] = '/';
        memcpy(sub + k, e->d_name, nl + 1);
        snprintf(s_full, sizeof(s_full), "%s/%s", root, sub);
        struct stat st;
        if (stat(s_full, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            memcpy(s_dn, sub, k + nl);
            s_dn[k + nl] = '/', s_dn[k + nl + 1] = 0;
            ok = header(out, s_dn, 0, '5') && add_dir(out, root, sub, buf);
            continue;
        }
        FILE *f = fopen(s_full, "rb");
        if (!f) continue;
        ok = header(out, sub, (uint32_t)st.st_size, '0');
        uint32_t left = (uint32_t)st.st_size;
        while (ok && left) {
            const size_t want = left > BLOCK * 8 ? BLOCK * 8 : left;
            const size_t got = fread(buf, 1, want, f);
            if (got != want) ok = false;
            else {
                const size_t padded = (got + BLOCK - 1) / BLOCK * BLOCK;
                memset(buf + got, 0, padded - got);
                ok = fwrite(buf, padded, 1, out) == 1;
                left -= got;
            }
        }
        fclose(f);
    }
    closedir(d);
    return ok;
}

esp_err_t fh1_tar_write(FILE *out, const char *dir)
{
    uint8_t *buf = malloc(BLOCK * 8);
    if (!buf) return ESP_ERR_NO_MEM;
    struct stat st;
    bool ok = true;
    if (stat(dir, &st) == 0) ok = add_dir(out, dir, "", buf);      // no folder: an empty archive
    memset(buf, 0, BLOCK * 2);
    ok = ok && fwrite(buf, BLOCK * 2, 1, out) == 1;                  // the end
    free(buf);
    return ok ? ESP_OK : ESP_FAIL;
}

// A name to write under the destination: relative, no "..", no backslashes.
static bool safe(const char *name)
{
    if (!name[0] || name[0] == '/' || strchr(name, '\\')) return false;
    for (const char *p = name; (p = strstr(p, "..")) != NULL; p += 2)
        if ((p == name || p[-1] == '/') && (p[2] == 0 || p[2] == '/')) return false;
    return true;
}

esp_err_t fh1_tar_extract(FILE *in, const char *dest, uint32_t max_bytes)
{
    uint8_t *buf = malloc(BLOCK * 8);
    if (!buf) return ESP_ERR_NO_MEM;
    esp_err_t r = ESP_OK;
    uint32_t total = 0;
    fh1_mkdirs(dest);
    for (;;) {
        char h[BLOCK];
        if (fread(h, BLOCK, 1, in) != 1) break;                      // the end of the stream
        if (!h[0]) break;                                            // the end blocks
        char name[101];
        memcpy(name, h, 100);
        name[100] = 0;
        const uint32_t size = (uint32_t)strtoul((char[13]){ h[124], h[125], h[126], h[127], h[128], h[129], h[130], h[131],
                                                           h[132], h[133], h[134], h[135], 0 }, NULL, 8);
        const char type = h[156];
        if (!safe(name) || (total += size) > max_bytes) {
            r = ESP_ERR_INVALID_ARG;
            break;
        }
        char path[200];
        snprintf(path, sizeof(path), "%s/%s", dest, name);
        if (type == '5') {
            fh1_mkdirs(path);
            continue;
        }
        if (type != '0' && type != 0) {                              // not a file: skipped
            const uint32_t padded = (size + BLOCK - 1) / BLOCK * BLOCK;
            fseek(in, padded, SEEK_CUR);
            continue;
        }
        fh1_mkdirs_parent(path);
        FILE *f = fopen(path, "wb");
        uint32_t left = size;
        while (left) {
            const uint32_t padded = (left > BLOCK * 8 ? BLOCK * 8 : (left + BLOCK - 1) / BLOCK * BLOCK);
            if (fread(buf, padded, 1, in) != 1) {
                r = ESP_FAIL;
                break;
            }
            const uint32_t n = left < padded ? left : padded;
            if (f && fwrite(buf, n, 1, f) != 1) r = ESP_FAIL;
            left -= n;
        }
        if (f) fclose(f);
        else r = ESP_FAIL;
        if (r != ESP_OK) break;
    }
    free(buf);
    fh1_int_info_changed();
    return r;
}
