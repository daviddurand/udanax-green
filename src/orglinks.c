/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

/* orglinks.d - permutation matrix enfilade calls */
/*      xuorglinks.d - link following routines included  */

#include "xanadu.h"
#include "enf.h"
#include "engine.h"

bool appendpm(typetask *taskptr, typeisa *docisaptr, typetextset textset) {
    typeorgl orglptr;
    tumbler vsa;

    if (!findorgl(taskptr, xu.enf.granf, docisaptr, &orglptr, WRITEBERT))
        return (FALSE);
    findvsatoappend((typecorecrum *)orglptr, &vsa);
    return (doinsert(taskptr, docisaptr, &vsa, textset));
}

void findvsatoappend(typecorecrum *ptr, tumbler *vsaptr) {
    tumbler linkspacevstart;
    typewid offset, grasp, reach;

    originwisp(&offset, POOM);
    tumblerclear(vsaptr);
    tumblerclear(&linkspacevstart);
    tumblerincrement(&linkspacevstart, 0, 2, &linkspacevstart);
    tumblertag(&linkspacevstart, ROLE_VP); /* 2, the link subspace (TODO 7) */
    prologuend(ptr, &offset, &grasp, &reach);
    if (iszerolock((tumbler *)&ptr->cwid, widsize(POOM)) ||
        (tumblercmp(&grasp.dsas[V], &linkspacevstart) != LESS)) {
        tumblerincrement(vsaptr, 0, 1, vsaptr); /* no text in doc */
        tumblerincrement(vsaptr, 1, 1, vsaptr);
        tumblertag(vsaptr, ROLE_VP);
    }
    else if (tumblercmp(&reach.dsas[V], &linkspacevstart) == LESS) {
        movetumbler(&reach.dsas[V], vsaptr);
        /* no links in doc */
    }
    else {
        findnextaddressinvspace(ptr, &grasp, &linkspacevstart, vsaptr);
    }
}

void findnextaddressinvspace(typecorecrum *crumptr, typewid *offsetptr, tumbler *nextvspacestartptr,
                             tumbler *vsaptr) {
    typecorecrum *ptr;
    typewid reach, grasp;
    tumbler maxt;

    if (!(ptr = findleftson((typecuc *)crumptr)))
        return;
    tumblerclear(&maxt);
    for (; ptr; ptr = findrightbro(ptr)) {
        prologuend(ptr, offsetptr, &grasp, &reach);
        if (whereoncrum(ptr, offsetptr, nextvspacestartptr, V) == THRUME) {
            findnextaddressinvspace(ptr, &grasp, nextvspacestartptr, vsaptr);
            return;
        }
        else if (tumblercmp(&grasp.dsas[V], nextvspacestartptr) != GREATER) {
            tumblermax(&reach.dsas[V], &maxt, &maxt);
        }
    }
    movetumbler(&maxt, vsaptr);
}

