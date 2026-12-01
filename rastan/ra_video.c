/*
 * Rastan: the picture, after MAME's taito/rastan.cpp (license
 * GPL-2.0-or-later, Jarek Burczynski), taito/pc080sn.cpp and
 * taito/pc090oj.cpp (license BSD-3-Clause, Nicola Salmoria).
 *
 * Back to front:
 *   - the PC080SN's background: 64x64 tiles of 8x8 (512x512 pixels),
 *     opaque;
 *   - its foreground: the same, pen 0 transparent;
 *   - the PC090OJ's sprites: 256 of 16x16, pen 0 transparent, over
 *     everything; the first in RAM wins.
 * A map entry is two words: the attribute (bits 0-6 the colour, 14 flip X,
 * 15 flip Y), then the code (14 bits). Each layer scrolls by its Y register
 * and by its X register less a value per line of the screen (the 256 words
 * after its map); the picture's row 0 is line 8 of the screen, and the
 * layers are shown 16 pixels to the left (MAME's scrolldx of -16).
 * A sprite is four words: flip Y (bit 15), flip X (14), colour (0-3); Y; the
 * code (13 bits); X (9 bits each, above 0x140 negative). Bits 5-7 of the
 * sprite control at 380000 add a colour bank. When bit 0 of the PC090OJ's
 * control word (at 1bfe of its RAM) is clear, the sprites are flipped.
 *
 * Colours: 2048 of xBGR555 in RAM at 200000, 16 per colour code; turned into
 * the canvas's format once per frame when they have changed.
 *
 * Drawn in bands of rows (ra_render_rows): each band complete, layers and
 * sprites, before the next. The graphics are 4-bit pixels in memory
 * (ra_load.c), read a row of a tile (32 bits) at a time.
 */
#include "ra_internal.h"

/* The palette in the canvas's format. */
static uint16_t RA_RAM_DATA pal16[2048];

/* The sprites of the frame, in RAM order. */
typedef struct
{
    int16_t x, y; /* the picture's */
    uint16_t code;
    uint8_t color; /* 0-127 */
    uint8_t flip;  /* bit 0 X, bit 1 Y */
} spr_t;

static spr_t RA_RAM_DATA spr[256];
static int nspr;

void ra_video_init(void)
{
    nspr = 0;
}

void ra_video_reset(void)
{
    nspr = 0;
    m.palette_dirty = 1;
}

static inline uint16_t to_canvas(int r5, int g5, int b5)
{
    switch (m.fmt)
    {
    case RA_FMT_RGB444:
        return (uint16_t)(((r5 >> 1) << 8) | ((g5 >> 1) << 4) | (b5 >> 1));
    case RA_FMT_RGB565:
        return (uint16_t)((r5 << 11) | (((g5 << 1) | (g5 >> 4)) << 5) | b5);
    case RA_FMT_RGB555:
    default:
        return (uint16_t)((r5 << 10) | (g5 << 5) | b5);
    }
}

static void rebuild_palette(void)
{
    for (int i = 0; i < 2048; i++)
    {
        const uint16_t v = m.palette[i]; /* xBBBBBGGGGGRRRRR */
        pal16[i] = to_canvas(v & 31, (v >> 5) & 31, (v >> 10) & 31);
    }
    m.palette_dirty = 0;
    m.stats.palette_rebuilds++;
}

/* MAME's pc090oj_device::draw_sprites, into the frame's list */
void RA_HOT(ra_render_begin)(void)
{
    if (m.set < 0)
        return;
    if (m.palette_dirty)
        rebuild_palette();

    const uint16_t ctrl = m.spare[(RA_SPARE_OBJ + 0x1bfe - RA_OBJ_KEPT) >> 1];
    const int colbank = (m.sprite_ctrl & 0xe0) >> 1;
    const uint32_t nsprites = m.part_size[RA_P_SPRITES] / 128;
    nspr = 0;
    for (int i = 0; i < 256; i++)
    {
        const uint16_t *s = &m.obj[i * 4];
        int flipy = (s[0] >> 15) & 1;
        int flipx = (s[0] >> 14) & 1;
        const int color = (s[0] & 0x000f) | colbank;
        const uint32_t code = (uint32_t)(s[2] & 0x1fff) % nsprites;
        int x = s[3] & 0x1ff;
        int y = s[1] & 0x1ff;
        if (x > 0x140)
            x -= 0x200;
        if (y > 0x140)
            y -= 0x200;
        if (!(ctrl & 1)) /* sprites flipscreen */
        {
            x = 320 - x - 16;
            y = 256 - y - 16;
            flipx = !flipx;
            flipy = !flipy;
        }
        y -= RA_FIRST_LINE;
        if (x <= -16 || x >= RA_W || y <= -16 || y >= RA_H)
            continue;
        spr_t *t = &spr[nspr++];
        t->x = (int16_t)x;
        t->y = (int16_t)y;
        t->code = (uint16_t)code;
        t->color = (uint8_t)color;
        t->flip = (uint8_t)(flipx | (flipy << 1));
    }
    m.stats.sprites_drawn = (uint32_t)nspr;
}

