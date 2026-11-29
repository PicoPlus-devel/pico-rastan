/*
 * Rastan: the 68000's side of the board, the PC060HA and the frame, after
 * MAME's taito/rastan.cpp (license GPL-2.0-or-later, copyright-holders Jarek
 * Burczynski), taito/pc080sn.cpp (license BSD-3-Clause, Nicola Salmoria)
 * and shared/taitosnd.cpp (license BSD-3-Clause, Philip Bennett).
 *
 * Main CPU (68000, 8 MHz):
 *   000000-05ffff  ROM
 *   10c000-10ffff  RAM
 *   200000-200fff  palette: 2048 colours of xBGR555
 *   380000  (w)    sprite control: b5-7 the sprites' colour bank, b0-3 coin
 *                  lockouts and counters
 *   390000-39000b  (r) P1, P2, SPECIAL, SYSTEM, DSWA, DSWB (the low byte)
 *   3c0000  (w)    watchdog
 *   3e0001  (w)    PC060HA: the register selected
 *   3e0003         PC060HA: the register (4 bits)
 *   c00000-c0ffff  PC080SN RAM: the two layers' maps and X scroll per line
 *   c20000-c20003  (w) PC080SN Y scroll of the two layers
 *   c40000-c40003  (w) PC080SN X scroll
 *   c50000-c50003  (w) PC080SN control (b0 flip screen)
 *   d00000-d03fff  PC090OJ RAM: 256 sprites of 4 words; at 1bfe its control
 * Interrupt: IRQ5 at the start of vblank, until the CPU acknowledges it
 * (MAME's irq5_line_hold). Unmapped addresses read 0.
 *
 * The PC060HA passes 4-bit values both ways through two pairs of registers,
 * with a status register on each side; a value from the 68000 raises the
 * Z80's NMI while it allows it, and the 68000 also holds the Z80's reset
 * line through it. MAME brings the Z80 up to the 68000's time whenever the
 * 68000 reads or writes the port (scheduler().synchronize()); so does this
 * board, at every access of the 68000 that the Z80 can see. Nothing else
 * passes between the two, so the 68000 runs a whole frame at a time.
 */
#include "ra_internal.h"

#include "ra_bus.h"
#include "m68k.h"

ra_t m = {.set = -1};

const uint16_t *ra_fetch_page[256];

/* what is not mapped reads as zeros (flash) */
static const uint16_t zero_page[2048];

/* The 4 KB pages of the program ROM kept in SRAM, in order of how much they
 * are read: 85% of the instructions of Rastan (World, Rev 1) in 100 s of
 * attract mode and scripted play (the host harness's --profile). */
static const uint8_t hot_pages[] = {65, 60, 68, 66, 84, 64, 83, 85};
#define NHOT (int)(sizeof(hot_pages) / sizeof(hot_pages[0]))

#if RA_FRAME_STATS
uint32_t ra_prof[RA_NPROF];
#endif

/* the 68000's overshoot of the last frame: cycles of this frame already run */
static int32_t debt;

uint32_t RA_HOT(ra_main_cycle_now)(void)
{
    int32_t cycle = debt + m68k_cycles_run();
    if (cycle < 0)
        cycle = 0;
    return (uint32_t)cycle;
}

/* the Z80 up to the 68000's time; and a change for the 68000's polling
 * loop detector (m68kcpu.c): what the 68000 reads from the PC060HA changes
 * with the Z80's time */
static inline void RA_HOT(sync_z80)(void)
{
    ra_m68k_changes++;
    ra_z80_catch_up(ra_main_cycle_now() >> 1);
}

/* ---------------------------------------------------------------------------
 * The PC060HA, MAME's tc0140syt_device
 * ------------------------------------------------------------------------ */

#define PORT01_FULL 0x01
#define PORT23_FULL 0x02
#define PORT01_FULL_MASTER 0x04
#define PORT23_FULL_MASTER 0x08

static void RA_HOT(ciu_update_nmi)(void)
{
    const int pending = (m.ciu.status & (PORT23_FULL | PORT01_FULL)) != 0;
    ra_z80_set_nmi(pending && m.ciu.nmi_enabled);
}

static void RA_HOT(ciu_master_port_w)(uint8_t data)
{
    m.ciu.mainmode = data & 0x0f;
}

static void RA_HOT(ciu_master_comm_w)(uint8_t data)
{
    sync_z80();
    data &= 0x0f;
    m.stats.commands++;
    switch (m.ciu.mainmode)
    {
    case 0x00:
    case 0x02:
        m.ciu.slavedata[m.ciu.mainmode++] = data;
        break;
    case 0x01:
        m.ciu.slavedata[m.ciu.mainmode++] = data;
        m.ciu.status |= PORT01_FULL;
        ciu_update_nmi();
        break;
    case 0x03:
        m.ciu.slavedata[m.ciu.mainmode++] = data;
        m.ciu.status |= PORT23_FULL;
        ciu_update_nmi();
        break;
    case 0x04: /* a high-low transition resets the sound CPU */
        m.ciu.reset = data ? 1 : 0;
        ra_z80_set_reset(m.ciu.reset);
        break;
    }
}

