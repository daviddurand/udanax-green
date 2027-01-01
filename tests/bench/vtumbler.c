/*
 * vtumbler.c -- the variable-length tumbler forms of the micro-benchmark
 * (see vtumbler.h; TODO 71).  In a file of its own so that each operation
 * is an ordinary call, as the engine's tumbler functions are.
 */
#include <string.h>
#include "vtumbler.h"

/* ------------------------------------------------------------------ */
/* Humbers, as src/tumbleari.c writes them                            */

static UINT hlen(uint64_t n) {
    UINT k;

    if (n < 128)
        return 1;
    for (k = 1; n; n >>= 8)
        ++k;
    return k;
}

static UINT hput(uint64_t n, unsigned char *p) {
    UINT k = hlen(n), j;

    if (k == 1) {
        *p = (unsigned char)n; /* n < 128 */
        return 1;
    }
    p[0] = (unsigned char)(128 + k); /* k <= 9 */
    for (j = k - 1; j >= 1; --j, n >>= 8)
        p[j] = (unsigned char)(n & 0xff);
    return k;
}

static UINT hget(const unsigned char *p, uint64_t *n) {
    UINT k, j;
    uint64_t v = 0;

    if (p[0] < 128) {
        *n = p[0];
        return 1;
    }
    k = (UINT)(p[0] - 128);
    for (j = 1; j < k; ++j)
        v = v << 8 | p[j];
    *n = v;
    return k;
}

/* The length of a packed tumbler whose body is body bytes, the humber
   holding the length included (calculatetotallength()). */
static UINT totallength(UINT body) {
    UINT n;

    for (n = 1; hlen((uint64_t)(body + n)) != n; ++n)
        ;
    return body + n;
}

/* ------------------------------------------------------------------ */
/* The inline form                                                    */

bool vfromtumbler(const tumbler *t, vtumbler *v) {
    INT n, i;

    memset(v, 0, sizeof(*v));
    if (iszerotumbler(t))
        return TRUE;
    n = nstories((tumbler *)t);
    if (n > VPLACES)
        return FALSE;
    for (i = 0; i < n; ++i) {
        if (tumblerdigit(t, i) > (tdigit)UINT32_MAX)
            return FALSE;
        v->d[i] = (uint32_t)tumblerdigit(t, i); /* fits: checked */
    }
    v->n = (unsigned char)n; /* at most VPLACES */
    v->exp = t->exp;
    v->sign = t->sign ? 1 : 0;
    return TRUE;
}

void vtotumbler(const vtumbler *v, tumbler *t) {
    INT i;

    tumblerclear(t);
    for (i = 0; i < v->n; ++i)
        (void)tumblersetdigit(t, i, v->d[i]); /* narrow digits, at most VPLACES: fit */
    t->exp = v->exp;
    t->sign = v->n ? (char)v->sign : 0;
}

static INT vabscmp(const vtumbler *a, const vtumbler *b) {
    INT i, n;

    if (a->exp != b->exp)
        return a->exp < b->exp ? LESS : GREATER;
    n = a->n < b->n ? a->n : b->n;
    for (i = 0; i < n; ++i)
        if (a->d[i] != b->d[i])
            return a->d[i] < b->d[i] ? LESS : GREATER;
    if (a->n == b->n)
        return EQUAL;
    return a->n < b->n ? LESS : GREATER;
}

INT vcmp(const vtumbler *a, const vtumbler *b) {
    if (!a->n) {
        if (!b->n)
            return EQUAL;
        return b->sign ? GREATER : LESS;
    }
    if (!b->n)
        return a->sign ? LESS : GREATER;
    if (a->sign == b->sign)
        return a->sign ? vabscmp(b, a) : vabscmp(a, b);
    return a->sign ? LESS : GREATER;
}

/* c = a moved by d, for a and d of one sign (absadd()). */
void vadd(const vtumbler *a, const vtumbler *d, vtumbler *c) {
    vtumbler r;
    INT temp, i, j;

    if (!d->n) {
        *c = *a;
        return;
    }
    if (!a->n || d->exp > a->exp) {
        *c = *d;
        return;
    }
    temp = a->exp - d->exp; /* d's first digit is at a's digit temp */
    if (temp + d->n > VPLACES)
        xu_fail(XU_EOVERFLOW, "vadd: more than %d digits", VPLACES);
    r.exp = a->exp;
    r.sign = a->sign;
    for (i = 0; i < temp; ++i)
        r.d[i] = i < a->n ? a->d[i] : 0;
    r.d[temp] = (temp < a->n ? a->d[temp] : 0) + d->d[0];
    if (r.d[temp] < d->d[0])
        xu_fail(XU_EOVERFLOW, "vadd: a digit beyond its range");
    for (i = temp + 1, j = 1; j < d->n; ++i, ++j)
        r.d[i] = d->d[j];
    r.n = (unsigned char)(temp + d->n); /* at most VPLACES: checked */
    *c = r;
}

UINT vpackedsize(const vtumbler *v) {
    UINT body = hlen((uint64_t)-v->exp);
    INT i;

    for (i = 0; i < v->n; ++i)
        body += hlen(v->d[i]);
    if (!v->n)
        body += 1; /* zero is packed with one digit, 0, as nstories(0) is 1 */
    return totallength(body);
}

