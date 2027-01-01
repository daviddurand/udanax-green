/*
 * tumbler_bench.c -- micro-benchmark of the tumbler operations of the
 * per-son walks, in three forms (TODO 71; docs/history/tumblers.md).
 *
 * Usage: tumbler_bench [-q] [MS]
 *   (built and run by `make tumbler-bench`, the timing build)
 *
 * The forms: F, the engine's tumbler (inline, TODO 9: digits of 32
 * bits, or 64 when one needs it, up to NPLACES; docs/tumblers.md section
 * 1) and its functions in src/tumble.c and src/tumbleari.c; V, an inline
 * variable-length form (a digit count and the significant digits, 32 bits
 * each, inline up to VPLACES); P, the packed humbers of enf.enf kept in
 * memory (tests/bench/vtumbler.c).  The data are nodes of S sons (S =
 * 10, 40 and 180: about a POOM leaf at 1, 2 and 8 KB blocks), each son a
 * 2D crum's dsp and wid in two dimensions and a homedoc, shaped like the
 * tumblers the benchmarks of docs/storage.md 2.11 hold (the "# tumblers"
 * line of stats.file):
 *
 *   long   the long session's POOM: every dsp and wid one digit
 *   poom   a POOM of the medium benchmark: V-dsp 4 digits, I-dsp 2, widths 1
 *   span   the spanfilade: document dsp 7 digits, I-dsp 4, widths 0 and 1,
 *          homedoc 6
 *
 * The operations, each timed per son:
 *
 *   cmp      compare each son's dsps with the next brother's (both dimensions)
 *   add      reach = dsp + wid (both dimensions)
 *   copy     copy a son's five tumblers (a crum made or moved)
 *   size     the packed size of a son's five tumblers (sonsbytes())
 *   setwisp  setwispnd(): the least dsp over the sons, then the greatest
 *            dsp + wid, in both dimensions (the lock routines of wisp.c)
 *   cut      whereoncrum() on every son, as the cuts did before the
 *            edits by descent (TODO 67): offset + dsp and that + wid
 *            compared with a knife
 *   pack     write a son's five tumblers as humbers (a checkpoint)
 *   unpack   read them back (a node read)
 *
 * "hot" runs on one node again and again (in the caches); "cold" on
 * 40,000 sons in nodes visited in random order (the crums of the medium
 * edit, about 30 MB in the F form).  Each figure is the best of five runs
 * of MS milliseconds (default 40).  Before timing, every V and P result
 * is checked against the engine's.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "testlib.h"
#include "vtumbler.h"

#define NSHAPES 3
#define COLDSONS 40000
#define RUNS 5

typedef struct {
    tumbler dsp[2], wid[2], home;
} fson;
typedef struct {
    vtumbler dsp[2], wid[2], home;
} vson;
typedef struct {
    ptumbler dsp[2], wid[2], home;
} pson;

typedef struct {
    const char *name;
    const char *dsp0, *dsp1, *wid0, *wid1, *home; /* %d: the son's number */
    const char *knife, *offset0;
} shape;

static const shape shapes[NSHAPES] = {
    {"long", "0.%d", "0.0.0.0.0.%d", "0.40", "0.0.0.0.0.40", "0", "1.4001", "1"},
    {"poom", "1.1.0.%d", "0.0.0.0.3.%d", "0.0.0.40", "0.0.0.0.0.40", "0", "1.1.0.4001", "0"},
    {"span", "1.1.0.1.0.7.%d", "0.0.1.0.1.%d", "0", "0.0.0.0.0.40", "1.1.0.1.0.7",
     "1.1.0.1.0.7.4001", "0"},
};

static volatile INT sink;

static void *xmalloc(size_t n) {
    void *p = malloc(n);

    if (!p) {
        fprintf(stderr, "tumbler_bench: out of memory\n");
        exit(2);
    }
    return p;
}

