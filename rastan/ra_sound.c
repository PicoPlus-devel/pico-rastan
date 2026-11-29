/*
 * Rastan: the sound board, after MAME's taito/rastan.cpp (license
 * GPL-2.0-or-later, copyright-holders Jarek Burczynski).
 *
 * Z80 at 4 MHz:
 *   0000-3fff  ROM
 *   4000-7fff  ROM bank: 4 banks of 16 KB of the same ROM, chosen by the
 *              YM2151's CT1 and CT2 outputs (register 1b, bits 6-7)
 *   8000-8fff  RAM
 *   9000-9001  YM2151 (4 MHz); its interrupt is the Z80's IRQ
 *   a000  (w)  PC060HA: the register selected
 *   a001       PC060HA: the register; NMI from it, and the reset line
 *   b000  (w)  MSM5205: start address, bits 8-15
 *   c000  (w)  MSM5205: start
 *   d000  (w)  MSM5205: stop (and the address's low byte cleared)
 *   The MSM5205 (384 kHz, 8 kHz) is fed by the board, a byte of the 64 KB
 *   sample ROM per two samples, the high nibble first, from the address set.
 *   MAME's mix, one speaker: the YM2151's two outputs at 0.50 each, the
 *   MSM5205 at 0.60.
 *
 * The Z80 runs with the 68000 (ra.c, ra_z80_catch_up), here, on the same
 * core. It sees the YM2151 only through its status and its interrupt, which
 * come from the timers: a copy of the chip that runs nothing but its timers
 * is kept here, advanced to the Z80's time at every access and run between
 * the moments its status can change, so the Z80 takes its interrupts at the
 * same cycles as with the whole chip. Every write to the two chips goes into
 * the frame's log, at its sample in the frame; the copies that make the
 * sound (ra_sound_frame) play the log back after the frame, on this core or
 * on core1: the same writes at the same samples, so the same sound.
 *
 * The program's main loop does little but write YM2151 register 1b (the ROM
 * bank) with the value it holds already, and turn the PC060HA's NMI off and
 * on, thousands of times a frame. A write to the YM2151 that stores the value
 * its register holds is left out of the log, as it changes nothing; so the
 * Z80's polling loop detector (z80.h) sees the loop for what it is, a wait,
 * and lets it pass at once. The registers whose writes do something whatever
 * the value (01 LFO reset, 08 key on, 10-14 the timers, 19 two registers in
 * one) always count.
 */
#include "ra_internal.h"

#include "msm5205.h"
#include "ym2151.h"
#include "z80.h"

#define YM_CLOCK 4000000
#define MSM_CLOCK 384000

#define YM_GAIN_Q8 128  /* 0.50 */
#define MSM_GAIN_Q8 154 /* 0.60 */
#define MASTER 1

/* ===========================================================================
 * The Z80, with the 68000
 * ======================================================================== */

typedef struct
{
    z80_t cpu;
    uint8_t ram[0x1000];
    uint8_t bank;
    uint8_t held; /* in reset, from the PC060HA */
    ym2151_t timers; /* the YM2151's copy for the status and the interrupt */
    uint8_t ym_reg;  /* the register selected */
    uint8_t ym_val[256], ym_known[256]; /* what each register was written last */
    uint32_t ym_pos; /* the samples of the frame the copy has run */
    int32_t base;    /* the Z80's cycle of the frame is base - cpu.icount */
    int nout;        /* samples a frame */
} z80_side_t;

static z80_side_t zs;

static inline uint32_t RA_HOT(z_now)(void)
{
    return (uint32_t)(zs.base - zs.cpu.icount);
}

/* the sample of the frame a cycle of the Z80 falls in */
static inline uint32_t RA_HOT(sample_at)(uint32_t cycle)
{
    if (cycle >= RA_Z80_PER_FRAME)
        return (uint32_t)zs.nout;
    return (cycle * (uint32_t)zs.nout) / RA_Z80_PER_FRAME;
}

static inline void RA_HOT(update_irq)(void)
{
    z80_set_irq_line(&zs.cpu, ym2151_irq(&zs.timers));
}

