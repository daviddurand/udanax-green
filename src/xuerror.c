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
#include "engine.h"
#include "settings.h"
#include "coredisk.h"
#include <time.h>

static const char *const statusnames[] = {
    [XU_OK] = "ok",
    [XU_EINPUT] = "bad input",
    [XU_EOVERFLOW] = "tumbler overflow",
    [XU_ELIMIT] = "limit exceeded",
    [XU_ENOTFOUND] = "not found",
    [XU_EDENIED] = "not permitted",
    [XU_EUNKNOWN] = "unknown request",
    [XU_EINTERNAL] = "internal error",
};

const char *xu_statusname(xu_status code) {
    if ((unsigned)code < sizeof(statusnames) / sizeof(statusnames[0]) && statusnames[code])
        return statusnames[code];
    return "unknown error";
}

const char *xu_failmessage(void) {
    return xu.request.failmessage;
}

/*
 * Restarts (docs/protocol.md section 3).  An internal error -- gerror(),
 * xu_fail() outside a read phase -- in a request that dorequest() runs, in
 * a front end that allows restarts (backend, backenddaemon), jumps back to
 * dorequest(), which restarts the engine (enginerestart(), entexit.c: its
 * memory discarded, the store read again and the log replayed) and answers
 * the request, unless more than restart.max restarts have come within
 * restart.window seconds: then, as anywhere else, it aborts.
 */
/* Not engine state (headers/engine.h): the restarts outlive them. */
static bool restartsallowed;
static int64_t restarttimes[RESTARTMAXMAX]; /* the last restart.max restarts, a ring */
static int restartnext, nrestarts;

void xu_allowrestarts(void) {
    restartsallowed = TRUE;
}

_Noreturn void xu_internalerror(const char *message) {
    jmp_buf *j = xu.request.restartjmp;
    size_t n;

    if (j) {
        xu.request.restartjmp = NULL; /* an error in the restart itself aborts */
        snprintf(xu.request.internalmessage, sizeof(xu.request.internalmessage), "%s", message);
        n = strlen(xu.request.internalmessage);
        if (n > 0 && xu.request.internalmessage[n - 1] == '\n')
            xu.request.internalmessage[n - 1] = '\0';
        longjmp(*j, 1);
    }
    abort();
}

/* Whether one more restart is within restart.max per restart.window (and
   if so, count it). */
static bool restartpermitted(void) {
    struct timespec ts;
    int64_t now;

    if (restartmax <= 0)
        return FALSE;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return FALSE;
    now = (int64_t)ts.tv_sec;
    if (nrestarts >= restartmax && now - restarttimes[restartnext] < restartwindow)
        return FALSE;
    restarttimes[restartnext] = now;
    restartnext = (restartnext + 1) % restartmax;
    if (nrestarts < restartmax)
        ++nrestarts;
    return TRUE;
}

/* test.internal_error: the request it names is armed (dorequest()), and
   has its internal error where test.internal_error_at says. */

_Noreturn static void inject(void) {
    xu.request.injectarmed = FALSE;
    gerror("test.internal_error: an injected internal error\n");
}

void xu_testchange(void) {
    if (xu.request.injectarmed && testinternalerrorat >= 0 &&
        xu.request.injectchanges++ == testinternalerrorat)
        inject();
}

void xu_testcheckpointwrite(void) {
    if (xu.request.injectarmed && testinternalerrorat == -3)
        inject();
}

_Noreturn void xu_fail(xu_status code, const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(xu.request.failmessage, sizeof(xu.request.failmessage), fmt, ap);
    va_end(ap);
    if (code == XU_OK)
        code = XU_EINPUT;
    if (xu.request.requestjmp && xu.request.inreadphase) {
        xu.request.failcode = code;
        longjmp(*xu.request.requestjmp, 1);
    }
    fprintf(stderr, "Error (%s%s): %s\n", xu_statusname(code),
            xu.request.requestjmp ? ", while changing state" : "", xu.request.failmessage);
    xu_internalerror(xu.request.failmessage); /* a restart, or abort() */
}

void xu_refuse(xu_status code, const char *fmt, ...) {
    va_list ap;

    if (xu.request.refusal != XU_OK)
        return; /* the first refusal counts */
    va_start(ap, fmt);
    vsnprintf(xu.request.failmessage, sizeof(xu.request.failmessage), fmt, ap);
    va_end(ap);
    xu.request.refusal = code == XU_OK ? XU_EINPUT : code;
}