static uint8_t RA_HOT(ciu_master_comm_r)(void)
{
    sync_z80();
    uint8_t res = 0;
    switch (m.ciu.mainmode)
    {
    case 0x00:
    case 0x02:
        res = m.ciu.masterdata[m.ciu.mainmode++];
        break;
    case 0x01:
        res = m.ciu.masterdata[m.ciu.mainmode++];
        m.ciu.status &= (uint8_t)~PORT01_FULL_MASTER;
        break;
    case 0x03:
        res = m.ciu.masterdata[m.ciu.mainmode++];
        m.ciu.status &= (uint8_t)~PORT23_FULL_MASTER;
        break;
    case 0x04:
        res = m.ciu.status;
        break;
    }
    return res;
}

uint64_t RA_HOT(ra_ciu_state)(void)
{
    const ra_ciu_t *c = &m.ciu;
    uint64_t v = (uint64_t)(c->mainmode & 15) | ((uint64_t)(c->submode & 15) << 4) | ((uint64_t)c->status << 8) |
                 ((uint64_t)c->nmi_enabled << 16) | ((uint64_t)c->reset << 17);
    for (int i = 0; i < 4; i++)
        v |= ((uint64_t)(c->slavedata[i] & 15) << (20 + 4 * i)) | ((uint64_t)(c->masterdata[i] & 15) << (36 + 4 * i));
    return v;
}

void RA_HOT(ra_ciu_slave_port_w)(uint8_t data)
{
    m.ciu.submode = data & 0x0f;
}

void RA_HOT(ra_ciu_slave_comm_w)(uint8_t data)
{
    data &= 0x0f;
    switch (m.ciu.submode)
    {
    case 0x00:
    case 0x02:
        m.ciu.masterdata[m.ciu.submode++] = data;
        break;
    case 0x01:
        m.ciu.masterdata[m.ciu.submode++] = data;
        m.ciu.status |= PORT01_FULL_MASTER;
        break;
    case 0x03:
        m.ciu.masterdata[m.ciu.submode++] = data;
        m.ciu.status |= PORT23_FULL_MASTER;
        break;
    case 0x05: /* NMI disable */
        m.ciu.nmi_enabled = 0;
        ciu_update_nmi();
        break;
    case 0x06: /* NMI enable */
        m.ciu.nmi_enabled = 1;
        ciu_update_nmi();
        break;
    }
}

uint8_t RA_HOT(ra_ciu_slave_comm_r)(void)
{
    uint8_t res = 0;
    switch (m.ciu.submode)
    {
    case 0x00:
    case 0x02:
        res = m.ciu.slavedata[m.ciu.submode++];
        break;
    case 0x01:
        res = m.ciu.slavedata[m.ciu.submode++];
        m.ciu.status &= (uint8_t)~PORT01_FULL;
        ciu_update_nmi();
        break;
    case 0x03:
        res = m.ciu.slavedata[m.ciu.submode++];
        m.ciu.status &= (uint8_t)~PORT23_FULL;
        ciu_update_nmi();
        break;
    case 0x04:
        res = m.ciu.status;
        break;
    }
    return res;
}

/* ---------------------------------------------------------------------------
 * The slow side of the bus
 * ------------------------------------------------------------------------ */

static uint8_t inputs_port(int n)
{
    const uint32_t in = m.inputs;
    switch (n)
    {
    case 0: /* P1, P2: up, down, left, right, button 1, button 2, active low */
    case 1:
    {
        const uint32_t p = n ? in >> 8 : in;
        return (uint8_t)~(((p & RA_IN_UP) ? 0x01 : 0) | ((p & RA_IN_DOWN) ? 0x02 : 0) |
                          ((p & RA_IN_LEFT) ? 0x04 : 0) | ((p & RA_IN_RIGHT) ? 0x08 : 0) |
                          ((p & RA_IN_B1) ? 0x10 : 0) | ((p & RA_IN_B2) ? 0x20 : 0));
    }
    case 2: /* SPECIAL: b4-6 from the PC050, 0: the coin lockouts not checked */
        return 0x8f;
    case 3: /* SYSTEM: service, tilt, starts (active low); coins (active high) */
        return (uint8_t)(0x1f & ~(((in & RA_IN_SERVICE) ? 0x01 : 0) | ((in & RA_IN_START1) ? 0x08 : 0) |
                                  ((in & RA_IN_START2) ? 0x10 : 0))) |
               ((in & RA_IN_COIN1) ? 0x20 : 0) | ((in & RA_IN_COIN2) ? 0x40 : 0);
    case 4:
        return m.dswa;
    case 5:
        return m.dswb;
    }
    return 0;
}