/* the timers up to the Z80's time, and the interrupt as it is then */
static void RA_HOT(timers_to_now)(void)
{
    const uint32_t s = sample_at(z_now());
    if (s > zs.ym_pos)
    {
        const int before = ym2151_irq(&zs.timers);
        ym2151_advance_timers(&zs.timers, (int)(s - zs.ym_pos));
        zs.ym_pos = s;
        if (ym2151_irq(&zs.timers) && !before)
            m.stats.ym_irqs++;
        update_irq();
    }
}

/* ends the Z80's run after the instruction it is in, the time kept */
static inline void RA_HOT(stop_run)(void)
{
    zs.base -= zs.cpu.icount;
    zs.cpu.icount = 0;
}

static void RA_HOT(log_event)(int kind, uint8_t reg, uint8_t data)
{
    if (m.nevents >= RA_MAX_EVENTS)
        return;
    const uint32_t s = sample_at(z_now());
    m.events[m.nevents++] = s | ((uint32_t)kind << 10) | ((uint32_t)reg << 12) | ((uint32_t)data << 20);
}

static void set_bank(uint8_t bank)
{
    zs.bank = bank & 3;
    const uint8_t *base = m.part[RA_P_SOUND] + (uint32_t)zs.bank * 0x4000;
    for (int p = 0; p < 0x40; p++)
        zs.cpu.rd_page[0x40 + p] = base + p * 256;
}

static uint8_t RA_HOT(z_read)(z80_t *cpu, uint16_t addr)
{
    (void)cpu;
    switch (addr)
    {
    case 0x9000:
        return ym2151_read(&zs.timers, 0);
    case 0x9001:
        timers_to_now();
        return ym2151_read(&zs.timers, 1);
    case 0xa001:
        return ra_ciu_slave_comm_r();
    }
    return 0; /* unmapped */
}

static void RA_HOT(z_write)(z80_t *cpu, uint16_t addr, uint8_t data)
{
    (void)cpu;
    switch (addr)
    {
    case 0x9000:
        zs.ym_reg = data;
        break;
    case 0x9001:
    {
        const uint8_t r = zs.ym_reg;
        const int always = r == 0x01 || r == 0x08 || (r >= 0x10 && r <= 0x14) || r == 0x19;
        if (!always && zs.ym_known[r] && zs.ym_val[r] == data)
            break; /* the value it holds: nothing changes */
        zs.ym_known[r] = 1;
        zs.ym_val[r] = data;
        z80_spin_break(&zs.cpu);
        timers_to_now();
        ym2151_write(&zs.timers, 0, r);
        ym2151_write(&zs.timers, 1, data);
        log_event(RA_EV_YM, r, data);
        m.stats.ym_writes++;
        if (zs.ym_reg == 0x1b) /* CT1, CT2: the ROM bank */
            set_bank((uint8_t)(data >> 6));
        else if (zs.ym_reg >= 0x10 && zs.ym_reg <= 0x14)
        {
            /* the timers changed: when the status changes next too */
            update_irq();
            stop_run();
        }
        break;
    }
    case 0xa000:
        ra_ciu_slave_port_w(data);
        break;
    case 0xa001:
        ra_ciu_slave_comm_w(data);
        break;
    case 0xb000:
        z80_spin_break(&zs.cpu);
        log_event(RA_EV_MSM_ADDR, 0, data);
        break;
    case 0xc000:
        z80_spin_break(&zs.cpu);
        log_event(RA_EV_MSM_START, 0, 0);
        m.stats.msm_starts++;
        break;
    case 0xd000:
        z80_spin_break(&zs.cpu);
        log_event(RA_EV_MSM_STOP, 0, 0);
        break;
    }
}

static uint8_t z_in(z80_t *cpu, uint16_t port)
{
    (void)cpu;
    (void)port;
    return 0xff;
}

static void z_out(z80_t *cpu, uint16_t port, uint8_t data)
{
    (void)cpu;
    (void)port;
    (void)data;
}

void ra_z80_start(void)
{
    zs.nout = m.samplerate / 60;
    ym2151_init(&zs.timers, YM_CLOCK, (uint32_t)m.samplerate);
}