bool insertpm(typetask *taskptr, tumbler *orglisa, typeorgl orgl, tumbler *vsaptr,
              typesporglset sporglset) {
    tumbler lstream, lwidth;
    type2dbottomcruminfo linfo;
    typewid crumorigin, crumwidth;
    tumbler zero;
    INT shift, inc;
    bool bother = FALSE;

#if DEBUG_LINKS
    if (debug) {
        fprintf(stderr, "\nINSERTpm  vsa ");
        dumptumbler(vsaptr);
        fprintf(stderr, "\n");
        dumpitemset((typeitemset)sporglset);
    }
#endif
    if (iszerotumbler(vsaptr)) {
#if DEBUG_LINKS
        fprintf(stderr, "insertpm inserting at 0 ---punt zzzz?");
#endif
        return (FALSE);
    }
    tumblerclear(&zero);
    if (tumblercmp(vsaptr, &zero) == LESS)
        gerror("insertpm called with negative vsa.\n");
    logbertmodified(orglisa, taskptr->connection);
    for (; sporglset; sporglset = (typesporglset)sporglset->xxxxsporgl.next) {
        unpacksporgl(sporglset, &lstream, &lwidth, &linfo);
#if DEBUG_LINKS
        footumbler("lstream = ", &lstream);
#endif
        movetumbler(&lstream, &crumorigin.dsas[I]);
#if DEBUG_LINKS
        footumbler("lwidth = ", &lwidth);
#endif
        movetumbler(&lwidth, &crumwidth.dsas[I]);
#if DEBUG_LINKS
        footumbler("vsaptr = ", vsaptr);
#endif
        movetumbler(vsaptr, &crumorigin.dsas[V]);
        /*I'm suspissious of this shift <reg> 3/1/85 zzzz*/
        shift = tumblerlength(vsaptr) - 1;
        /* The V width is rebuilt from the I width via tumblerintdiff, which
         * yields its single digit: the I width must be one-story.
         * Fixed: a client's I-span (COPY, CREATELINK) could reach here with
         * a width across several levels; docopy() and docreatelink() now
         * refuse those (ispanwidthsok()).  Widths from V-specs come from POOM
         * crums and are one-story. */
        /* the new crum's roles (TODO 7; CHECK_TUMBLER asserts that each
           is of its role) */
        tumblertag(&crumorigin.dsas[V], ROLE_VP);
        tumblertag(&crumorigin.dsas[I], ROLE_IA);
        tumblertag(&crumwidth.dsas[I], ROLE_ID);
#if CHECK_TUMBLER
        asserttumbler(tumblerlength(vsaptr) == 2, vsaptr,
                      "insertpm: a V-position subspace.position");
        asserttumbler(!lwidth.sign && is1story(&lwidth), &lwidth, "insertpm: a one-story I-width");
#endif
        inc = tumblerintdiff(&lwidth, &zero);
        tumblerincrement(&zero, shift, inc, &crumwidth.dsas[V]);
        tumblertag(&crumwidth.dsas[V], ROLE_VD);
#if CHECK_TUMBLER
        /* the POOM invariant: as many positions as atoms */
        asserttumbler(lastdigitintumbler(&crumwidth.dsas[I]) ==
                          lastdigitintumbler(&crumwidth.dsas[V]),
                      &crumwidth.dsas[V], "insertpm: V-width counts as the I-width");
#endif
#if DEBUG_LINKS
        footumbler("crumwidth = ", &crumwidth.dsas[V]);
#endif
        if (iszerotumbler(&crumwidth.dsas[V]))
            gerror("crum width 0 in insertpm\n");
#if DEBUG_LINKS
        if (debug) {
            fprintf(stderr, "    crumorigin: ");
            dumpwid(&crumorigin, POOM);
            fprintf(stderr, "    crumwidth: ");
            dumpwid(&crumwidth, POOM);
        }
#endif
        if (insertnd(taskptr, (typecuc *)orgl, &crumorigin, &crumwidth, &linfo, V))
            bother = TRUE;
        /**/ tumbleradd(vsaptr, &crumwidth.dsas[V], vsaptr);
    }
    if (bother) /* once for all the pieces (insertnd()) */
        recombine((typecuc *)orgl);
    return (TRUE);
}

bool rearrangepm(typetask *taskptr, tumbler *docisaptr, typeorgl docorgl, typecutseq *cutseqptr) {
    rearrangend((typecuc *)docorgl, cutseqptr, V);
    logbertmodified(docisaptr, taskptr->connection);
    return (TRUE);
}

bool deletevspanpm(typetask *taskptr, tumbler *docisaptr, typeorgl docorgl, typevspan *vspanptr) {
    if (iszerotumbler(&vspanptr->width))
        return (FALSE);
    deletend((typecuc *)docorgl, &vspanptr->stream, &vspanptr->width, V);
    logbertmodified(docisaptr, taskptr->connection);
    return (TRUE);
}

