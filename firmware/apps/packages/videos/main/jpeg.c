// JPEGDEC (jpegdec/: Larry Bank's, Apache 2.0) built here, once: the frames of a video, straight into a picture.
#include <stdlib.h>
#include "fh1_sdk.h"
#define FH1_JPEGDEC                      // the library's C API (jpeg.inl keeps it for a few platforms)
#include "JPEGDEC.h"
#include "jpeg.inl"
#include "jpeg.h"

#ifndef PC_HOST
#include "esp_heap_caps.h"
#endif

static JPEGIMAGE *s_jpg;
#ifndef PC_HOST
static bool s_internal;
#endif

bool vjpeg_init(void)
{
    if (s_jpg) return true;
#ifndef PC_HOST
    // The decoder's tables are read for every pixel: internal RAM when it can spare them, else PSRAM.
    s_jpg = heap_caps_malloc(sizeof(JPEGIMAGE), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_internal = s_jpg != NULL;
#endif
    if (!s_jpg) s_jpg = malloc(sizeof(JPEGIMAGE));
    return s_jpg != NULL;
}

void vjpeg_free(void)
{
#ifndef PC_HOST
    if (s_internal) heap_caps_free(s_jpg);
    else
#endif
        free(s_jpg);
    s_jpg = NULL;
}

static int no_draw(JPEGDRAW *d)
{
    (void)d;
    return 1;
}

void vjpeg_simd(bool on)
{
#ifdef ESP32S3_SIMD
    fh1_jpeg_simd = on;
#else
    (void)on;
#endif
}

bool vjpeg_decode(const uint8_t *data, int len, uint16_t *px, int pitch)
{
    if (((uintptr_t)px & 15) || !s_jpg || !JPEG_openRAM(s_jpg, (uint8_t *)data, len, no_draw)) return false;
    if (JPEG_getWidth(s_jpg) > pitch) {
        JPEG_close(s_jpg);
        return false;
    }
    JPEG_setPixelType(s_jpg, RGB565_LITTLE_ENDIAN);
    JPEG_setFramebuffer(s_jpg, px);
    // The framebuffer's rows are the crop width apart: the picture's own width (a multiple of its blocks' width).
    int cx, cy, cw, ch;
    JPEG_getCropArea(s_jpg, &cx, &cy, &cw, &ch);
    const bool ok = cw <= pitch && JPEG_decode(s_jpg, 0, 0, 0);
    JPEG_close(s_jpg);
    return ok;
}