UINT vpack(const vtumbler *v, unsigned char *p) {
    unsigned char body[PSLOT];
    UINT n = hput((uint64_t)-v->exp, body), total, k;
    INT i;

    for (i = 0; i < v->n; ++i)
        n += hput(v->d[i], body + n);
    if (!v->n)
        body[n++] = 0; /* as tumblerfixedtoptr() packs zero */
    total = totallength(n);
    k = hput(total, p);
    memcpy(p + k, body, n);
    return total;
}

void vunpack(const unsigned char *p, vtumbler *v) {
    uint64_t total, e, x;
    const unsigned char *end;
    INT i;

    end = p;
    p += hget(p, &total);
    end += total;
    p += hget(p, &e);
    v->exp = (short)-(INT)e; /* the benchmark's exponents are small */
    v->sign = 0;
    for (i = 0; p < end && i < VPLACES; ++i) {
        p += hget(p, &x);
        v->d[i] = (uint32_t)x; /* written from a uint32_t */
    }
    if (i == 1 && !v->d[0])
        i = 0;               /* zero */
    v->n = (unsigned char)i; /* at most VPLACES */
}

/* ------------------------------------------------------------------ */
/* The packed form                                                    */

bool pfromtumbler(tumbler *t, ptumbler *p) {
    unsigned char buf[MAXPACKEDTUMBLER + 1];
    INT n;

    memset(p, 0, sizeof(*p));
    if (t->sign)
        return FALSE;
    n = tumblerfixedtoptr(t, buf);
    if (n > PSLOT)
        return FALSE;
    memcpy(p->b, buf, (size_t)n);
    return TRUE;
}

void ptotumbler(const ptumbler *p, tumbler *t) {
    typepackreader r;

    r.p = (char *)p->b;
    r.end = (const char *)p->b + PSLOT;
    packedtumbler(&r, t, "ptumbler");
}

UINT psize(const ptumbler *p) {
    uint64_t total;

    hget(p->b, &total);
    return (UINT)total; /* at most PSLOT */
}

/* The parts of a packed tumbler: its exponent (stored as -exp) and its
   digits, from *digits to *end (none for zero, which is packed with one
   digit 0). */
static void pparts(const ptumbler *p, uint64_t *e, const unsigned char **digits,
                   const unsigned char **end) {
    uint64_t total;
    UINT k = hget(p->b, &total);

    *end = p->b + total;
    *digits = p->b + k + hget(p->b + k, e);
    if (*end - *digits == 1 && !**digits)
        *end = *digits;
}

INT pcmp(const ptumbler *a, const ptumbler *b) {
    uint64_t ea, eb;
    const unsigned char *da, *db, *enda, *endb;
    size_t na, nb;
    int c;

    pparts(a, &ea, &da, &enda);
    pparts(b, &eb, &db, &endb);
    na = (size_t)(enda - da);
    nb = (size_t)(endb - db);
    if (!na || !nb) {
        if (na == nb)
            return EQUAL;
        return na ? GREATER : LESS;
    }
    if (ea != eb)
        return ea > eb ? LESS : GREATER; /* more leading zeros: smaller */
    c = memcmp(da, db, na < nb ? na : nb);
    if (c)
        return c < 0 ? LESS : GREATER;
    if (na == nb)
        return EQUAL;
    return na < nb ? LESS : GREATER;
}

/* c = a moved by d (absadd()), on the packed form: a's digits above d's
   first are copied as bytes, one digit is decoded and added, and d's
   other digits are copied as bytes. */
void padd(const ptumbler *a, const ptumbler *d, ptumbler *c) {
    unsigned char body[PSLOT + 16];
    uint64_t ea, ed, x = 0, y;
    const unsigned char *da, *dd, *enda, *endd, *q;
    UINT n, k;
    uint64_t i;

    pparts(a, &ea, &da, &enda);
    pparts(d, &ed, &dd, &endd);
    if (dd == endd) { /* d is zero */
        *c = *a;
        return;
    }
    if (da == enda || ed < ea) {
        *c = *d;
        return;
    }
    n = hput(ea, body);
    for (i = 0, q = da; i < ed - ea; ++i) { /* a's digits above d's first */
        if (q < enda) {
            k = hget(q, &y);
            memcpy(body + n, q, k);
            q += k;
            n += k;
        }
        else
            body[n++] = 0;
        if (n > PSLOT)
            xu_fail(XU_EOVERFLOW, "padd: too long");
    }
    if (q < enda)
        hget(q, &x);
    dd += hget(dd, &y);
    if (x + y < y)
        xu_fail(XU_EOVERFLOW, "padd: a digit beyond its range");
    n += hput(x + y, body + n);
    if (n + (UINT)(endd - dd) > PSLOT - 2)
        xu_fail(XU_EOVERFLOW, "padd: too long");
    memcpy(body + n, dd, (size_t)(endd - dd));
    n += (UINT)(endd - dd);
    k = hput(totallength(n), c->b);
    memcpy(c->b + k, body, n);
}
