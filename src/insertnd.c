/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

#include <assert.h>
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
    bool gapsplit;

#if CHECK_ENF
    asserttreeisok((typecorecrum *)fullcrumptr); /* was every 100th request, then off */
#endif
    oldheight = fullcrumptr->height;
    if (iszerotumbler(&width->dsas[index]))
        gerror("zero width in insertnd\n");
    switch (fullcrumptr->cenftype) {

        case POOM:
            gapsplit = makegappm(fullcrumptr, origin, width);
            bothertorecombine = doinsertnd(fullcrumptr, origin, width, infoptr, index);
            if (gapsplit)
                bothertorecombine = TRUE;
            break;
        case SPAN:
            bothertorecombine = doinsertnd(fullcrumptr, origin, width, infoptr, index);
            break;
        default:
            gerror("insertnd: bad enftype\n");
    }
        /* (doinsertnd() leaves the wisps fitted: no setwispupwards() of the
       apex, a walk over its sons, is needed here.) */
#if CHECK_ENF
    asserttreeisok((typecorecrum *)fullcrumptr);
#endif
    /* The tree is to be recombined when a crum was split or the tree grew.
       recombine() looks at every crum modified in the request, so the
       callers recombine once after all the pieces of a COPY or
       CREATENEWVERSION (TODO 58). */
    return (bothertorecombine || fullcrumptr->height != oldheight);
}

/* The bottom crums makegapdownpm() sliced have new brothers: their
   fathers are split, if they must be, once the walk is over. */
struct slicedfathers {
    typecuc *father[MAXCUTS];
    INT n;
};

/* Open the gap for an insert in the subtree of father, whose father's
   grasp is offset, by descent (TODO 67; docs/algorithms.md 3.5): every
   son of father is classified against the knives -- one a knife passes
   through is descended into, or, a bottom crum, sliced at the knife (the
   piece beyond it is the next son classified); one at or past the first
   knife and before the second is shifted by width as a whole, its subtree
   untouched; the others stay -- and father is then refitted to its sons.
   Only the crums a knife passes through are visited: a POOM's levels are
   disjoint in V, so a knife passes through at most one son of a node, and
   the path is at most one crum per level and knife.  Nothing is split on
   the way down, so nothing is left for recombine() to merge; the fathers
   of sliced bottom crums are split afterwards (makegappm()), since a split
   now would give the crums being walked new brothers. */
static void makegapdownpm(typecuc *father, typewid *offset, typeknives *knives, tumbler *width,
                          struct slicedfathers *sliced) {
    typewid grasp;
    typecorecrum *son, *new;
    INT blade, where0, where1;
    bool shifted = FALSE, slicedhere = FALSE;

    prologuend((typecorecrum *)father, offset, &grasp, (typedsp *)NULL);
    for (son = findleftson(father); son; son = findrightbro(son)) {
        /* The first knife before the second: a bottom crum both pass
           through is sliced at the first, and its piece beyond, the next
           son, at the second. */
        where1 = TOMYLEFT;
        where0 = whereoncrum(son, &grasp, &knives->blades[0], V);
        if (where0 == THRUME) {
            blade = 0;
        }
        else if (where0 >= ONMYRIGHTBORDER) {
            continue; /* wholly before the gap */
        }
        else {
            where1 = whereoncrum(son, &grasp, &knives->blades[1], V);
            blade = where1 == THRUME ? 1 : -1;
        }
        if (blade >= 0) {
            if (son->height > 0) {
                makegapdownpm((typecuc *)son, &grasp, knives, width, sliced);
                continue;
            }
            new = createcrum(0, (INT)father->cenftype);
            slicecbcpm(son, &grasp, new, &knives->blades[blade], V);
            ivemodified(son);
            ivemodified(new);
            slicedhere = TRUE;
            continue;
        }
        if (where1 >= ONMYRIGHTBORDER) {
            /* from the first knife on and before the second (where0 is at
               or before the son's start) */
            tumbleradd(&son->cdsp.dsas[V], width, &son->cdsp.dsas[V]);
            ++xustats.work[W_SHIFT];
            shifted = TRUE;
        }
    }
    if (slicedhere) {
        assert(sliced->n < MAXCUTS);
        sliced->father[sliced->n++] = father;
    }
    /* A shifted son's displacement is recorded in father's loaf (not
       ivemodified(son), which would have the checkpoint rewrite son's own
       sons, TODO 39); setwispnd() marks father only if its wisp changed. */
    if (shifted)
        ivemodified((typecorecrum *)father);
    (void)setwispnd(father);
}

/* Open a gap of width's V width at origin in a POOM, for an insert there:
   the crums at or past origin in its subspace are moved on by the width,
   a bottom crum across origin is sliced there.  Returns whether a crum
   was split (the tree is then to be recombined, insertnd()). */
bool makegappm(typecuc *fullcrumptr, typewid *origin, typewid *width) {
    typeknives knives;
    typewid offset, grasp, reach;
    struct slicedfathers sliced;
    bool splitsomething = FALSE;
    INT i;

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
        return (FALSE); /* this if for extensions to bc without calling cut*/
    movetumbler(&origin->dsas[V], &knives.blades[0]);
    findaddressofsecondcutforinsert(&origin->dsas[V], &knives.blades[1]);
    knives.nblades = 2;
    knives.dimension = V;
    logbertmodifiedforcrum();
    sliced.n = 0;
    makegapdownpm(fullcrumptr, &offset, &knives, &width->dsas[V], &sliced);
    for (i = 0; i < sliced.n; ++i) {
        if (splitcrumupwards(sliced.father[i]))
            splitsomething = TRUE;
    }
#if CHECK_ENF
    asserttreeisok((typecorecrum *)fullcrumptr);
#endif
#if DEBUG_ENF
    foo("leaving makegappm\n");
#endif
    return (splitsomething);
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

    if (iszerotumbler(&width->dsas[index]))
        gerror("zero width in insertmorend\n");
    makeroomonleftnd(father, offset, origin, &grasp);
    if (father->height == 1) {
        return (insertcbcnd(father, &grasp, origin, width, infoptr));
    }
    ptr = findsontoinsertundernd(father, &grasp, origin, width, index);
    /* Fixed (TODO 67): this refitted father to its sons
       (setwispupwards()) and marked ptr modified on the way back up, at
       every level: a walk over the sons of each crum on the path, and
       another over its brothers.  insertcbcnd() has refitted the crums
       above the new or extended one, up to the first whose wisp did not
       change (the rest cannot change either), and marked them modified;
       makeroomonleftnd() keeps the wisps it changes consistent. */
    return (insertmorend((typecuc *)ptr, &grasp, origin, width, infoptr, index));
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
            /* Fixed (TODO 67): this then refitted father's father again,
               and returned whether that changed its wisp -- which, after
               the refit of father and the crums above it, it cannot -- as
               whether something was split. */
            setwispupwards(father, 1);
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
