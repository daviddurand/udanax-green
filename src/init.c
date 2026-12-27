/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

/*#include <signal.h>*/
/*#include <errno.h>*/
#include <time.h>
#include "xanadu.h"
#include "requests.h"
typerequestfn requestfns[NREQUESTS];

/* These two were tentative definitions in common.h (one per source file,
   merged by old "common" linkers); C17 needs exactly one definition. */
INT debug;
long ntaskorcommand;

/* Log streams used by the front ends.  These were defined (as tentative
   definitions) in up to five files each; now defined once, here. */
FILE *logfile;
FILE *nulllog;
FILE *reallog;
FILE *interfaceinput;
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

void nullfun(typetask *taskptr) {
    putrequestfailed(taskptr);
}

void init(bool safe) {
    INT i;
    for (i = 0; i < NREQUESTS; ++i)
        requestfns[i] = nullfun;

    /* REVIEW(c17): the debugging requests below are enabled in every front
       end, including the FEBE ones (backend, backenddaemon), where any
       client can send them: none sends a FEBE reply (the client waits
       forever; SETMAXIMUMSETUPSIZE and IOINFO too); SHOWENFILADES, EXAMINE
       and DUMPGRANFWIDS read their answers with getc() from the raw stream,
       past the request's framing, so they eat the next request's bytes (the
       connection is then dropped as a protocol violation) or, in the
       daemon, block every user until the client sends more; they write
       their prompts into the reply stream; and DUMPGRANFWIDS abort()s the
       server if the client's next byte is 'a' after a width mismatch.
       SETDEBUG lets any client turn the debugging output on. */
    requestfns[SETDEBUG] = setdebug;
    requestfns[SHOWENFILADES] = showenfilades;
    requestfns[EXAMINE] = examine;
    requestfns[DUMPGRANFWIDS] = dumpgranfwids;
    requestfns[IOINFO] = ioinfo;
    requestfns[SETMAXIMUMSETUPSIZE] = setmaximumsetupsize;
    requestfns[INSERT] = insert;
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
    requestfns[XACCOUNT] = xaccount;

    /* Fixed: the safe mode, which every front end uses, also turned
     * FINDNUMOFLINKSFROMTOTHREE and FINDNEXTNLINKSFROMTOTHREE off (as in the
     * original), so they always replied "?", although they are only
     * FINDLINKSFROMTOTHREE counted or paged.  They are on now. */
    if (safe) {
        requestfns[SOURCEUNIXCOMMAND] = nullfun;
        requestfns[NAVIGATEONHT] = nullfun;
    }

    ntaskorcommand = 0;
}
