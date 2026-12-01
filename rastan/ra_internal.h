/*
 * Rastan core internals: the machine state shared by the core's files.
 *
 * One machine runs at a time. `m` holds the 68000's side, the video and the
 * PC060HA; ra_sound.c keeps the Z80 and its copy of the YM2151's timers
 * (the same core as the 68000) and, apart from them, the chips that make the
 * sound (which may run on another core).
 */
#ifndef RA_INTERNAL_H
#define RA_INTERNAL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "ra.h"
#include "ra_port.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The board's timing: 60 Hz; the 68000 at 8 MHz and the Z80 at 4 MHz, from
 * the same 16 MHz crystal: exactly two 68000 cycles to a Z80 cycle. */
#define RA_MAIN_PER_FRAME 133334
#define RA_Z80_PER_FRAME (RA_MAIN_PER_FRAME / 2)
#define RA_FIRST_LINE 8 /* the picture's row 0 is line 8 of the 256 */

/* The PC080SN's RAM, 64 KB: the background's map (0000-3fff), its X scroll
 * per line (4000-41ff), the foreground's map (8000-bfff) and its X scroll
 * (c000-c1ff). The rest has no known use; what the game stores there is kept
 * in RA_P_SPARE (PSRAM, or the SRAM heap on a board without). The same for
 * the PC090OJ's 16 KB: the 256 sprites (0000-07ff) here, the rest, its
 * control word at 1bfe included, in RA_P_SPARE. RA_P_SPARE holds only what
 * is not kept here: of each half of the PC080SN's RAM the bytes after the
 * first RA_SCN_HALF, then the PC090OJ's after its sprites. */
#define RA_SCN_HALF 0x4200 /* bytes of each half kept here */
#define RA_OBJ_KEPT 0x800  /* the PC090OJ's bytes kept here */
#define RA_SPARE_SCN_HALF (0x8000 - RA_SCN_HALF)             /* RA_P_SPARE: each half's rest, */
#define RA_SPARE_SCN 0
#define RA_SPARE_OBJ (2 * RA_SPARE_SCN_HALF)                 /* then the PC090OJ's */
#define RA_SPARE_SIZE (RA_SPARE_OBJ + 0x4000 - RA_OBJ_KEPT) /* 0xb400 */

/* The PC060HA (MAME's tc0140syt_device) */
typedef struct
{
    uint8_t mainmode, submode, status, nmi_enabled;
    uint8_t slavedata[4];  /* what the 68000 sent */
    uint8_t masterdata[4]; /* what the Z80 sent */
    uint8_t reset;         /* the Z80's reset line, from the 68000 */
} ra_ciu_t;

typedef struct
{
    int set; /* ra_set_id_t, or -1 */
    int variant;
    ra_fmt_t fmt;
    int samplerate;

    /* the data, see ra_part_t */
    const uint8_t *part[RA_P_COUNT];
    uint32_t part_size[RA_P_COUNT];
    uint16_t *spare;

    /* the 68000's RAM and the video RAM, 16-bit words in the host's order */
    uint16_t ram[0x2000];               /* 10c000-10ffff */
    uint16_t palette[0x800];            /* 200000-200fff */
    uint16_t scn[2][RA_SCN_HALF / 2];   /* c00000-c041ff, c08000-c0c1ff */
    uint16_t obj[0x400];                /* d00000-d007ff */
    uint16_t scn_ctrl[6];               /* the PC080SN's Y scroll (2), X scroll (2), control (2) */
    uint16_t sprite_ctrl;               /* 380000 */

    uint8_t dswa, dswb;
    uint32_t inputs;
    uint8_t palette_dirty;
    ra_ciu_t ciu;

    ra_event_t events[RA_MAX_EVENTS];
    int nevents;

    ra_stats_t stats;
    uint32_t fast_bytes;
} ra_t;

extern ra_t m;

/* ra.c: the 68000's cycle of the frame now */
uint32_t ra_main_cycle_now(void);

/* ra.c: the PC060HA's side of the Z80 */
void ra_ciu_slave_port_w(uint8_t data);
uint8_t ra_ciu_slave_comm_r(void);
void ra_ciu_slave_comm_w(uint8_t data);
/* all of the PC060HA's state, for the Z80's polling loop detector */
uint64_t ra_ciu_state(void);

/* ra_sound.c: the Z80 */
void ra_z80_start(void);
void ra_z80_reset(void);
/* runs the Z80 up to its cycle `cycle` of the frame */
void ra_z80_catch_up(uint32_t cycle);
/* at the end of a frame: up to its end, then the next frame's cycles */
void ra_z80_end_frame(void);
void ra_z80_set_nmi(int state);
void ra_z80_set_reset(int state);
uint32_t ra_z80_pc(void);
uint32_t ra_z80_spins(void);

/* ra_video.c */
void ra_video_init(void);
void ra_video_reset(void);

/* --- Profiling ---------------------------------------------------------------
 * In RA_FRAME_STATS builds: CPU cycles summed per part of the frame into
 * ra_prof[]: 0 the 68000, 7 the Z80 (in 0), 1 the sound chips (2 the YM2151,
 * 3 the MSM5205 included), 4 drawing (5 the layers and 6 the sprites
 * included). The board provides ra_cycles() and prints the sums. */
#if RA_FRAME_STATS
#define RA_NPROF 8
extern uint32_t ra_prof[RA_NPROF];
uint32_t ra_cycles(void);
#define RA_PROF_START(t) const uint32_t t = ra_cycles()
#define RA_PROF_ADD(i, t) (ra_prof[i] += ra_cycles() - (t))
#else
#define RA_PROF_START(t) ((void)0)
#define RA_PROF_ADD(i, t) ((void)0)
#endif

#ifdef __cplusplus
}
#endif

#endif
