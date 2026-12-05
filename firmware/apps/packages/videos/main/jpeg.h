// One JPEG (a video frame) decoded into a picture: JPEGDEC, built once in jpeg.c.
#pragma once
#include <stdbool.h>
#include <stdint.h>

bool vjpeg_init(void);           // its working memory (about 20 KB), internal RAM when there is room
void vjpeg_free(void);
// The JPEG at data (len bytes) into px, a picture `pitch` pixels wide with room for the JPEG's height rounded up to
// 16 rows (the decoder writes whole blocks): RGB565 as the screen takes it. px must be 16-byte aligned (the S3's
// vector stores ignore the address's low bits). false: not a JPEG it decodes, or px not aligned.
bool vjpeg_decode(const uint8_t *data, int len, uint16_t *px, int pitch);
// The S3's vector colour conversion (jpegdec/s3_simd_*.S) on or off (plain C); on at first. Nothing on the PC.
void vjpeg_simd(bool on);
