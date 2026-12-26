/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

#include "crum.h"

void makeroomonleftnd(typecuc *father, typedsp *offset, typewid *origin, typedsp *grasp) {
    typedsp newdsp;
    tumbler base;
    INT i;
#if DEBUG_ENF
    INT savedebug;

    savedebug = debug;
    foo("entering makeroomonleftnd\n");
#endif
    prologuend((typecorecrum *)father, offset, grasp, (typedsp *)NULL);
    for (i = 0; i < widsize(father->cenftype); ++i) {
        if (tumblercmp(&origin->dsas[i], &grasp->dsas[i]) == LESS) {
#if DEBUG_ENF
            footumbler(" origin = ", &origin->dsas[i]);
            footumbler(" grasp = ", &grasp->dsas[i]);
#endif
            tumblersub(&grasp->dsas[i], &origin->dsas[i], &base);
#if DEBUG_ENF
            footumbler(" base = ", &base);
            footumbler(" origin = ", &origin->dsas[i]);
            footumbler(" offset = ", &offset->dsas[i]);
#endif
            tumblersub(&origin->dsas[i], &offset->dsas[i], &newdsp.dsas[i]);
#if DEBUG_ENF
            footumbler(" newdsp = ", &newdsp.dsas[i]);
#endif
            expandcrumleftward((typecorecrum *)father, &newdsp.dsas[i], &base, i);
            prologuend((typecorecrum *)father, offset, grasp, (typedsp *)NULL);
        }
    }
#if DEBUG_ENF
    foo("leaving makeroomonleftnd\n");
    debug = savedebug;
#endif
}

void expandcrumleftward(typecorecrum *crumptr, tumbler *newdsp, tumbler *base, INT index) {
    typecorecrum *ptr;
#if DEBUG_ENF
    foo("entering expandcrum leftward \n");
#endif
    movetumbler(newdsp, &crumptr->cdsp.dsas[index]);
    tumbleradd(base, &crumptr->cwid.dsas[index], &crumptr->cwid.dsas[index]);
#if DEBUG_ENF
    footumbler("in expandcrumleftward cwid = ", &crumptr->cwid.dsas[index]);
#endif
    ptr = findleftson((typecuc *)crumptr);
    for (; ptr; ptr = (typecorecrum *)findrightbro(ptr)) {
        tumbleradd(base, &ptr->cdsp.dsas[index], &ptr->cdsp.dsas[index]);
        /* Fixed (TODO 39): each son was marked modified (ivemodified()),
           which makes the checkpoint rewrite the son's own sons, although
           only its displacement changed, and that is recorded in
           crumptr's loaf, marked below. */
#if DEBUG_ENF
        footumbler("in expandcrumleftward cdsp = ", &crumptr->cdsp.dsas[index]);
#endif
    }
    ivemodified(crumptr);
#if DEBUG_ENF
    foo("leaveing expandcrum leftward \n");
#endif
}
