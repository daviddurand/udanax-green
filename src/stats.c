/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/*
 * stats.c -- per-request counters written to the file named by the setting
 * stats.file (headers/stats.h; docs/storage.md section 2.11).  Read by
 * tools/bench.py.
 *
 * The file starts with a comment line giving the configuration, then a
 * header line and one tab-separated line per request:
 *   seq        requests so far (1, 2, ...)
 *   req        the request number (headers/requests.h)
 *   run_us     microseconds the request ran (xu_runrequest())
 *   ckpt_us    microseconds of making it durable: its record in the request
 *              log or a checkpoint (0 if it changed nothing)
 *   reap_us    microseconds of the reap after it (reaptobudget())
 *   reads      blocks read from enf.enf (cache misses: nolread)
 *   writes     blocks written to enf.enf (nolwrote)
 *   syncs      syncs of enf.enf and of the request log (made or, with
 *              disk.unsafe_nosync, skipped) and of segment files (made)
 *   visits     nodes the reaper's clock looked at (candidates)
 *   reaps      nodes (or orgls) the reaper freed
 *   crum_peak  the most bytes of crums in memory during the request
 *   crum_after bytes of crums in memory at its end
 *   wblocks    blocks it wrote: nodes and pages of the space map (not the
 *              checkpoint slot)
 *   wruns      runs of consecutive block numbers among them
 *   wspan      the last block it wrote minus the first, plus 1 (0: none)
 *   w4k, w16k  the 4 KB and 16 KB pages of enf.enf they fall in (file-system
 *              pages and flash pages: what a scattered small block costs)
 *   free_ext   stretches of free blocks in enf.enf at its end (below the
 *              high-water mark)
 *   free_blocks  free blocks in them
 *   free_max   the longest
 *   highwater  the blocks of enf.enf
 *   ckpts      checkpoints during it (instead of its log record, or for
 *              memory after it; reqlog.c)
 *   logged     records it appended to the request log (0 or 1)
 * At exit, a comment line "# summary" with the totals (checkpoints,
 * logged requests and the request log's syncs -- one per round of requests
 * in the daemon, group commit -- among them, the checkpoint at exit
 * included), the longest reap
 * and request, peak crum memory, the process's peak RSS and its CPU time,
 * a line "# layout" with histograms (powers of 2: NAME_K counts the sizes
 * from K to 2K-1, in blocks) of the runs each checkpoint wrote (wrun), the
 * gaps between them (wgap: blocks skipped between two runs of a
 * checkpoint), the free stretches after each checkpoint (freeckpt) and at
 * exit (freeend), and a line "# trees" with the shape of the trees in memory then: the
 * heights of the granfilade, the spanfilade and the tallest POOM, and for
 * each enfilade the nodes whose sons are in memory and their sons, apart
 * for nodes of height 1 (leaves: their sons are bottom crums) and above,
 * and a line "# tumblers" with the sizes of the tumblers those crums hold:
 * TREE.LEVEL.FIELD.N=COUNT, the number of dsp0, dsp1, wid0, wid1 (one per
 * dimension) and home (a 2D bottom crum's homedoc) tumblers with N
 * significant digits (nstories(); 0 for the zero tumbler) in the bottom or upper crums of the
 * granfilade, the POOMs and the spanfilade, and how many of their
 * significant digits need more than 31 bits (TODO 71); a line "# nodebytes"
 * with the bytes of the nodes in memory as they are packed, by tree, son
 * and field, and the nodes by how full they are (statsnodebytes(); TODO
 * 70); then a line
 * "# work req=R requests=N ..." for each request type that ran, the work
 * of its requests in all (xustats.work[], headers/stats.h: what the edits'
 * cuts and balancing did, and in the measurement build a model of editing
 * by descent and the tumbler operations; TODO 67), and in the measurement
 * build "# tumblerops" and a line "# tumblerop" per operation and call
 * site (statsops(); tools/editwork.py summarizes them).
 */
/* ru_maxrss (getrusage()) is a Darwin extension there, hidden by the
   Makefile's _XOPEN_SOURCE unless _DARWIN_C_SOURCE is set. */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#endif
