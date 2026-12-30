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

/* The requests: name, a one-line summary and whether the FEBE front ends
   (backend, backenddaemon) have it; the others are xumain's only.  xumain's
   help (get2.c) and the table of docs/operations.md
   (tools/operations.py) are made from this table. */
static const struct requestinfo {
    const char *name;
    const char *summary;
    bool febe;
} requestinfo[NREQUESTS] = {
    [INSERT] = {"INSERT", "insert text into a document at a V-address", TRUE},
    [RETRIEVEDOCVSPANSET] = {"RETRIEVEDOCVSPANSET", "the V-spans of a document's contents", TRUE},
    [COPY] = {"COPY", "copy (transclude) the material of a spec set into a document", TRUE},
    [REARRANGE] = {"REARRANGE", "move regions of a document, given by 3 or 4 cuts", TRUE},
    [RETRIEVEV] = {"RETRIEVEV", "the contents (text, links) of a spec set", TRUE},
    [NAVIGATEONHT] = {"NAVIGATEONHT", "historical trace: does nothing", FALSE},
    [SHOWRELATIONOF2VERSIONS] = {"SHOWRELATIONOF2VERSIONS",
                                 "the material two spec sets share, as span pairs", TRUE},
    [CREATENEWDOCUMENT] = {"CREATENEWDOCUMENT", "create an empty document in the account", TRUE},
    [DELETEVSPAN] = {"DELETEVSPAN", "delete a V-span from a document", TRUE},
    [CREATENEWVERSION] = {"CREATENEWVERSION", "create a new version of a document", TRUE},
    [RETRIEVEDOCVSPAN] = {"RETRIEVEDOCVSPAN", "the V-span of a document's contents", TRUE},
    [SETDEBUG] = {"SETDEBUG", "set the debugging level", FALSE},
    [QUIT] = {"QUIT", "end the session", TRUE},
    [SHOWENFILADES] = {"SHOWENFILADES", "print the granfilade, the spanfilade or an orgl", FALSE},
    [FOLLOWLINK] = {"FOLLOWLINK", "one end set of a link (1 from, 2 to, 3 three)", TRUE},
    [EXAMINE] = {"EXAMINE", "examine the spanfilade, an orgl or the istream", FALSE},
    [SOURCEUNIXCOMMAND] = {"SOURCEUNIXCOMMAND", "store a shell command's output as a new document",
                           FALSE},
    [FINDDOCSCONTAINING] = {"FINDDOCSCONTAINING",
                            "the documents that contain material of a spec set", TRUE},
    [DUMPGRANFWIDS] = {"DUMPGRANFWIDS", "check and print the granfilade's widths", FALSE},
    [IOINFO] = {"IOINFO", "print the disk read and write counts", FALSE},
    [CREATELINK] = {"CREATELINK", "create a link in a document from three spec sets", TRUE},
    [RETRIEVEENDSETS] = {"RETRIEVEENDSETS", "the end sets of the links in a spec set", TRUE},
    [FINDNUMOFLINKSFROMTOTHREE] = {"FINDNUMOFLINKSFROMTOTHREE",
                                   "the number of links FINDLINKSFROMTOTHREE finds", TRUE},
    [FINDLINKSFROMTOTHREE] = {"FINDLINKSFROMTOTHREE",
                              "the links whose end sets overlap the given spec sets", TRUE},
    [FINDNEXTNLINKSFROMTOTHREE] = {"FINDNEXTNLINKSFROMTOTHREE",
                                   "the links FINDLINKSFROMTOTHREE finds after a given one", TRUE},
    [SETMAXIMUMSETUPSIZE] = {"SETMAXIMUMSETUPSIZE", "set maximumsetupsize", FALSE},
    [XACCOUNT] = {"XACCOUNT", "set the session's account", TRUE},
    [OPEN] = {"OPEN", "open a document for reading or writing", TRUE},
    [CLOSE] = {"CLOSE", "close a document", TRUE},
    [BASE] = {"BASE", "set, clear or report the base address for relative addresses", TRUE},
    [CREATENODE_OR_ACCOUNT] = {"CREATENODE_OR_ACCOUNT", "create a node or an account", TRUE},
    [IMPORT] = {"IMPORT", "insert a file of the import directory into a document at a V-address",
                TRUE},
    [IMPORTDOCUMENT] = {"IMPORTDOCUMENT",
                        "create a document in the account holding a file of the import directory",
                        TRUE},
    [UPLOAD] = {"UPLOAD", "insert the text sent after the request into a document at a V-address",
                TRUE},
    [UPLOADDOCUMENT] = {"UPLOADDOCUMENT",
                        "create a document in the account holding the text sent after the request",
                        TRUE},
};

/* The name of a request, for messages. */
const char *requestname(INT request) {
    if (request >= 0 && request < NREQUESTS && requestinfo[request].name)
        return requestinfo[request].name;
    return "request";
}

/* The one-line summary of a request (xumain's help); NULL if it has none. */
const char *requestsummary(INT request) {
    if (request >= 0 && request < NREQUESTS)
        return requestinfo[request].summary;
    return NULL;
}

/* Whether the FEBE front ends have the request (xumain has more). */
bool requestisfebe(INT request) {
    return request >= 0 && request < NREQUESTS && requestinfo[request].febe;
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
