// PCM5102A I2S DAC as an audio.out device (firmware/PLAN.md, "Dev-board audio"). The chip cannot be probed
// (no I2C, nothing to read back): the board registers it switched off, and the user enables it in Devices
// once it is wired.
#pragma once
#include "fh1_devices.h"

typedef struct {
    int bck, ws, dout;       // GPIOs: bit clock, word select (LCK), data (DIN)
    int mck;                 // MCLK at 256 x the rate (a codec that needs it, the FH1's ES8311), or -1: none
    int din;                 // data in from a codec's ADC (the FH1's ES8311 mic), or -1: none
    int drive;               // the pins' drive strength, 1 (weakest: slow edges for long wires) to 4; 0: the default
    bool mono;               // one speaker (the FH1's ES8311): both channels always mixed into each slot
    void (*hw_volume)(uint8_t pct);   // the volume set in the codec (finer than scaling 16-bit samples), or NULL
    void (*clock_change)(bool before);   // around a sample rate change (a codec clocked from BCK mutes), or NULL
} fh1_pcm5102a_cfg_t;

extern const fh1_driver_t fh1_pcm5102a_driver;

// Frames in (L, R pairs, 16-bit, at the output's rate) from din, while the output is on: frames read, or -1 (none).
int fh1_pcm5102a_read(int16_t *lr, size_t frames, uint32_t timeout_ms);
uint32_t fh1_pcm5102a_rate(void);
