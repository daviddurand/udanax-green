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

/* Open a gap of width's V width at origin in a POOM, for an insert there:
   the crums at or past origin in its subspace are moved on by the width,
   a bottom crum across origin is sliced there.  Returns whether a crum
   was split (the tree is then to be recombined, insertnd()). */
bool makegappm(typecuc *fullcrumptr, typewid *origin, typewid *width) {
    typedescent edit;
    typewid offset, grasp, reach;

#if DEBUG_ENF
    foo("makegappm\n");
#endif
#if CHECK_ENF
    checkwholesubtree(fullcrumptr);
#endif
    originwisp(&offset, POOM);
    /* fullcrum alway has zero offset */
    prologuend((typecorecrum *)fullcrumptr, &offset, &grasp, &reach);
    if (iszerotumbler(&fullcrumptr->cwid.dsas[V]) ||
        tumblercmp(&origin->dsas[V], &grasp.dsas[V]) == LESS ||
        tumblercmp(&origin->dsas[V], &reach.dsas[V]) != LESS)
        return (FALSE); /* this if for extensions to bc without calling cut*/
    /* The crums from origin up to the start of the next subspace move on
       by the width; a bottom crum across either knife is sliced there. */
    movetumbler(&origin->dsas[V], &edit.knives.blades[0]);
    findaddressofsecondcutforinsert(&origin->dsas[V], &edit.knives.blades[1]);
    edit.knives.nblades = 2;
    edit.knives.dimension = V;
    edit.action[0] = SECTIONSTAYS;
    edit.action[1] = SECTIONSHIFTS;
    movetumbler(&width->dsas[V], &edit.shift[1]);
    edit.action[2] = SECTIONSTAYS;
    edit.closesgap = FALSE;
    /* The content goes into the gap, in the leaf whose crum was sliced at
       origin as a rule, and insertcbcnd() splits that leaf if it must; so
       the gap does not (a sons' size is a walk over them).  A leaf left
       over-full otherwise is split before it is written (fitsubtree()). */
    edit.insertfollows = TRUE;
    return (editbydescentpm(fullcrumptr, &edit));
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
    originwisp(&offset, (INT)father->cenftype);
    return (insertmorend(father, &offset, origin, width, infoptr, index));
}