void ra_z80_reset(void)
{
    z80_t *cpu = &zs.cpu;
    z80_init(cpu);
    z80_reset(cpu);
    for (int p = 0; p < 256; p++)
    {
        cpu->rd_page[p] = NULL;
        cpu->wr_page[p] = NULL;
    }
    for (int p = 0; p < 0x40; p++)
        cpu->rd_page[p] = m.part[RA_P_SOUND] + p * 256;
    for (int p = 0; p < 0x10; p++)
        cpu->rd_page[0x80 + p] = cpu->wr_page[0x80 + p] = zs.ram + p * 256;
    cpu->read = z_read;
    cpu->write = z_write;
    cpu->in = z_in;
    cpu->out = z_out;
    cpu->spin_state = ra_ciu_state;
    memset(zs.ram, 0, sizeof(zs.ram));
    memset(zs.ym_known, 0, sizeof(zs.ym_known));
    set_bank(0);
    zs.held = 0;
    zs.ym_reg = 0;
    zs.ym_pos = 0;
    zs.base = 0;
    cpu->icount = 0;
    ym2151_reset(&zs.timers);
}

void RA_HOT(ra_z80_set_nmi)(int state)
{
    z80_set_nmi_line(&zs.cpu, state);
}

/* MAME's INPUT_LINE_RESET: held while asserted, from the start once released */
void RA_HOT(ra_z80_set_reset)(int state)
{
    if (state)
        zs.held = 1;
    else if (zs.held)
    {
        const uint32_t now = z_now();
        const uint8_t nmi = zs.cpu.nmi_state;
        z80_reset(&zs.cpu);
        zs.cpu.nmi_state = nmi;
        zs.cpu.icount = 0;
        zs.base = (int32_t)now;
        update_irq();
        zs.held = 0;
    }
}

uint32_t ra_z80_pc(void)
{
    return zs.cpu.pc.w;
}

uint32_t ra_z80_spins(void)
{
    return zs.cpu.spins;
}

void RA_HOT(ra_z80_catch_up)(uint32_t target)
{
    if (target > RA_Z80_PER_FRAME)
        target = RA_Z80_PER_FRAME;
    RA_PROF_START(t0);
    while (z_now() < target)
    {
        timers_to_now();
        const uint32_t now = z_now();
        /* up to the target, or to the first cycle the status changes at */
        uint32_t end = target;
        const int n = ym2151_status_horizon(&zs.timers);
        if (n >= 0)
        {
            const uint32_t cs = zs.ym_pos + (uint32_t)n;
            const uint32_t cc = (cs * RA_Z80_PER_FRAME + (uint32_t)zs.nout - 1) / (uint32_t)zs.nout;
            if (cc < end)
                end = cc;
        }
        if (zs.held)
        {
            /* held in reset: the time passes */
            zs.base = (int32_t)end + zs.cpu.icount;
            continue;
        }
        /* the last run's overshoot is in `now` already */
        zs.cpu.icount = (int32_t)(end - now);
        zs.base = (int32_t)end;
        z80_run(&zs.cpu, 0);
    }
    timers_to_now();
    RA_PROF_ADD(7, t0);
}

void RA_HOT(ra_z80_end_frame)(void)
{
    ra_z80_catch_up(RA_Z80_PER_FRAME);
    /* the next frame's cycles and samples: the overshoot carried */
    zs.base -= RA_Z80_PER_FRAME;
    zs.ym_pos -= (uint32_t)zs.nout;
}

/* ===========================================================================
 * The sound, from the log
 * ======================================================================== */

#define MAX_CHUNK 64

typedef struct
{
    ym2151_t ym;
    msm5205_t msm;
    uint16_t adpcm_pos;
    uint8_t adpcm_ff, adpcm_byte;

    /* the frame being made */
    int16_t *out; /* stereo, interleaved */
    int nout, pos;
} sound_t;

static sound_t snd;

/* The host harness's choice of what is heard (--only): bit 0 the YM2151,
 * bit 1 the MSM5205. */
int ra_snd_mask = 3;

