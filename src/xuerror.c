/*
 * xuerror.c -- request-level error propagation (see headers/xuerror.h).
 */
#include <setjmp.h>
#include <stdarg.h>
#include "xanadu.h"
#include "stats.h"
#include "alloc.h"

/* The request being run by xu_runrequest(), if any.  The backend is single
   threaded and runs one request at a time. */
static jmp_buf *requestjmp; /* NULL: no request */
static bool inreadphase;
static bool changing; /* the request has entered its change phase */
static char failmessage[256];
static xu_status failcode;

static const char *const statusnames[] = {
    [XU_OK] = "ok",
    [XU_EINPUT] = "bad input",
    [XU_EOVERFLOW] = "tumbler overflow",
    [XU_ELIMIT] = "limit exceeded",
};

const char *xu_statusname(xu_status code) {
    if ((unsigned)code < sizeof(statusnames) / sizeof(statusnames[0]) && statusnames[code])
        return statusnames[code];
    return "unknown error";
}

const char *xu_failmessage(void) {
    return failmessage;
}

_Noreturn void xu_fail(xu_status code, const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(failmessage, sizeof(failmessage), fmt, ap);
    va_end(ap);
    if (code == XU_OK)
        code = XU_EINPUT;
    if (requestjmp && inreadphase) {
        failcode = code;
        longjmp(*requestjmp, 1);
    }
    fprintf(stderr, "Error (%s%s): %s\n", xu_statusname(code),
            requestjmp ? ", while changing state" : "", failmessage);
    abort();
}

void xu_readphase(void) {
    inreadphase = requestjmp != NULL && !changing;
}

bool xu_changephase(void) {
    inreadphase = FALSE;
    changing = requestjmp != NULL;
    return TRUE;
}

void xu_resetrequest(void) {
    requestjmp = NULL;
    diskwritesforbidden = FALSE;
    inreadphase = FALSE;
    changing = FALSE;
}

xu_status xu_runrequest(void (*fn)(typetask *), typetask *taskptr) {
    jmp_buf here;

    failmessage[0] = '\0';
    if (setjmp(here)) { /* xu_fail() in the read phase */
        xu_resetrequest();
        return failcode;
    }
    requestjmp = &here;
    diskwritesforbidden = TRUE; /* the checkpoint comes after (dorequest()) */
    inreadphase = FALSE;        /* every request starts in the change phase */
    changing = FALSE;
    fn(taskptr);
    xu_resetrequest();
    return XU_OK;
}

/*
 * A reply goes to the front end only from here, and only once the request
 * is over: a handler writes it (putfe.c) into a buffer, an in-memory stream
 * that stands in for taskptr->outp while it runs, and the buffer is sent
 * when the request has succeeded and its change is durable -- or dropped,
 * and a failure reply sent instead, when it failed.  The FEBE transcript
 * (-l) records what was sent.  xumain (taskptr->interactive) writes to its
 * terminal as it goes: its handlers prompt for their arguments.
 */
typedef struct {
    FILE *client; /* where the reply goes */
    char *bytes;  /* open_memstream()'s buffer */
    size_t len;
} typereply;

static void replybegin(typetask *taskptr, typereply *reply) {
    reply->client = taskptr->outp;
    reply->bytes = NULL;
    reply->len = 0;
    if (taskptr->interactive)
        return;
    if (!(taskptr->outp = open_memstream(&reply->bytes, &reply->len)))
        gerror("no memory for a reply\n");
}

/* Stop collecting the reply; the client stream is taskptr->outp again. */
static void replyend(typetask *taskptr, typereply *reply) {
    if (taskptr->interactive)
        return;
    if (fclose(taskptr->outp) != 0)
        gerror("no memory for a reply\n");
    taskptr->outp = reply->client;
}

static void replysend(typetask *taskptr, typereply *reply) {
    if (taskptr->interactive)
        return;
    fwrite(reply->bytes, 1, reply->len, reply->client);
    if (febelog && febelog != nulllog) {
        fputs("\nbe:\n", febelog);
        fwrite(reply->bytes, 1, reply->len, febelog);
    }
    free(reply->bytes);
    reply->bytes = NULL;
}

/* The failure reply, instead of whatever the handler wrote (after
   replyend(), or with reply->bytes NULL when no handler ran). */
static void replyfailed(typetask *taskptr, typereply *reply) {
    if (taskptr->interactive) {
        putrequestfailed(taskptr);
        return;
    }
    free(reply->bytes);
    replybegin(taskptr, reply);
    putrequestfailed(taskptr);
    replyend(taskptr, reply);
    replysend(taskptr, reply);
}

/* After xu_fail() in a request's read phase: free what the request was
   using when it was jumped out of.  Nothing persistent has changed (that is
   what the read phase means); in memory, crums may be left reserved,
   contexts allocated, a node's slab open.  None of these outlives a request
   otherwise, so all of them go.  Pinned orgls and task memory are released
   for every request (unpinorgls(), tfree()). */
static void readphasecleanup(void) {
    slabclose();
    contextfreeall();
    (void)unreserveall();
    if (enfiladesmodified())
        gerror("a request changed the enfilades in its read phase\n");
}

/*
 * Read the next request (getrequest()), run it and answer it: exactly one
 * reply per request.  The reply is the handler's when it ran to its end
 * (which may be its own failure reply, when a do*() function returned
 * FALSE); the failure reply when getrequest() rejected the request or
 * xu_fail() was called in its read phase.  An xu_fail() in the change
 * phase, gerror() or a failed assert() aborts.  A request that changed
 * anything is checkpointed before its reply is sent (docs/storage.md
 * 2.10), so that a reply means the change is durable; then the orgls it
 * pinned are released and the reaper frees crum memory down to
 * memory.crum_budget (only freeing: everything is unmodified now).  Nothing
 * is written to enf.enf while the request runs.  Returns the request
 * number, or -1 if the request was rejected.  The caller flushes the
 * client stream (sendresultoutput()).
 */
typerequest dorequest(typetask *taskptr) {
    typerequest request;
    typereply reply;
    xu_status code;

    if (!getrequest(taskptr, &request)) {
        reply.bytes = NULL;
        replyfailed(taskptr, &reply);
        return -1;
    }
    statsrequeststart();
    replybegin(taskptr, &reply);
    code = xu_runrequest(requestfns[request], taskptr);
    replyend(taskptr, &reply);
    if (code != XU_OK) {
        fprintf(stderr, "request %" XU_PRId " failed (%s): %s\n", (INT)request, xu_statusname(code),
                xu_failmessage());
        readphasecleanup();
    }
    statsranrequest();
    requestcheckpoint();
    statscheckpointed();
    if (code == XU_OK)
        replysend(taskptr, &reply);
    else
        replyfailed(taskptr, &reply);
    unpinorgls(taskptr);
    reaptobudget();
    /* Nothing a request uses outlives it (readphasecleanup()); a walk over
       every crum in memory, so under CHECK_ALLOC. */
#if CHECK_ALLOC
    testforreservedness("dorequest");
    if (contextsalive())
        gerror("dorequest: a context outlived its request\n");
#endif
    statsrequestend((INT)request);
    return request;
}