/* the 8 pixels of a row the other way round */
static inline uint32_t flip_row(uint32_t px)
{
    px = __builtin_bswap32(px);
    return ((px >> 4) & 0x0f0f0f0fu) | ((px & 0x0f0f0f0fu) << 4);
}

/* One row of a layer: picture row y, to dst[0..RA_W-1]. */
static void RA_HOT(layer_row)(int layer, uint16_t *dst, int y, int opaque)
{
    const uint16_t *map = m.scn[layer];
    const int sy = y + RA_FIRST_LINE; /* the screen's line */
    const int my = (sy - m.scn_ctrl[layer]) & 511;
    const int row = my >> 3, ty = my & 7;
    const uint16_t *mrow = map + row * 64 * 2;
    const uint8_t *gfx = m.part[RA_P_TILES];
    int mx = (16 - m.scn_ctrl[2 + layer] - map[0x2000 + sy]) & 511;
    int x = 0;
    while (x < RA_W)
    {
        const int col = mx >> 3, tx = mx & 7;
        int n = 8 - tx;
        if (n > RA_W - x)
            n = RA_W - x;
        const uint16_t attr = mrow[col * 2];
        const uint32_t code = mrow[col * 2 + 1] & 0x3fff;
        const int r = (attr & 0x8000) ? 7 - ty : ty;
        uint32_t px = *(const uint32_t *)(gfx + code * 32 + r * 4);
        if (attr & 0x4000)
            px = flip_row(px);
        px >>= 4 * tx;
        const uint16_t *pal = pal16 + (attr & 0x7f) * 16;
        uint16_t *d = dst + x;
        if (opaque)
        {
            for (int k = 0; k < n; k++, px >>= 4)
                d[k] = pal[px & 15];
        }
        else if (px)
        {
            for (int k = 0; k < n; k++, px >>= 4)
                if (px & 15)
                    d[k] = pal[px & 15];
        }
        x += n;
        mx = (mx + n) & 511;
    }
}

/* The sprites' rows y0..y1-1, the first in RAM on top. */
static void RA_HOT(draw_sprites)(uint16_t *fb, int stride, int y0, int y1)
{
    const uint8_t *gfx = m.part[RA_P_SPRITES];
    for (int i = nspr - 1; i >= 0; i--)
    {
        const spr_t *t = &spr[i];
        const int ya = t->y > y0 ? t->y : y0;
        const int yb = t->y + 16 < y1 ? t->y + 16 : y1;
        if (ya >= yb)
            continue;
        const uint16_t *pal = pal16 + t->color * 16;
        const uint32_t *tile = (const uint32_t *)(gfx + (uint32_t)t->code * 128);
        const int xa = t->x < 0 ? -t->x : 0;
        const int xb = t->x + 16 > RA_W ? RA_W - t->x : 16;
        for (int y = ya; y < yb; y++)
        {
            const int r = (t->flip & 2) ? 15 - (y - t->y) : (y - t->y);
            /* 16 pixels: two words, the left one first */
            uint32_t w0 = tile[r * 2], w1 = tile[r * 2 + 1];
            if (t->flip & 1)
            {
                const uint32_t f0 = flip_row(w1), f1 = flip_row(w0);
                w0 = f0;
                w1 = f1;
            }
            if (!(w0 | w1))
                continue;
            uint16_t *dst = fb + (y - y0) * stride + t->x;
            for (int k = xa; k < xb; k++)
            {
                const int pen = (int)(((k < 8 ? w0 >> (4 * k) : w1 >> (4 * (k - 8)))) & 15);
                if (pen)
                    dst[k] = pal[pen];
            }
        }
    }
}

void RA_HOT(ra_render_rows)(uint16_t *fb, int stride, int y0, int y1)
{
    if (m.set < 0)
        return;
    if (y1 > RA_H)
        y1 = RA_H;
    if (y0 >= y1)
        return;
    RA_PROF_START(t0);
    for (int y = y0; y < y1; y++)
    {
        uint16_t *d = fb + (y - y0) * stride;
        layer_row(0, d, y, 1);
        layer_row(1, d, y, 0);
    }
    RA_PROF_ADD(5, t0);
    RA_PROF_START(t1);
    draw_sprites(fb, stride, y0, y1);
    RA_PROF_ADD(6, t1);
    RA_PROF_ADD(4, t0);
}
