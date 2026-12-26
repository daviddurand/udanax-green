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
 *   ckpt_us    microseconds of its checkpoint (0 if it changed nothing)
 *   reap_us    microseconds of the reap after it (reaptobudget())
 *   reads      blocks read from enf.enf (cache misses: nolread)
 *   writes     blocks written to enf.enf (nolwrote)
 *   syncs      syncs of enf.enf (made or, with disk.unsafe_nosync, skipped)
 *   visits     nodes the reaper's clock looked at (candidates)
 *   reaps      nodes (or orgls) the reaper freed
 *   crum_peak  the most bytes of crums in memory during the request
 *   crum_after bytes of crums in memory at its end
 * At exit, a comment line "# summary" with the totals, the longest reap
 * and request, peak crum memory, the process's peak RSS and its CPU time,
 * and a line "# trees" with the shape of the trees in memory then: the
 * heights of the granfilade, the spanfilade and the tallest POOM, and for
 * each enfilade the nodes whose sons are in memory and their sons, apart
 * for nodes of height 1 (leaves: their sons are bottom crums) and above.
 */
/* ru_maxrss (getrusage()) is a Darwin extension there, hidden by the
   Makefile's _XOPEN_SOURCE unless _DARWIN_C_SOURCE is set. */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#endif
#include <errno.h>
#include <sys/resource.h>
#include <time.h>
#include "xanadu.h"
#include "settings.h"
#include "alloc.h"
#include "stats.h"

xustatcounters xustats;

static FILE *statsfp;
static bool statsfailed; /* could not open stats.file: do not retry */

/* This request's start and phase boundaries, and its counters at the start. */
static uint64_t t0, tran, tckpt;
static INT reads0, writes0;
static xustatcounters c0;

/* Session totals. */
static uint64_t nrequests, totrun, totckpt, totreap, maxreap, maxrequest;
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

    if ((ptr = allcrums)) {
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
        while (ptr != allcrums);
    }
    fprintf(statsfp, "# trees gran_height=%d span_height=%d poom_height_max=%" XU_PRId,
            granf ? ((typecuc *)granf)->height : 0, spanf ? ((typecuc *)spanf)->height : 0,
            poomheight);
    for (e = GRAN; e <= SPAN; ++e)
        for (up = 0; up < 2; ++up)
            fprintf(statsfp, " %s_%s_nodes=%lld %s_%s_sons=%lld", names[e], up ? "upper" : "leaf",
                    nodes[e][up], names[e], up ? "upper" : "leaf", sons[e][up]);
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
    fprintf(statsfp,
            "# summary requests=%llu run_us=%llu ckpt_us=%llu reap_us=%llu"
            " max_reap_us=%llu max_request_us=%llu reads=%lld writes=%lld syncs=%llu"
            " visits=%llu reaps=%llu crum_peak=%zu max_rss=%lld user_s=%.3f sys_s=%.3f\n",
            (unsigned long long)nrequests, (unsigned long long)totrun, (unsigned long long)totckpt,
            (unsigned long long)totreap, (unsigned long long)maxreap,
            (unsigned long long)maxrequest, (long long)nolread, (long long)nolwrote,
            (unsigned long long)xustats.syncs, (unsigned long long)xustats.reapvisits,
            (unsigned long long)xustats.reaps, maxcrum, rss, tvsec(ru.ru_utime),
            tvsec(ru.ru_stime));
    statstrees();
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
    fprintf(statsfp, "seq\treq\trun_us\tckpt_us\treap_us\treads\twrites\tsyncs\tvisits\treaps"
                     "\tcrum_peak\tcrum_after\n");
    atexit(statssummary);
    return TRUE;
}

void statsrequeststart(void) {
    if (!statsenabled())
        return;
    crummemoryresetpeak();
    reads0 = nolread;
    writes0 = nolwrote;
    c0 = xustats;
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

    if (!statsfp)
        return;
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
    fprintf(statsfp, "%llu\t%lld\t%llu\t%llu\t%llu\t%lld\t%lld\t%llu\t%llu\t%llu\t%zu\t%zu\n",
            (unsigned long long)nrequests, (long long)request, (unsigned long long)(tran - t0),
            (unsigned long long)(tckpt - tran), (unsigned long long)reap,
            (long long)(nolread - reads0), (long long)(nolwrote - writes0),
            (unsigned long long)(xustats.syncs - c0.syncs),
            (unsigned long long)(xustats.reapvisits - c0.reapvisits),
            (unsigned long long)(xustats.reaps - c0.reaps), peak, crummemoryinuse());
}
