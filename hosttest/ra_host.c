/*
 * Host harness for the Rastan core: loads the set through the same loader
 * as the firmware, runs it, dumps frames as PPM and the audio as WAV, or
 * plays it in a window (live mode).
 *
 *   ./hosttest/ra_host <romroot> [rastan] <frames> <dump-every-N> [outdir] [options]
 *
 * <romroot> holds the set folder as on the SD card (RASTAN).
 *
 * Options:
 *   --variant N    the version of the set (see ra_sets.c); by default the
 *                  first one found
 *   --wav FILE     write the audio (stereo, 16-bit, 44.1 kHz)
 *   --coin F       insert a coin at frame F (held for 6 frames)
 *   --start F      press 1P start at frame F (held for 6 frames)
 *   --play F       from frame F: walk right, attack and jump
 *   --keys F:MASK  hold inputs MASK (RA_IN_*, hex) from frame F for 6 frames
 *   --video FILE   every frame, as raw RGB24 (320x240), for
 *                  ffmpeg -f rawvideo -pix_fmt rgb24 -s 320x240 -r 60 -i FILE
 *   --only ym|adpcm  hear only one of the chips
 *   --profile FILE write what the 68000 ran: instructions per 4 KB page of
 *                  its ROM (FILE.pages) and per handler of its core
 *                  (FILE.handlers), most first
 *   --trace F      print the CPUs' PCs at the end of frames F..F+59
 *   --dumpram F    write the RAM, video RAM and palette at the end of frame
 *                  F (outdir/ram_F_*.bin)
 *   --dswa N       the DIP switches of DSWA, instead of the set's default
 *   --dswb N       the same for DSWB (N in decimal or 0x hex)
 *   --store        run from a copy made by the flash store (pico_shared's
 *                  flashstore_core.c), each part compared with the loader's;
 *                  --window N: its window (default: the board's smallest)
 *   --hash FILE    write, per frame, a CRC32 of the 68000's RAM and the video
 *                  RAM, for comparing two builds of the core
 *
 * Every dumped frame is outdir/frame_NNNNN.ppm (320x240, the canvas the board
 * shows). A summary line per second reports the time spent per frame and what
 * the machine did.
 *
 * Live mode (built with SDL2, see build.sh):
 *
 *   ./hosttest/ra_host <romroot> [rastan] [frames] [dump-every-N] [outdir] --live [options]
 *
 * shows the frames in a window, plays the sound and reads the keyboard, in
 * real time. Without a frame count it runs until the window is closed; frames
 * are dumped with F12, and every Nth when N is given. Scripted input is ORed
 * with the keyboard, and --wav and --video record what was played.
 *   --scale N      window size, N times the picture (default 3)
 *   --mute         no sound output; paced on a timer
 * The keys are those of a USB keyboard on the board, mapped as on the board
 * (ra_input.c, a keyboard plays as a NES pad): arrows joystick, Z, C or V
 * attack, X jump, A coin (when released), S start; also MAME's 5 coin, 1
 * start, 2 two player start. A+S resets the game (the board opens its
 * settings menu). Space pauses, N steps a frame while paused, Tab (held)
 * fast-forwards, F12 dumps the frame on screen, Esc quits.
 *
 * From pico-salamander's sal_host.c.
 */
#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "ra.h"
#include "flashstore_host.h" /* --store */
#include "ra_input.h"
#include "ra_internal.h" /* --dumpram, --hash */
#include "miniz.h"
#if HOST_SDL
#include "host_sdl.h"
#endif

#define SAMPLERATE 44100
#define SAMPLES_PER_FRAME 735
#define MAX_KEYS 64
#define CANVAS_W 320
#define CANVAS_H 240
#define MAX_PIXELS (CANVAS_W * CANVAS_H)
static const int canvas_w = CANVAS_W, canvas_h = CANVAS_H;

/* --profile: the 68000's instructions per ROM page and per handler, from
 * Musashi's instruction hook (RA_M68K_PROFILE, m68kconf.h) */