xu_status xu_refusal(void) {
    return xu.request.refusal;
}

void xu_clearfailure(void) {
    xu.request.failmessage[0] = '\0';
    xu.request.failcode = XU_OK;
    xu.request.refusal = XU_OK;
}

void xu_readphase(void) {
    xu.request.inreadphase = xu.request.requestjmp != NULL && !xu.request.changing;
}

bool xu_changephase(void) {
    xu.request.inreadphase = FALSE;
    xu.request.changing = xu.request.requestjmp != NULL;
    return TRUE;
}

void xu_markrequeststart(void) {
    if (++xu.genf.requeststamp == 0) /* (0 is for crums read from disk) */
        xu.genf.requeststamp = 1;
    xu.request.modificationsatstart = xu.genf.enfmodifications;
    xu.request.modifiedatstart = enfiladesmodified();
}

/* A change goes through ivemodified(), which counts it; the apexes'
   flags are a second witness, for a crum marked modified directly. */
bool xu_requestchanged(void) {
    /* Every change reaches an apex: from a checkpointed state, the count
       and the flags agree (a change that did not reach the granfilade or
       the spanfilade, or a count of something that is not a change, would
       break replay, which logs by the count). */
    assert(xu.request.modifiedatstart ||
           (xu.genf.enfmodifications != xu.request.modificationsatstart) == enfiladesmodified());
    return (xu.genf.enfmodifications != xu.request.modificationsatstart ||
            (!xu.request.modifiedatstart && enfiladesmodified()));
}

void xu_resetrequest(void) {
    xu.request.requestjmp = NULL;
    xu.request.runningtask = NULL;
    xu.disk.diskwritesforbidden = FALSE;
    xu.request.inreadphase = FALSE;
    xu.request.changing = FALSE;
}

xu_status xu_runrequest(void (*fn)(typetask *), typetask *taskptr) {
    jmp_buf here;

    if (setjmp(here)) { /* xu_fail() in the read phase */
        xu_resetrequest();
        return xu.request.failcode;
    }
    xu_markrequeststart();
    xu.request.requestjmp = &here;
    xu.request.runningtask = taskptr;
    xu.disk.diskwritesforbidden = TRUE; /* the checkpoint comes after (dorequest()) */
    xu.request.inreadphase = FALSE;     /* every request starts in the change phase */
    xu.request.changing = FALSE;
    fn(taskptr);
    xu_resetrequest();
    return XU_OK;
}

/* Whether tp is in the account of the request being run (its task's
   account: the connection's in the daemon, the replayed record's in replay,
   reqlog.c).  Only a request asks (checkforopen(), docreatenewversion()). */
bool isthisusersdocument(tumbler *tp) {
    if (!xu.request.runningtask)
        gerror("isthisusersdocument() outside a request\n");
    return (tumbleraccounteq(tp, &xu.request.runningtask->account));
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
typedef struct replystate typereply;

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

static void runone(typetask *taskptr) {
    typerequest request;
    xu_status code;

    xu.request.running.request = -1;
    xu.request.running.reply.bytes = NULL;
    xu.request.running.collecting = xu.request.running.committing = xu.request.running.replied =
        FALSE;
    xu_clearfailure();
    xu_markrequeststart(); /* (changes are counted from here: xu_requestchanged()) */
    if (!getrequest(taskptr, &request)) {
        code = xu_refusal() != XU_OK ? xu_refusal() : XU_EINPUT;
        fprintf(stderr, "request rejected (%s): %s\n", xu_statusname(code), xu_failmessage());
        replyfailed(taskptr, &xu.request.running.reply, code);
        xu.request.running.replied = TRUE;
        uploaddone(taskptr); /* a body it sent is dropped */
        return;
    }
    xu.request.running.request = request;
    ++xu.request.requestcount;
    xu.request.injectarmed =
        testinternalerror == -1 || testinternalerror == xu.request.requestcount;
    xu.request.injectchanges = 0;
    statsrequeststart();
    reqlogbegin(taskptr);
    replybegin(taskptr, &xu.request.running.reply);
    xu.request.running.collecting = TRUE;
    code = xu_runrequest(requestfns[request], taskptr);
    replyend(taskptr, &xu.request.running.reply);
    xu.request.running.collecting = FALSE;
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
        xu.request.running.seqbefore = reqloglast();
        xu.request.running.ckptbefore = xu.alloc.checkpointsequence;
        xu.request.running.committing = TRUE;
        reqlogcommit(taskptr); /* durable: logged, or checkpointed */
    }
    statscheckpointed();
    if (xu.request.injectarmed && testinternalerrorat == -1)
        inject();
    if (code == XU_OK)
        replysend(taskptr, &xu.request.running.reply);
    else
        replyfailed(taskptr, &xu.request.running.reply, code);
    xu.request.running.replied = TRUE;
    if (xu.request.injectarmed && testinternalerrorat == -2)
        inject();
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
}

