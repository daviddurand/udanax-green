/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

/* spanf2.d - lower-level spanfilade calls */

#include "xanadu.h"
#include "enf.h"

bool isinlinklist(typelinkset linkset, typeisa *linkisaptr) {
    for (; linkset; linkset = linkset->next) {
        if (tumblereq(&linkset->address, linkisaptr))
            return (TRUE);
    }
    return (FALSE);
}

/* Add a link to a link set, which is kept sorted by address and without
   duplicates.
   Fixed: the search stopped before testing the last element (it compared
   only nodes with a successor), so a link equal to the tail -- including
   the only element of a one-item list -- was appended again: FINDLINKS...
   reported it twice.  The set was also in the order the spanfilade gave
   the links; it is now sorted (behaviour change), which gives
   FINDNEXTNLINKSFROMTOTHREE a defined order to page through. */
void onlinklist(typetask *taskptr, typelinkset *linksetptr, typeisa *linkisaptr) {
    typelink *link;
    INT cmp = LESS;

    for (; *linksetptr; linksetptr = &(*linksetptr)->next) {
        cmp = tumblercmp(&(*linksetptr)->address, linkisaptr);
        if (cmp != LESS)
            break;
    }
    if (*linksetptr && cmp == EQUAL)
        return;
    link = makelinkitem(taskptr, linkisaptr);
    link->next = *linksetptr;
    *linksetptr = link;
}

void intersectlinksets(typetask *taskptr, typelinkset linkset1, typelinkset linkset2,
                       typelinkset linkset3, typelinkset *linkset4ptr) {
    typelinkset linkset4;
    typelinkset temp1;
    typelinkset temp2;
    typelinkset temp3;
    INT olddebug = debug;
#if DEBUG_SPANF
    if (debug) {
        fprintf(stderr, "\nINTERSECTLINKSETS\n");
        fooitemset("", (typeitemset)linkset1);
        fooitemset("", (typeitemset)linkset2);
        fprintf(stderr, "inter linkset1 = %p, linkset2 = %p, linkset3 = %p\n", linkset1, linkset2,
                linkset3);
    }
#endif

    /* If only one linkset is non-null, then just use it */
    if (linkset1 && !linkset2 && !linkset3)
        *linkset4ptr = linkset1;
    else if (!linkset1 && linkset2 && !linkset3)
        *linkset4ptr = linkset2;
    else if (!linkset1 && !linkset2 && linkset3)
        *linkset4ptr = linkset3;
    else
        *linkset4ptr = NULL;

    if (*linkset4ptr) {
#if DEBUG_SPANF
        if (debug) {
            fprintf(stderr, "*linkset4ptr = %p\n", *linkset4ptr);
        }
#endif
        debug = olddebug;
        return;
    }

    /* At least two linksets aren't null */
    /* If only two are, put them in temp1 and linkset2 */
    /* Fixed: if all three linksets were NULL, temp1 was never assigned and
     * the loop below walked an uninitialized pointer; now it finds nothing. */
    temp1 = NULL;
    if (linkset1)
        temp1 = linkset1;
    if (linkset1 && !linkset2 && linkset3) {
        linkset2 = linkset3;
        linkset3 = NULL;
    }
    else if (!linkset1 && linkset2 && linkset3) {
        temp1 = linkset3;
        linkset3 = NULL;
    }
#if DEBUG_SPANF
    if (debug) {
        fprintf(stderr, "temp1 = %p, linkset2 = %p, linkset3 = %p\n", temp1, linkset2, linkset3);
    }
#endif
    if (!linkset3) {
        for (; temp1; temp1 = temp1->next) {
            for (temp2 = linkset2; temp2; temp2 = temp2->next) {
                if (tumblereq(&temp1->address, &temp2->address)) {
                    linkset4 = makelinkitem(taskptr, &temp1->address);
                    *linkset4ptr = linkset4;
                    linkset4ptr = &linkset4->next;
                }
            }
        }
    }
    else {
        for (; temp1; temp1 = temp1->next) {
            for (temp2 = linkset2; temp2; temp2 = temp2->next) {
                for (temp3 = linkset3; temp3; temp3 = temp3->next) {
                    if (tumblereq(&temp1->address, &temp2->address) &&
                        tumblereq(&temp2->address, &temp3->address)) {
                        linkset4 = makelinkitem(taskptr, &temp1->address);
                        *linkset4ptr = linkset4;
                        linkset4ptr = &linkset4->next;
                    }
                }
            }
        }
    }
    debug = olddebug;
}

typelink *makelinkitem(typetask *taskptr, typeisa *linkisa) {
    typelink *link;
#if DEBUG_SPANF
    footumbler("makelinkitem", linkisa);
#endif
    link = (typelink *)taskalloc(taskptr, sizeof(typelink));
    movetumbler(linkisa, &link->address);
    link->itemid = LINKID;
    link->next = NULL;
    return (link);
}
