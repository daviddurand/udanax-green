/*
 * xuerror.c -- request-level error propagation (see headers/xuerror.h).
 */
#include <setjmp.h>
#include <stdarg.h>
#include "xanadu.h"
#include "stats.h"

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

/* Run request number 'request' (already read by getrequest()).  A request
   that fails in its read phase still aborts the process for now; later it
   will answer "request failed" (see headers/xuerror.h).
   Then the end of the request (docs/storage.md, TODO 2): if it changed
   anything, a checkpoint -- before the caller sends the reply, so that a
   reply means the change is durable; then the orgls it pinned are released
   and the reaper frees crum memory down to memory.crum_budget (only
   freeing: everything is unmodified now).  Nothing is written to enf.enf
   while the request runs. */
void dorequest(typetask *taskptr, typerequest request) {
    xu_status code;

    statsrequeststart();
    code = xu_runrequest(requestfns[request], taskptr);
    if (code != XU_OK) {
        fprintf(stderr, "Error: request %" XU_PRId " failed (%s): %s\n", (INT)request,
                xu_statusname(code), xu_failmessage());
        abort();
    }
    statsranrequest();
    requestcheckpoint();
    statscheckpointed();
    unpinorgls(taskptr);
    reaptobudget();
    statsrequestend((INT)request);
}
