/*
 * vtumbler.h -- two variable-length tumbler forms for the micro-benchmark
 * tests/bench/tumbler_bench.c (TODO 71; docs/history/tumblers.md).  Not
 * part of the engine: the sketches TODO 9 was measured with, with enough
 * of the arithmetic to time the operations that the per-son walks use.
 *
 * vtumbler: the inline form -- a digit count, then only the significant
 * digits (32 bits each: no digit held in the benchmarks needs more than
 * 31), inline up to VPLACES.  The same value as a tumbler: sign, exp (the
 * leading zero digits, negated), n digits with d[0] != 0 unless n == 0
 * (zero) and d[n-1] != 0.  A real form would escape to a longer one for
 * longer tumblers and larger digits; here a tumbler that does not fit is
 * refused by vfromtumbler().
 *
 * ptumbler: the packed form -- the bytes tumblerfixedtoptr() writes (a
 * total length, the exponent and the digits as humbers), in a fixed slot.
 * Comparison is the exponent and a memcmp() of the digits (humbers sort
 * as their values); addition decodes only the digit it adds to.  Positive
 * only, like the packed form on disk.
 *
 * The operations follow src/tumble.c: vcmp() = tumblercmp(), vadd() =
 * tumbleradd() for operands of one sign (absadd()), vpackedsize() =
 * tumblerpackedsize(); pcmp(), padd() and psize() likewise.
 */
#ifndef XU_VTUMBLER_H
#define XU_VTUMBLER_H

#include "xanadu.h"

#define VPLACES 12

typedef struct {
    short exp;
    unsigned char n;    /* significant digits, 0 for zero */
    unsigned char sign; /* 1 if negative */
    uint32_t d[VPLACES];
} vtumbler;

#define PSLOT 48 /* bytes of a ptumbler slot */

typedef struct {
    unsigned char b[PSLOT];
} ptumbler;

bool vfromtumbler(const tumbler *t, vtumbler *v);
void vtotumbler(const vtumbler *v, tumbler *t);
INT vcmp(const vtumbler *a, const vtumbler *b);
void vadd(const vtumbler *a, const vtumbler *d, vtumbler *c);
UINT vpackedsize(const vtumbler *v);
UINT vpack(const vtumbler *v, unsigned char *p);
void vunpack(const unsigned char *p, vtumbler *v);

bool pfromtumbler(tumbler *t, ptumbler *p);
void ptotumbler(const ptumbler *p, tumbler *t);
INT pcmp(const ptumbler *a, const ptumbler *b);
void padd(const ptumbler *a, const ptumbler *d, ptumbler *c);
UINT psize(const ptumbler *p);

#endif