static void parse(const char *fmt, int k, tumbler *t) {
    char buf[128];

    snprintf(buf, sizeof(buf), fmt, k);
    if (!tl_parse_tumbler(buf, t)) {
        fprintf(stderr, "tumbler_bench: cannot parse %s\n", buf);
        exit(2);
    }
}

static void makeson(const shape *s, int k, fson *f, vson *v, pson *p) {
    tumbler *ft[5];
    vtumbler *vt[5];
    ptumbler *pt[5];
    int i;

    parse(s->dsp0, 1 + 40 * k, &f->dsp[0]);
    parse(s->dsp1, 1 + 40 * k, &f->dsp[1]);
    parse(s->wid0, k, &f->wid[0]);
    parse(s->wid1, k, &f->wid[1]);
    parse(s->home, k, &f->home);
    ft[0] = &f->dsp[0], ft[1] = &f->dsp[1], ft[2] = &f->wid[0], ft[3] = &f->wid[1];
    ft[4] = &f->home;
    vt[0] = &v->dsp[0], vt[1] = &v->dsp[1], vt[2] = &v->wid[0], vt[3] = &v->wid[1];
    vt[4] = &v->home;
    pt[0] = &p->dsp[0], pt[1] = &p->dsp[1], pt[2] = &p->wid[0], pt[3] = &p->wid[1];
    pt[4] = &p->home;
    for (i = 0; i < 5; ++i) {
        if (!vfromtumbler(ft[i], vt[i]) || !pfromtumbler(ft[i], pt[i])) {
            fprintf(stderr, "tumbler_bench: a tumbler does not fit the V or P form\n");
            exit(2);
        }
    }
}

/* ------------------------------------------------------------------ */
/* The operations, in each form, over the sons of one node            */

/* F */
static INT fcmp_op(fson *s, INT n) {
    INT i, r = 0;

    for (i = 0; i + 1 < n; ++i)
        r +=
            tumblercmp(&s[i].dsp[0], &s[i + 1].dsp[0]) + tumblercmp(&s[i].dsp[1], &s[i + 1].dsp[1]);
    return r;
}

static INT fadd_op(fson *s, INT n) {
    tumbler r[2];
    INT i, x = 0;

    for (i = 0; i < n; ++i) {
        tumbleradd(&s[i].dsp[0], &s[i].wid[0], &r[0]);
        tumbleradd(&s[i].dsp[1], &s[i].wid[1], &r[1]);
        x += (INT)tumblerdigit(&r[1], 0);
    }
    return x;
}

/* The copies go to a destination the compiler cannot see through. */
static fson fdst[2];
static fson *volatile fdstp = fdst;
static vson vdst[2];
static vson *volatile vdstp = vdst;
static pson pdst[2];
static pson *volatile pdstp = pdst;

static INT fcopy_op(fson *s, INT n) {
    INT i;

    for (i = 0; i < n; ++i)
        fdstp[i & 1] = s[i];
    return fdstp[0].dsp[1].exp;
}

static INT fsize_op(fson *s, INT n) {
    INT i;
    UINT x = 0;

    for (i = 0; i < n; ++i)
        x += tumblerpackedsize(&s[i].dsp[0]) + tumblerpackedsize(&s[i].dsp[1]) +
             tumblerpackedsize(&s[i].wid[0]) + tumblerpackedsize(&s[i].wid[1]) +
             tumblerpackedsize(&s[i].home);
    return (INT)x;
}

static INT fsetwisp_op(fson *s, INT n) {
    tumbler mind[2], newwid[2], temp[2];
    INT i, j;

    mind[0] = s[0].dsp[0], mind[1] = s[0].dsp[1];
    for (i = 1; i < n; ++i)
        for (j = 0; j < 2; ++j)
            if (tumblercmp(&s[i].dsp[j], &mind[j]) == LESS)
                mind[j] = s[i].dsp[j];
    tumblerclear(&newwid[0]);
    tumblerclear(&newwid[1]);
    for (i = 0; i < n; ++i)
        for (j = 0; j < 2; ++j) {
            tumbleradd(&s[i].dsp[j], &s[i].wid[j], &temp[j]);
            if (tumblercmp(&temp[j], &newwid[j]) == GREATER)
                newwid[j] = temp[j];
        }
    return (INT)tumblerdigit(&newwid[0], 0) + mind[1].exp;
}

