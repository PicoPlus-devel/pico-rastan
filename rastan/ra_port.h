/*
 * Build glue shared by the Rastan core. The core has no Pico
 * dependencies, so the same sources build for the board and for the host
 * harness in hosttest/. On the board the hot paths go to SRAM.
 *
 * So do the tables they read: RA_RAM_DATA, the SDK's __not_in_flash (not
 * merely leaving out const: GCC puts a table that is never written in flash
 * all the same). Flash is read through the XIP cache, which the ROMs in PSRAM
 * and core1's sound code compete for; a table there misses all the time, and
 * each miss waits for the QSPI bus. The same goes for library calls (memset,
 * memcpy, 64-bit division), which live in flash: the hot paths use loops.
 *
 * From pico-contra's ct_port.h (from pico-ddragon's and pico-salamander's).
 */
#ifndef RA_PORT_H
#define RA_PORT_H

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico.h"
#define RA_HOT(f) __not_in_flash_func(f)
#define RA_RAM_DATA __not_in_flash("ra")
/* for const tables: a section of their own, as a read-only and a writable
 * object cannot share one */
#define RA_RAM_CONST __not_in_flash("raro")
#else
#define RA_HOT(f) f
#define RA_RAM_DATA
#define RA_RAM_CONST
#endif

/* The Z80 core (z80.c, 80 KB of code) runs from flash unless the build asks
 * for SRAM. */
#if RA_Z80_IN_SRAM
#define RA_Z80_HOT(f) RA_HOT(f)
#else
#define RA_Z80_HOT(f) f
#endif

#endif
