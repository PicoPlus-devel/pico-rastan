/*
 * Rastan / Rastan Saga (Taito, 1987), the emulated board, for the Frens
 * family of RP2350 emulators.
 *
 * Plain C with no Pico dependencies: the same sources build for the board
 * and for the host harness in hosttest/.
 *
 * The board, after MAME's taito/rastan.cpp (license GPL-2.0-or-later, Jarek
 * Burczynski) and its devices taito/pc080sn.cpp and pc090oj.cpp (license
 * BSD-3-Clause, Nicola Salmoria) and shared/taitosnd.cpp (license
 * BSD-3-Clause, Philip Bennett):
 *   - a 68000 at 8 MHz with 384 KB of program ROM;
 *   - a PC080SN: two scrolling 512x512 layers of 8x8 tiles, with an X scroll
 *     per line, from 512 KB of graphics ROM;
 *   - a PC090OJ: 256 sprites of 16x16, from 512 KB of graphics ROM;
 *   - 2048 colours of xBGR555;
 *   - a sound board reached through a PC060HA, a two-way port: a Z80 at
 *     4 MHz with banked ROM, a YM2151 and an MSM5205 playing 64 KB of ADPCM.
 * The raster is 320x240 at 60 Hz, horizontal (ROT0).
 *
 * The main CPU reads the PC060HA's status to see whether the sound CPU has
 * taken a command, so the two CPUs run together here, as in MAME: the Z80 is
 * brought up to the 68000's time whenever the 68000 reaches the PC060HA, and
 * at the end of the frame (ra.c). The sound chips are not needed for that:
 * the Z80 sees the YM2151's status and interrupt from a copy of its timers.
 * The sound itself is made from the frame's log of chip writes, timestamped
 * in samples (ra_sound.c): on the same core after the frame, or on core1.
 *
 * Video. The picture is drawn in bands of rows into the canvas of the
 * framework (ra_render_rows), from the machine's RAM as it is, right after a
 * frame (ra_run_frame), which ends at the start of vblank.
 */
#ifndef RA_CORE_H
#define RA_CORE_H

#include <stdint.h>

#include "flashstore_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The picture. */
#define RA_W 320
#define RA_H 240

/* The games: one, with versions. */
typedef enum
{
    RA_SET_RASTAN = 0,
    RA_SET_COUNT
} ra_set_id_t;

/* Pixel format of the canvas: RGB555 on HSTX, RGB565 on the host. */
typedef enum
{
    RA_FMT_RGB555 = 0,
    RA_FMT_RGB444,
    RA_FMT_RGB565
} ra_fmt_t;

/* Inputs, active high. */
#define RA_IN_RIGHT 0x01 /* P1 in bits 0..6, P2 the same in bits 8..14 */
#define RA_IN_LEFT 0x02
#define RA_IN_UP 0x04
#define RA_IN_DOWN 0x08
#define RA_IN_B1 0x10 /* attack */
#define RA_IN_B2 0x20 /* jump */
#define RA_IN_B3 0x40 /* not used */
#define RA_IN_P2(b) ((uint32_t)(b) << 8)
#define RA_IN_START1 0x10000u
#define RA_IN_START2 0x20000u
#define RA_IN_COIN1 0x40000u
#define RA_IN_COIN2 0x80000u
#define RA_IN_SERVICE 0x100000u

/* --- File access, implemented by the board (FatFs) and the host (stdio) --- */

typedef void (*ra_dir_cb)(void *arg, const char *name, uint32_t size, int is_dir);