static inline int16_t RA_HOT(clamp16)(int32_t v)
{
    if (v > 32767)
        return 32767;
    if (v < -32768)
        return -32768;
    return (int16_t)v;
}

/* MAME's msm5205_vck: a byte of the samples every two calls, through an
 * LS157: its high nibble, then its low one */
static void RA_HOT(adpcm_vck)(msm5205_t *chip, void *arg)
{
    (void)arg;
    snd.adpcm_ff = !snd.adpcm_ff;
    if (snd.adpcm_ff)
    {
        snd.adpcm_byte = m.part[RA_P_ADPCM][snd.adpcm_pos];
        snd.adpcm_pos = (uint16_t)(snd.adpcm_pos + 1);
        msm5205_data_w(chip, (uint8_t)(snd.adpcm_byte >> 4));
    }
    else
        msm5205_data_w(chip, (uint8_t)(snd.adpcm_byte & 0x0f));
}

static void RA_HOT(render_upto)(int upto)
{
    if (upto > snd.nout)
        upto = snd.nout;
    while (snd.pos < upto)
    {
        int n = upto - snd.pos;
        if (n > MAX_CHUNK)
            n = MAX_CHUNK;
        int32_t l[MAX_CHUNK], r[MAX_CHUNK], a[MAX_CHUNK];
        for (int i = 0; i < n; i++)
            l[i] = r[i] = a[i] = 0;
        RA_PROF_START(t0);
        ym2151_render(&snd.ym, l, r, n);
        RA_PROF_ADD(2, t0);
        RA_PROF_START(t1);
        msm5205_render(&snd.msm, a, n);
        RA_PROF_ADD(3, t1);
        const int gy = (ra_snd_mask & 1) ? YM_GAIN_Q8 * MASTER : 0;
        const int ga = (ra_snd_mask & 2) ? MSM_GAIN_Q8 * MASTER : 0;
        int16_t *out = snd.out + 2 * snd.pos;
        for (int i = 0; i < n; i++)
        {
            const int16_t v = clamp16(((l[i] + r[i]) * gy >> 8) + (a[i] * ga >> 8));
            out[2 * i] = v;
            out[2 * i + 1] = v;
        }
        snd.pos += n;
    }
}

void ra_sound_reset(void)
{
    ym2151_init(&snd.ym, YM_CLOCK, (uint32_t)m.samplerate);
    ym2151_reset(&snd.ym);
    msm5205_init(&snd.msm, MSM_CLOCK, 48, (uint32_t)m.samplerate);
    snd.msm.vck = adpcm_vck;
    snd.msm.arg = NULL;
    msm5205_reset(&snd.msm);
    msm5205_reset_w(&snd.msm, 1);
    snd.adpcm_pos = 0;
    snd.adpcm_ff = 0;
    snd.adpcm_byte = 0;
}

void RA_HOT(ra_sound_frame)(const ra_event_t *events, int nevents, int16_t *audio, int n)
{
    for (int i = 0; i < 2 * n; i++)
        audio[i] = 0;
    if (m.set < 0)
        return;
    snd.out = audio;
    snd.nout = n;
    snd.pos = 0;
    RA_PROF_START(t0);
    for (int i = 0; i < nevents; i++)
    {
        const ra_event_t e = events[i];
        render_upto((int)(e & 0x3ff));
        const uint8_t reg = (uint8_t)(e >> 12), data = (uint8_t)(e >> 20);
        switch ((e >> 10) & 3)
        {
        case RA_EV_YM:
            ym2151_write(&snd.ym, 0, reg);
            ym2151_write(&snd.ym, 1, data);
            break;
        case RA_EV_MSM_ADDR:
            snd.adpcm_pos = (uint16_t)((snd.adpcm_pos & 0x00ff) | (data << 8));
            break;
        case RA_EV_MSM_START:
            msm5205_reset_w(&snd.msm, 0);
            snd.adpcm_ff = 0;
            break;
        case RA_EV_MSM_STOP:
            msm5205_reset_w(&snd.msm, 1);
            snd.adpcm_pos &= 0xff00;
            break;
        }
    }
    render_upto(n);
    RA_PROF_ADD(1, t0); /* the chips (2, 3) included */
}