unsigned RA_HOT(ra_m68k_read16_slow)(unsigned a)
{
    switch (a >> 16)
    {
    case 0x20:
        if ((a & 0xffff) < 0x1000)
            return m.palette[(a & 0xfff) >> 1];
        break;
    case 0x39:
        if ((a & 0xffff) < 0x0c)
            return inputs_port((a & 0xf) >> 1);
        break;
    case 0x3e:
        if ((a & 0xffff) == 0x0002)
            return ciu_master_comm_r(); /* the low byte, 3e0003 */
        break;
    }
    return 0; /* unmapped, and the write-only registers */
}

unsigned RA_HOT(ra_m68k_read8_slow)(unsigned a)
{
    if ((a >> 16) == 0x3e)
        return (a & 0xffff) == 0x0003 ? ciu_master_comm_r() : 0;
    const unsigned v = ra_m68k_read16_slow(a & ~1u);
    return (a & 1) ? (v & 0xff) : (v >> 8);
}

/* a register of 16 bits written a byte at a time (MAME's COMBINE_DATA) */
static inline uint16_t combine8(uint16_t old, unsigned a, unsigned v)
{
    return (a & 1) ? (uint16_t)((old & 0xff00) | (v & 0xff)) : (uint16_t)((old & 0x00ff) | ((v & 0xff) << 8));
}

static void RA_HOT(scn_ctrl_w)(unsigned a, uint16_t v)
{
    /* c20000/2 Y scroll, c40000/2 X scroll, c50000/2 control */
    const int k = (int)((a >> 1) & 1);
    switch ((a >> 16) & 0xff)
    {
    case 0xc2:
        m.scn_ctrl[0 + k] = v;
        break;
    case 0xc4:
        m.scn_ctrl[2 + k] = v;
        break;
    case 0xc5:
        m.scn_ctrl[4 + k] = v;
        break;
    }
}

static uint16_t scn_ctrl_r(unsigned a)
{
    const int k = (int)((a >> 1) & 1);
    switch ((a >> 16) & 0xff)
    {
    case 0xc2:
        return m.scn_ctrl[0 + k];
    case 0xc4:
        return m.scn_ctrl[2 + k];
    default:
        return m.scn_ctrl[4 + k];
    }
}

void RA_HOT(ra_m68k_write16_slow)(unsigned a, unsigned v)
{
    if ((a >> 16) != 0x3c) /* all but the watchdog: a change, for m68kcpu.c */
        ra_m68k_changes++;
    switch (a >> 16)
    {
    case 0x20:
        if ((a & 0xffff) < 0x1000)
        {
            m.palette[(a & 0xfff) >> 1] = (uint16_t)v;
            m.palette_dirty = 1;
        }
        break;
    case 0x38:
        if ((a & 0xffff) == 0)
            m.sprite_ctrl = (uint16_t)v;
        break;
    case 0x3e:
        if ((a & 0xffff) == 0x0000)
            ciu_master_port_w((uint8_t)v);
        else if ((a & 0xffff) == 0x0002)
            ciu_master_comm_w((uint8_t)v);
        break;
    case 0xc2:
    case 0xc4:
    case 0xc5:
        if ((a & 0xffff) < 4)
            scn_ctrl_w(a, (uint16_t)v);
        break;
    }
    /* 350008, 3c0000 (watchdog): nothing to do */
}

void RA_HOT(ra_m68k_write8_slow)(unsigned a, unsigned v)
{
    if ((a >> 16) != 0x3c)
        ra_m68k_changes++;
    switch (a >> 16)
    {
    case 0x20:
        if ((a & 0xffff) < 0x1000)
        {
            uint16_t *p = &m.palette[(a & 0xfff) >> 1];
            *p = combine8(*p, a, v);
            m.palette_dirty = 1;
        }
        break;
    case 0x38:
        if ((a & 0xfffe) == 0)
            m.sprite_ctrl = (uint16_t)((a & 1) ? (v & 0xff) : ((v & 0xff) << 8));
        break;
    case 0x3e:
        if ((a & 0xffff) == 0x0001)
            ciu_master_port_w((uint8_t)v);
        else if ((a & 0xffff) == 0x0003)
            ciu_master_comm_w((uint8_t)v);
        break;
    case 0xc2:
    case 0xc4:
    case 0xc5:
        if ((a & 0xffff) < 4)
            scn_ctrl_w(a, combine8(scn_ctrl_r(a), a, v));
        break;
    }
}

/* MAME's irq5_line_hold: the line is released when the CPU takes it */
int RA_HOT(ra_m68k_int_ack)(int level)
{
    (void)level;
    m68k_set_irq(0);
    return M68K_INT_ACK_AUTOVECTOR;
}

