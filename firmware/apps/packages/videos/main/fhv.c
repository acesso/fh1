// Reading .fhv files (fhv.h).
#include <stdlib.h>
#include <string.h>
#include "fhv.h"

static uint32_t u16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t u64(const uint8_t *p) { return u32(p) | (uint64_t)u32(p + 4) << 32; }

bool fhv_open(fhv_t *v, const char *path, bool to_play)
{
    memset(v, 0, sizeof(*v));
    v->f = fopen(path, "rb");
    if (!v->f) return false;
    uint8_t h[FHV_HEADER];
    if (fread(h, 1, sizeof(h), v->f) != sizeof(h) || memcmp(h, "FHV1", 4) != 0 || u16(h + 4) < 48) goto bad;
    v->w = u16(h + 6), v->h = u16(h + 8);
    v->fps_num = u16(h + 10), v->fps_den = u16(h + 12);
    v->rate = u32(h + 16), v->frames = u32(h + 20), v->step = u32(h + 24), v->entries = u32(h + 28);
    v->index_at = u64(h + 32), v->largest = u32(h + 40);
    memcpy(v->title, h + 48, 80);
    v->title[80] = 0;
    if (!v->w || !v->h || v->w > 320 || v->h > 240 || v->w % 16 || !v->fps_num || !v->fps_den || !v->step || !v->frames) goto bad;
    if (to_play) {
        if (!v->entries || v->index_at > 0xffffffffull || fseek(v->f, (long)v->index_at, SEEK_SET) != 0) goto bad;
        v->index = malloc(v->entries * 4);
        uint8_t e[8];
        for (uint32_t i = 0; v->index && i < v->entries; i++) {
            if (fread(e, 1, 8, v->f) != 8) goto bad;
            v->index[i] = (uint32_t)u64(e);
        }
        if (!v->index || fseek(v->f, FHV_HEADER, SEEK_SET) != 0) goto bad;
    }
    v->next = 0;
    return true;
bad:
    fhv_close(v);
    return false;
}

void fhv_close(fhv_t *v)
{
    if (v->f) fclose(v->f);
    free(v->index);
    v->f = NULL;
    v->index = NULL;
}

int fhv_next(fhv_t *v, uint32_t *samples, uint32_t *jpeg_len)
{
    uint8_t r[8];
    if (v->next >= v->frames || fread(r, 1, 8, v->f) != 8) return 0;
    *samples = u32(r), *jpeg_len = u32(r + 4);
    v->next++;
    return 1;
}

bool fhv_read(fhv_t *v, void *buf, uint32_t n) { return fread(buf, 1, n, v->f) == n; }

int32_t fhv_seek(fhv_t *v, uint32_t frame)
{
    if (!v->index) return -1;
    if (frame >= v->frames) frame = v->frames - 1;
    uint32_t e = frame / v->step;
    if (e >= v->entries) e = v->entries - 1;
    if (fseek(v->f, (long)v->index[e], SEEK_SET) != 0) return -1;
    v->next = e * v->step;
    return (int32_t)v->next;
}

uint64_t fhv_sample_of(const fhv_t *v, uint32_t frame)
{
    const uint64_t rate = v->rate ? v->rate : 44100;
    return (uint64_t)frame * rate * v->fps_den / v->fps_num;
}

uint32_t fhv_ms_of(const fhv_t *v, uint32_t frame) { return (uint32_t)((uint64_t)frame * 1000 * v->fps_den / v->fps_num); }
