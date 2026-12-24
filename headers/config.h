/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/*
 * config.h -- build configuration: word and address sizes.
 *
 * Two independent sizes matter to this code:
 *
 *   Address size (XU_ADDRESS_BITS)
 *       The width of a pointer.  This is chosen by the compiler target
 *       (e.g. -m32 / -m64, or --target=...), not by this file; it is
 *       detected here so the rest of the code can check it.  The Makefile's
 *       ADDRESS_BITS variable adds the matching -m32/-m64 flag.
 *
 *   Word size (XU_WORD_BITS)
 *       The width of INT, the engine's general-purpose integer.  INT is used
 *       for counts, disk block numbers, tumbler digits (tdigit), etc.  The
 *       historical value is 32.  Define XU_WORD_BITS as 32 or 64 on the
 *       command line (the Makefile's WORD_BITS variable does this) to choose.
 *       If it is not defined it defaults to 32, which keeps the in-memory
 *       layout of tumblers the same as on the original 32-bit machines.
 *
 * Any combination of the two is accepted (32/32, 32-bit words on a 64-bit
 * address machine, 64/64, ...).
 *
 *   Tumbler places (XU_TUMBLER_PLACES)
 *       The number of digits a tumbler holds (NPLACES): addresses and
 *       displacements longer than this are an overflow error.  Default 16
 *       (the original was 11, which a link in a version of a version
 *       already exceeds); 11 to 32.  It sets the size of every tumbler in
 *       memory (about 12 + 4 * NPLACES bytes with 32-bit words) and of the
 *       tumbler fields in enf.enf, so a file written with one value cannot
 *       be read with another.  The Makefile's PLACES variable sets it.
 *
 * The types defined here:
 *
 *   INT / UINT    signed / unsigned engine word (XU_WORD_BITS wide)
 *   SINT          small unsigned integer used in packed headers (8 bits)
 *   xu_intptr     signed integer wide enough to hold a pointer
 *   xu_uintptr    unsigned integer wide enough to hold a pointer
 *
 * and printf/scanf format helpers for INT / UINT values:
 *
 *   XU_PRId, XU_PRIu, XU_PRIx    e.g. printf("%" XU_PRId "\n", someINT)
 *   XU_SCNd                      e.g. sscanf(s, "%" XU_SCNd, &someINT)
 *
 * and XU_ABS(x), an absolute value that works for INT of either width.
 */
#ifndef XU_CONFIG_H
#define XU_CONFIG_H

#include <inttypes.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#if !defined(__STDC_VERSION__) || __STDC_VERSION__ < 201710L
#error "This code requires a C17 (or later) compiler; compile with -std=c17."
#endif

/* ------------------------------------------------------------------ */
/* Address size: detected from the compilation target.                */
/* ------------------------------------------------------------------ */

#if UINTPTR_MAX == 0xFFFFFFFFu
#define XU_ADDRESS_BITS 32
#elif UINTPTR_MAX == 0xFFFFFFFFFFFFFFFFu
#define XU_ADDRESS_BITS 64
#else
#error "Unsupported pointer size: only 32- and 64-bit addresses are supported."
#endif

typedef intptr_t xu_intptr;
typedef uintptr_t xu_uintptr;

/* ------------------------------------------------------------------ */
/* Word size: selected by XU_WORD_BITS (default 32).                  */
/* ------------------------------------------------------------------ */

#ifndef XU_WORD_BITS
#define XU_WORD_BITS 32
#endif

#if XU_WORD_BITS == 32
typedef int32_t xu_int;
typedef uint32_t xu_uint;
#define XU_INT_MAX INT32_MAX
#define XU_INT_MIN INT32_MIN
#define XU_UINT_MAX UINT32_MAX
#define XU_PRId PRId32
#define XU_PRIu PRIu32
#define XU_PRIx PRIx32
#define XU_SCNd SCNd32
#elif XU_WORD_BITS == 64
typedef int64_t xu_int;
typedef uint64_t xu_uint;
#define XU_INT_MAX INT64_MAX
#define XU_INT_MIN INT64_MIN
#define XU_UINT_MAX UINT64_MAX
#define XU_PRId PRId64
#define XU_PRIu PRIu64
#define XU_PRIx PRIx64
#define XU_SCNd SCNd64
#else
#error "XU_WORD_BITS must be 32 or 64."
#endif

/*
 * INT and UINT are kept as macros (rather than only typedefs) because the
 * historical code spells them that way everywhere.  The original code wrote
 * "unsigned INT", which cannot work with a typedef; all such uses have been
 * changed to UINT.
 */
#define INT xu_int
#define UINT xu_uint

/* Absolute value for INT regardless of its width (abs() takes an int). */
#define XU_ABS(x) ((x) < 0 ? -(x) : (x))

/* Small packed integer used in crum and loaf headers (heights, enf types). */
#define SINT unsigned char

/* ------------------------------------------------------------------ */
/* Tumbler places: XU_TUMBLER_PLACES (default 16).                    */
/* ------------------------------------------------------------------ */

#ifndef XU_TUMBLER_PLACES
#define XU_TUMBLER_PLACES 16
#endif
#if XU_TUMBLER_PLACES < 11 || XU_TUMBLER_PLACES > 32
#error "XU_TUMBLER_PLACES must be between 11 and 32."
#endif

/* ------------------------------------------------------------------ */
/* Sanity checks.                                                     */
/* ------------------------------------------------------------------ */

_Static_assert(sizeof(xu_int) * CHAR_BIT == XU_WORD_BITS, "INT has the wrong width");
_Static_assert(sizeof(void *) * CHAR_BIT == XU_ADDRESS_BITS, "pointer has the wrong width");
_Static_assert(CHAR_BIT == 8, "8-bit bytes are assumed throughout (humbers, disk loaves)");

/* Debugging output and consistency-check switches (DEBUG_*, CHECK_*). */
#include "debug.h"

#endif /* XU_CONFIG_H */
