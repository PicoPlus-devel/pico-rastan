/*
 * The 68000's bus: what Musashi reads and writes, inline, from the machine's
 * RAM (ra_internal.h) and the ROM pages. Included by m68kconf.h, so every
 * file of Musashi sees it.
 *
 * Instruction fetches and ROM reads go through ra_fetch_page: one pointer
 * per 4 KB page of the CPU's first megabyte, to the page's copy in SRAM (the
 * pages read most, ra.c), to the ROM image (PSRAM on the board), or to a
 * page of zeros for what is not mapped. The RAM is 16-bit words in the
 * host's byte order, so a byte at address A is at byte A ^ 1 of its word
 * (both the host and the board are little-endian).
 *
 * From pico-salamander's sal_bus.h.
 */
#ifndef RA_BUS_H
#define RA_BUS_H

#include <stdint.h>

#include "ra_internal.h"

extern const uint16_t *ra_fetch_page[256];

/* musashi/m68kcpu.c: for the polling loop detector, the I/O changes and the
 * words of RAM written since its last check, with what they held then */
extern uint32_t ra_m68k_changes;
typedef struct
{
    uint16_t *p[16];
    uint16_t old[16];
    uint8_t n, overflow;
} ra_m68k_wlog_t;
extern ra_m68k_wlog_t ra_m68k_wlog;

/* a word about to change */
static inline void ra_m68k_log(uint16_t *p)
{
    if (ra_m68k_wlog.overflow)
        return;
    for (int i = 0; i < ra_m68k_wlog.n; i++)
        if (ra_m68k_wlog.p[i] == p)
            return;
    if (ra_m68k_wlog.n == 16)
    {
        ra_m68k_wlog.overflow = 1;
        return;
    }
    ra_m68k_wlog.p[ra_m68k_wlog.n] = p;
    ra_m68k_wlog.old[ra_m68k_wlog.n++] = *p;
}

/* ra.c: the interrupt acknowledge, and the slow side of the bus: the
 * palette, the inputs, the PC060HA, the PC080SN's registers and what is
 * unmapped */
int ra_m68k_int_ack(int level);
unsigned ra_m68k_read16_slow(unsigned a);
unsigned ra_m68k_read8_slow(unsigned a);
void ra_m68k_write16_slow(unsigned a, unsigned v);
void ra_m68k_write8_slow(unsigned a, unsigned v);

static inline unsigned ra_m68k_fetch16(unsigned a)
{
    return ra_fetch_page[(a >> 12) & 0xff][(a & 0xfff) >> 1];
}

static inline unsigned ra_m68k_fetch32(unsigned a)
{
    return (ra_m68k_fetch16(a) << 16) | ra_m68k_fetch16(a + 2);
}

/* The word of RAM at address a (above the ROM), or NULL. */
static inline uint16_t *ra_m68k_ram_word(unsigned a)
{
    switch (a >> 16)
    {
    case 0x10:
        if ((a & 0xc000) == 0xc000)
            return &m.ram[(a & 0x3fff) >> 1];
        return NULL;
    case 0xc0:
    {
        const unsigned o = a & 0xffff;
        if ((o & 0x7fff) < RA_SCN_HALF)
            return &m.scn[o >> 15][(o & 0x7fff) >> 1];
        return &m.spare[(RA_SPARE_SCN + (o >> 15) * RA_SPARE_SCN_HALF + (o & 0x7fff) - RA_SCN_HALF) >> 1];
    }
    case 0xd0:
    {
        const unsigned o = a & 0xffff;
        if (o < RA_OBJ_KEPT)
            return &m.obj[o >> 1];
        if (o < 0x4000)
            return &m.spare[(RA_SPARE_OBJ + o - RA_OBJ_KEPT) >> 1];
        return NULL;
    }
    default:
        return NULL;
    }
}

static inline unsigned ra_m68k_read16(unsigned a)
{
    a &= 0xffffff;
    if (a < 0x60000)
        return ra_fetch_page[a >> 12][(a & 0xfff) >> 1];
    const uint16_t *p = ra_m68k_ram_word(a);
    if (p)
        return *p;
    return ra_m68k_read16_slow(a);
}

static inline unsigned ra_m68k_read8(unsigned a)
{
    a &= 0xffffff;
    if (a < 0x60000)
        return ((const uint8_t *)ra_fetch_page[a >> 12])[(a & 0xfff) ^ 1];
    const uint16_t *p = ra_m68k_ram_word(a);
    if (p)
        return ((const uint8_t *)p)[(a & 1) ^ 1];
    return ra_m68k_read8_slow(a);
}

static inline unsigned ra_m68k_read32(unsigned a)
{
    return (ra_m68k_read16(a) << 16) | ra_m68k_read16(a + 2);
}

static inline void ra_m68k_write16(unsigned a, unsigned v)
{
    a &= 0xffffff;
    uint16_t *p = ra_m68k_ram_word(a);
    if (p)
    {
        if (*p != (uint16_t)v)
        {
            ra_m68k_log(p);
            *p = (uint16_t)v;
        }
        return;
    }
    ra_m68k_write16_slow(a, v);
}

static inline void ra_m68k_write8(unsigned a, unsigned v)
{
    a &= 0xffffff;
    uint16_t *p = ra_m68k_ram_word(a);
    if (p)
    {
        uint8_t *b = &((uint8_t *)p)[(a & 1) ^ 1];
        if (*b != (uint8_t)v)
        {
            ra_m68k_log(p);
            *b = (uint8_t)v;
        }
        return;
    }
    ra_m68k_write8_slow(a, v);
}

static inline void ra_m68k_write32(unsigned a, unsigned v)
{
    ra_m68k_write16(a, v >> 16);
    ra_m68k_write16(a + 2, v & 0xffff);
}

#endif