typedef struct
{
    void *ctx;
    /* Calls cb for every entry of dir; returns 0 when dir cannot be opened. */
    int (*list_dir)(void *ctx, const char *dir, ra_dir_cb cb, void *arg);
    void *(*open)(void *ctx, const char *path);
    uint32_t (*size)(void *ctx, void *file);
    /* Returns the number of bytes read, or -1. */
    int (*read_at)(void *ctx, void *file, uint32_t offset, void *buf, uint32_t len);
    void (*close)(void *ctx, void *file);
    /* The loader's scratch memory, all freed before it returns: the list of a
     * folder's files, a 4 KB read buffer and the inflate state (about 8 KB).
     * NULL for malloc and free. */
    void *(*alloc)(void *ctx, uint32_t size);
    void (*free)(void *ctx, void *p);
    /* Told of each file loaded, by its size: for a progress bar. NULL: nobody. */
    void (*loaded)(void *ctx, uint32_t size);
} ra_io_t;

/* --- The ROM sets ----------------------------------------------------------- */

/* The regions the files are loaded into. MAME loads the 68000's program and
 * each graphics chip's ROMs a byte from each of two files in turn
 * (ROM_LOAD16_BYTE); here the even and the odd bytes are regions of their
 * own, put together by ra_load. */
typedef enum
{
    RA_R_MAIN_EVEN = 0, /* the 68000's program, the bytes at even addresses */
    RA_R_MAIN_ODD,
    RA_R_SOUND, /* the Z80's ROM: 0000-3fff, and 4 banks of 16 KB at 4000-7fff */
    RA_R_TILES_EVEN, /* the PC080SN's graphics */
    RA_R_TILES_ODD,
    RA_R_SPRITES_EVEN, /* the PC090OJ's */
    RA_R_SPRITES_ODD,
    RA_R_ADPCM, /* the MSM5205's samples */
    RA_R_COUNT
} ra_region_t;

typedef struct
{
    const char *name; /* MAME's name, for messages */
    uint32_t crc;
    uint32_t size;
    uint8_t region; /* ra_region_t */
    uint8_t skip;   /* 1: contiguous */
    uint32_t offset; /* in the region */
    /* 0: every variant of the set needs the file; else the variants (bit v)
     * whose own file it is */
    uint16_t variants;
} ra_romfile_t;

#define RA_MAX_VARIANTS 10

/* The DIP switches, as rows of a menu. */
typedef enum
{
    RA_DIP_DSWA = 0,
    RA_DIP_DSWB,
    RA_DIP_PORTS
} ra_dip_port_t;

typedef struct
{
    const char *label;        /* "Lives" */
    const char *help;         /* at most 40 characters */
    uint8_t port;             /* ra_dip_port_t */
    uint8_t mask;             /* its bits in that port */
    uint8_t count;            /* its choices */
    const char *const *names; /* what each choice is shown as */
    const uint8_t *values;    /* the bits of each choice */
} ra_dip_t;

typedef struct
{
    const char *title;   /* "Rastan" */
    const char *folder;  /* below /roms/arcade: "RASTAN" */
    const char *mameset; /* "rastan": the zip the set is usually found in */
    /* The variants in order of preference: MAME's set names ("rastanu"),
     * and what is shown for each ("US, Rev 1"). */
    const char *variant_set[RA_MAX_VARIANTS];
    const char *variant_name[RA_MAX_VARIANTS];
    uint8_t nvariants;
    const ra_romfile_t *files;
    uint8_t nfiles;
    uint32_t region_size[RA_R_COUNT];
    /* MAME's defaults of the DIP switches */
    uint8_t dswa, dswb;
} ra_set_info_t;

extern const ra_set_info_t ra_sets[RA_SET_COUNT];

/* The title of a variant: "Rastan", or "Rastan Saga" for the Japanese ones. */
const char *ra_variant_title(ra_set_id_t set, int variant);

/* The switches a menu offers for a variant (the coinage differs: the World
 * Rev 1 version has Taito's World coinage, the others the old Japanese one),
 * and how many. */
const ra_dip_t *ra_variant_dips(ra_set_id_t set, int variant, int *count);

/* The ports (RA_DIP_PORTS bytes) a variant starts with: MAME's defaults. */
void ra_dip_defaults(ra_set_id_t set, int variant, uint8_t *ports);

