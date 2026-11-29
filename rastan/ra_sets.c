/*
 * The ROM sets, from MAME's taito/rastan.cpp. The files are found by size
 * and CRC32 (romload.c), so their names are only for messages.
 *
 * MAME's rastan (World, Rev 1) with its clones rastana (World), rastanu and
 * rastanua (US), rastsaga (Japan, Rastan Saga) and the earlier code base of
 * rastanb, rastanub, rastsagaa and rastsagab, which differ in the six
 * program ROMs of the 68000; the sound program, the graphics and the samples
 * are the same in all of them. A file that versions share is listed once,
 * for all of them: the loader matches by CRC and would otherwise find the
 * same file twice. MAME's merged zips hold every version (the clones in
 * subfolders); a split or non-merged set holds one. The bootleg
 * (rastsagaabl) is not offered.
 *
 * The DIP switches start at MAME's defaults. A menu offers all of them but
 * the cabinet and flip screen switches (the flipped picture is not
 * emulated) and the unused ones. The coinage of the World Rev 1 version is
 * Taito's World coinage; the others read the switches as the old Japanese
 * coinage (MAME's rastsaga inputs).
 */
#include "ra.h"

#define N(a) (uint8_t)(sizeof(a) / sizeof((a)[0]))

#define V0 0x001
#define V1 0x002
#define V2 0x004
#define V3 0x008
#define V4 0x010
#define V5 0x020
#define V6 0x040
#define V7 0x080
#define V8 0x100

/* rastan, rastana, rastanu, rastanua, rastsaga, rastanb, rastanub,
 * rastsagaa, rastsagab (V0..V8). Generated from MAME's ROM_START blocks;
 * ROM_LOAD16_BYTE files go to the even or odd region at half their offset. */
static const ra_romfile_t files_rastan[] = {
    {"b04-19.49", 0xee81fdd8, 0x10000, RA_R_SOUND, 1, 0x00000, 0},
    {"b04-01.40", 0xcd30de19, 0x20000, RA_R_TILES_EVEN, 1, 0x00000, 0},
    {"b04-02.67", 0x54040fec, 0x20000, RA_R_TILES_ODD, 1, 0x00000, 0},
    {"b04-03.39", 0xab67e064, 0x20000, RA_R_TILES_EVEN, 1, 0x20000, 0},
    {"b04-04.66", 0x94737e93, 0x20000, RA_R_TILES_ODD, 1, 0x20000, 0},
    {"b04-05.15", 0xc22d94ac, 0x20000, RA_R_SPRITES_EVEN, 1, 0x00000, 0},
    {"b04-06.28", 0x002ccf39, 0x20000, RA_R_SPRITES_ODD, 1, 0x00000, 0},
    {"b04-07.14", 0xb5632a51, 0x20000, RA_R_SPRITES_EVEN, 1, 0x20000, 0},
    {"b04-08.27", 0xfeafca05, 0x20000, RA_R_SPRITES_ODD, 1, 0x20000, 0},
    {"b04-20.76", 0xfd1a34cc, 0x10000, RA_R_ADPCM, 1, 0x00000, 0},
    {"b04-38.19", 0x1c91dbb1, 0x10000, RA_R_MAIN_EVEN, 1, 0x00000, V0 | V1 | V2 | V3 | V4},
    {"b04-37.7", 0xecf20bdd, 0x10000, RA_R_MAIN_ODD, 1, 0x00000, V0 | V1 | V2 | V3},
    {"b04-40.20", 0x0930d4b3, 0x10000, RA_R_MAIN_EVEN, 1, 0x10000, V0 | V1},
    {"b04-39.8", 0xd95ade5e, 0x10000, RA_R_MAIN_ODD, 1, 0x10000, V0 | V1},
    {"b04-42.21", 0x1857a7cb, 0x10000, RA_R_MAIN_EVEN, 1, 0x20000, V0 | V1 | V2 | V3},
    {"b04-43-1.9", 0xca4702ff, 0x10000, RA_R_MAIN_ODD, 1, 0x20000, V0},
    {"b04-43.9", 0xc34b9152, 0x10000, RA_R_MAIN_ODD, 1, 0x20000, V1},
    {"b04-45.20", 0x362812dd, 0x10000, RA_R_MAIN_EVEN, 1, 0x10000, V2 | V3},
    {"b04-44.8", 0x51cc5508, 0x10000, RA_R_MAIN_ODD, 1, 0x10000, V2 | V3},
    {"b04-41-1.9", 0xbd403269, 0x10000, RA_R_MAIN_ODD, 1, 0x20000, V2},
    {"b04-41.9", 0xb44ca1c4, 0x10000, RA_R_MAIN_ODD, 1, 0x20000, V3},
    {"b04-31.7", 0x4c62e89e, 0x10000, RA_R_MAIN_ODD, 1, 0x00000, V4},
    {"b04-34-1.20", 0x8f54dd19, 0x10000, RA_R_MAIN_EVEN, 1, 0x10000, V4},
    {"b04-33-1.8", 0x810a02a3, 0x10000, RA_R_MAIN_ODD, 1, 0x10000, V4},
    {"b04-36.21", 0x32e286c0, 0x10000, RA_R_MAIN_EVEN, 1, 0x20000, V4},
    {"b04-35.9", 0xee5ec5bc, 0x10000, RA_R_MAIN_ODD, 1, 0x20000, V4},
    {"b04-14.19", 0xa38ac909, 0x10000, RA_R_MAIN_EVEN, 1, 0x00000, V5 | V6 | V7 | V8},
    {"b04-21.7", 0x7c8dde9a, 0x10000, RA_R_MAIN_ODD, 1, 0x00000, V5 | V6},
    {"b04-27.20", 0xce37694b, 0x10000, RA_R_MAIN_EVEN, 1, 0x10000, V5},
    {"b04-26.8", 0xfbdb98c7, 0x10000, RA_R_MAIN_ODD, 1, 0x10000, V5},
    {"b04-29.21", 0x90d7c6e8, 0x10000, RA_R_MAIN_EVEN, 1, 0x20000, V5},
    {"b04-28.9", 0xd6440242, 0x10000, RA_R_MAIN_ODD, 1, 0x20000, V5},
    {"b04-23.20", 0x254b3dce, 0x10000, RA_R_MAIN_EVEN, 1, 0x10000, V6},
    {"b04-22.8", 0x98e8edcf, 0x10000, RA_R_MAIN_ODD, 1, 0x10000, V6},
    {"b04-25.21", 0xd1e5adee, 0x10000, RA_R_MAIN_EVEN, 1, 0x20000, V6},
    {"b04-24.9", 0xa3dcc106, 0x10000, RA_R_MAIN_ODD, 1, 0x20000, V6},
    {"b04-13.7", 0xbad60872, 0x10000, RA_R_MAIN_ODD, 1, 0x00000, V7 | V8},
    {"b04-16-1.20", 0x00b59e60, 0x10000, RA_R_MAIN_EVEN, 1, 0x10000, V7},
    {"b04-15-1.8", 0xff9e018a, 0x10000, RA_R_MAIN_ODD, 1, 0x10000, V7},
    {"b04-18-1.21", 0xb626c439, 0x10000, RA_R_MAIN_EVEN, 1, 0x20000, V7 | V8},
    {"b04-17-1.9", 0xc928a516, 0x10000, RA_R_MAIN_ODD, 1, 0x20000, V7 | V8},
    {"b04-16.20", 0x6bcf70dc, 0x10000, RA_R_MAIN_EVEN, 1, 0x10000, V8},
    {"b04-15.8", 0x8838ecc5, 0x10000, RA_R_MAIN_ODD, 1, 0x10000, V8},
}; /* 43 files */