void firstinsertionnd(typecuc *father, typewid *origin, typewid *width,
                      type2dbottomcruminfo *infoptr) {
    typecorecrum *ptr;

    ptr = findleftson(father);
    /* REVIEW(c17): origin is a point of each dimension's space (an
       I-address, a V-position or a span key), copied with its role into a
       crum's displacement, which docs/tumblers.md 7.4 says is tagged a
       displacement (dimrole()).  The value is right (the father, the apex,
       is at the origin), but the point role spreads to the apex's dsp
       when it is refitted (setwispnd(): the father's dsp plus the sons'
       minimum), so a POOM's or the spanfilade's apex often has a dsp
       tagged IA, VP or SK, and comparing the apex's dsp with a
       displacement fails CHECK_TUMBLER's role check.  Nothing wrong is
       computed: only the tags. */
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
    typedsp originrel;
    bool splitsomething, fatherwasreserved;

#if DEBUG_ENF
    foo("insertcbcnd\n");
#endif
    /* origin relative to father's grasp, for all the sons (as
       whereonson()): makeroomonleftnd() has put the grasp at or before it */
    dspsub(origin, grasp, &originrel, (INT)father->cenftype);
    for (ptr = findleftson(father); ptr; ptr = findrightbro(ptr)) {
#if CHECK_ENF
        {
            typedsp sgrasp, sreach;

            prologuend(ptr, grasp, &sgrasp, &sreach);
            if (isanextensionnd((typecbc *)ptr, &originrel, infoptr) !=
                (tumblereq(&infoptr->homedoc, &((type2dcbc *)ptr)->c2dinfo.homedoc) &&
                 lockeq(sreach.dsas, origin->dsas, (unsigned)dspsize(ptr->cenftype))))
                gerror("insertcbcnd: an extension relative to the grasp is not one\n");
        }
#endif
        if (isanextensionnd((typecbc *)ptr, &originrel, infoptr)) {
            dspadd(&ptr->cwid, width, &ptr->cwid, (INT)father->cenftype);
            ivemodified(ptr);
            /* Fixed (TODO 67): this then refitted father's father again,
               and returned whether that changed its wisp -- which, after
               the refit of father and the crums above it, it cannot -- as
               whether something was split.  The crums above only grow
               (growwispupwards()). */
            growwispupwards(ptr);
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
    /* The crums above only grow: makeroomonleftnd() has widened them
       leftwards to origin, so new's displacement is not negative. */
    growwispupwards(new);
    splitsomething = splitcrumupwards(father);
    unreserve(new);
    if (!fatherwasreserved)
        unreserve((typecorecrum *)father);
    return (splitsomething);
}

typecorecrum *findsontoinsertundernd(typecuc *father, typedsp *grasp, typewid *origin,
                                     typewid *width, INT index) {
    typecorecrum *ptr, *nearestonleft;
    tumbler spanend, originrel, spanendrel;

    if (iszerotumbler(&width->dsas[index]))
        gerror("width is zero in findsontoinsertundernd\n");
    tumbleradd(&origin->dsas[index], &width->dsas[index], &spanend);
    /* origin and the span's end relative to father's grasp, once for all
       the sons (whereonson()) */
    tumblersub(&origin->dsas[index], &grasp->dsas[index], &originrel);
    tumblersub(&spanend, &grasp->dsas[index], &spanendrel);
    ptr = nearestonleft = findleftson(father);
    for (; ptr; ptr = findrightbro(ptr)) {
#if CHECK_ENF
        {
            tumbler sonstart;

            tumbleradd(&grasp->dsas[index], &ptr->cdsp.dsas[index], &sonstart);
            if ((tumblercmp(&sonstart, &origin->dsas[index]) != GREATER) !=
                    (tumblercmp(&ptr->cdsp.dsas[index], &originrel) != GREATER) ||
                whereonson(ptr, &originrel, index) !=
                    whereoncrum(ptr, grasp, &origin->dsas[index], index) ||
                whereonson(ptr, &spanendrel, index) != whereoncrum(ptr, grasp, &spanend, index))
                gerror("findsontoinsertundernd: relative to the grasp is elsewhere\n");
            xustats.work[W_WHERE] -= 4; /* the check's calls */
        }
#endif
        if (tumblercmp(&ptr->cdsp.dsas[index], &originrel) != GREATER &&
            tumblercmp(&ptr->cdsp.dsas[index], &nearestonleft->cdsp.dsas[index]) != LESS) {
            nearestonleft = ptr;
        }
        if (whereonson(ptr, &originrel, index) >= ONMYLEFTBORDER &&
            whereonson(ptr, &spanendrel, index) <= ONMYRIGHTBORDER)
            return (ptr);
    }
    return (nearestonleft);
}

/* Does ptr end where the new content starts, in every dimension (originrel:
   origin relative to the grasp of ptr's father, as whereonson()), and
   come from the same home document?  Then the content extends it. */
bool isanextensionnd(typecbc *ptr, typedsp *originrel, type2dbottomcruminfo *infoptr) {
    tumbler reach;
    INT i;

    if (!tumblereq(&infoptr->homedoc, &((type2dcbc *)ptr)->c2dinfo.homedoc))
        return (FALSE);
    for (i = 0; i < dspsize(ptr->cenftype); ++i) {
        tumbleradd(&ptr->cdsp.dsas[i], &ptr->cwid.dsas[i], &reach);
        if (!tumblereq(&reach, &originrel->dsas[i]))
            return (FALSE);
    }
    return (TRUE);
}