#include <assert.h>
#include <errno.h>
#include <sys/resource.h>
#include <time.h>
#include "xanadu.h"
#include "settings.h"
#include "alloc.h"
#include "crum.h"
#include "coredisk.h"
#include "stats.h"
#include "diskformat.h"
#include "engine.h"

xustatcounters xustats;

static FILE *statsfp;
static bool statsfailed; /* could not open stats.file: do not retry */

/* This request's start and phase boundaries, and its counters at the start. */
static uint64_t t0, tran, tckpt;
static INT reads0, writes0;
static xustatcounters c0;

/* The blocks written during this request (statsblockwritten()). */
static INT *written;
static size_t nwritten, writtensize;

/* Layout histograms (see the comment at the top): bucket k counts the sizes
   from 2^k to 2^(k+1)-1. */
enum { NBUCKETS = 32 };
typedef struct {
    uint64_t bucket[NBUCKETS];
} sizehistogram;
static sizehistogram hwrun, hwgap, hfreeckpt, hfreeend;

static void histadd(sizehistogram *h, INT size) {
    int k = 0;

    assert(size > 0);
    while (k < NBUCKETS - 1 && (size >> (k + 1)) > 0)
        ++k;
    ++h->bucket[k];
}

static void histprint(const char *name, const sizehistogram *h) {
    int k;

    for (k = 0; k < NBUCKETS; ++k)
        if (h->bucket[k])
            fprintf(statsfp, " %s_%lld=%llu", name, 1LL << k, (unsigned long long)h->bucket[k]);
}

/* The free stretches of enf.enf (diskfreeextents()). */
typedef struct {
    INT count, blocks, longest;
    sizehistogram *h;
} freeextents;

static void addfreeextent(INT length, void *arg) {
    freeextents *f = arg;

    ++f->count;
    f->blocks += length;
    if (length > f->longest)
        f->longest = length;
    if (f->h)
        histadd(f->h, length);
}

void statsblockwritten(INT n) {
    if (!statsfp)
        return;
    if (nwritten == writtensize) {
        size_t size = writtensize ? 2 * writtensize : 256;
        INT *p = realloc(written, size * sizeof(*p));

        if (!p)
            gerror("stats: out of memory\n");
        written = p;
        writtensize = size;
    }
    written[nwritten++] = n;
}

static int cmpint(const void *a, const void *b) {
    INT x = *(const INT *)a, y = *(const INT *)b;

    return x < y ? -1 : x > y;
}

/* The pages of pagesize bytes the blocks written touch (after
   writtenruns() has sorted them). */
static INT writtenpages(INT pagesize) {
    size_t i;
    INT n = 0;
    long long page, last = -1;

    for (i = 0; i < nwritten; ++i) {
        page = (long long)written[i] * XU_BLOCKSIZE / pagesize;
        if (page != last)
            ++n;
        last = page;
    }
    return n;
}

/* Sort the blocks this request wrote; count their runs and record the runs
   and the gaps between them.  *span: the last minus the first, plus 1. */
static INT writtenruns(INT *span) {
    size_t i, start;
    INT runs = 0;

    *span = 0;
    if (nwritten == 0)
        return 0;
    qsort(written, nwritten, sizeof(*written), cmpint);
    *span = written[nwritten - 1] - written[0] + 1;
    for (start = 0, i = 1; i <= nwritten; ++i) {
        if (i < nwritten && written[i] <= written[i - 1] + 1)
            continue; /* (a block written twice would repeat) */
        ++runs;
        histadd(&hwrun, written[i - 1] - written[start] + 1);
        if (i < nwritten)
            histadd(&hwgap, written[i] - written[i - 1] - 1);
        start = i;
    }
    return runs;
}

/* Session totals. */
static uint64_t nrequests, totrun, totckpt, totreap, maxreap, maxrequest;

/* The work of the edits (xustats.work[], stats.h), summed per request
   type: "# work" lines at exit. */