bool retrievedocumentpartofvspanpm(typeorgl orgl, typevspan *vspanptr) { /* this is a kluge*/
    vspanptr->next = NULL;
    vspanptr->itemid = VSPANID;
    /* the root's dsp from the origin: a V-position (TODO 7) */
    tumblerfromorigin(&((typecuc *)orgl)->cdsp.dsas[V], ROLE_VP, &vspanptr->stream);
    movetumbler(&((typecuc *)orgl)->cwid.dsas[V], &vspanptr->width);
    return (TRUE);
}

bool retrievevspanpm(typeorgl orgl, typevspan *vspanptr) {
    vspanptr->next = NULL;
    vspanptr->itemid = VSPANID;
    /* the root's dsp from the origin: a V-position (TODO 7) */
    tumblerfromorigin(&((typecuc *)orgl)->cdsp.dsas[V], ROLE_VP, &vspanptr->stream);
    movetumbler(&((typecuc *)orgl)->cwid.dsas[V], &vspanptr->width);
    return (TRUE);
}

bool retrievevspansetpm(typetask *taskptr, typeorgl orgl, typevspanset *vspansetptr) {
    tumbler voffset;

    tumblerclear(&voffset);
    tumblertag(&voffset, ROLE_VP); /* the origin (TODO 7) */
    *vspansetptr = NULL;
    walkorglonvpm(taskptr, (typecorecrum *)orgl, &voffset, vspansetptr);
    cleanupvspanlist(vspansetptr);
    return (TRUE);
}

void walkorglonvpm(typetask *taskptr, typecorecrum *crumptr, tumbler *voffset,
                   typevspanset *vspansetptr) {
    typecorecrum *ptr;
    typevspan vspan;
    tumbler localvoffset;

    if (is1story(&crumptr->cwid.dsas[V])) {
        vspan.itemid = VSPANID;
        tumbleradd(voffset, &crumptr->cdsp.dsas[V], &vspan.stream);
        movetumbler(&crumptr->cwid.dsas[V], &vspan.width);
        vspan.next = NULL;
        putvspaninlist(taskptr, &vspan, vspansetptr);
    }
    else {
        tumbleradd(voffset, &crumptr->cdsp.dsas[V], &localvoffset);
        for (ptr = findleftson((typecuc *)crumptr); ptr; ptr = findrightbro(ptr)) {
            walkorglonvpm(taskptr, ptr, &localvoffset, vspansetptr);
        }
    }
}

typevspan *makevspan(typetask *taskptr, typevspan *spanptr, typevspan *nextspan) {
    typevspan *ret;

    ret = (typevspan *)taskalloc(taskptr, sizeof(typevspan));
    movetumbler(&spanptr->stream, &ret->stream);
    movetumbler(&spanptr->width, &ret->width);
    ret->itemid = VSPANID;
    ret->next = nextspan;
    return (ret);
}

/* Fixed: after merging a span with the next one, the loop stepped to the
   span after that without comparing it with the merged span, so of three
   or more adjacent spans only pairs were merged (RETRIEVEDOCVSPANSET gave
   a document's text as 1.1+0.25 and 1.26+0.7 instead of 1.1+0.32).  The
   list is sorted (putvspaninlist()); a span that has absorbed its
   successor is compared again with the new successor. */
void cleanupvspanlist(typevspanset *vspansetptr) {
    typevspan *ptr;
    tumbler spanend;

    for (ptr = *vspansetptr; ptr && ptr->next;) {
        tumbleradd(&ptr->stream, &ptr->width, &spanend);
        if (tumblereq(&spanend, &ptr->next->stream)) {
            tumbleradd(&ptr->width, &ptr->next->width, &ptr->width);
            ptr->next = ptr->next->next;
        }
        else {
            ptr = ptr->next;
        }
    }
}