static tumbler fknife, foffset;

static INT fcut_op(fson *s, INT n) {
    tumbler left, right;
    INT i, x = 0, c;

    for (i = 0; i < n; ++i) {
        tumbleradd(&foffset, &s[i].dsp[0], &left);
        c = tumblercmp(&fknife, &left);
        if (c == GREATER) {
            tumbleradd(&left, &s[i].wid[0], &right);
            c += tumblercmp(&fknife, &right);
        }
        x += c;
    }
    return x;
}

static unsigned char packbuf[5 * (MAXPACKEDTUMBLER + 1)];

static INT fpack_op(fson *s, INT n) {
    INT i, x = 0;
    humber p;

    for (i = 0; i < n; ++i) {
        p = packbuf;
        p += tumblerfixedtoptr(&s[i].dsp[0], p);
        p += tumblerfixedtoptr(&s[i].dsp[1], p);
        p += tumblerfixedtoptr(&s[i].wid[0], p);
        p += tumblerfixedtoptr(&s[i].wid[1], p);
        p += tumblerfixedtoptr(&s[i].home, p);
        x += (INT)(p - packbuf);
    }
    return x;
}

static INT funpack_op(fson *s, INT n) {
    typepackreader r;
    fson t;
    INT i, x = 0;

    for (i = 0; i < n; ++i) {
        r.p = (char *)packbuf;
        r.end = (const char *)packbuf + sizeof(packbuf);
        packedtumbler(&r, &t.dsp[0], "bench");
        packedtumbler(&r, &t.dsp[1], "bench");
        packedtumbler(&r, &t.wid[0], "bench");
        packedtumbler(&r, &t.wid[1], "bench");
        packedtumbler(&r, &t.home, "bench");
        x += t.dsp[0].exp + (INT)(r.p - (char *)packbuf);
    }
    (void)s;
    return x;
}

/* V */
static INT vcmp_op(vson *s, INT n) {
    INT i, r = 0;

    for (i = 0; i + 1 < n; ++i)
        r += vcmp(&s[i].dsp[0], &s[i + 1].dsp[0]) + vcmp(&s[i].dsp[1], &s[i + 1].dsp[1]);
    return r;
}

static INT vadd_op(vson *s, INT n) {
    vtumbler r[2];
    INT i, x = 0;

    for (i = 0; i < n; ++i) {
        vadd(&s[i].dsp[0], &s[i].wid[0], &r[0]);
        vadd(&s[i].dsp[1], &s[i].wid[1], &r[1]);
        x += (INT)r[1].d[0];
    }
    return x;
}

static INT vcopy_op(vson *s, INT n) {
    INT i;

    for (i = 0; i < n; ++i)
        vdstp[i & 1] = s[i];
    return vdstp[0].dsp[1].exp;
}

static INT vsize_op(vson *s, INT n) {
    INT i;
    UINT x = 0;

    for (i = 0; i < n; ++i)
        x += vpackedsize(&s[i].dsp[0]) + vpackedsize(&s[i].dsp[1]) + vpackedsize(&s[i].wid[0]) +
             vpackedsize(&s[i].wid[1]) + vpackedsize(&s[i].home);
    return (INT)x;
}

static INT vsetwisp_op(vson *s, INT n) {
    vtumbler mind[2], newwid[2], temp[2];
    INT i, j;

    mind[0] = s[0].dsp[0], mind[1] = s[0].dsp[1];
    for (i = 1; i < n; ++i)
        for (j = 0; j < 2; ++j)
            if (vcmp(&s[i].dsp[j], &mind[j]) == LESS)
                mind[j] = s[i].dsp[j];
    memset(newwid, 0, sizeof(newwid));
    for (i = 0; i < n; ++i)
        for (j = 0; j < 2; ++j) {
            vadd(&s[i].dsp[j], &s[i].wid[j], &temp[j]);
            if (vcmp(&temp[j], &newwid[j]) == GREATER)
                newwid[j] = temp[j];
        }
    return (INT)newwid[0].d[0] + mind[1].exp;
}

