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

void onlinklist(typetask *taskptr, typelinkset *linksetptr, typeisa *linkisaptr) {
    typelink *linkset, *temp, *nextlink;

    linkset = makelinkitem(taskptr, linkisaptr);

    if (*linksetptr == NULL) {
        *linksetptr = linkset;
        return;
    }

    /* REVIEW(c17): the loop stops before testing the LAST element (it only compares
     * nodes that have a successor), so a link equal to the tail -- including the only
     * element of a one-item list -- is appended again as a duplicate. */
    for (temp = *linksetptr; nextlink = temp->next; temp = nextlink) {
        if (tumblereq(&temp->address, linkisaptr))
            return;
    }

    temp->next = linkset;
}

void intersectlinksets(typetask *taskptr, typelinkset linkset1, typelinkset linkset2,
                       typelinkset linkset3, typelinkset *linkset4ptr) {
    typelinkset linkset4;
    typelinkset temp1;
    typelinkset temp2;
    typelinkset temp3;
    bool olddebug = debug;
#ifndef DISTRIBUTION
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
#ifndef DISTRIBUTION
        if (debug) {
            fprintf(stderr, "*linkset4ptr = %p\n", *linkset4ptr);
        }
#endif
        debug = olddebug;
        return;
    }

    /* At least two linksets aren't null */
    /* If only two are, put them in temp1 and linkset2 */
    /* REVIEW(c17): if all three linksets are NULL (e.g. findlinksfromtothreesp called
     * with no from/to/three specs), the early return above is skipped and temp1 is
     * never assigned, so the loop below walks an uninitialized pointer. */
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
#ifndef DISTRIBUTION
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
#ifndef DISTRIBUTION
    footumbler("makelinkitem", linkisa);
#endif
    link = (typelink *)taskalloc(taskptr, sizeof(typelink));
    movetumbler(linkisa, &link->address);
    link->itemid = LINKID;
    link->next = NULL;
    return (link);
}