static const char *const worknames[NWORK] = {
    "where",    "cutsplit", "slice",    "split", "merge", "nephew", "wispfit",
    "wispstep", "sizewalk", "sizestep", "shift", "t_cmp", "t_add",  "t_sub"};
static uint64_t workbyrequest[NREQUESTS][NWORK], requestsbytype[NREQUESTS];

/* The tumbler operations of the measurement build (XU_MEASURE): for each
   operation and call site -- the return addresses into the caller and
   the caller's caller -- the calls, and histograms of the digits the
   operation handles and of those of them that are the same in both
   operands ("shared": a prefix common to both, which an operation on
   the differences alone would not touch).  Statistics, not engine state. */
#define OPSITES 8192
typedef struct {
    int op; /* 0 compare, 1 add, 2 subtract; -1: unused */
    uintptr_t ra0, ra1;
    uint64_t calls;
    uint64_t digits[NPLACES + 1], shared[NPLACES + 1];
} opsite;
static opsite *opsites;
static uint64_t opsitesfull; /* calls not recorded: the table was full */

/* measuretumblerop(op, a, b) -- record an operation on a and b, called at
   the start of tumblercmp(), tumbleradd() and tumblersub() in the
   measurement build.  The call site is found through the frame pointers
   (the build keeps them): this function's frame, then the operation's,
   then its caller's.  Its own work is not counted. */
void measuretumblerop(int op, tumbler *a, tumbler *b) {
    void **fp = __builtin_frame_address(0), **opfp, **callerfp;
    uintptr_t ra0, ra1;
    size_t h, i;
    INT digits, shared, temp;
    opsite *s = NULL;

    ++xustats.work[W_TCMP + op];
    if (!opsites && !(opsites = calloc(OPSITES, sizeof(*opsites))))
        return;
    opfp = fp ? (void **)fp[0] : NULL;
    callerfp = opfp ? (void **)opfp[0] : NULL;
    ra0 = opfp ? (uintptr_t)opfp[1] : 0;
    ra1 = callerfp ? (uintptr_t)callerfp[1] : 0;
    /* the digits handled and those shared: for a compare or a
       subtraction, the significant digits of the longer operand, and the
       leading ones that agree (only at the same level and sign); for an
       addition, the digits of the answer, of which a's above d's level are
       a's, copied unchanged */
    shared = 0;
    if (op == 1) {
        if (iszerotumbler(a) || iszerotumbler(b))
            digits = iszerotumbler(a) ? b->ndigits : a->ndigits;
        else if (a->exp < b->exp)
            digits = b->ndigits;
        else {
            temp = a->exp - b->exp;
            digits = temp + b->ndigits;
            shared = temp;
        }
    }
    else {
        digits = a->ndigits > b->ndigits ? a->ndigits : b->ndigits;
        if (a->exp == b->exp && a->sign == b->sign)
            for (; shared < a->ndigits && shared < b->ndigits &&
                   tumblerdigit(a, shared) == tumblerdigit(b, shared);
                 ++shared)
                ;
    }
    if (digits > NPLACES)
        digits = NPLACES;
    if (shared > digits)
        shared = digits;
    h = (size_t)((ra0 * 31u + ra1) * 7u + (uintptr_t)op) % OPSITES;
    for (i = 0; i < OPSITES; ++i, h = (h + 1) % OPSITES) {
        s = &opsites[h];
        if (s->calls == 0) {
            s->op = op;
            s->ra0 = ra0;
            s->ra1 = ra1;
            break;
        }
        if (s->op == op && s->ra0 == ra0 && s->ra1 == ra1)
            break;
    }
    if (i == OPSITES || !s) {
        ++opsitesfull;
        return;
    }
    ++s->calls;
    ++s->digits[digits];
    ++s->shared[shared];
}

