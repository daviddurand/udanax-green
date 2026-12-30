/*
 * xuerror.c -- request-level error propagation (see headers/xuerror.h).
 */
#include <assert.h>
#include <setjmp.h>
#include <stdarg.h>
#include "xanadu.h"
#include "stats.h"
#include "alloc.h"
#include "reqlog.h"

/* The request being run by xu_runrequest(), if any.  The backend is single
   threaded and runs one request at a time. */
static jmp_buf *requestjmp; /* NULL: no request */
static bool inreadphase;
static bool changing; /* the request has entered its change phase */
static char failmessage[256];
static xu_status failcode;
static xu_status refusal;             /* xu_refuse()'s code, XU_OK if none */
static typetask *runningtask;         /* the task of the request being run */
static uint64_t modificationsatstart; /* enfmodifications then */
static bool modifiedatstart;          /* enfiladesmodified() then */

static const char *const statusnames[] = {
    [XU_OK] = "ok",
    [XU_EINPUT] = "bad input",
    [XU_EOVERFLOW] = "tumbler overflow",
    [XU_ELIMIT] = "limit exceeded",
    [XU_ENOTFOUND] = "not found",
    [XU_EDENIED] = "not permitted",
    [XU_EUNKNOWN] = "unknown request",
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

void xu_refuse(xu_status code, const char *fmt, ...) {
    va_list ap;

    if (refusal != XU_OK)
        return; /* the first refusal counts */
    va_start(ap, fmt);
    vsnprintf(failmessage, sizeof(failmessage), fmt, ap);
    va_end(ap);
    refusal = code == XU_OK ? XU_EINPUT : code;
}

xu_status xu_refusal(void) {
    return refusal;
}

void xu_clearfailure(void) {
    failmessage[0] = '\0';
    failcode = XU_OK;
    refusal = XU_OK;
}

void xu_readphase(void) {
    inreadphase = requestjmp != NULL && !changing;
}

bool xu_changephase(void) {
    inreadphase = FALSE;
    changing = requestjmp != NULL;
    return TRUE;
}

void xu_markrequeststart(void) {
    if (++requeststamp == 0) /* (0 is for crums read from disk) */
        requeststamp = 1;
    modificationsatstart = enfmodifications;
    modifiedatstart = enfiladesmodified();
}

/* A change goes through ivemodified(), which counts it; the apexes'
   flags are a second witness, for a crum marked modified directly. */
bool xu_requestchanged(void) {
    /* Every change reaches an apex: from a checkpointed state, the count
       and the flags agree (a change that did not reach the granfilade or
       the spanfilade, or a count of something that is not a change, would
       break replay, which logs by the count). */
    assert(modifiedatstart || (enfmodifications != modificationsatstart) == enfiladesmodified());
    return (enfmodifications != modificationsatstart || (!modifiedatstart && enfiladesmodified()));
}

void xu_resetrequest(void) {
    requestjmp = NULL;
    runningtask = NULL;
    diskwritesforbidden = FALSE;
    inreadphase = FALSE;
    changing = FALSE;
}

xu_status xu_runrequest(void (*fn)(typetask *), typetask *taskptr) {
    jmp_buf here;

    if (setjmp(here)) { /* xu_fail() in the read phase */
        xu_resetrequest();
        return failcode;
    }
    xu_markrequeststart();
    requestjmp = &here;
    runningtask = taskptr;
    diskwritesforbidden = TRUE; /* the checkpoint comes after (dorequest()) */
    inreadphase = FALSE;        /* every request starts in the change phase */
    changing = FALSE;
    fn(taskptr);
    xu_resetrequest();
    return XU_OK;
}

/* Whether tp is in the account of the request being run (its task's
   account: the connection's in the daemon, the replayed record's in replay,
   reqlog.c).  Only a request asks (checkforopen(), docreatenewversion()). */
bool isthisusersdocument(tumbler *tp) {
    if (!runningtask)
        gerror("isthisusersdocument() outside a request\n");
    return (tumbleraccounteq(tp, &runningtask->account));
}

/*
 * A reply goes to the front end only from here, and only once the request
 * is over: a handler writes it (putfe.c) into a buffer, an in-memory stream
 * that stands in for taskptr->outp while it runs, and the buffer is sent,
 * framed as "LENGTH:" and the reply, when the request has succeeded and its
 * change is durable -- or dropped, and a failure reply sent instead, when
 * it failed.  The FEBE transcript (-l) records what was sent.  xumain
 * (taskptr->interactive) writes to its terminal as it goes, unframed: its
 * handlers prompt for their arguments.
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
    fprintf(reply->client, "%zu:", reply->len);
    fwrite(reply->bytes, 1, reply->len, reply->client);
    if (febelog && febelog != nulllog) {
        fprintf(febelog, "\nbe:\n%zu:", reply->len);
        fwrite(reply->bytes, 1, reply->len, febelog);
    }
    free(reply->bytes);
    reply->bytes = NULL;
}

/* The failure reply with CODE and the failure message, instead of whatever
   the handler wrote (after replyend(), or with reply->bytes NULL when no
   handler ran). */
static void replyfailed(typetask *taskptr, typereply *reply, xu_status code) {
    const char *message = xu_failmessage()[0] ? xu_failmessage() : xu_statusname(code);

    if (taskptr->interactive) {
        putrequestfailed(taskptr, code, message);
        return;
    }
    free(reply->bytes);
    replybegin(taskptr, reply);
    putrequestfailed(taskptr, code, message);
    replyend(taskptr, reply);
    replysend(taskptr, reply);
}

/* After xu_fail() in a request's read phase: free what the request was
   using when it was jumped out of.  Nothing persistent has changed (that is
   what the read phase means); in memory, crums may be left reserved,
   contexts allocated, a node's slab open; an import's file may be open and
   its bytes in the segment files, where no checkpoint names them.  None of
   these outlives a request otherwise, so all of them go.  Pinned orgls and task memory are released
   for every request (unpinorgls(), tfree()). */
static void readphasecleanup(void) {
    importdone(); /* the file closed, its bytes taken back */
    slabclose();
    contextfreeall();
    (void)unreserveall();
    if (xu_requestchanged())
        gerror("a request changed the enfilades in its read phase\n");
}

/* Run fn as a request without a front end (backend -i): its read phase's
   failure is returned (the message in xu_failmessage()), not answered, and
   what it changed is checkpointed (it is not a FEBE request, so it cannot
   be logged). */
xu_status xu_runlocal(void (*fn)(typetask *), typetask *taskptr) {
    xu_status code;

    xu_clearfailure();
    reqlogbegin(taskptr);
    reqlogforcecheckpoint(); /* (it has no FEBE request to log) */
    code = xu_runrequest(fn, taskptr);
    if (code != XU_OK)
        readphasecleanup();
    else if (xu_requestchanged())
        reqlogcommit(taskptr);
    unpinorgls(taskptr);
    return code;
}

/*
 * Read the next request (getrequest()), run it and answer it: exactly one
 * reply per request.  The reply is the handler's when it ran to its end
 * without refusing; the failure reply -- the code and message given to
 * xu_refuse() or xu_fail() -- when getrequest() rejected the request, the
 * handler refused it (xu_refuse(): malformed arguments) or xu_fail() was
 * called in its read phase.  An
 * xu_fail() in the change phase, gerror() or a failed assert() aborts.  A
 * request that changed anything is made durable before its reply is sent --
 * appended to the request log and synced, or checkpointed (reqlogcommit();
 * docs/storage.md 2.10, 2.13) -- so that a reply means the change is
 * durable; then the orgls it pinned are released and the reaper frees crum
 * memory down to memory.crum_budget (only freeing: it leaves modified crums
 * alone), with a checkpoint if modified crums keep it over the budget
 * (reqlogmemory()).  Nothing is written to enf.enf while the request runs.  Every failure is also
 * logged to stderr.  Returns the request number, or -1 if the request was
 * rejected.  The caller flushes the client stream (sendresultoutput()).
 */
typerequest dorequest(typetask *taskptr) {
    typerequest request;
    typereply reply;
    xu_status code;

    xu_clearfailure();
    xu_markrequeststart(); /* (changes are counted from here: xu_requestchanged()) */
    if (!getrequest(taskptr, &request)) {
        code = xu_refusal() != XU_OK ? xu_refusal() : XU_EINPUT;
        fprintf(stderr, "request rejected (%s): %s\n", xu_statusname(code), xu_failmessage());
        reply.bytes = NULL;
        replyfailed(taskptr, &reply, code);
        uploaddone(taskptr); /* a body it sent is dropped */
        return -1;
    }
    statsrequeststart();
    reqlogbegin(taskptr);
    replybegin(taskptr, &reply);
    code = xu_runrequest(requestfns[request], taskptr);
    replyend(taskptr, &reply);
    if (code != XU_OK)
        readphasecleanup();
    else
        code = xu_refusal();
    if (code != XU_OK)
        fprintf(stderr, "request %" XU_PRId " failed (%s): %s\n", (INT)request, xu_statusname(code),
                xu_failmessage());
    statsranrequest();
    if (xu_requestchanged()) {
        /* A refusal is decided before any change (xu_refuse() is for the
           arguments), so a refused request that changed something would be
           acknowledged as failed and not logged, yet stay in memory. */
        if (code != XU_OK)
            gerror("a refused request changed the enfilades\n");
        reqlogcommit(taskptr); /* durable: logged, or checkpointed */
    }
    statscheckpointed();
    if (code == XU_OK)
        replysend(taskptr, &reply);
    else
        replyfailed(taskptr, &reply, code);
    unpinorgls(taskptr);
    uploaddone(taskptr); /* a body the request did not take is dropped */
    reaptobudget();
    reqlogmemory();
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