/* The choice these ports hold for a switch, or -1 if they hold none of them. */
int ra_dip_choice(const ra_dip_t *d, const uint8_t *ports);

/* Puts a choice of a switch into the ports. */
void ra_dip_select(const ra_dip_t *d, uint8_t *ports, int choice);

/* A mask of a set's files: bit i = files[i]. */
typedef uint64_t ra_files_t;

/* The files of the set's variant v. */
ra_files_t ra_variant_files(ra_set_id_t set, int v);

/* The first variant (in order of preference) whose files are all in found, or
 * -1. */
int ra_variant_found(ra_set_id_t set, ra_files_t found);

/* The variant closest to complete: for listing the missing files. */
int ra_variant_nearest(ra_set_id_t set, ra_files_t found);

/* The mask of the set's files present in dir (and dir/<mameset>, and
 * dir/<variant set> for an unzipped merged set), from the zip directories and
 * the CRCs of loose files, without loading anything. */
ra_files_t ra_probe(ra_set_id_t set, const ra_io_t *io, const char *dir);

/* The ROM loader: loads the files in `want` from dir, each to dest(arg, i)
 * (i = its index in the set's files), which may return NULL to skip one.
 * Returns the mask of the wanted files found. */
ra_files_t ra_load_files(ra_set_id_t set, ra_files_t want, const ra_io_t *io, const char *dir,
                         uint8_t *(*dest)(void *arg, int i), void *arg);

/* --- The machine's data ---------------------------------------------------
 * What the machine runs from, built from the ROMs in memory from alloc (PSRAM
 * on the board): the 68000's program as 16-bit words in the host's byte
 * order, the Z80's program and the samples as they are, the graphics as
 * 4-bit pixels (two a byte, the left one in the low nibble). */
typedef enum
{
    RA_P_MAIN = 0, /* 384 KB */
    RA_P_SOUND,    /* 64 KB */
    RA_P_TILES,    /* 16384 tiles of 8x8, 32 bytes each */
    RA_P_SPRITES,  /* 4096 sprites of 16x16, 128 bytes each */
    RA_P_ADPCM,    /* 64 KB */
    RA_P_SPARE,    /* the video RAM the game does not use, see ra_internal.h
                    * (written by the machine) */
    RA_P_COUNT
} ra_part_t;

/* Loads the set's variant v from dir into memory from alloc (about 1.6 MB,
 * plus 1 MB while loading). Fills parts[] (and their sizes) and returns the
 * mask of files found; the parts are complete only when the variant's files
 * are all in it. */
ra_files_t ra_load(ra_set_id_t set, int v, const ra_io_t *io, const char *dir, void *(*alloc)(uint32_t),
                   void (*free_fn)(void *), const uint8_t **parts, uint32_t *part_sizes);

/* --- The flash store (boards without PSRAM; pico_shared's flashstore_core.h)
 * Finds the files in `want` as ra_probe does and notes in locs where each is,
 * so that the store can stream them again without a scan of the folders.
 * Returns the mask of the wanted files found. */
ra_files_t ra_locate(ra_set_id_t set, ra_files_t want, const ra_io_t *io, const char *dir, fs_locs_t *locs);

/* RA_P_SPARE's size: video RAM the game writes, so not in the flash store;
 * on a board without PSRAM it comes from the SRAM heap (see ra_internal.h). */
#define RA_SPARE_BYTES 0xb400

/* Each part's size in the flash store for the variant (0: none there). */
void ra_part_sizes(ra_set_id_t set, int v, uint32_t *sizes);

/* A window of a part, ofs..ofs+size-1, built in buf from the files
 * ra_locate found (rd reads them): the same bytes as ra_load makes.
 * Returns 1 when done. */
int ra_load_window(ra_set_id_t set, int v, const fs_reader_t *rd, const fs_locs_t *locs, fs_stream_t *st,
                   const uint8_t *extra, int part, uint32_t ofs, uint32_t size, uint8_t *buf);