static void statsops(void) {
    static const char *const opnames[] = {"cmp", "add", "sub"};
    size_t i;
    INT k;

    if (!opsites)
        return;
    /* the anchor's address now, to relate the return addresses to the
       binary (tools/editwork.py, with nm and atos) */
    fprintf(statsfp, "# tumblerops anchor=0x%llx full=%llu\n",
            (unsigned long long)(uintptr_t)&statsrequestend, (unsigned long long)opsitesfull);
    for (i = 0; i < OPSITES; ++i) {
        opsite *s = &opsites[i];

        if (!s->calls)
            continue;
        fprintf(
            statsfp, "# tumblerop op=%s ra0=0x%llx ra1=0x%llx calls=%llu digits=", opnames[s->op],
            (unsigned long long)s->ra0, (unsigned long long)s->ra1, (unsigned long long)s->calls);
        for (k = 0; k <= NPLACES; ++k)
            fprintf(statsfp, "%s%llu", k ? "," : "", (unsigned long long)s->digits[k]);
        fprintf(statsfp, " shared=");
        for (k = 0; k <= NPLACES; ++k)
            fprintf(statsfp, "%s%llu", k ? "," : "", (unsigned long long)s->shared[k]);
        fprintf(statsfp, "\n");
    }
}

static void statswork(void) {
    INT r, w;

    for (r = 0; r < NREQUESTS; ++r) {
        if (!requestsbytype[r])
            continue;
        fprintf(statsfp, "# work req=%lld requests=%llu", (long long)r,
                (unsigned long long)requestsbytype[r]);
        for (w = 0; w < NWORK; ++w)
            fprintf(statsfp, " %s=%llu", worknames[w], (unsigned long long)workbyrequest[r][w]);
        fprintf(statsfp, "\n");
    }
}
static size_t maxcrum;