#include "ra_m68k_dispatch.h"
#include "ra_m68k_names.h"
static int profiling;
static uint32_t page_count[96];
static uint32_t handler_count[RA_M68K_NHANDLERS];
extern const uint16_t *ra_fetch_page[256];
void ra_m68k_profile_hook(unsigned int pc)
{
    if (!profiling)
        return;
    pc &= 0xffffff;
    if (pc < 0x60000)
        page_count[pc >> 12]++;
    const unsigned op = ra_fetch_page[(pc >> 12) & 0xff][(pc & 0xfff) >> 1];
    handler_count[ra_m68k_index[op]]++;
}

static int cmp_desc(const void *a, const void *b, const uint32_t *counts)
{
    const uint32_t ca = counts[*(const int *)a], cb = counts[*(const int *)b];
    return ca < cb ? 1 : ca > cb ? -1 : 0;
}
static int cmp_pages(const void *a, const void *b)
{
    return cmp_desc(a, b, page_count);
}
static int cmp_handlers(const void *a, const void *b)
{
    return cmp_desc(a, b, handler_count);
}

static void write_profile(const char *base)
{
    char path[1100];
    static int idx[RA_M68K_NHANDLERS];
    uint64_t total = 0;
    for (int i = 0; i < 96; i++)
    {
        idx[i] = i;
        total += page_count[i];
    }
    qsort(idx, 96, sizeof(int), cmp_pages);
    snprintf(path, sizeof(path), "%s.pages", base);
    FILE *f = fopen(path, "w");
    if (f)
    {
        fprintf(f, "# instructions fetched per 4 KB page of the ROM, most first: page count share\n");
        uint64_t acc = 0;
        for (int i = 0; i < 96 && page_count[idx[i]]; i++)
        {
            acc += page_count[idx[i]];
            fprintf(f, "%3d %10u %5.1f%% (%5.1f%% so far)\n", idx[i], page_count[idx[i]],
                    100.0 * page_count[idx[i]] / (double)total, 100.0 * acc / (double)total);
        }
        fclose(f);
    }
    for (int i = 0; i < RA_M68K_NHANDLERS; i++)
        idx[i] = i;
    qsort(idx, RA_M68K_NHANDLERS, sizeof(int), cmp_handlers);
    snprintf(path, sizeof(path), "%s.handlers", base);
    f = fopen(path, "w");
    if (f)
    {
        fprintf(f, "# instructions per handler of the 68000 core, most first (for tools/m68k_dispatch.py --hot)\n");
        uint64_t acc = 0;
        for (int i = 0; i < RA_M68K_NHANDLERS && handler_count[idx[i]]; i++)
        {
            acc += handler_count[idx[i]];
            fprintf(f, "%-32s # %10u %5.1f%% (%5.1f%% so far)\n", ra_m68k_names[idx[i]], handler_count[idx[i]],
                    100.0 * handler_count[idx[i]] / (double)total, 100.0 * acc / (double)total);
        }
        fclose(f);
    }
    printf("profile: %llu instructions, %s.pages and %s.handlers written\n", (unsigned long long)total, base, base);
}

#if RA_FRAME_STATS
/* the core's profiling (ra_internal.h): nanoseconds here */
uint32_t ra_cycles(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000000ull + ts.tv_nsec);
}
#endif

extern int ra_snd_mask;

/* The machine's data is kept until the end: no leak reports for it. */
const char *__asan_default_options(void)
{
    return "detect_leaks=0";
}

/* --- stdio implementation of ra_io_t --------------------------------------- */

static int host_list_dir(void *ctx, const char *dir, ra_dir_cb cb, void *arg)
{
    (void)ctx;
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        if (e->d_name[0] == '.')
            continue;
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(path, &st) != 0)
            continue;
        cb(arg, e->d_name, (uint32_t)st.st_size, S_ISDIR(st.st_mode));
    }
    closedir(d);
    return 1;
}

static void *host_open(void *ctx, const char *path)
{
    (void)ctx;
    return fopen(path, "rb");
}

static uint32_t host_size(void *ctx, void *f)
{
    (void)ctx;
    long cur = ftell((FILE *)f);
    fseek((FILE *)f, 0, SEEK_END);
    long n = ftell((FILE *)f);
    fseek((FILE *)f, cur, SEEK_SET);
    return (uint32_t)n;
}

static int host_read_at(void *ctx, void *f, uint32_t ofs, void *buf, uint32_t len)
{
    (void)ctx;
    if (fseek((FILE *)f, ofs, SEEK_SET) != 0)
        return -1;
    return (int)fread(buf, 1, len, (FILE *)f);
}

