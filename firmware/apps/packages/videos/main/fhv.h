// The .fhv video file (firmware/tools/fh1video.py writes it): a header, then per frame its sound and its JPEG,
// then an index of where every step-th frame starts.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define FHV_HEADER 128

typedef struct {
    FILE *f;
    int w, h;                       // the picture
    uint32_t fps_num, fps_den;
    uint32_t rate;                  // the sound's samples a second (mono, 16-bit), 0: none
    uint32_t frames, step, entries, largest;   // frames; the index's step and entries; the largest JPEG
    uint64_t index_at;
    uint32_t *index;                // where frame i * step starts (files stay under 4 GB: FAT32)
    char title[81];
    uint32_t next;                  // the frame the next record holds
} fhv_t;

// The header only (a list of videos), or with the index too (to play).
bool fhv_open(fhv_t *v, const char *path, bool to_play);
void fhv_close(fhv_t *v);
// The next frame's record: its sound's samples and its JPEG's bytes, then read them in that order. 0: the end.
int fhv_next(fhv_t *v, uint32_t *samples, uint32_t *jpeg_len);
bool fhv_read(fhv_t *v, void *buf, uint32_t n);
// To the indexed frame at or before frame: returns it (the next record's), or -1.
int32_t fhv_seek(fhv_t *v, uint32_t frame);
// Frame k's first sound sample (also its time, in samples, when there is no sound: at 44.1 kHz then).
uint64_t fhv_sample_of(const fhv_t *v, uint32_t frame);
uint32_t fhv_ms_of(const fhv_t *v, uint32_t frame);
