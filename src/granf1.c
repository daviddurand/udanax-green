/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/* granf1.d - Xanadu granfilade calls */
#include "xanadu.h"
#include "players.h"

int backenddaemon = 0;

bool findorgl(/*BERT*/
              typetask *taskptr, typegranf granfptr, typeisa *isaptr, typeorgl *orglptr, int type) {
    int temp;

    if (/*backenddaemon &&*/ (temp = checkforopen(isaptr, type, user)) <= 0) {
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
    *orglptr = fetchorglgr(taskptr, granfptr, isaptr);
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

bool inserttextingranf(typetask *taskptr, typegranf granfptr, typehint *hintptr,
                       typetextset textset, typeispanset *ispansetptr) {
    return (inserttextgr(taskptr, granfptr, hintptr, textset, ispansetptr));
}

bool createorglingranf(typetask *taskptr, typegranf granfptr, typehint *hintptr, typeisa *isaptr) {

    return (createorglgr(taskptr, /*GRR not defd (typecuc*)*/ granfptr, hintptr, isaptr));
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
