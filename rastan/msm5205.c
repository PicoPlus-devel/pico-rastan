/*
 * OKI MSM5205 ADPCM, after MAME's src/devices/sound/msm5205.cpp (license
 * BSD-3-Clause, copyright-holders Aaron Giles); see msm5205.h.
 */
#include "msm5205.h"

#include <math.h>

#include "ra_port.h"

/* step size index shift table */
static const int index_shift[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

/* the difference table, MAME's compute_tables(), the same for every chip */
static int16_t RA_RAM_DATA diff_lookup[49 * 16];
static int tables_done = 0;

static void compute_tables(void)
{
    /* nibble to bit map */
    static const int nbl2bit[16][4] = {
        {1, 0, 0, 0},  {1, 0, 0, 1},  {1, 0, 1, 0},  {1, 0, 1, 1},  {1, 1, 0, 0},  {1, 1, 0, 1},
        {1, 1, 1, 0},  {1, 1, 1, 1},  {-1, 0, 0, 0}, {-1, 0, 0, 1}, {-1, 0, 1, 0}, {-1, 0, 1, 1},
        {-1, 1, 0, 0}, {-1, 1, 0, 1}, {-1, 1, 1, 0}, {-1, 1, 1, 1}};

    if (tables_done)
        return;
    tables_done = 1;
    /* loop over all possible steps */
    for (int step = 0; step <= 48; step++)
    {
        /* compute the step value */
        int stepval = (int)floor(16.0 * pow(11.0 / 10.0, (double)step));

        /* loop over all nibbles and compute the difference */
        for (int nib = 0; nib < 16; nib++)
        {
            diff_lookup[step * 16 + nib] =
                (int16_t)(nbl2bit[nib][0] * (stepval * nbl2bit[nib][1] + stepval / 2 * nbl2bit[nib][2] +
                                             stepval / 4 * nbl2bit[nib][3] + stepval / 8));
        }
    }
}

void msm5205_init(msm5205_t *chip, uint32_t clock, int prescaler, uint32_t samplerate)
{
    compute_tables();
    chip->clock = clock;
    chip->prescaler = prescaler;
    chip->bitwidth = 4;
    /* VCK = clock / prescaler; in VCK periods per output sample, 16.16 */
    chip->tick_add = (uint32_t)(((uint64_t)clock << 16) / ((uint64_t)prescaler * samplerate));
    chip->vck = 0;
    chip->arg = 0;
    msm5205_reset(chip);
}

void msm5205_reset(msm5205_t *chip)
{
    /* initialize work */
    chip->data = 0;
    chip->reset = 0;
    chip->signal = 0;
    chip->step = 0;
    chip->tick_pos = 0;
}

void msm5205_reset_w(msm5205_t *chip, int state)
{
    chip->reset = (uint8_t)state;
}

void msm5205_data_w(msm5205_t *chip, uint8_t data)
{
    if (chip->bitwidth == 4)
        chip->data = data & 0x0f;
    else
        chip->data = (uint8_t)((data & 0x07) << 1); /* unknown */
}

/* MAME's update_adpcm, at the VCK falling edge */
static void RA_HOT(update_adpcm)(msm5205_t *chip)
{
    int new_signal;

    /* callback user handler and latch next data */
    if (chip->vck)
        chip->vck(chip, chip->arg);

    /* reset check at last high edge of VCK */
    if (chip->reset)
    {
        new_signal = 0;
        chip->step = 0;
    }
    else
    {
        /* update signal */
        int val = chip->data;
        new_signal = chip->signal + diff_lookup[chip->step * 16 + (val & 15)];
        if (new_signal > 2047)
            new_signal = 2047;
        else if (new_signal < -2048)
            new_signal = -2048;
        chip->step += index_shift[val & 7];
        if (chip->step > 48)
            chip->step = 48;
        else if (chip->step < 0)
            chip->step = 0;
    }
    chip->signal = new_signal;
}

void RA_HOT(msm5205_render)(msm5205_t *chip, int32_t *out, int n)
{
    for (int i = 0; i < n; i++)
    {
        chip->tick_pos += chip->tick_add;
        while (chip->tick_pos >= 0x10000u)
        {
            chip->tick_pos -= 0x10000u;
            update_adpcm(chip);
        }
        /* the 10-bit DAC: the signal's low two bits dropped */
        out[i] += (chip->signal & ~3) * 8;
    }
}
