/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/* granf1.d - Xanadu granfilade calls */
#include "xanadu.h"
#include "engine.h"

int backenddaemon = 0;

bool findorgl(/*BERT*/
              typetask *taskptr, typegranf granfptr, typeisa *isaptr, typeorgl *orglptr, int type) {
    int temp;

    temp = checkforopen(isaptr, type, taskptr->connection);
    if (/*backenddaemon &&*/ temp <= 0) {
        if (!isxumain) {
#if DEBUG_GRANF
            fprintf(stderr, "orgl for ");
            dumptumbler(isaptr);
            fprintf(stderr, " not open in findorgl temp = %d\n", temp);
#endif
            /* ECH ?? or should I simply return FALSE? */
            *orglptr = NULL;
            return FALSE;
        }
    }
    *orglptr = fetchorglgr(granfptr, isaptr);
    /* Fixed: the orgl was not protected from the grim reaper, so an
       allocation later in the request (any insert or copy into it) could
       write it out and free it -- the whole POOM -- while the request still
       used it (use after free; seen with small memory pools as wrong text
       or "enftype mismatch in varunpackloaf").  It stays reserved, and
       isreapable() leaves everything in a reserved orgl alone, until the
       request ends. */
    if (*orglptr)
        pinorgl(taskptr, (typecorecrum *)*orglptr);
    return (*orglptr ? TRUE : FALSE);
}

/*
 * requireorgl(taskptr, isa, type, what) -- for a request's checks: the
 * orgl at isa (`what`, for the messages: a document, a link, ...), which
 * this connection
 * must have open as type asks (as for findorgl(): NOBERTREQUIRED asks
 * nothing).  Never NULL: it fails the request with xu_fail() -- code 1 for
 * the zero address (xumain's; the FEBE readers refuse it, lookuparg()), 5 (not permitted) when the connection does not have
 * the address open as asked, 4 (not found) when there is no orgl there.
 * Permission is checked first, so a connection is not told whether an
 * address it may not use exists.  In a request's read phase that is a
 * failure reply; after it, an internal error.  (findorgl() is for the
 * callers to whom a missing orgl is not a failure.)
 */
typeorgl requireorgl(typetask *taskptr, typeisa *isaptr, int type, const char *what) {
    typeorgl orgl;

    if (iszerotumbler(isaptr))
        /* failure: xumain only (the FEBE readers refuse 0, lookuparg()) */
        xu_fail(XU_EINPUT, "bad argument: %s 0", what);
    if (checkforopen(isaptr, type, taskptr->connection) <= 0 && !isxumain)
        xu_fail(XU_EDENIED, "not permitted: %s %s not open%s", what, tumblerstring(isaptr),
                type == WRITEBERT ? " for writing" : "");
    if ((orgl = fetchorglgr(xu.enf.granf, isaptr)) == NULL)
        xu_fail(XU_ENOTFOUND, "not found: no such %s %s", what, tumblerstring(isaptr));
    pinorgl(taskptr, (typecorecrum *)orgl); /* as in findorgl() */
    return (orgl);
}

bool inserttextingranf(typetask *taskptr, typegranf granfptr, typehint *hintptr,
                       typetextset textset, typeispanset *ispansetptr) {
    return (inserttextgr(taskptr, granfptr, hintptr, textset, ispansetptr));
}

bool importtextingranf(typetask *taskptr, typegranf granfptr, typehint *hintptr, INT length,
                       typeispanset *ispansetptr) {
    return (importtextgr(taskptr, granfptr, hintptr, length, ispansetptr));
}

bool createorglingranf(typetask *taskptr, typegranf granfptr, typehint *hintptr, typeisa *isaptr) {
    (void)taskptr;

    return (createorglgr(granfptr, hintptr, isaptr));
}

bool ispanset2vstuffset(typetask *taskptr, typegranf granfptr, typeispanset ispanset,
                        typevstuffset *vstuffsetptr) {
#if DEBUG_GRANF
    typevstuffset *save = vstuffsetptr;
#endif
#if DEBUG_GRANF
    if (debug) {
        fprintf(stderr, "\n\nISPANSET2VSTUFFSET\n");
        fooitemset("", (typeitemset)ispanset);
    }
#endif
    *vstuffsetptr = NULL;
    for (; ispanset; ispanset = ispanset->next) {
        vstuffsetptr = ispan2vstuffset(taskptr, granfptr, ispanset, vstuffsetptr);
    }
#if DEBUG_GRANF
    if (debug)
        fooitemset("", (typeitemset)(*save));
#endif
    return (TRUE);
}
