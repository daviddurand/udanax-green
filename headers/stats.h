/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/*
 * stats.h -- per-request counters for benchmarks (src/stats.c; TODO 33,
 * docs/storage.md section 2.11).
 *
 * The counters are always compiled and always counted (a few increments).
 * With the setting stats.file, dorequest() writes one line per request --
 * the time it ran, the time of its checkpoint and of the reap after it, the
 * block reads, writes and syncs, the reaper's work and crum memory -- and a
 * summary when the program exits.  Without it the only cost is a test per
 * request.
 */
#ifndef XU_STATS_H
#define XU_STATS_H

#include <stdint.h>
#include "xanadu.h"

/* The work of the edits, counted to compare cutting with editing by
   descent (TODO 67): xustats.work[], summed per request type in the stats
   file ("# work").  The W_M* counters are a model of editing by descent,
   run before each edit's cuts in the measurement build (XU_MEASURE,
   measureedit(), ndcuts.c); W_T* count tumbler operations there. */
enum {
    W_WHERE,    /* whereoncrum() calls */
    W_CUTSPLIT, /* upper crums split by a cut (cutcrumnd()) */
    W_SLICE,    /* bottom crums sliced by a cut (slicecbcpm()) */
    W_SPLIT,    /* crums split for size (splitcrum()) */
    W_MERGE,    /* brothers merged (eatbrossubtreend(), eatbrossubtreeseq()) */
    W_NEPHEW,   /* sons taken over from a brother (takenephewnd(), takeovernephewsseq()) */
    W_WISPFIT,  /* setwispnd() calls */
    W_WISPSTEP, /* sons visited by setwispnd() */
    W_SIZEWALK, /* sonsbytes() computed (not kept) */
    W_SIZESTEP, /* sons visited by those */
    W_SHIFT,    /* displacements shifted by an edit's gap or move */
    W_MEDITS,   /* edits modelled */
    W_MNODES,   /* nodes the descent visits (those a knife passes through) */
    W_MSONS,    /* sons it classifies there */
    W_MLOG2,    /* the same with the sons in V order (a binary search per knife) */
    W_MSECT1,   /* sons wholly in the first section past a knife (an insert's shift) */
    W_MSECT2,   /* sons wholly in a later section */
    W_MSLICES,  /* bottom crums a knife passes through */
    W_MOVERLAP, /* nodes where a knife passes through more than one son */
    W_MUNREAD,  /* nodes on the descent whose sons are not in memory (not modelled) */
    W_TCMP,     /* tumblercmp() calls (measurement build) */
    W_TADD,     /* tumbleradd() calls (measurement build) */
    W_TSUB,     /* tumblersub() calls (measurement build) */
    NWORK
};

typedef struct {
    uint64_t syncs;       /* syncfile() calls (diskalloc.c), made or skipped */
    uint64_t reapvisits;  /* nodes the reaper's clock looked at (credel.c) */
    uint64_t reaps;       /* nodes (or orgls) it freed */
    uint64_t checkpoints; /* checkpoints (writecheckpoint(), diskalloc.c) */
    uint64_t logged;      /* records appended to the request log (reqlog.c) */
    uint64_t logsyncs; /* syncs of the request log: one per record, or per round (reqlogsync()) */
    uint64_t restarts; /* in-process restarts after internal errors (dorequest()) */
    uint64_t relationsteps; /* SHOWRELATIONOF2VERSIONS: pieces examined in the sweep and
                               continuations looked up (correspond.c) */
    uint64_t work[NWORK];   /* the work of the edits (above) */
} xustatcounters;

extern xustatcounters xustats;

/* Called by dorequest() (xuerror.c): at the start of a request, after it
   ran, once it is durable (logged or checkpointed), and at the end (after
   the reap, and a checkpoint for memory if there is one). */
void statsrequeststart(void);
void statsranrequest(void);
void statscheckpointed(void);
void statsrequestend(INT request);

/* The measurement build (XU_MEASURE): an operation of tumble.c on a and b
   (op 0 compare, 1 add, 2 subtract), and a pause around a model. */
void measuretumblerop(int op, tumbler *a, tumbler *b);
void measurepause(bool on);

/* disk.c: block n (a node or a page of the space map) is being written. */
void statsblockwritten(INT n);

/* credel.c: the most bytes of crums in memory since the last reset. */
size_t crummemorypeak(void);
void crummemoryresetpeak(void);

#endif /* XU_STATS_H */
