/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

/*#include <signal.h>*/
/*#include <errno.h>*/
#include <assert.h>
#include <time.h>
#include "xanadu.h"
#include "requests.h"
#include "requestinfo.h"
typerequestfn requestfns[NREQUESTS];

/* These two were tentative definitions in common.h (one per source file,
   merged by old "common" linkers); C17 needs exactly one definition. */
INT debug;
long ntaskorcommand;

/* Log streams used by the front ends.  These were defined (as tentative
   definitions) in up to five files each; now defined once, here. */
FILE *logfile;
FILE *nulllog;
FILE *febelog;

/* Open the protocol transcript file given with -l (backend, backenddaemon):
   append mode, unbuffered so that it is complete if the backend dies.
   Exits with a message on failure; called before stderr is redirected. */
FILE *openfebelog(const char *path) {
    FILE *fp;

    if ((fp = fopen(path, "a")) == NULL) {
        perror(path);
        exit(1);
    }
    setbuf(fp, NULL);
    return fp;
}

/* The handler of the request numbers that have none; validrequest()
   refuses them before they run, so this is only a safety net. */
void nullfun(typetask *taskptr) {
    (void)taskptr;
    /* failure: any request */
    xu_refuse(XU_EUNKNOWN, "unknown request: no handler");
}

/* The name of a request, for messages. */
const char *requestname(INT request) {
    const struct xu_requestinfo *r = xu_request(request);

    return r ? r->name : "request";
}

/* The one-line summary of a request (xumain's help); NULL if it has none. */
const char *requestsummary(INT request) {
    const struct xu_requestinfo *r = xu_request(request);

    return r ? r->summary : NULL;
}

/* Whether the FEBE front ends have the request (xumain has more).  The
   table of names, summaries and shapes is src/requestinfo.c. */
bool requestisfebe(INT request) {
    const struct xu_requestinfo *r = xu_request(request);

    return r && r->febe;
}

void init(bool safe) {
    INT i;
    for (i = 0; i < NREQUESTS; ++i)
        requestfns[i] = nullfun;

    /* Fixed: the debugging requests (SETDEBUG, SHOWENFILADES, EXAMINE,
       DUMPGRANFWIDS, IOINFO, SETMAXIMUMSETUPSIZE) were enabled in every
       front end, including the FEBE ones (backend, backenddaemon), where
       any client could send them: none sent a FEBE reply; SHOWENFILADES,
       EXAMINE and DUMPGRANFWIDS read their answers with getc() from the raw
       stream, past the request's framing, eating the next request (or, in
       the daemon, blocking every user); they wrote their prompts into the
       reply; DUMPGRANFWIDS abort()ed on a client's 'a'; and SETDEBUG let any
       client turn the debugging output on.  They are xumain's only now
       (xumain.c); over FEBE they are unknown requests (code 6). */
    requestfns[INSERT] = insert;
    requestfns[IMPORT] = import;
    requestfns[IMPORTDOCUMENT] = importdocument;
    requestfns[UPLOAD] = upload;
    requestfns[UPLOADDOCUMENT] = uploaddocument;
    /* Fixed: COPY was missing (in the original too), so copy() was never
       called and a COPY request got nullfun()'s "?". */
    requestfns[COPY] = copy;
    requestfns[RETRIEVEDOCVSPANSET] = retrievedocvspanset;
    requestfns[REARRANGE] = rearrange;
    requestfns[RETRIEVEV] = retrievev;
    requestfns[NAVIGATEONHT] = navigateonht;
    requestfns[SHOWRELATIONOF2VERSIONS] = showrelationof2versions;
    requestfns[CREATENEWDOCUMENT] = createnewdocument;
    requestfns[DELETEVSPAN] = deletevspan;
    requestfns[CREATENEWVERSION] = createnewversion;
    requestfns[RETRIEVEDOCVSPAN] = retrievedocvspan;
    requestfns[QUIT] = quitxanadu;
    requestfns[SOURCEUNIXCOMMAND] = sourceunixcommand;
    requestfns[FOLLOWLINK] = followlink;
    requestfns[FINDDOCSCONTAINING] = finddocscontaining;
    requestfns[CREATELINK] = createlink;
    requestfns[RETRIEVEENDSETS] = retrieveendsets;
    requestfns[FINDNUMOFLINKSFROMTOTHREE] = findnumoflinksfromtothree;
    requestfns[FINDLINKSFROMTOTHREE] = findlinksfromtothree;
    requestfns[FINDNEXTNLINKSFROMTOTHREE] = findnextnlinksfromtothree;
    requestfns[CREATENODE_OR_ACCOUNT] = createnode_or_account;
    requestfns[OPEN] = myopen;
    requestfns[CLOSE] = myclose;
    requestfns[BASE] = sessionbase;
    requestfns[XACCOUNT] = xaccount;

    /* Fixed: the safe mode, which every front end uses, also turned
     * FINDNUMOFLINKSFROMTOTHREE and FINDNEXTNLINKSFROMTOTHREE off (as in the
     * original), so they always replied "?", although they are only
     * FINDLINKSFROMTOTHREE counted or paged.  They are on now. */
    if (safe) {
        requestfns[SOURCEUNIXCOMMAND] = nullfun;
        requestfns[NAVIGATEONHT] = nullfun;
        /* The FEBE front ends have exactly the requests marked so. */
        for (i = 0; i < NREQUESTS; ++i)
            assert((requestfns[i] != nullfun) == requestisfebe(i));
    }

    ntaskorcommand = 0;
}