void putvspaninlist(typetask *taskptr, typevspan *spanptr, typevspanset *spansetptr) {
    typevspan *ptr, *last;
    tumbler newspanend, oldspanend;
    INT startcmp, endcmp, spancmp;

    ptr = *spansetptr;
    last = NULL;
    if (!ptr) {
        *spansetptr = makevspan(taskptr, spanptr, (typevspan *)NULL);
        return;
    }
    for (; ptr; last = ptr, ptr = ptr->next) {
        tumbleradd(&spanptr->stream, &spanptr->width, &newspanend);
        tumbleradd(&ptr->stream, &ptr->width, &oldspanend);
        spancmp = tumblercmp(&spanptr->stream, &oldspanend);
        if (!spancmp) {
            tumbleradd(&ptr->width, &spanptr->width, &ptr->width);
            return;
        }
        else if (spancmp == GREATER)
            continue;
        spancmp = tumblercmp(&ptr->stream, &newspanend);
        if (!spancmp) {
            movetumbler(&spanptr->stream, &ptr->stream);
            tumbleradd(&spanptr->width, &ptr->width, &ptr->width);
            return;
        }
        else if (spancmp == GREATER) {
            if (ptr != *spansetptr)
                last->next = makevspan(taskptr, spanptr, ptr);
            else
                *spansetptr = makevspan(taskptr, spanptr, ptr);
            return;
        }
        startcmp = tumblercmp(&spanptr->stream, &ptr->stream);
        endcmp = tumblercmp(&newspanend, &oldspanend);
        if (startcmp > LESS && endcmp < GREATER)
            return;
        switch (startcmp) {
            case EQUAL:
                if (endcmp == GREATER)
                    movetumbler(&spanptr->width, &ptr->width);
                return;
            case LESS:
                movetumbler(&spanptr->stream, &ptr->stream);
                if (endcmp == GREATER)
                    movetumbler(&spanptr->width, &ptr->width);
                else
                    tumblersub(&oldspanend, &spanptr->stream, &ptr->width);
                break;
            case GREATER:
                if (endcmp == GREATER) {
                    tumblersub(&newspanend, &ptr->stream, &ptr->width);
                    return;
                    break;
                }
        }
    }
    last->next = makevspan(taskptr, spanptr, (typevspan *)NULL);
}

typevspanset *ispan2vspanset(typetask *taskptr, typeorgl orgl, typeispan *ispanptr,
                             typevspanset *vspansetptr) {

    return permute(taskptr, orgl, ispanptr, I, vspansetptr, V);
}

typeispanset *vspanset2ispanset(typetask *taskptr, typeorgl orgl, typevspanset vspanptr,
                                typeispanset *ispansetptr) {

    return permute(taskptr, orgl, vspanptr, V, ispansetptr, I);
}

typespanset *permute(typetask *taskptr, typeorgl orgl, typespanset restrictionspanset,
                     INT restrictionindex, typespanset *targspansetptr, INT targindex) {
    typespanset *save;
    save = targspansetptr;
#if DEBUG_LINKS
    foo("entering permute\n");
    foospanset("targspanset ", *targspansetptr);
    foospanset("restrictionset is ", restrictionspanset);
#endif
    for (; restrictionspanset; restrictionspanset = restrictionspanset->next) {
        targspansetptr = span2spanset(taskptr, orgl, restrictionspanset, restrictionindex,
                                      targspansetptr, targindex);
    }
#if DEBUG_LINKS
    foospanset("leaving permute\n", *save);
    /*checkpointer ("targspansetptr(permute): ", targspansetptr);*/
#endif
    return (save);
}