static vtumbler vknife, voffset;

static INT vcut_op(vson *s, INT n) {
    vtumbler left, right;
    INT i, x = 0, c;

    for (i = 0; i < n; ++i) {
        vadd(&voffset, &s[i].dsp[0], &left);
        c = vcmp(&vknife, &left);
        if (c == GREATER) {
            vadd(&left, &s[i].wid[0], &right);
            c += vcmp(&vknife, &right);
        }
        x += c;
    }
    return x;
}

static INT vpack_op(vson *s, INT n) {
    INT i, x = 0;
    unsigned char *p;

    for (i = 0; i < n; ++i) {
        p = packbuf;
        p += vpack(&s[i].dsp[0], p);
        p += vpack(&s[i].dsp[1], p);
        p += vpack(&s[i].wid[0], p);
        p += vpack(&s[i].wid[1], p);
        p += vpack(&s[i].home, p);
        x += (INT)(p - packbuf);
    }
    return x;
}

static INT vunpack_op(vson *s, INT n) {
    vson t;
    const unsigned char *p;
    INT i, x = 0;

    for (i = 0; i < n; ++i) {
        p = packbuf;
        vunpack(p, &t.dsp[0]);
        p += vpackedsize(&t.dsp[0]);
        vunpack(p, &t.dsp[1]);
        p += vpackedsize(&t.dsp[1]);
        vunpack(p, &t.wid[0]);
        p += vpackedsize(&t.wid[0]);
        vunpack(p, &t.wid[1]);
        p += vpackedsize(&t.wid[1]);
        vunpack(p, &t.home);
        x += t.dsp[0].exp + t.home.n;
    }
    (void)s;
    return x;
}

/* P */
static INT pcmp_op(pson *s, INT n) {
    INT i, r = 0;

    for (i = 0; i + 1 < n; ++i)
        r += pcmp(&s[i].dsp[0], &s[i + 1].dsp[0]) + pcmp(&s[i].dsp[1], &s[i + 1].dsp[1]);
    return r;
}

static INT padd_op(pson *s, INT n) {
    ptumbler r[2];
    INT i, x = 0;

    for (i = 0; i < n; ++i) {
        padd(&s[i].dsp[0], &s[i].wid[0], &r[0]);
        padd(&s[i].dsp[1], &s[i].wid[1], &r[1]);
        x += r[1].b[2];
    }
    return x;
}

static INT pcopy_op(pson *s, INT n) {
    INT i;

    for (i = 0; i < n; ++i)
        pdstp[i & 1] = s[i];
    return pdstp[0].dsp[1].b[1];
}

static INT psize_op(pson *s, INT n) {
    INT i;
    UINT x = 0;

    for (i = 0; i < n; ++i)
        x += psize(&s[i].dsp[0]) + psize(&s[i].dsp[1]) + psize(&s[i].wid[0]) + psize(&s[i].wid[1]) +
             psize(&s[i].home);
    return (INT)x;
}

static INT psetwisp_op(pson *s, INT n) {
    ptumbler mind[2], newwid[2], temp[2];
    INT i, j;

    mind[0] = s[0].dsp[0], mind[1] = s[0].dsp[1];
    for (i = 1; i < n; ++i)
        for (j = 0; j < 2; ++j)
            if (pcmp(&s[i].dsp[j], &mind[j]) == LESS)
                mind[j] = s[i].dsp[j];
    memset(newwid, 0, sizeof(newwid));
    newwid[0].b[0] = newwid[1].b[0] = 3; /* zero: length 3, exponent 0, digit 0 */
    for (i = 0; i < n; ++i)
        for (j = 0; j < 2; ++j) {
            padd(&s[i].dsp[j], &s[i].wid[j], &temp[j]);
            if (pcmp(&temp[j], &newwid[j]) == GREATER)
                newwid[j] = temp[j];
        }
    return newwid[0].b[2] + mind[1].b[1];
}