#define DIP_HELP(text) text ". Saving restarts game"
#define DIP(label, text, port, mask, names, values) {label, DIP_HELP(text), port, mask, N(values), names, values}

/* TAITO_COINAGE_WORLD */
static const char *const world_a_names[] = {"4 coins, 1 credit", "3 coins, 1 credit", "2 coins, 1 credit",
                                             "1 coin, 1 credit"};
static const uint8_t world_a[] = {0x00, 0x10, 0x20, 0x30};
static const char *const world_b_names[] = {"1 coin, 2 credits", "1 coin, 3 credits", "1 coin, 4 credits",
                                            "1 coin, 6 credits"};
static const uint8_t world_b[] = {0xc0, 0x80, 0x40, 0x00};

/* TAITO_COINAGE_JAPAN_OLD */
static const char *const japan_names[] = {"2 coins, 1 credit", "1 coin, 1 credit", "2 coins, 3 credits",
                                          "1 coin, 2 credits"};
static const uint8_t japan_a[] = {0x10, 0x30, 0x00, 0x20};
static const uint8_t japan_b[] = {0x40, 0xc0, 0x00, 0x80};

static const char *const difficulty_names[] = {"Easy", "Medium", "Hard", "Hardest"};
static const uint8_t difficulty_values[] = {0x02, 0x03, 0x01, 0x00};

static const char *const bonus_names[] = {"100k, 200k, 400k...", "150k, 300k, 600k...", "200k, 400k, 800k...",
                                          "250k, 500k, 1000k..."};
static const uint8_t bonus_values[] = {0x0c, 0x08, 0x04, 0x00};

static const char *const lives_names[] = {"3", "4", "5", "6"};
static const uint8_t lives_values[] = {0x30, 0x20, 0x10, 0x00};

static const char *const off_on_names[] = {"OFF", "ON"};
static const uint8_t continue_values[] = {0x00, 0x40};
static const uint8_t service_values[] = {0x04, 0x00};

