/*
 * OKI MSM5205 ADPCM, after MAME's src/devices/sound/msm5205.cpp (license
 * BSD-3-Clause, copyright-holders Aaron Giles), in plain C, for the master
 * clock modes (a prescaler of 48, 64 or 96): the chip makes its own sample
 * clock (VCK), and at each falling edge calls the board, which feeds it the
 * next nibble (MAME's vck_legacy_callback), then decodes it.
 *
 * Rendered at the output rate: each output sample holds the DAC's value at
 * that moment, as the chip's analog output does between its samples.
 */
#ifndef RA_MSM5205_H
#define RA_MSM5205_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct msm5205
{
    uint32_t clock;     /* the master clock */
    int prescaler;      /* 48, 64 or 96 */
    uint32_t tick_add;  /* VCK periods per output sample, 16.16 */
    uint32_t tick_pos;  /* 16.16, the time since the last VCK falling edge */
    uint8_t data;       /* the nibble latched */
    uint8_t reset;      /* the reset pin */
    uint8_t bitwidth;   /* 4 */
    int32_t signal;     /* -2048..2047 */
    int32_t step;
    /* called at every VCK falling edge, before the nibble is decoded */
    void (*vck)(struct msm5205 *chip, void *arg);
    void *arg;
} msm5205_t;

void msm5205_init(msm5205_t *chip, uint32_t clock, int prescaler, uint32_t samplerate);
void msm5205_reset(msm5205_t *chip);
void msm5205_reset_w(msm5205_t *chip, int state);
void msm5205_data_w(msm5205_t *chip, uint8_t data);

/* n output samples of the DAC, added to out (MAME's level x 32768: 10 bits
 * of the 12-bit signal, times 8). */
void msm5205_render(msm5205_t *chip, int32_t *out, int n);

#ifdef __cplusplus
}
#endif

#endif