typespanset *span2spanset(typetask *taskptr, typeorgl orgl, typespanset restrictionspanptr,
                          INT restrictionindex, typespanset *targspansetptr, INT targindex) {
    typecontext *context, *c;
    typespan foundspan;
    typespan *nextptr = NULL; /* set whenever context != NULL */
#if DEBUG_LINKS
    foo("entering span2spanset\n");
#endif

    context = retrieverestricted((typecuc *)orgl, restrictionspanptr, restrictionindex,
                                 (typespan *)NULL, targindex, (typeisa *)NULL);
#if DEBUG_LINKS
    foocontextlist("in sapan2spanset after retrieverestrictec context =", context);
#endif
    /* appended at the end of the list, found once (onitemlist() looked for
       it for every span: quadratic in the spans) */
    while (*targspansetptr)
        targspansetptr = &(*targspansetptr)->next;
    for (c = context; c; c = c->nextcontext) {
#if DEBUG_LINKS
        foocontext("in span2spanset loop  ", c);
#endif
        context2span(c, restrictionspanptr, restrictionindex, &foundspan, targindex);
        nextptr = (typespan *)taskalloc(taskptr, sizeof(typespan));
        *nextptr = foundspan;
        nextptr->next = NULL;
        *targspansetptr = nextptr;
        targspansetptr = &nextptr->next;
    }
    if (!context) {
        return (targspansetptr);
    }
#if DEBUG_LINKS
    foocontext("leaving span2spanset returning context = \n", context);
#endif
    contextfree(context);
    return (&nextptr->next);
}

typeitem *onitemlist(typetask *taskptr, typeitem *itemptr, typeitemset *itemsetptr) {
    typeitem *temp, *newitem;
    /*foo("entering onitemlist\n");*/
    if (!itemsetptr)
        gerror("Null itemsetptr\n");
    if (!itemptr)
        gerror("Null itemptr\n");
    switch (((typeitemheader *)itemptr)->itemid) { /* allocate and copy to proper sized item*/
        case TEXTID:
            newitem = (typeitem *)taskalloc(taskptr, sizeof(typetext));
            movmem(itemptr, newitem, sizeof(typetext));
            break;
        case ISPANID:
            newitem = (typeitem *)taskalloc(taskptr, sizeof(typeispan));
            movmem(itemptr, newitem, sizeof(typeispan));
            break;

        case VSPANID:
            newitem = (typeitem *)taskalloc(taskptr, sizeof(typevspan));
            movmem(itemptr, newitem, sizeof(typevspan));
            break;

        case VSPECID:
            newitem = (typeitem *)taskalloc(taskptr, sizeof(typevspec));
            movmem(itemptr, newitem, sizeof(typevspec));
            break;

        case NODEID:
            newitem = (typeitem *)taskalloc(taskptr, sizeof(typeboolsetnode));
            movmem(itemptr, newitem, sizeof(typeboolsetnode));
            break;

        case ADDRESSID: /* also LINKID*/
            newitem = (typeitem *)taskalloc(taskptr, sizeof(typeaddress));
            movmem(itemptr, newitem, sizeof(typeaddress));
            break;

        case SPORGLID: /* zzz kluge sporglitem is union sporgl is struct which should i use here i.e. how is this used and set  in fact sporgl happens to be big member in union but this is troubles me  REG 1/5/86*/
            newitem = (typeitem *)taskalloc(taskptr, sizeof(typesporglitem));
            movmem(itemptr, newitem, sizeof(typesporglitem));
            break;

        default:
            gerror("improper item");
    }
    ((typeitemheader *)newitem)->next = NULL;
    if (*itemsetptr == NULL) {
        *itemsetptr = newitem;
    }
    else {
        /* this loop advances the ptr ot the end of the list */
        for (temp = *itemsetptr;
#if CHECK_LINKS
             checkitem("onitem2.5: ", temp),
            checkitem("onitem2.75: ", (typeitem *)(((typeitemheader *)temp)->next)),
#endif
            temp && ((typeitemheader *)temp)->next;
             temp = (typeitem *)((typeitemheader *)temp)->next) {
#if CHECK_LINKS
            if (debug) {
                checkitem("onitem3: ", temp);
            }
#endif
        }
        ((typeitemheader *)temp)->next = (typeitemheader *)newitem;
    }
    return (newitem);
}

bool isemptyorgl(typeorgl fullcrumptr) {
    return (iszerolock((tumbler *)&((typecuc *)fullcrumptr)->cwid, widsize(POOM)) &&
            iszerolock((tumbler *)&((typecuc *)fullcrumptr)->cdsp, dspsize(POOM)));
}
