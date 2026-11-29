/*
 * Loading a set: the ROM files into their regions, then the parts the
 * machine runs from.
 *
 * MAME loads the 68000's program and each graphics chip's ROMs a byte from
 * each of two files in turn (ROM_LOAD16_BYTE: the even bytes from one, the
 * odd ones from the other). The program becomes 16-bit words in the host's
 * byte order. The graphics are MAME's gfx_8x8x4_packed_msb (PC080SN: 8x8
 * tiles of 32 bytes) and gfx_16x16x4_packed_msb (PC090OJ: 16x16 of 128
 * bytes): two pixels a byte, the left one in the high nibble. The core keeps
 * the left pixel in the low nibble, so each byte's nibbles are swapped.
 */
#include "ra_internal.h"

#include <stdlib.h>

typedef struct
{
    const ra_set_info_t *s;
    uint8_t *region[RA_R_COUNT];
} load_ctx_t;

static uint8_t *dest(void *arg, int i)
{
    load_ctx_t *c = (load_ctx_t *)arg;
    const ra_romfile_t *f = &c->s->files[i];
    if (!c->region[f->region])
        return NULL;
    return c->region[f->region] + f->offset;
}

/* even and odd bytes, n of each, to 2n bytes of pixels */
static void interleave_gfx(const uint8_t *even, const uint8_t *odd, uint32_t n, uint8_t *out)
{
    for (uint32_t i = 0; i < n; i++)
    {
        const uint8_t e = even[i], o = odd[i];
        out[2 * i] = (uint8_t)((e << 4) | (e >> 4));
        out[2 * i + 1] = (uint8_t)((o << 4) | (o >> 4));
    }
}

ra_files_t ra_load(ra_set_id_t set, int v, const ra_io_t *io, const char *dir, void *(*alloc)(uint32_t),
                   void (*free_fn)(void *), const uint8_t **parts, uint32_t *part_sizes)
{
    const ra_set_info_t *s = &ra_sets[set];
    load_ctx_t c;
    c.s = s;
    for (int p = 0; p < RA_P_COUNT; p++)
    {
        parts[p] = NULL;
        part_sizes[p] = 0;
    }
    for (int r = 0; r < RA_R_COUNT; r++)
    {
        c.region[r] = NULL;
        if (!s->region_size[r])
            continue;
        c.region[r] = (uint8_t *)alloc(s->region_size[r]);
        if (!c.region[r])
            goto fail;
        memset(c.region[r], 0, s->region_size[r]);
    }

    const ra_files_t want = ra_variant_files(set, v);
    const ra_files_t got = ra_load_files(set, want, io, dir, dest, &c);
    if (got != want)
    {
        for (int r = 0; r < RA_R_COUNT; r++)
            if (c.region[r])
                free_fn(c.region[r]);
        return got;
    }

    /* the 68000's program: word k is (even[k] << 8) | odd[k] */
    {
        const uint32_t n = s->region_size[RA_R_MAIN_EVEN];
        uint16_t *words = (uint16_t *)alloc(2 * n);
        if (!words)
            goto fail;
        const uint8_t *even = c.region[RA_R_MAIN_EVEN], *odd = c.region[RA_R_MAIN_ODD];
        for (uint32_t k = 0; k < n; k++)
            words[k] = (uint16_t)((even[k] << 8) | odd[k]);
        parts[RA_P_MAIN] = (const uint8_t *)words;
        part_sizes[RA_P_MAIN] = 2 * n;
        free_fn(c.region[RA_R_MAIN_EVEN]);
        free_fn(c.region[RA_R_MAIN_ODD]);
        c.region[RA_R_MAIN_EVEN] = c.region[RA_R_MAIN_ODD] = NULL;
    }

    /* the Z80's program and the samples, as they are */
    parts[RA_P_SOUND] = c.region[RA_R_SOUND];
    part_sizes[RA_P_SOUND] = s->region_size[RA_R_SOUND];
    c.region[RA_R_SOUND] = NULL;
    parts[RA_P_ADPCM] = c.region[RA_R_ADPCM];
    part_sizes[RA_P_ADPCM] = s->region_size[RA_R_ADPCM];
    c.region[RA_R_ADPCM] = NULL;

    /* the graphics, put together */
    static const struct
    {
        uint8_t part, even, odd;
    } gfx[] = {
        {RA_P_TILES, RA_R_TILES_EVEN, RA_R_TILES_ODD},
        {RA_P_SPRITES, RA_R_SPRITES_EVEN, RA_R_SPRITES_ODD},
    };
    for (unsigned k = 0; k < sizeof(gfx) / sizeof(gfx[0]); k++)
    {
        const uint32_t n = s->region_size[gfx[k].even];
        uint8_t *out = (uint8_t *)alloc(2 * n);
        if (!out)
            goto fail;
        interleave_gfx(c.region[gfx[k].even], c.region[gfx[k].odd], n, out);
        parts[gfx[k].part] = out;
        part_sizes[gfx[k].part] = 2 * n;
        free_fn(c.region[gfx[k].even]);
        free_fn(c.region[gfx[k].odd]);
        c.region[gfx[k].even] = c.region[gfx[k].odd] = NULL;
    }

    /* the video RAM the game is not known to use */
    {
        uint8_t *spare = (uint8_t *)alloc(RA_SPARE_SIZE);
        if (!spare)
            goto fail;
        memset(spare, 0, RA_SPARE_SIZE);
        parts[RA_P_SPARE] = spare;
        part_sizes[RA_P_SPARE] = RA_SPARE_SIZE;
    }
    return got;

fail:
    for (int r = 0; r < RA_R_COUNT; r++)
        if (c.region[r])
            free_fn(c.region[r]);
    for (int p = 0; p < RA_P_COUNT; p++)
    {
        if (parts[p])
            free_fn((void *)parts[p]);
        parts[p] = NULL;
        part_sizes[p] = 0;
    }
    return 0;
}