static ptumbler pknife, poffset;

static INT pcut_op(pson *s, INT n) {
    ptumbler left, right;
    INT i, x = 0, c;

    for (i = 0; i < n; ++i) {
        padd(&poffset, &s[i].dsp[0], &left);
        c = pcmp(&pknife, &left);
        if (c == GREATER) {
            padd(&left, &s[i].wid[0], &right);
            c += pcmp(&pknife, &right);
        }
        x += c;
    }
    return x;
}

static INT ppack_op(pson *s, INT n) {
    INT i, x = 0;
    UINT k;
    unsigned char *p;

    for (i = 0; i < n; ++i) {
        p = packbuf;
        k = psize(&s[i].dsp[0]), memcpy(p, s[i].dsp[0].b, k), p += k;
        k = psize(&s[i].dsp[1]), memcpy(p, s[i].dsp[1].b, k), p += k;
        k = psize(&s[i].wid[0]), memcpy(p, s[i].wid[0].b, k), p += k;
        k = psize(&s[i].wid[1]), memcpy(p, s[i].wid[1].b, k), p += k;
        k = psize(&s[i].home), memcpy(p, s[i].home.b, k), p += k;
        x += (INT)(p - packbuf);
    }
    return x;
}

static INT punpack_op(pson *s, INT n) {
    pson t;
    const unsigned char *p;
    UINT k;
    INT i, x = 0;

    for (i = 0; i < n; ++i) {
        p = packbuf;
        k = psize((const ptumbler *)(const void *)p), memcpy(t.dsp[0].b, p, k), p += k;
        k = psize((const ptumbler *)(const void *)p), memcpy(t.dsp[1].b, p, k), p += k;
        k = psize((const ptumbler *)(const void *)p), memcpy(t.wid[0].b, p, k), p += k;
        k = psize((const ptumbler *)(const void *)p), memcpy(t.wid[1].b, p, k), p += k;
        k = psize((const ptumbler *)(const void *)p), memcpy(t.home.b, p, k), p += k;
        x += t.dsp[0].b[1] + (INT)(p - packbuf);
    }
    (void)s;
    return x;
}

/* ------------------------------------------------------------------ */
/* Checking V and P against F                                         */

static int failures;

static void same(const char *what, const shape *s, const tumbler *f, const tumbler *other) {
    char b1[TL_BUFSIZE], b2[TL_BUFSIZE];

    if (!tl_tumbler_same(f, other)) {
        fprintf(stderr, "tumbler_bench: %s %s: engine %s, other form %s\n", s->name, what,
                tl_fmt_tumbler(f, b1, sizeof(b1)), tl_fmt_tumbler(other, b2, sizeof(b2)));
        ++failures;
    }
}