/*
 * After an internal error in the request (xu_internalerror()): restart the
 * engine (enginerestart()) and answer the request, unless it has been
 * answered.  The store then holds what the requests answered before had
 * changed -- the round's records, not yet synced (group commit), are
 * replayed with the rest -- and this request's change only if it reached
 * the store before the error: if its record was appended, or its
 * checkpoint's slot written (it was being made durable), the reopened
 * store holds it, and the client gets the handler's reply; otherwise the
 * failure reply, code 7, and the connection's opens (bert) are dropped,
 * since the request may have been changing them.  The session goes on.
 */
static typerequest restartrequest(typetask *taskptr) {
    uint64_t slotsequence;
    bool durable;

    xu.request.injectarmed = FALSE;
    if (!restartpermitted()) {
        fprintf(stderr,
                "internal error: more than restart.max (%d) restarts within restart.window "
                "(%d s): stopping\n",
                restartmax, restartwindow);
        abort();
    }
    fprintf(stderr, "internal error in request %" XU_PRId ": restarting the engine\n",
            (INT)xu.request.running.request);
    if (xu.request.running.collecting && !taskptr->interactive) {
        (void)fclose(taskptr->outp); /* (the reply is dropped below, or sent) */
        taskptr->outp = xu.request.running.reply.client;
    }
    xu.request.running.collecting = FALSE;
    taskptr->npinned = 0; /* (the crums go with the engine) */
    uploaddone(taskptr);
    slotsequence = enginerestart();
    ++xustats.restarts;
    durable = xu.request.running.committing && (reqloglast() > xu.request.running.seqbefore ||
                                                slotsequence > xu.request.running.ckptbefore);
    if (!xu.request.running.replied) {
        if (durable) {
            replysend(taskptr, &xu.request.running.reply);
        }
        else {
            free(xu.request.running.reply.bytes);
            xu.request.running.reply.bytes = NULL;
            dobertexit(taskptr->connection);
            xu_clearfailure();
            snprintf(xu.request.failmessage, sizeof(xu.request.failmessage), "internal error: %s",
                     xu.request.internalmessage);
            replyfailed(taskptr, &xu.request.running.reply, XU_EINTERNAL);
        }
        xu.request.running.replied = TRUE;
    }
    fprintf(stderr, "restarted (%llu restarts): the request %s\n",
            (unsigned long long)xustats.restarts,
            durable ? "was made durable before the error, and is answered" : "failed");
    return xu.request.running.request;
}

/*
 * Read the next request (getrequest()), run it and answer it: exactly one
 * reply per request.  The reply is the handler's when it ran to its end
 * without refusing; the failure reply -- the code and message given to
 * xu_refuse() or xu_fail() -- when getrequest() rejected the request, the
 * handler refused it (xu_refuse(): malformed arguments) or xu_fail() was
 * called in its read phase.  An internal error -- xu_fail() in the change
 * phase, gerror() -- restarts the engine in a front end that allows it
 * (restartrequest()), and aborts otherwise, as a failed assert() always
 * does.  A request that changed anything is made durable before its reply
 * is sent -- appended to the request log and synced, or checkpointed
 * (reqlogcommit(); docs/storage.md 2.10, 2.13) -- so that a reply means
 * the change is durable; then the orgls it pinned are released and the
 * reaper frees crum memory down to memory.crum_budget (only freeing: it
 * leaves modified crums alone), with a checkpoint if modified crums keep it
 * over the budget (reqlogmemory()).  Nothing is written to enf.enf while
 * the request runs.  Every failure is also logged to stderr.  Returns the
 * request number, or -1 if the request was rejected.  The caller flushes
 * the client stream (sendresultoutput()).
 */
typerequest dorequest(typetask *taskptr) {
    jmp_buf here;

    if (setjmp(here)) {
        xu.request.restartjmp = NULL;
        return restartrequest(taskptr);
    }
    xu.request.restartjmp = restartsallowed ? &here : NULL;
    runone(taskptr);
    xu.request.restartjmp = NULL;
    xu.request.injectarmed = FALSE;
    return xu.request.running.request;
}
