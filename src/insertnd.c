/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

#include "crum.h"
#include "stats.h"

/* use with SPAN and POOM */

/* Insert a bottom crum.  Whether the tree is to be recombined is returned
   rather than done: the callers (insertpm(), insertspanf()) insert many
   pieces in one request and recombine once after all of them. */
bool insertnd(typetask *taskptr, typecuc *fullcrumptr, typewid *origin, /* origin is vsa fo crum*/
              typewid *width, /* and in deletend they're single tumblers */
              type2dbottomcruminfo *infoptr, INT index) {
    (void)taskptr;
    INT bothertorecombine;
    INT oldheight;

#if CHECK_ENF
    asserttreeisok((typecorecrum *)fullcrumptr); /* was every 100th request, then off */
#endif
    oldheight = fullcrumptr->height;
    if (iszerotumbler(&width->dsas[index]))
        gerror("zero width in insertnd\n");
    switch (fullcrumptr->cenftype) {

        case POOM:
            makegappm(fullcrumptr, origin, width);
            setwispupwards(fullcrumptr, 0);
            bothertorecombine = doinsertnd(fullcrumptr, origin, width, infoptr, index);
            setwispupwards(fullcrumptr, 1);

            break;
        case SPAN:
            bothertorecombine = doinsertnd(fullcrumptr, origin, width, infoptr, index);
            setwispupwards(fullcrumptr, 1);
            /*fixincoresubtreewids(fullcrumptr);// a temp kluge zzz till we find where setwisp isnt called//*/
            break;
        default:
            gerror("insertnd: bad enftype\n");
    }
    /* A POOM is always to be recombined: makegappm()'s cuts split the
       crums they pass through at every level, and the fragments must not
       stay (TODO 39: after 8,000 inserts at random places the POOM was 23
       levels high, 1.1 sons per upper crum).  But recombine() looks at
       every crum modified in the request, so once per piece was quadratic
       in the pieces of a COPY or CREATENEWVERSION (TODO 58): the caller
       recombines once. */
    return (fullcrumptr->cenftype == POOM || bothertorecombine || fullcrumptr->height != oldheight);
}

void makegappm(typecuc *fullcrumptr, typewid *origin, typewid *width) {
    typeknives knives;
    typewid offset, grasp, reach;
    typecuc *father;
    typecorecrum *ptr;
    typewid foffset, fgrasp;
    INT i /*,enfheight*/;

#if DEBUG_ENF
    foo("makegappm\n");
#endif
#if CHECK_ENF
    checkwholesubtree(fullcrumptr);
#endif
    clear(&offset, sizeof(offset));
    /* fullcrum alway has zero offset */
    prologuend((typecorecrum *)fullcrumptr, &offset, &grasp, &reach);
    if (iszerotumbler(&fullcrumptr->cwid.dsas[V]) ||
        tumblercmp(&origin->dsas[V], &grasp.dsas[V]) == LESS ||
        tumblercmp(&origin->dsas[V], &reach.dsas[V]) != LESS)
        return; /* this if for extensions to bc without calling cut*/
    movetumbler(&origin->dsas[V], &knives.blades[0]);
    findaddressofsecondcutforinsert(&origin->dsas[V], &knives.blades[1]);
    knives.nblades = /*1*/ 2;
    knives.dimension = V;
#if XU_MEASURE
    measureedit(fullcrumptr, &knives);
#endif
    makecutsnd(fullcrumptr, &knives);
    newfindintersectionnd(fullcrumptr, &father, &foffset);
    prologuend((typecorecrum *)father, &foffset, &fgrasp, (typedsp *)NULL);
    for (ptr = findleftson(father); ptr; ptr = findrightbro(ptr)) {
        i = insertcutsectionnd(ptr, &fgrasp, &knives);
        switch (i) {
            case 0:
            case 2:
                break;
            case -1: /* THRUME*/
#if DEBUG_ENF
                dump(ptr);
#endif
                gerror("makegappm can't classify crum\n");
                break;
            case 1: /*9-17-87 fix */
                tumbleradd(&ptr->cdsp.dsas[V], &width->dsas[V], &ptr->cdsp.dsas[V]);
                ++xustats.work[W_SHIFT];
                /* Fixed (TODO 39): this was ivemodified(ptr), which makes the
                   checkpoint rewrite ptr's own sons (reading them in first if
                   they are not in memory) for every son after the insertion
                   point -- 33 leaves per insert in the long benchmark at 4 KB
                   -- although only ptr's displacement changed, and that is
                   recorded in father's loaf. */
                ivemodified((typecorecrum *)father);
                break;
            default:
                gerror("unexpected cutsection\n");
                break;
        }
    }
    setwidnd(father);
    setwispupwards(findfather((typecorecrum *)father), 1);
#if DEBUG_ENF
    foo("leaving makegappm\n");
#endif
}

void findaddressofsecondcutforinsert(
    tumbler *position,
    tumbler *secondcut) { /*needs this to give it a place to find intersectionof for text is 2.1*/
    tumbler zero, intpart;

    tumblerclear(&zero);
#if CHECK_TUMBLER
    /* shift -1 steps the subspace digit: position must be subspace.position */
    asserttumbler(isvalidvposition(position) && tumblerlength(position) == 2, position,
                  "a V-position subspace.position");
#endif
    tumblerincrement(position, -1, 1, secondcut);
    beheadtumbler(position, &intpart);
    tumblerincrement(secondcut, 0, -tumblerintdiff(&intpart, &zero), secondcut);
    tumblerincrement(secondcut, 1, 1, secondcut);
}