static void host_close(void *ctx, void *f)
{
    (void)ctx;
    fclose((FILE *)f);
}

/* The loader's scratch memory, counted. */
static uint32_t scratch_now, scratch_peak;

static void *scratch_alloc(void *ctx, uint32_t size)
{
    (void)ctx;
    uint32_t *p = malloc(size + 8);
    p[0] = size;
    scratch_now += size;
    if (scratch_now > scratch_peak)
        scratch_peak = scratch_now;
    return p + 2;
}

static void scratch_free(void *ctx, void *p)
{
    (void)ctx;
    uint32_t *h = (uint32_t *)p - 2;
    scratch_now -= h[0];
    free(h);
}

static const ra_io_t io = {NULL,         host_list_dir, host_open,     host_size,
                           host_read_at, host_close,    scratch_alloc, scratch_free};

/* The machine's data: PSRAM on the board, counted. */
static uint32_t data_total;
static void *host_alloc(uint32_t size)
{
    data_total += size;
    return malloc(size);
}

/* The board's SRAM for what the core keeps there. */
static void *fast_alloc(uint32_t size)
{
    return malloc(size);
}

/* --- output helpers ------------------------------------------------------ */

static uint32_t rgb565(uint16_t p)
{
    return (uint32_t)(((p >> 11) & 0x1f) * 255 / 31) << 16 | (uint32_t)(((p >> 5) & 0x3f) * 255 / 63) << 8 |
           (uint32_t)((p & 0x1f) * 255 / 31);
}

static void to_rgb32(const uint16_t *fb, uint32_t *out)
{
    for (int i = 0; i < canvas_w * canvas_h; i++)
        out[i] = rgb565(fb[i]);
}

static void put_rgb(FILE *f, const uint16_t *fb)
{
    static uint32_t px[MAX_PIXELS];
    static uint8_t rgb[MAX_PIXELS * 3];
    to_rgb32(fb, px);
    for (int i = 0; i < canvas_w * canvas_h; i++)
    {
        rgb[3 * i] = (uint8_t)(px[i] >> 16);
        rgb[3 * i + 1] = (uint8_t)(px[i] >> 8);
        rgb[3 * i + 2] = (uint8_t)px[i];
    }
    fwrite(rgb, 3, canvas_w * canvas_h, f);
}

static void dump_frame(const char *outdir, int frame, const uint16_t *fb)
{
    char path[1100];
    snprintf(path, sizeof(path), "%s/frame_%05d.ppm", outdir, frame);
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", canvas_w, canvas_h);
    put_rgb(f, fb);
    fclose(f);
}

static void put16(FILE *f, uint16_t v)
{
    fputc(v & 0xff, f);
    fputc(v >> 8, f);
}

static void put32(FILE *f, uint32_t v)
{
    put16(f, v & 0xffff);
    put16(f, v >> 16);
}

static void wav_header(FILE *f, uint32_t samples)
{
    fseek(f, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, f);
    put32(f, 36 + samples * 4);
    fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16);
    put16(f, 1);
    put16(f, 2);
    put32(f, SAMPLERATE);
    put32(f, SAMPLERATE * 4);
    put16(f, 4);
    put16(f, 16);
    fwrite("data", 1, 4, f);
    put32(f, samples * 4);
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static int set_by_name(const char *s)
{
    for (int i = 0; i < RA_SET_COUNT; i++)
        if (!strcasecmp(s, ra_sets[i].folder) || !strcasecmp(s, ra_sets[i].mameset))
            return i;
    return -1;
}

/* --- main ---------------------------------------------------------------- */