static uint64_t nowus(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static double tvsec(struct timeval tv) {
    return (double)tv.tv_sec + (double)tv.tv_usec / 1e6;
}

/* The shape of the trees in memory (see the comment at the top). */
static void statstrees(void) {
    static const char *const names[] = {"", "gran", "poom", "span"};
    long long nodes[4][2] = {{0}}, sons[4][2] = {{0}};
    INT poomheight = 0;
    typecorecrum *ptr;
    int e, up;

    if ((ptr = xu.crum.allcrums)) {
        do {
            if (ptr->height > 0 && ((typecuc *)ptr)->leftson && ptr->cenftype >= GRAN &&
                ptr->cenftype <= SPAN) {
                up = ptr->height > 1;
                ++nodes[ptr->cenftype][up];
                sons[ptr->cenftype][up] += ((typecuc *)ptr)->numberofsons;
            }
            if (ptr->isapex && ptr->cenftype == POOM && ptr->height > poomheight)
                poomheight = ptr->height;
            ptr = ptr->nextcrum;
        }
        while (ptr != xu.crum.allcrums);
    }
    fprintf(statsfp, "# trees gran_height=%d span_height=%d poom_height_max=%" XU_PRId,
            xu.enf.granf ? ((typecuc *)xu.enf.granf)->height : 0,
            xu.enf.spanf ? ((typecuc *)xu.enf.spanf)->height : 0, poomheight);
    for (e = GRAN; e <= SPAN; ++e)
        for (up = 0; up < 2; ++up)
            fprintf(statsfp, " %s_%s_nodes=%lld %s_%s_sons=%lld", names[e], up ? "upper" : "leaf",
                    nodes[e][up], names[e], up ? "upper" : "leaf", sons[e][up]);
    fprintf(statsfp, "\n");
}

/* The significant digits (nstories()) of the tumblers the crums in memory
   hold (see the comment at the top; TODO 71): one count per tree, bottom
   or upper crum, field (dsp, wid, the homedoc of a 2D bottom crum),
   dimension and number of digits, and the digits that need more than 31
   bits. */
static void statstumblers(void) {
    static const char *const names[] = {"", "gran", "poom", "span"};
    static const char *const fields[] = {"dsp0", "dsp1", "wid0", "wid1", "home"};
    long long n[4][2][5][NPLACES + 1];
    long long wide = 0, total = 0;
    typecorecrum *ptr;
    tumbler *t;
    INT d, k;
    int i, e, b, f;

    memset(n, 0, sizeof(n));
    if ((ptr = xu.crum.allcrums)) {
        do {
            e = (int)ptr->cenftype; /* GRAN .. SPAN, checked below */
            if (e >= GRAN && e <= SPAN) {
                b = ptr->height > 0;
                for (f = 0; f < 5; ++f) {
                    if (f < 2)
                        t = f < (INT)dspsize(e) ? &ptr->cdsp.dsas[f] : NULL;
                    else if (f < 4)
                        t = f - 2 < (INT)widsize(e) ? &ptr->cwid.dsas[f - 2] : NULL;
                    else
                        t = !b && is2dcrum(ptr) ? &((type2dcbc *)ptr)->c2dinfo.homedoc : NULL;
                    if (!t)
                        continue;
                    d = iszerotumbler(t) ? 0 : nstories(t); /* 0 (zero) .. NPLACES */
                    ++n[e][b][f][d];
                    for (k = 0; k < d; ++k) {
                        ++total;
                        if (tumblerdigit(t, k) > (tdigit)INT32_MAX)
                            ++wide;
                    }
                }
            }
            ptr = ptr->nextcrum;
        }
        while (ptr != xu.crum.allcrums);
    }
    fprintf(statsfp, "# tumblers places=%d digits=%lld digits_over_31_bits=%lld", NPLACES, total,
            wide);
    for (e = GRAN; e <= SPAN; ++e)
        for (b = 0; b < 2; ++b)
            for (f = 0; f < 5; ++f)
                for (i = 0; i <= NPLACES; ++i)
                    if (n[e][b][f][i])
                        fprintf(statsfp, " %s.%s.%s.%d=%lld", names[e], b ? "upper" : "bottom",
                                fields[f], i, n[e][b][f][i]);
    fprintf(statsfp, "\n");
}

/* The bytes of the nodes in memory as packnode() packs them (see the
   comment at the top; TODO 70): per tree and bottom or upper son, the
   sons, their bytes (packedsonsize()), of which those of each field's
   tumblers, those of zero tumblers and those of a homedoc equal to the
   previous brother's; and the nodes by their sons' bytes, in tenths of
   SONSPAYLOAD (the fan-out's measure, sonsbytes()). */
static void statsnodebytes(void) {
    static const char *const names[] = {"", "gran", "poom", "span"};
    static const char *const fields[] = {"dsp0", "dsp1", "wid0", "wid1", "home"};
    long long sons[4][2], bytes[4][2], field[4][2][5], zero[4][2], homerepeat[4][2];
    long long fill[4][11];
    typecorecrum *ptr, *son, *prev;
    tumbler *t;
    INT nodebytes, tb;
    int e, b, f, k;

    memset(sons, 0, sizeof(sons));
    memset(bytes, 0, sizeof(bytes));
    memset(field, 0, sizeof(field));
    memset(zero, 0, sizeof(zero));
    memset(homerepeat, 0, sizeof(homerepeat));
    memset(fill, 0, sizeof(fill));
    if ((ptr = xu.crum.allcrums)) {
        do {
            e = (int)ptr->cenftype;
            if (ptr->height > 0 && ((typecuc *)ptr)->leftson && e >= GRAN && e <= SPAN) {
                nodebytes = 0;
                prev = NULL;
                for (son = ((typecuc *)ptr)->leftson; son; son = son->rightbro) {
                    b = son->height > 0;
                    ++sons[e][b];
                    bytes[e][b] += packedsonsize(son, TRUE);
                    nodebytes += packedsonsize(son, FALSE);
                    for (f = 0; f < 5; ++f) {
                        if (f < 2)
                            t = f < (INT)dspsize(e) ? &son->cdsp.dsas[f] : NULL;
                        else if (f < 4)
                            t = f - 2 < (INT)widsize(e) ? &son->cwid.dsas[f - 2] : NULL;
                        else
                            t = !b && is2dcrum(son) ? &((type2dcbc *)son)->c2dinfo.homedoc : NULL;
                        if (!t)
                            continue;
                        tb = (INT)tumblerpackedsize(t);
                        field[e][b][f] += tb;
                        if (iszerotumbler(t))
                            zero[e][b] += tb;
                        if (f == 4 && prev && prev->height == 0 &&
                            tumblereq(t, &((type2dcbc *)prev)->c2dinfo.homedoc))
                            homerepeat[e][b] += tb;
                    }
                    prev = son;
                }
                k = (int)(nodebytes * 10 / SONSPAYLOAD);
                ++fill[e][k > 10 ? 10 : k];
            }
            ptr = ptr->nextcrum;
        }
        while (ptr != xu.crum.allcrums);
    }
    fprintf(statsfp, "# nodebytes payload=%d", (int)SONSPAYLOAD);
    for (e = GRAN; e <= SPAN; ++e) {
        for (b = 0; b < 2; ++b) {
            if (!sons[e][b])
                continue;
            fprintf(statsfp, " %s.%s.sons=%lld %s.%s.bytes=%lld", names[e], b ? "upper" : "bottom",
                    sons[e][b], names[e], b ? "upper" : "bottom", bytes[e][b]);
            for (f = 0; f < 5; ++f)
                if (field[e][b][f])
                    fprintf(statsfp, " %s.%s.%s=%lld", names[e], b ? "upper" : "bottom", fields[f],
                            field[e][b][f]);
            fprintf(statsfp, " %s.%s.zero=%lld %s.%s.homerepeat=%lld", names[e],
                    b ? "upper" : "bottom", zero[e][b], names[e], b ? "upper" : "bottom",
                    homerepeat[e][b]);
        }
        for (k = 0; k <= 10; ++k)
            if (fill[e][k])
                fprintf(statsfp, " %s.fill.%d=%lld", names[e], k, fill[e][k]);
    }
    fprintf(statsfp, "\n");
}

static void statssummary(void) {
    struct rusage ru;
    long long rss;

    if (!statsfp)
        return;
    getrusage(RUSAGE_SELF, &ru);
#if defined(__APPLE__)
    rss = (long long)ru.ru_maxrss; /* bytes */
#else
    rss = (long long)ru.ru_maxrss * 1024; /* kilobytes */
#endif
    fprintf(
        statsfp,
        "# summary requests=%llu run_us=%llu ckpt_us=%llu reap_us=%llu"
        " max_reap_us=%llu max_request_us=%llu reads=%lld writes=%lld syncs=%llu"
        " visits=%llu reaps=%llu checkpoints=%llu logged=%llu logsyncs=%llu restarts=%llu crum_peak=%zu"
        " max_rss=%lld"
        " user_s=%.3f sys_s=%.3f\n",
        (unsigned long long)nrequests, (unsigned long long)totrun, (unsigned long long)totckpt,
        (unsigned long long)totreap, (unsigned long long)maxreap, (unsigned long long)maxrequest,
        (long long)xu.disk.nolread, (long long)xu.disk.nolwrote, (unsigned long long)xustats.syncs,
        (unsigned long long)xustats.reapvisits, (unsigned long long)xustats.reaps,
        (unsigned long long)xustats.checkpoints, (unsigned long long)xustats.logged,
        (unsigned long long)xustats.logsyncs, (unsigned long long)xustats.restarts, maxcrum, rss,
        tvsec(ru.ru_utime), tvsec(ru.ru_stime));
    {
        freeextents f = {0, 0, 0, &hfreeend};

        diskfreeextents(addfreeextent, &f);
        fprintf(statsfp, "# layout highwater=%lld free_ext=%lld free_blocks=%lld free_max=%lld",
                (long long)diskhighwater(), (long long)f.count, (long long)f.blocks,
                (long long)f.longest);
        histprint("wrun", &hwrun);
        histprint("wgap", &hwgap);
        histprint("freeckpt", &hfreeckpt);
        histprint("freeend", &hfreeend);
        fprintf(statsfp, "\n");
    }
    statstrees();
    statstumblers();
    statsnodebytes();
    statswork();
    statsops();
    fclose(statsfp);
    statsfp = NULL;
}

/* Open stats.file on the first request (after the settings are read and
   the front end has changed directory and stderr). */
static bool statsenabled(void) {
    if (statsfp)
        return TRUE;
    if (!statsfilename[0] || statsfailed)
        return FALSE;
    if (!(statsfp = fopen(statsfilename, "w"))) {
        statsfailed = TRUE;
        fprintf(stderr, "stats.file: cannot open %s: %s\n", statsfilename, strerror(errno));
        return FALSE;
    }
    fprintf(statsfp,
            "# xanadu stats: blocksize=%d places=%d wordbits=%d crum_budget=%zu"
            " crum_low_water=%d crum_max=%lld unsafe_nosync=%d\n",
            (int)XU_BLOCKSIZE, (int)NPLACES, (int)XU_WORD_BITS, crumbudget, crumlowwater,
            crummaxbytes, (int)unsafenosync);
    fprintf(
        statsfp,
        "seq\treq\trun_us\tckpt_us\treap_us\treads\twrites\tsyncs\tvisits\treaps"
        "\tcrum_peak\tcrum_after\twblocks\twruns\twspan\tw4k\tw16k\tfree_ext\tfree_blocks\tfree_max"
        "\thighwater\tckpts\tlogged\n");
    atexit(statssummary);
    return TRUE;
}

void statsrequeststart(void) {
    if (!statsenabled())
        return;
    crummemoryresetpeak();
    reads0 = xu.disk.nolread;
    writes0 = xu.disk.nolwrote;
    c0 = xustats;
    nwritten = 0;
    t0 = tran = tckpt = nowus();
}

void statsranrequest(void) {
    if (statsfp)
        tran = tckpt = nowus();
}

void statscheckpointed(void) {
    if (statsfp)
        tckpt = nowus();
}

void statsrequestend(INT request) {
    uint64_t t1, reap;
    size_t peak;
    INT runs, span, pages4k, pages16k, blocks = (INT)nwritten;
    freeextents f = {0, 0, 0, NULL};

    if (!statsfp)
        return;
    if (request >= 0 && request < NREQUESTS) {
        INT w;

        ++requestsbytype[request];
        for (w = 0; w < NWORK; ++w)
            workbyrequest[request][w] += xustats.work[w] - c0.work[w];
    }
    t1 = nowus();
    reap = t1 - tckpt;
    peak = crummemorypeak();
    ++nrequests;
    totrun += tran - t0;
    totckpt += tckpt - tran;
    totreap += reap;
    if (reap > maxreap)
        maxreap = reap;
    if (t1 - t0 > maxrequest)
        maxrequest = t1 - t0;
    if (peak > maxcrum)
        maxcrum = peak;
    runs = writtenruns(&span);
    pages4k = writtenpages(4096);
    pages16k = writtenpages(16384);
    nwritten = 0;
    if (runs > 0)
        f.h = &hfreeckpt; /* after a checkpoint */
    diskfreeextents(addfreeextent, &f);
    fprintf(statsfp,
            "%llu\t%lld\t%llu\t%llu\t%llu\t%lld\t%lld\t%llu\t%llu\t%llu\t%zu\t%zu"
            "\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%llu\t%llu\n",
            (unsigned long long)nrequests, (long long)request, (unsigned long long)(tran - t0),
            (unsigned long long)(tckpt - tran), (unsigned long long)reap,
            (long long)(xu.disk.nolread - reads0), (long long)(xu.disk.nolwrote - writes0),
            (unsigned long long)(xustats.syncs - c0.syncs),
            (unsigned long long)(xustats.reapvisits - c0.reapvisits),
            (unsigned long long)(xustats.reaps - c0.reaps), peak, crummemoryinuse(),
            (long long)blocks, (long long)runs, (long long)span, (long long)pages4k,
            (long long)pages16k, (long long)f.count, (long long)f.blocks, (long long)f.longest,
            (long long)diskhighwater(), (unsigned long long)(xustats.checkpoints - c0.checkpoints),
            (unsigned long long)(xustats.logged - c0.logged));
}