/* The store's description of a version (ra_flash.c): its parts, and how to
 * build them, from dir through io. ctx must stay while s is used. */
typedef struct
{
    ra_set_id_t set;
    int variant;
    const ra_io_t *io;
    const char *dir;
    fs_reader_t rd;
} ra_flash_ctx_t;
void ra_flash_set(fs_set_t *s, ra_flash_ctx_t *ctx, ra_set_id_t set, int v, const ra_io_t *io,
                  const char *dir);

/* --- Life cycle ------------------------------------------------------------ */

/* Once, before anything else. */
void ra_init(ra_fmt_t fmt, int samplerate);

/* Memory the core keeps for good in SRAM (for the program ROM read most),
 * or NULL when it cannot be had. */
typedef void *(*ra_alloc_fn)(uint32_t size);

/* Starts the machine on the parts (which must stay where they are). Returns
 * 0 when the set is not valid. */
int ra_start(ra_set_id_t set, int variant, const uint8_t *const *parts, const uint32_t *part_sizes,
             ra_alloc_fn fast);

/* The running set, or -1. */
int ra_running(void);

/* Power-on reset. */
void ra_reset(void);

/* The DIP switches (RA_DIP_PORTS bytes), seen the next time the game reads
 * them. ra_start sets the defaults. */
void ra_set_dips(const uint8_t *ports);

/* --- Running ---------------------------------------------------------------
 * A frame is ra_run_frame (the 68000 and the Z80), then the sound of the
 * frame from the chip writes the Z80 made: ra_sound_frame on the same core,
 * or the same function on another core with the events of ra_take_events. */

/* Runs a frame of the board with these inputs (RA_IN_*): from the start of
 * vblank to the start of the next. */
void ra_run_frame(uint32_t inputs);

/* A write of the Z80 to a sound chip, at its sample in the frame: bits 0-9
 * the sample, 10-11 the kind (RA_EV_*), 12-19 the register, 20-27 the data. */
typedef uint32_t ra_event_t;

#define RA_EV_YM 0        /* a YM2151 register written */
#define RA_EV_MSM_ADDR 1  /* the MSM5205's start address, high byte */
#define RA_EV_MSM_START 2 /* the MSM5205 started */
#define RA_EV_MSM_STOP 3  /* stopped */
#define RA_MAX_EVENTS 512

/* The events of the frame just run; they stay valid until the next
 * ra_run_frame. */
int ra_take_events(const ra_event_t **events);

/* The sound of a frame from its events: n stereo samples (left and right
 * interleaved) at the rate given to ra_init. */
void ra_sound_frame(const ra_event_t *events, int nevents, int16_t *audio, int n);

/* The sound chips' own reset (with ra_reset when they run elsewhere). */
void ra_sound_reset(void);

/* --- Video ------------------------------------------------------------------ */

/* Once per frame, before its bands: the sprite list and the colours. */
void ra_render_begin(void);

/* Draws rows y0..y1-1 of the picture; `fb` is the canvas pixel of the
 * picture's (0, y0), `stride` the canvas width in pixels. */
void ra_render_rows(uint16_t *fb, int stride, int y0, int y1);

/* --- Diagnostics ------------------------------------------------------------ */

typedef struct
{
    uint32_t main_pc, sound_pc;
    uint32_t commands;      /* nibbles the 68000 wrote to the PC060HA */
    uint32_t sprites_drawn; /* last frame */
    uint32_t palette_rebuilds;
    uint32_t ym_writes, ym_irqs, msm_starts;
    uint32_t max_events; /* the most sound events in a frame */
    uint32_t m68k_spins, z80_spins; /* polling loops skipped (m68kcpu.c, z80.h) */
} ra_stats_t;

const ra_stats_t *ra_stats(void);

/* The core's SRAM use: the bytes from `fast` at the last ra_start. */
uint32_t ra_fast_bytes(void);

#ifdef __cplusplus
}
#endif

#endif