int main(int argc, char **argv)
{
    /* the positional arguments come before the options */
    const char *pos[5] = {NULL};
    int npos = 0, a = 1;
    for (; a < argc && argv[a][0] != '-'; a++)
    {
        if (npos == 5)
        {
            fprintf(stderr, "unexpected argument %s\n", argv[a]);
            return 1;
        }
        pos[npos++] = argv[a];
    }
    /* the set is optional: a number there is the frame count */
    if (npos >= 2 && isdigit((unsigned char)pos[1][0]) && set_by_name(pos[1]) < 0)
    {
        for (int i = npos; i > 1; i--)
            pos[i] = pos[i - 1];
        pos[1] = NULL;
        npos++;
    }
    int coin_at = -1, start_at = -1, play_at = -1, live = 0, scale = 0, mute = 0;
    int variant = -1, trace_at = -1, dumpram_at = -1;
    int dswa = -1, dswb = -1;
    const char *profile_path = NULL;
    const char *video_path = NULL, *wav_path = NULL, *hash_path = NULL;
    int use_store = 0;          /* --store */
    uint32_t store_window = 0; /* --window */
    int key_at[MAX_KEYS], nkeys = 0;
    uint32_t key_mask[MAX_KEYS];
    for (; a < argc; a++)
    {
        if (!strcmp(argv[a], "--live"))
            live = 1;
        else if (!strcmp(argv[a], "--scale") && a + 1 < argc)
            scale = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--mute"))
            mute = 1;
        else if (!strcmp(argv[a], "--variant") && a + 1 < argc)
            variant = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--wav") && a + 1 < argc)
            wav_path = argv[++a];
        else if (!strcmp(argv[a], "--coin") && a + 1 < argc)
            coin_at = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--start") && a + 1 < argc)
            start_at = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--play") && a + 1 < argc)
            play_at = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--video") && a + 1 < argc)
            video_path = argv[++a];
        else if (!strcmp(argv[a], "--dswa") && a + 1 < argc)
            dswa = (int)strtol(argv[++a], NULL, 0);
        else if (!strcmp(argv[a], "--dswb") && a + 1 < argc)
            dswb = (int)strtol(argv[++a], NULL, 0);
        else if (!strcmp(argv[a], "--profile") && a + 1 < argc)
            profile_path = argv[++a];
        else if (!strcmp(argv[a], "--hash") && a + 1 < argc)
            hash_path = argv[++a];
        else if (!strcmp(argv[a], "--store"))
            use_store = 1;
        else if (!strcmp(argv[a], "--window") && a + 1 < argc)
            store_window = (uint32_t)atoi(argv[++a]);
        else if (!strcmp(argv[a], "--slots") && a + 1 < argc)
            fs_host_slots = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--only") && a + 1 < argc)
        {
            a++;
            ra_snd_mask = !strcmp(argv[a], "ym") ? 1 : !strcmp(argv[a], "adpcm") ? 2 : 3;
        }
        else if (!strcmp(argv[a], "--trace") && a + 1 < argc)
            trace_at = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--dumpram") && a + 1 < argc)
            dumpram_at = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--keys") && a + 1 < argc && nkeys < MAX_KEYS)
        {
            if (sscanf(argv[++a], "%d:%x", &key_at[nkeys], &key_mask[nkeys]) == 2)
                nkeys++;
        }
        else
        {
            fprintf(stderr, "unknown option %s\n", argv[a]);
            return 1;
        }
    }
#if !HOST_SDL
    (void)scale;
    (void)mute;
    if (live)
    {
        fprintf(stderr,
                "%s: built without SDL2, so --live is not available.\n"
                "Install libsdl2-dev and rerun hosttest/build.sh.\n",
                argv[0]);
        return 1;
    }
#endif
    if (npos < (live ? 1 : 4))
    {
        fprintf(stderr,
                "usage: %s <romroot> [rastan] <frames> <dump-every-N> [outdir] [options]\n"
                "       %s <romroot> [rastan] [frames] [dump-every-N] [outdir] --live [options]\n",
                argv[0], argv[0]);
        return 1;
    }
    const char *romroot = pos[0];
    int set = pos[1] ? set_by_name(pos[1]) : -1;
    if (pos[1] && set < 0)
    {
        fprintf(stderr, "unknown set %s\n", pos[1]);
        return 1;
    }
    /* live: until the window is closed, frames dumped with F12 */
    const int frames = pos[2] ? atoi(pos[2]) : INT_MAX;
    const int every = pos[3] ? atoi(pos[3]) : 0;
    const char *outdir = pos[4] ? pos[4] : "hosttest/out";

    ra_init(RA_FMT_RGB565, SAMPLERATE);

    /* what is on the "card" */
    char dir[1024];
    ra_files_t found[RA_SET_COUNT];
    for (int s = 0; s < RA_SET_COUNT; s++)
    {
        const ra_set_info_t *si = &ra_sets[s];
        snprintf(dir, sizeof(dir), "%s/%s", romroot, si->folder);
        found[s] = ra_probe((ra_set_id_t)s, &io, dir);
        const int v = ra_variant_found((ra_set_id_t)s, found[s]);
        printf("%-17s %2d of %2d files: %s%s\n", si->title, __builtin_popcountll(found[s]), si->nfiles,
               v >= 0 ? "complete, " : "incomplete", v >= 0 ? si->variant_set[v] : "");
        for (int w = 0; w < si->nvariants; w++)
            if (ra_variant_found((ra_set_id_t)s, found[s] & ra_variant_files((ra_set_id_t)s, w)) == w)
                printf("  variant %d %-10s (%s) complete\n", w, si->variant_set[w], si->variant_name[w]);
        if (set < 0 && v >= 0)
            set = s;
    }
    if (set < 0)
    {
        fprintf(stderr, "no complete set under %s\n", romroot);
        return 2;
    }
    const ra_set_info_t *si = &ra_sets[set];
    if (variant < 0)
        variant = ra_variant_found((ra_set_id_t)set, found[set]);
    if (variant < 0 || variant >= si->nvariants)
    {
        const int near = ra_variant_nearest((ra_set_id_t)set, found[set]);
        const ra_files_t missing = ra_variant_files((ra_set_id_t)set, near) & ~found[set];
        printf("%s is incomplete; for %s these are missing:\n", si->title, si->variant_set[near]);
        for (int i = 0; i < si->nfiles; i++)
            if (missing & ((ra_files_t)1 << i))
                printf("  %s (crc %08x)\n", si->files[i].name, si->files[i].crc);
        return 2;
    }

    snprintf(dir, sizeof(dir), "%s/%s", romroot, si->folder);
    const uint8_t *parts[RA_P_COUNT];
    uint32_t part_sizes[RA_P_COUNT];
    double t0 = now_s();
    const ra_files_t got = ra_load((ra_set_id_t)set, variant, &io, dir, host_alloc, free, parts, part_sizes);
    if (got != ra_variant_files((ra_set_id_t)set, variant))
    {
        printf("%s (%s): loading failed\n", si->title, si->variant_set[variant]);
        return 2;
    }
    const double t_load = now_s() - t0;
    if (use_store)
    {
        /* the same version copied by the flash store into a flash of its own,
         * compared with the loader's parts, and run from there: the board
         * without PSRAM */
        static fs_set_t fset;
        static ra_flash_ctx_t fctx;
        ra_flash_set(&fset, &fctx, (ra_set_id_t)set, variant, &io, dir);
        const uint8_t *sparts[FS_MAX_PARTS];
        uint32_t ssizes[FS_MAX_PARTS];
        if (fs_host_copy(&fset, store_window, parts, part_sizes, sparts, ssizes))
            return 2;
        for (int p = 0; p < RA_P_COUNT; p++)
            if (ssizes[p]) /* else the loader's: the game's RAM, not in the store */
            {
                parts[p] = sparts[p];
                part_sizes[p] = ssizes[p];
            }
    }
    t0 = now_s();
    if (!ra_start((ra_set_id_t)set, variant, parts, part_sizes, fast_alloc))
    {
        printf("start failed\n");
        return 2;
    }
    uint8_t dips[RA_DIP_PORTS];
    ra_dip_defaults((ra_set_id_t)set, variant, dips);
    if (dswa >= 0)
        dips[RA_DIP_DSWA] = (uint8_t)dswa;
    if (dswb >= 0)
        dips[RA_DIP_DSWB] = (uint8_t)dswb;
    ra_set_dips(dips);
    printf("%s (%s, %s): loaded in %.0f ms (%u KB of data), started in %.1f ms; %u bytes kept in SRAM\n",
           si->title, si->variant_set[variant], si->variant_name[variant], t_load * 1000, data_total / 1024,
           (now_s() - t0) * 1000, ra_fast_bytes());
    printf("ROM loader: at most %u bytes of scratch memory\n", scratch_peak);

    mkdir(outdir, 0755);

    FILE *wav = NULL;
    if (wav_path)
    {
        wav = fopen(wav_path, "wb");
        if (wav)
            wav_header(wav, 0);
    }
    FILE *video = video_path ? fopen(video_path, "wb") : NULL;
    FILE *hash = hash_path ? fopen(hash_path, "w") : NULL;

    static uint16_t fb[MAX_PIXELS];
    int16_t audio[2 * SAMPLES_PER_FRAME];
    uint32_t total_samples = 0;
    double t_emu = 0, t_snd = 0, t_render = 0, t_emu_max = 0, t_snd_max = 0, t_render_max = 0;
    int peak = 0;

#if HOST_SDL
    static uint32_t px[MAX_PIXELS];
    if (live)
    {
        if (!hsdl_init(canvas_w, canvas_h, 0, scale ? scale : 3, !mute, 16667))
            return 1;
    }
#endif

    ra_pads_t pads;
    ra_pads_reset(&pads);
    pads.wait_release = 0;
    profiling = profile_path != NULL;
    uint32_t pad = 0; /* live: the keyboard */
    int quit = 0;
    int max_events = 0; /* the most events in a frame (RA_MAX_EVENTS) */
    for (int f = 0; f < frames && !quit; f++)
    {
        int settings = 0, fps = 0;
        uint32_t in = ra_pads_map(&pads, pad, 0, ra_pads_roles(pad, 0), 0, 0, &settings, &fps);
        if (settings)
        {
            printf("frame %d: SELECT+START: reset\n", f);
            ra_reset();
            ra_sound_reset();
            ra_pads_reset(&pads);
        }
        if (coin_at >= 0 && f >= coin_at && f < coin_at + 6)
            in |= RA_IN_COIN1;
        if (start_at >= 0 && f >= start_at && f < start_at + 6)
            in |= RA_IN_START1;
        for (int k = 0; k < nkeys; k++)
            if (f >= key_at[k] && f < key_at[k] + 6)
                in |= key_mask[k];
        if (play_at >= 0 && f >= play_at)
        {
            /* mostly right, as the rounds go; attack often, jump now and then */
            static const uint32_t dirs[8] = {RA_IN_RIGHT, RA_IN_RIGHT, RA_IN_RIGHT | RA_IN_UP, RA_IN_RIGHT,
                                             RA_IN_LEFT,  RA_IN_DOWN,  RA_IN_RIGHT,            RA_IN_UP};
            const int p = f - play_at;
            if ((p & 7) < 3)
                in |= RA_IN_B1;
            if ((p % 90) < 6)
                in |= RA_IN_B2;
            in |= dirs[(p / 40) & 7];
        }

        double ta = now_s();
        ra_run_frame(in);
        double tb = now_s();
        const ra_event_t *ev;
        const int nev = ra_take_events(&ev);
        if (nev > max_events)
            max_events = nev;
        ra_sound_frame(ev, nev, audio, SAMPLES_PER_FRAME);
        double tc = now_s();
        ra_render_begin();
        for (int y = 0; y < RA_H; y += 16) /* in bands, as the board draws */
            ra_render_rows(fb + y * CANVAS_W, CANVAS_W, y, y + 16);
        double td = now_s();
        t_emu += tb - ta;
        t_snd += tc - tb;
        t_render += td - tc;
        if (tb - ta > t_emu_max)
            t_emu_max = tb - ta;
        if (tc - tb > t_snd_max)
            t_snd_max = tc - tb;
        if (td - tc > t_render_max)
            t_render_max = td - tc;

        for (int i = 0; i < 2 * SAMPLES_PER_FRAME; i++)
        {
            int v = audio[i] < 0 ? -audio[i] : audio[i];
            if (v > peak)
                peak = v;
        }
        if (wav)
        {
            fwrite(audio, sizeof(int16_t), 2 * SAMPLES_PER_FRAME, wav);
            total_samples += SAMPLES_PER_FRAME;
        }
        if (video)
            put_rgb(video, fb);
        if (every > 0 && (f % every) == 0)
            dump_frame(outdir, f, fb);

#if HOST_SDL
        if (live)
        {
            to_rgb32(fb, px);
            hsdl_present(px);
            for (;;)
            {
                int evs = 0;
                pad = hsdl_poll(&evs);
                if (evs & HSDL_EV_DUMP)
                {
                    dump_frame(outdir, f, fb);
                    printf("LIVE: frame %d dumped to %s/frame_%05d.ppm\n", f, outdir, f);
                }
                if (evs & HSDL_EV_QUIT)
                {
                    quit = 1;
                    break;
                }
                hsdl_status(si->title, f);
                if (!hsdl_paused() || (evs & HSDL_EV_STEP))
                    break;
                hsdl_idle();
            }
            if (!quit)
            {
                hsdl_audio(audio, SAMPLES_PER_FRAME);
                hsdl_pace();
            }
        }
#endif
        if (hash)
        {
            uint32_t c = (uint32_t)mz_crc32(MZ_CRC32_INIT, (const uint8_t *)m.ram, sizeof(m.ram));
            c = (uint32_t)mz_crc32(c, (const uint8_t *)m.scn, sizeof(m.scn));
            c = (uint32_t)mz_crc32(c, (const uint8_t *)m.obj, sizeof(m.obj));
            c = (uint32_t)mz_crc32(c, (const uint8_t *)m.palette, sizeof(m.palette));
            fprintf(hash, "%d %08x %04x\n", f, c, ra_stats()->main_pc);
        }
        if (f == dumpram_at)
        {
            static const struct
            {
                const char *name;
                const void *p;
                size_t n;
            } dumps[] = {{"ram", m.ram, sizeof(m.ram)},
                         {"scn", m.scn, sizeof(m.scn)},
                         {"obj", m.obj, sizeof(m.obj)},
                         {"palette", m.palette, sizeof(m.palette)}};
            for (size_t i = 0; i < sizeof(dumps) / sizeof(dumps[0]); i++)
            {
                char path[1100];
                snprintf(path, sizeof(path), "%s/ram_%d_%s.bin", outdir, f, dumps[i].name);
                FILE *df = fopen(path, "wb");
                if (df)
                {
                    fwrite(dumps[i].p, 1, dumps[i].n, df);
                    fclose(df);
                }
            }
            printf("frame %d: RAM dumped to %s/ram_%d_*.bin\n", f, outdir, f);
        }
        if (trace_at >= 0 && f >= trace_at && f < trace_at + 60)
        {
            const ra_stats_t *st = ra_stats();
            printf("trace frame %d: main pc %06x, sound pc %04x, scroll y %04x %04x x %04x %04x, ciu status %x\n",
                   f, st->main_pc, st->sound_pc, m.scn_ctrl[0], m.scn_ctrl[1], m.scn_ctrl[2], m.scn_ctrl[3],
                   m.ciu.status);
        }
        if ((f + 1) % 60 == 0)
        {
            const ra_stats_t *st = ra_stats();
            printf("frame %5d  cpus %.2f ms (max %.2f)  sound %.2f (max %.2f)  render %.2f (max %.2f)  peak %5d  "
                   "pc %06x/%04x  cmds %u  sprites %u  ym w %u irq %u  msm %u  events max %u  spins %u/%u\n",
                   f + 1, t_emu * 1000 / 60, t_emu_max * 1000, t_snd * 1000 / 60, t_snd_max * 1000,
                   t_render * 1000 / 60, t_render_max * 1000, peak, st->main_pc, st->sound_pc, st->commands,
                   st->sprites_drawn, st->ym_writes, st->ym_irqs, st->msm_starts, st->max_events, st->m68k_spins,
                   st->z80_spins);
#if RA_FRAME_STATS
            printf("  parts us a frame: cpus %u (Z80 %u), sound %u (YM %u, MSM %u), draw %u (layers %u, sprites %u)\n",
                   ra_prof[0] / 60000, ra_prof[7] / 60000, ra_prof[1] / 60000, ra_prof[2] / 60000,
                   ra_prof[3] / 60000, ra_prof[4] / 60000, ra_prof[5] / 60000, ra_prof[6] / 60000);
            memset(ra_prof, 0, sizeof(ra_prof));
#endif
            t_emu = t_snd = t_render = t_emu_max = t_snd_max = t_render_max = 0;
            peak = 0;
        }
    }

    printf("most events in a frame: %d (room for %d)\n", max_events, RA_MAX_EVENTS);
    if (profile_path)
        write_profile(profile_path);
    if (wav)
    {
        wav_header(wav, total_samples);
        fclose(wav);
    }
    if (video)
        fclose(video);
    if (hash)
        fclose(hash);
#if HOST_SDL
    if (live)
        hsdl_quit();
#endif
    return 0;
}