INT doinsertnd(typecuc *father, typewid *origin, typewid *width, type2dbottomcruminfo *infoptr,
               INT index) {
    typedsp offset;

#if DEBUG_ENF
    foo("doinsertnd\n");
#endif
    if (iszerotumbler(&width->dsas[index]))
        gerror("zero width in doinsertnd\n");
    if (isemptyenfilade(father)) {
        firstinsertionnd(father, origin, width, infoptr);
        return (FALSE);
    }
    clear(&offset, sizeof(typedsp));
    return (insertmorend(father, &offset, origin, width, infoptr, index));
}

void firstinsertionnd(typecuc *father, typewid *origin, typewid *width,
                      type2dbottomcruminfo *infoptr) {
    typecorecrum *ptr;

    ptr = findleftson(father);
    movewisp(origin, &ptr->cdsp);
    movewisp(width, &ptr->cwid);
    move2dinfo(infoptr, &((type2dcbc *)ptr)->c2dinfo);
    ivemodified(ptr);
    setwisp((typecorecrum *)father);
    return;
}
INT insertmorend(typecuc *father, typedsp *offset, typewid *origin, typewid *width,
                 type2dbottomcruminfo *infoptr, INT index) {

    typedsp grasp;
    typecorecrum *ptr;
    INT temp;

    if (iszerotumbler(&width->dsas[index]))
        gerror("zero width in insertmorend\n");
    makeroomonleftnd(father, offset, origin, &grasp);
    if (father->height == 1) {
        return (insertcbcnd(father, &grasp, origin, width, infoptr));
    }
    ptr = findsontoinsertundernd(father, &grasp, origin, width, index);
    temp = insertmorend((typecuc *)ptr, &grasp, origin, width, infoptr, index);
    /*setwispupwards(ptr,1);*/ /* was done in insertcbcnd*/
    setwispupwards(father, 1);
    ivemodified(ptr); /*zzz possibly redundant with setwispupwards*/
    return (temp);
}

/*#include "makeroom.c"*/

INT insertcbcnd(typecuc *father, typedsp *grasp, typewid *origin, typewid *width,
                type2dbottomcruminfo *infoptr) {
    typecorecrum *ptr, *new;
    bool splitsomething, fatherwasreserved;

#if DEBUG_ENF
    foo("insertcbcnd\n");
#endif
    for (ptr = findleftson(father); ptr; ptr = findrightbro(ptr)) {
        if (isanextensionnd((typecbc *)ptr, grasp, origin, infoptr)) {
            dspadd(&ptr->cwid, width, &ptr->cwid, (INT)father->cenftype);
            ivemodified(ptr);
            setwispupwards(father, 1);
            if (!isfullcrum((typecorecrum *)father)) {
                return (setwispupwards(findfather((typecorecrum *)father),
                                       1)); /* was ...),1); ECH ****/
            }
            return (FALSE);
        }
    }
    /* Fixed: father was held unreserved across createcrum(), whose
       allocation can run the grim reaper until under budget: it wrote out
       and freed father's sons, then father with its brothers, and adopt()
       below used the freed crum (use after free; with WORD_BITS=64 and a
       small crum budget a second CREATELINK aborted in varunpackloaf()).
       Reserving father keeps its sons, and so the whole path above it, in
       memory (isreapable() spares the sons of a reserved father and any
       family with sons in memory). */
    fatherwasreserved = father->reserved;
    if (!fatherwasreserved)
        reserve((typecorecrum *)father);
    new = createcrum(0, (INT)father->cenftype);
    reserve(new);
    adopt(new, SON, (typecorecrum *)father);
    dspsub(origin, grasp, &new->cdsp, (INT)father->cenftype);
    if (iszerolock((tumbler *)width, 2))
        gerror("zero width in insertnd\n");
    movewisp(width, &new->cwid);
    move2dinfo(infoptr, &((type2dcbc *)new)->c2dinfo);
    ivemodified(new);
    setwispupwards((typecuc *)new /*father*/, 0);
    setwispupwards(father, 1);
    splitsomething = splitcrumupwards(father);
    unreserve(new);
    if (!fatherwasreserved)
        unreserve((typecorecrum *)father);
    return (splitsomething);
}

typecorecrum *findsontoinsertundernd(typecuc *father, typedsp *grasp, typewid *origin,
                                     typewid *width, INT index) {
    typecorecrum *ptr, *nearestonleft;
    tumbler spanend, sonstart;

    if (iszerotumbler(&width->dsas[index]))
        gerror("width is zero in findsontoinsertundernd\n");
    tumbleradd(&origin->dsas[index], &width->dsas[index], &spanend);
    ptr = nearestonleft = findleftson(father);
    for (; ptr; ptr = findrightbro(ptr)) {
        tumbleradd(&grasp->dsas[index], &ptr->cdsp.dsas[index], &sonstart);
        if (tumblercmp(&sonstart, &origin->dsas[index]) != GREATER &&
            tumblercmp(&ptr->cdsp.dsas[index], &nearestonleft->cdsp.dsas[index]) != LESS) {
            nearestonleft = ptr;
        }
        if (whereoncrum(ptr, grasp, &origin->dsas[index], index) >= ONMYLEFTBORDER &&
            whereoncrum(ptr, grasp, &spanend, index) <= ONMYRIGHTBORDER)
            return (ptr);
    }
    return (nearestonleft);
}

bool isanextensionnd(typecbc *ptr, typedsp *offsetptr, typedsp *originptr,
                     type2dbottomcruminfo *infoptr) {
    typedsp grasp, reach;
    if (!tumblereq(&infoptr->homedoc, &((type2dcbc *)ptr)->c2dinfo.homedoc))
        return (FALSE);
    prologuend((typecorecrum *)ptr, offsetptr, &grasp, &reach);
    return (lockeq(reach.dsas, originptr->dsas, (unsigned)dspsize(ptr->cenftype)));
}
