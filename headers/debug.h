/*
 * debug.h -- compile-time switches for debugging output and consistency
 * checks, one per functional area of the code.
 *
 *   DEBUG_<AREA>   diagnostic output: tracing, dumps of crums, tumblers and
 *                  disk blocks, state printed before a fatal error.
 *   CHECK_<AREA>   expensive consistency checks (whole-tree walks, tumbler
 *                  kinds, round-trip invariants).  A failure is an internal
 *                  error: it is reported with a message and gerror()
 *                  (asserttumbler() for tumblers, headers/common.h).
 *
 * Each switch is 0 or 1; any not defined on the command line takes the value
 * of DEBUG_ALL or CHECK_ALL (default 0, as in the Makefile's default build;
 * the tests turn everything on -- see its DEBUG and CHECK variables).  Use
 * them as
 *
 *     #if DEBUG_DISK
 *         dumphexstuff(loafp);
 *     #endif
 *
 * never with #ifdef: the build uses -Wundef, so a misspelt switch is a
 * warning instead of silently false.
 *
 * Areas:
 *   TUMBLER  tumbler arithmetic and kinds (docs/tumblers.md section 7): the
 *            round trip of tumblersub(), one-story tumblerintdiff(), new
 *            addresses (granf2.c), insertpm()'s and makegappm()'s
 *            arguments
 *   ALLOC    memory allocator and the grim reaper (alloc.c, credel.c, ...)
 *   DISK     enf.enf block I/O and loaf packing (disk.c, corediskin.c,
 *            corediskout.c, multiloaf.c, diskalloc.c)
 *   ENF      the generic enfilade core: cutting, splitting, insertion,
 *            recombination, retrieval (genf.c, ndcuts.c, split.c, ...);
 *            asserttreeisok(), which also checks every crum's points and
 *            widths for their dimension's kinds
 *   GRANF    the granfilade (granf1.c, granf2.c)
 *   SPANF    the spanfilade (spanf1.c, spanf2.c)
 *   LINKS    links, sporgls and correspondence (orglinks.c, sporgl.c,
 *            correspond.c)
 *   BERT     document open/close bookkeeping (bert.c)
 *   FEBE     request handling and the front-end protocol (fns.c, do1.c,
 *            do2.c, get*.c, put*.c, be.c, bed.c, socketbe.c)
 *
 * Cheap local invariants use plain assert() (controlled by NDEBUG as usual).
 * Never use assert() or a CHECK_ switch to validate client input or enf.enf
 * contents: those checks must stay in every build.
 *
 * The functions that print or check things (dump(), dumptumbler(),
 * asserttreeisok(), ...) are always compiled; only their call sites are
 * conditional, so they cannot silently stop compiling.
 */
#ifndef XU_DEBUG_H
#define XU_DEBUG_H

#ifndef DEBUG_ALL
#define DEBUG_ALL 0
#endif
#ifndef CHECK_ALL
#define CHECK_ALL 0
#endif

#ifndef DEBUG_TUMBLER
#define DEBUG_TUMBLER DEBUG_ALL
#endif
#ifndef DEBUG_ALLOC
#define DEBUG_ALLOC DEBUG_ALL
#endif
#ifndef DEBUG_DISK
#define DEBUG_DISK DEBUG_ALL
#endif
#ifndef DEBUG_ENF
#define DEBUG_ENF DEBUG_ALL
#endif
#ifndef DEBUG_GRANF
#define DEBUG_GRANF DEBUG_ALL
#endif
#ifndef DEBUG_SPANF
#define DEBUG_SPANF DEBUG_ALL
#endif
#ifndef DEBUG_LINKS
#define DEBUG_LINKS DEBUG_ALL
#endif
#ifndef DEBUG_BERT
#define DEBUG_BERT DEBUG_ALL
#endif
#ifndef DEBUG_FEBE
#define DEBUG_FEBE DEBUG_ALL
#endif

#ifndef CHECK_TUMBLER
#define CHECK_TUMBLER CHECK_ALL
#endif
#ifndef CHECK_ALLOC
#define CHECK_ALLOC CHECK_ALL
#endif
#ifndef CHECK_DISK
#define CHECK_DISK CHECK_ALL
#endif
#ifndef CHECK_ENF
#define CHECK_ENF CHECK_ALL
#endif
#ifndef CHECK_GRANF
#define CHECK_GRANF CHECK_ALL
#endif
#ifndef CHECK_SPANF
#define CHECK_SPANF CHECK_ALL
#endif
#ifndef CHECK_LINKS
#define CHECK_LINKS CHECK_ALL
#endif
#ifndef CHECK_BERT
#define CHECK_BERT CHECK_ALL
#endif
#ifndef CHECK_FEBE
#define CHECK_FEBE CHECK_ALL
#endif

#endif /* XU_DEBUG_H */