#define COMMON_DIPS                                                                                          \
    DIP("Difficulty", "Game difficulty", RA_DIP_DSWB, 0x03, difficulty_names, difficulty_values),            \
        DIP("Bonus life", "Extra lives", RA_DIP_DSWB, 0x0c, bonus_names, bonus_values),                      \
        DIP("Lives", "Lives at start", RA_DIP_DSWB, 0x30, lives_names, lives_values),                        \
        DIP("Allow continue", "Continue a game", RA_DIP_DSWB, 0x40, off_on_names, continue_values), \
        DIP("Service mode", "Board test mode", RA_DIP_DSWA, 0x04, off_on_names, service_values)

static const ra_dip_t dips_world[] = {
    DIP("Coin A", "Coin slot 1", RA_DIP_DSWA, 0x30, world_a_names, world_a),
    DIP("Coin B", "Coin slot 2", RA_DIP_DSWA, 0xc0, world_b_names, world_b),
    COMMON_DIPS,
};

static const ra_dip_t dips_japan[] = {
    DIP("Coin A", "Coin slot 1", RA_DIP_DSWA, 0x30, japan_names, japan_a),
    DIP("Coin B", "Coin slot 2", RA_DIP_DSWA, 0xc0, japan_names, japan_b),
    COMMON_DIPS,
};

const ra_set_info_t ra_sets[RA_SET_COUNT] = {
    [RA_SET_RASTAN] =
        {
            .title = "Rastan",
            .folder = "RASTAN",
            .mameset = "rastan",
            .variant_set = {"rastan", "rastana", "rastanu", "rastanua", "rastsaga", "rastanb", "rastanub",
                            "rastsagaa", "rastsagab"},
            .variant_name = {"World, Rev 1", "World", "US, Rev 1", "US", "Japan, Rev 1", "World, earlier",
                             "US, earlier", "Japan, Rev 1, earlier", "Japan, earlier"},
            .nvariants = 9,
            .files = files_rastan,
            .nfiles = N(files_rastan),
            .region_size =
                {
                    [RA_R_MAIN_EVEN] = 0x30000,
                    [RA_R_MAIN_ODD] = 0x30000,
                    [RA_R_SOUND] = 0x10000,
                    [RA_R_TILES_EVEN] = 0x40000,
                    [RA_R_TILES_ODD] = 0x40000,
                    [RA_R_SPRITES_EVEN] = 0x40000,
                    [RA_R_SPRITES_ODD] = 0x40000,
                    [RA_R_ADPCM] = 0x10000,
                },
            /* upright, flip off, service off; 1 coin 1 credit in slot 1
             * (World: 1 coin 2 credits in slot 2); medium, bonus at 100k and
             * then more, 3 lives, continue on */
            .dswa = 0xfe,
            .dswb = 0xff,
        },
};

const char *ra_variant_title(ra_set_id_t set, int variant)
{
    (void)set;
    return (variant == 4 || variant == 7 || variant == 8) ? "Rastan Saga" : "Rastan";
}

const ra_dip_t *ra_variant_dips(ra_set_id_t set, int variant, int *count)
{
    (void)set;
    if (variant == 0)
    {
        *count = N(dips_world);
        return dips_world;
    }
    *count = N(dips_japan);
    return dips_japan;
}

void ra_dip_defaults(ra_set_id_t set, int variant, uint8_t *ports)
{
    (void)variant;
    ports[RA_DIP_DSWA] = ra_sets[set].dswa;
    ports[RA_DIP_DSWB] = ra_sets[set].dswb;
}

int ra_dip_choice(const ra_dip_t *d, const uint8_t *ports)
{
    for (int c = 0; c < d->count; c++)
        if ((ports[d->port] & d->mask) == d->values[c])
            return c;
    return -1;
}

void ra_dip_select(const ra_dip_t *d, uint8_t *ports, int choice)
{
    ports[d->port] = (uint8_t)((ports[d->port] & ~d->mask) | d->values[choice]);
}

ra_files_t ra_variant_files(ra_set_id_t set, int v)
{
    const ra_set_info_t *s = &ra_sets[set];
    ra_files_t m = 0;
    for (int i = 0; i < s->nfiles; i++)
        if (!s->files[i].variants || (s->files[i].variants & (1u << v)))
            m |= (ra_files_t)1 << i;
    return m;
}

int ra_variant_found(ra_set_id_t set, ra_files_t found)
{
    for (int v = 0; v < ra_sets[set].nvariants; v++)
    {
        const ra_files_t need = ra_variant_files(set, v);
        if ((found & need) == need)
            return v;
    }
    return -1;
}

int ra_variant_nearest(ra_set_id_t set, ra_files_t found)
{
    int best = 0, best_missing = 1000;
    for (int v = 0; v < ra_sets[set].nvariants; v++)
    {
        const ra_files_t missing = ra_variant_files(set, v) & ~found;
        const int n = __builtin_popcountll(missing);
        if (n < best_missing)
        {
            best_missing = n;
            best = v;
        }
    }
    return best;
}
