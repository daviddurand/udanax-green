/*
 * xuerror.h -- request-level error propagation.
 *
 * A request has two phases:
 *
 *   read phase    it parses its arguments and checks them, computes
 *                 addresses, looks things up -- nothing persistent has been
 *                 changed yet;
 *   change phase  it changes the enfilades, the disk or other state.
 *
 * xu_fail(code, ...) reports an error that is not an internal bug: bad
 * client input, a tumbler overflow, an exhausted limit.  Like gerror() it
 * never returns.  In the read phase of a request run by xu_runrequest() it
 * jumps back there, which returns the code to the dispatcher; anywhere else
 * (change phase, outside any request) it aborts the process, as gerror()
 * does -- a half-done change must not be left in place.
 *
 * Every request starts in the change phase, so code that has not been
 * converted behaves as before.  A request handler that has been checked
 * calls xu_readphase() at its start (in fns.c, once per request), and the
 * code that makes the first change calls xu_changephase() just before it
 * (it returns TRUE, so it can be part of an && chain).  The phases only go
 * one way: after xu_changephase(), xu_readphase() has no effect until the
 * next request.
 *
 * The dispatcher (dorequest(), xuerror.c) answers a request that failed in
 * its read phase with the failure reply, dropping whatever reply the
 * handler had written, and frees what the request was using when it was
 * jumped out of: the crums it had reserved, its contexts, a node's slab
 * (readphasecleanup()).  A read phase may change nothing else that
 * outlives the request -- no persistent state, no global that is saved and
 * restored around a call -- and may only read in whole nodes from disk
 * (slabopen() checks memory.crum_max for all of a node).
 *
 * xu_refuse(code, ...) answers the request with a failure reply but, unlike
 * xu_fail(), returns: it records the code and the message, and the
 * dispatcher sends the failure reply instead of whatever the handler wrote.
 * A handler uses it when a get*() function finds its arguments malformed
 * (XU_EINPUT) or a do*() function returns FALSE (XU_EFAILED, until TODO 3
 * classifies those failures); getrequest() when it rejects the request.  It
 * stands in for xu_fail() where a jump is not safe: a do*() function may
 * return FALSE after changing something.  The first refusal of a request
 * counts.
 *
 * A failure reply on the wire is "?CODE~MESSAGE" (putrequestfailed(),
 * docs/protocol.md section 1); the codes are the xu_status values.
 *
 * Internal errors (broken invariants, corrupt enf.enf) still use gerror().
 */
#ifndef XU_ERROR_H
#define XU_ERROR_H

#include "common.h" /* bool, typetask; common.h includes this file */

#if defined(__GNUC__) || defined(__clang__)
#define XU_PRINTF(f, a) __attribute__((format(printf, f, a)))
#else
#define XU_PRINTF(f, a)
#endif

/* The codes of failure replies (docs/protocol.md section 3): numbered,
   they are sent to the client. */
typedef enum {
    XU_OK = 0,
    XU_EINPUT = 1,    /* malformed or invalid client request */
    XU_EOVERFLOW = 2, /* a tumbler result needs more than NPLACES digits */
    XU_ELIMIT = 3,    /* some other size or address-space limit */
    XU_ENOTFOUND = 4, /* no such document, version or link (TODO 3) */
    XU_EDENIED = 5,   /* not open, open in the wrong mode, another account's
                         (TODO 3) */
    XU_EUNKNOWN = 6,  /* no such request */
    XU_EFAILED = 7    /* failed, not classified yet (TODO 3) */
} xu_status;

/* Report an error (see above); printf-style message, no newline needed. */
_Noreturn void xu_fail(xu_status code, const char *fmt, ...) XU_PRINTF(2, 3);

/* Answer the request with a failure reply (see above); returns. */
void xu_refuse(xu_status code, const char *fmt, ...) XU_PRINTF(2, 3);

/* Phase markers for request handlers. */
void xu_readphase(void);
bool xu_changephase(void);

/* Run fn(taskptr) as one request: XU_OK, or the code that xu_fail() was
   given in the request's read phase. */
xu_status xu_runrequest(void (*fn)(typetask *), typetask *taskptr);

/* After a non-local exit (e.g. the daemon's longjmp when a front end dies)
   from inside a request: forget the request. */
void xu_resetrequest(void);

/* Forget the failure of the previous request (dorequest(), before it reads
   the next one). */
void xu_clearfailure(void);

/* The code that the current request was refused with (XU_OK if none). */
xu_status xu_refusal(void);

/* The message passed to the last xu_fail() or xu_refuse(), and a name for
   a code. */
const char *xu_failmessage(void);
const char *xu_statusname(xu_status code);

#endif /* XU_ERROR_H */