static void checkforms(const shape *s, fson *f, vson *v, pson *p, INT n) {
    tumbler r, x;
    vtumbler vr;
    ptumbler pr;
    INT i, j, c;

    for (i = 0; i < n; ++i) {
        for (j = 0; j < 2; ++j) {
            tumbleradd(&f[i].dsp[j], &f[i].wid[j], &r);
            vadd(&v[i].dsp[j], &v[i].wid[j], &vr);
            vtotumbler(&vr, &x);
            same("vadd", s, &r, &x);
            padd(&p[i].dsp[j], &p[i].wid[j], &pr);
            ptotumbler(&pr, &x);
            same("padd", s, &r, &x);
            if (i + 1 < n) {
                c = tumblercmp(&f[i].dsp[j], &f[i + 1].dsp[j]);
                if (vcmp(&v[i].dsp[j], &v[i + 1].dsp[j]) != c ||
                    pcmp(&p[i].dsp[j], &p[i + 1].dsp[j]) != c ||
                    vcmp(&v[i + 1].dsp[j], &v[i].dsp[j]) != -c ||
                    pcmp(&p[i + 1].dsp[j], &p[i].dsp[j]) != -c) {
                    fprintf(stderr, "tumbler_bench: %s: a comparison differs\n", s->name);
                    ++failures;
                }
            }
        }
        if (vpackedsize(&v[i].dsp[0]) != tumblerpackedsize(&f[i].dsp[0]) ||
            psize(&p[i].home) != tumblerpackedsize(&f[i].home)) {
            fprintf(stderr, "tumbler_bench: %s: a packed size differs\n", s->name);
            ++failures;
        }
    }
    tumbleradd(&foffset, &f[0].dsp[0], &r);
    vadd(&voffset, &v[0].dsp[0], &vr);
    vtotumbler(&vr, &x);
    same("vadd offset", s, &r, &x);
    padd(&poffset, &p[0].dsp[0], &pr);
    ptotumbler(&pr, &x);
    same("padd offset", s, &r, &x);
    {
        INT got[7][2] = {{fsetwisp_op(f, n), vsetwisp_op(v, n)}, {fcut_op(f, n), vcut_op(v, n)},
                         {fcut_op(f, n), pcut_op(p, n)},         {fsize_op(f, n), vsize_op(v, n)},
                         {fsize_op(f, n), psize_op(p, n)},       {fpack_op(f, n), vpack_op(v, n)},
                         {fpack_op(f, n), ppack_op(p, n)}};
        static const char *const what[7] = {"setwisp V", "cut V",  "cut P", "size V",
                                            "size P",    "pack V", "pack P"};

        for (i = 0; i < 7; ++i) {
            if (got[i][0] != got[i][1]) {
                fprintf(stderr, "tumbler_bench: %s: %s differs (%lld, %lld)\n", s->name, what[i],
                        (long long)got[i][0], (long long)got[i][1]);
                ++failures;
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Timing                                                             */

static double nowns(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

typedef INT (*fop)(fson *, INT);
typedef INT (*vop)(vson *, INT);
typedef INT (*pop)(pson *, INT);

/* One form's operation over the nodes (each of S sons) in the order
   order[]: the best of RUNS runs of ms milliseconds, in ns per son. */
#define TIMEOP(OP, SONS)                                                                           \
    do {                                                                                           \
        double best = 1e30, t0, t;                                                                 \
        long reps, r;                                                                              \
        int run;                                                                                   \
        INT k;                                                                                     \
        for (run = 0; run < RUNS; ++run) {                                                         \
            reps = 0;                                                                              \
            t0 = nowns();                                                                          \
            do {                                                                                   \
                for (r = 0; r < 16; ++r, ++reps)                                                   \
                    for (k = 0; k < nnodes; ++k)                                                   \
                        sink += OP((SONS) + (size_t)order[k] * (size_t)sons, sons);                \
                t = nowns() - t0;                                                                  \
            }                                                                                      \
            while (t < ms * 1e6);                                                                  \
            t /= (double)reps * (double)nnodes * (double)sons;                                     \
            if (t < best)                                                                          \
                best = t;                                                                          \
        }                                                                                          \
        res = best;                                                                                \
    }                                                                                              \
    while (0)

int main(int argc, char **argv) {
    static const INT sonsizes[] = {10, 40, 180};
    static const char *const opnames[] = {"cmp",     "add", "copy", "size",
                                          "setwisp", "cut", "pack", "unpack"};
    static const fop fops[] = {fcmp_op,     fadd_op, fcopy_op, fsize_op,
                               fsetwisp_op, fcut_op, fpack_op, funpack_op};
    static const vop vops[] = {vcmp_op,     vadd_op, vcopy_op, vsize_op,
                               vsetwisp_op, vcut_op, vpack_op, vunpack_op};
    static const pop pops[] = {pcmp_op,     padd_op, pcopy_op, psize_op,
                               psetwisp_op, pcut_op, ppack_op, punpack_op};
    double ms = 40, res, tf, tv, tp;
    bool quiet = FALSE;
    int a, si, zi, oi, cold;
    INT sons, nnodes, i, j, *order;
    fson *f;
    vson *v;
    pson *p;

    for (a = 1; a < argc; ++a) {
        if (!strcmp(argv[a], "-q"))
            quiet = TRUE;
        else
            ms = atof(argv[a]);
    }
    if (ms <= 0)
        ms = 40;
    printf("# tumbler_bench: F %zu bytes (NPLACES %d, %zu-byte digits), V %zu (VPLACES %d), "
           "P %zu; ns per son, best of %d runs of %.0f ms\n",
           sizeof(tumbler), NPLACES, sizeof(tdigit), sizeof(vtumbler), VPLACES, sizeof(ptumbler),
           RUNS, ms);
    printf("| shape | sons | cache | op | F ns | V ns | P ns | V/F | P/F |\n");
    printf("|---|---|---|---|---|---|---|---|---|\n");
    for (si = 0; si < NSHAPES; ++si) {
        const shape *s = &shapes[si];

        parse(s->knife, 0, &fknife);
        parse(s->offset0, 0, &foffset);
        if (!vfromtumbler(&fknife, &vknife) || !vfromtumbler(&foffset, &voffset) ||
            !pfromtumbler(&fknife, &pknife) || !pfromtumbler(&foffset, &poffset)) {
            fprintf(stderr, "tumbler_bench: a knife does not fit\n");
            return 2;
        }
        for (zi = 0; zi < 3; ++zi) {
            sons = sonsizes[zi];
            for (cold = 0; cold < 2; ++cold) {
                nnodes = cold ? COLDSONS / sons : 1;
                f = xmalloc(sizeof(fson) * (size_t)(nnodes * sons));
                v = xmalloc(sizeof(vson) * (size_t)(nnodes * sons));
                p = xmalloc(sizeof(pson) * (size_t)(nnodes * sons));
                order = xmalloc(sizeof(INT) * (size_t)nnodes);
                for (i = 0; i < nnodes; ++i) {
                    for (j = 0; j < sons; ++j)
                        makeson(s, (int)j, &f[i * sons + j], &v[i * sons + j], &p[i * sons + j]);
                    order[i] = i;
                }
                for (i = nnodes - 1; i > 0; --i) { /* a fixed shuffle */
                    INT k = (INT)(((uint64_t)i * 2654435761u + 12345) % (uint64_t)(i + 1)), x;

                    x = order[i], order[i] = order[k], order[k] = x;
                }
                if (!cold) {
                    checkforms(s, f, v, p, sons);
                    fpack_op(f, 1); /* packbuf holds a son for the unpacks */
                }
                for (oi = 0; oi < 8; ++oi) {
                    if (oi == 7) {
                        fpack_op(f, 1);
                    }
                    TIMEOP(fops[oi], f);
                    tf = res;
                    if (oi == 7) {
                        vpack_op(v, 1);
                    }
                    TIMEOP(vops[oi], v);
                    tv = res;
                    if (oi == 7) {
                        ppack_op(p, 1);
                    }
                    TIMEOP(pops[oi], p);
                    tp = res;
                    if (!quiet || oi >= 4)
                        printf("| %s | %d | %s | %s | %.1f | %.1f | %.1f | %.2f | %.2f |\n",
                               s->name, (int)sons, cold ? "cold" : "hot", opnames[oi], tf, tv, tp,
                               tv / tf, tp / tf);
                    fflush(stdout);
                }
                free(f);
                free(v);
                free(p);
                free(order);
            }
        }
    }
    if (failures) {
        fprintf(stderr, "tumbler_bench: %d results differ from the engine's\n", failures);
        return 1;
    }
    return 0;
}