/* ---------------------------------------------------------------------------
 * Life cycle
 * ------------------------------------------------------------------------ */

void ra_init(ra_fmt_t fmt, int samplerate)
{
    m.fmt = fmt;
    m.samplerate = samplerate;
    m.set = -1;
    for (int p = 0; p < 256; p++)
        ra_fetch_page[p] = zero_page;
    ra_video_init();
}

int ra_start(ra_set_id_t set, int variant, const uint8_t *const *parts, const uint32_t *part_sizes,
             ra_alloc_fn fast)
{
    if ((int)set < 0 || set >= RA_SET_COUNT || variant < 0 || variant >= ra_sets[set].nvariants)
        return 0;
    m.fast_bytes = 0;
    for (int p = 0; p < RA_P_COUNT; p++)
    {
        m.part[p] = parts[p];
        m.part_size[p] = part_sizes[p];
    }
    m.spare = (uint16_t *)parts[RA_P_SPARE];
    const uint16_t *rom = (const uint16_t *)parts[RA_P_MAIN];

    /* the pages: the ROM, its hottest pages copied into SRAM, nothing else */
    for (int p = 0; p < 256; p++)
        ra_fetch_page[p] = zero_page;
    for (int p = 0; p < 0x60; p++)
        ra_fetch_page[p] = rom + p * 2048;
    for (int i = 0; i < NHOT; i++)
    {
        uint16_t *copy = fast ? (uint16_t *)fast(4096) : NULL;
        if (!copy)
            break;
        memcpy(copy, rom + hot_pages[i] * 2048, 4096);
        ra_fetch_page[hot_pages[i]] = copy;
        m.fast_bytes += 4096;
    }

    uint8_t dips[RA_DIP_PORTS];
    ra_dip_defaults(set, variant, dips);
    ra_set_dips(dips);
    m.set = set;
    m.variant = variant;

    static int cpu_done;
    if (!cpu_done)
    {
        m68k_init();
        m68k_set_cpu_type(M68K_CPU_TYPE_68000);
        cpu_done = 1;
    }
    ra_z80_start();
    ra_sound_reset();
    ra_reset();
    return 1;
}

int ra_running(void)
{
    return m.set;
}

uint32_t ra_fast_bytes(void)
{
    return m.fast_bytes;
}

const ra_stats_t *ra_stats(void)
{
    m.stats.main_pc = m68k_get_reg(NULL, M68K_REG_PC);
    m.stats.sound_pc = ra_z80_pc();
    extern uint32_t ra_m68k_spins;
    m.stats.m68k_spins = ra_m68k_spins;
    m.stats.z80_spins = ra_z80_spins();
    return &m.stats;
}

void ra_set_dips(const uint8_t *ports)
{
    m.dswa = ports[RA_DIP_DSWA];
    m.dswb = ports[RA_DIP_DSWB];
}

void ra_reset(void)
{
    if (m.set < 0)
        return;
    memset(m.ram, 0, sizeof(m.ram));
    memset(m.palette, 0, sizeof(m.palette));
    memset(m.scn, 0, sizeof(m.scn));
    memset(m.obj, 0, sizeof(m.obj));
    memset(m.spare, 0, RA_SPARE_SIZE);
    memset(m.scn_ctrl, 0, sizeof(m.scn_ctrl));
    memset(&m.ciu, 0, sizeof(m.ciu));
    m.sprite_ctrl = 0;
    m.palette_dirty = 1;
    m.nevents = 0;
    debt = 0;
    memset(&m.stats, 0, sizeof(m.stats));
    ra_video_reset();
    ra_z80_reset();
    m68k_set_irq(0);
    m68k_pulse_reset();
}

/* ---------------------------------------------------------------------------
 * Running
 * ------------------------------------------------------------------------ */

void RA_HOT(ra_run_frame)(uint32_t inputs)
{
    if (m.set < 0)
        return;
    m.inputs = inputs;
    m.nevents = 0;
    RA_PROF_START(t0);
    /* the start of vblank: IRQ5 (MAME's vblank callback) */
    m68k_set_irq(5);
    const int32_t target = RA_MAIN_PER_FRAME - debt;
    if (target > 0)
    {
        const int used = m68k_execute(target);
        debt += used - RA_MAIN_PER_FRAME;
    }
    else
        debt -= RA_MAIN_PER_FRAME;
    /* the Z80 to the end of the frame: the 68000's overshoot (debt) is the
     * next frame's */
    ra_z80_end_frame();
    RA_PROF_ADD(0, t0);
    if (m.nevents > (int)m.stats.max_events)
        m.stats.max_events = (uint32_t)m.nevents;
}

int ra_take_events(const ra_event_t **events)
{
    *events = m.events;
    return m.nevents;
}
