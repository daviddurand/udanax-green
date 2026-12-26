/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* Xanadu Back-end routines to handle sporgls */

#include "xanadu.h"
#include "enf.h"

bool specset2sporglset(typetask *taskptr, typespecset specset, typesporglset *sporglsetptr,
                       int type) {

    typeispan *ispan;

    *sporglsetptr = NULL;
    for (; specset; specset = (typespecset)((typeitemheader *)specset)->next) {
        if (((typeitemheader *)specset)->itemid == ISPANID) {
            /* Fixed: the caller's I-span item was spliced into the result in
             * place, so a following V-spec's sporgls (or the final NULL)
             * overwrote its ->next and changed the caller's specset.  It is
             * copied now.  (No caller reads its specset again, so nothing
             * showed.) */
            ispan = (typeispan *)taskalloc(taskptr, sizeof(typesporglitem));
            movmem(specset, ispan, sizeof(typeispan));
            ispan->next = NULL;
            *sporglsetptr = (typesporglset)ispan;
            sporglsetptr = (typesporglset *)&ispan->next;
        }
        else if (((typeitemheader *)specset)->itemid == VSPECID) {

            if (!(sporglsetptr =
                      vspanset2sporglset(taskptr, &((typevspec *)specset)->docisa,
                                         ((typevspec *)specset)->vspanset, sporglsetptr, type))) {
                return (FALSE);
            }
        }
    }
    *sporglsetptr = NULL;

    return (TRUE);
}

typesporglset *vspanset2sporglset(typetask *taskptr, typeisa *docisa, typevspanset vspanset,
                                  typesporglset *sporglsetptr, int type) {
    typeorgl orgl;
    typesporgl *sporglset;
    typeispanset ispanset;

    ispanset = NULL;
    if (!findorgl(taskptr, granf, docisa, &orgl, type)) {
        return (NULL);
    }
    /* REVIEW(c17): vspanset2ispanset() (permute()) converts the V-span it is
     * given and every one after it in the chain, and it is called for each
     * V-span, so the k-th V-span is converted k times.  A V-spec of 3 spans
     * in CREATELINK makes an end of 6 pieces (1.1, 1.3, 1.5, 1.3, 1.5,
     * 1.5), which FOLLOWLINK and RETRIEVEENDSETS then report. */
    for (; vspanset; vspanset = vspanset->next) {
        (void)vspanset2ispanset(taskptr, orgl, vspanset, &ispanset);
        for (; ispanset; ispanset = ispanset->next) {
            sporglset = (typesporgl *)taskalloc(taskptr, sizeof(typesporgl));
            sporglset->itemid = SPORGLID;
            sporglset->next = NULL;
            movetumbler(docisa, &sporglset->sporgladdress);
            movetumbler(&ispanset->stream, &sporglset->sporglorigin);
            movetumbler(&ispanset->width, &sporglset->sporglwidth);
            *sporglsetptr = (typesporglset)sporglset;
            sporglsetptr = (typesporglset *)&sporglset->next;
        }
    }
    /* note that this returns the LAST sporgl alloced this is ok
     the returned value gets passed back to here to be used
     for a linked list
     */
    return (sporglsetptr);
}

bool link2sporglset(typetask *taskptr, typeisa *linkisa, typesporglset *sporglsetptr, INT whichend,
                    int type) {
    typeorgl orgl;
    tumbler zero;
    typevspan vspan;
    typecontext *context, *c;
    typesporgl *sporglptr;

    if (!findorgl(taskptr, granf, linkisa, &orgl, type)) {
        return (FALSE);
    }
    tumblerclear(&zero);
    tumblerincrement(&zero, 0, whichend, &vspan.stream);
    tumblerincrement(&zero, 0 /*1*/, 1, &vspan.width);
    if (context =
            retrieverestricted((typecuc *)orgl, &vspan, V, (typespan *)NULL, I, (typeisa *)NULL)) {
        for (c = context; c; c = c->nextcontext) {
            sporglptr = (typesporgl *)taskalloc(taskptr, sizeof(typesporgl));
            contextintosporgl((type2dcontext *)c, (tumbler *)NULL, sporglptr, I);
            *sporglsetptr = (typesporglset)sporglptr;
            sporglsetptr = (typesporglset *)&sporglptr->next;
        }
        contextfree(context);
        return (TRUE);
    }
    else {
        /* REVIEW(c17): an end with no pieces (e.g. a link made without a
         * three-end) is reported as a failure, the same as a link that does
         * not exist: FOLLOWLINK of it replies "?" instead of an empty set. */
        return (FALSE);
    }
}

/* REVIEW(c17): every sporgl of the set is converted through the POOM of
 * `homedoc` and labelled with it, because the per-sporgl address is commented
 * out here and in linksporglset2vspec() and sporglset2vspanset().  dofollowlink()
 * passes the FIRST sporgl's document, so FOLLOWLINK of an end that spans two
 * documents (doc1 1.1+5 and doc2 1.1+3) returns doc1 twice: 1.1+5, then 1.1+3
 * looked up in doc1 -- wrong spans, or none -- and doc2 is never named.
 * (Cf. the note in spanf1.c for RETRIEVEENDSETS.) */
bool linksporglset2specset(typetask *taskptr, typeisa *homedoc, typesporglset sporglset,
                           typespecset *specsetptr, int type) {
    typespecset specset;

    *specsetptr = NULL;
    for (; sporglset; sporglset = (typesporglset)((typeitemheader *)sporglset)->next) {
        /* Fixed: allocated sizeof(typevspec), but the ISPANID branch writes a
         * (larger) typeispan, overrunning the allocation.  typespec is the union. */
        specset = (typespecset)taskalloc(taskptr, sizeof(typespec));
        if (iszerotumbler(&((typesporgl *)sporglset)->sporgladdress)) {
            if (iszerotumbler(&((typesporgl *)sporglset)->sporglwidth))
                gerror("zero wid I span in linksporglset2specset\n");
            ((typeitemheader *)specset)->itemid = ISPANID;
            movetumbler(&((typesporgl *)sporglset)->sporglorigin, &((typeispan *)specset)->stream);
            movetumbler(&((typesporgl *)sporglset)->sporglwidth, &((typeispan *)specset)->width);
        }
        else {
            linksporglset2vspec(taskptr, homedoc, &sporglset, (typevspec *)specset, type);
        }
        ((typeitemheader *)specset)->next = NULL;
        *specsetptr = specset;
        specsetptr = (typespecset *)&((typeitemheader *)specset)->next;
    }
    return (TRUE);
}

/* leaves sporglsetptr on last sporgl processed, NOT next to be processed */

void linksporglset2vspec(typetask *taskptr, typeisa *homedoc, typesporglset *sporglsetptr,
                         typevspec *specptr, int type) {
    specptr->itemid = VSPECID;
    specptr->next = NULL;
    movetumbler(homedoc /*&sporglset->sporgladdress*/, &specptr->docisa);
    specptr->vspanset = NULL;
    sporglset2vspanset(taskptr, homedoc, sporglsetptr, &specptr->vspanset, type);
}

/* leaves sporglsetptr on last sporgl processed, NOT next to be processed */

void sporglset2vspanset(typetask *taskptr, typeisa *homedoc, typesporglset *sporglsetptr,
                        typevspanset *vspansetptr, int type) {
    typeorgl orgl;
    typeispan ispan;
    typesporgl *sporglptr;

    sporglptr = (typesporgl *)*sporglsetptr;
    /* Fixed: findorgl's result was ignored, so on failure ispan2vspanset ran on
     * an uninitialized orgl pointer.  Now nothing is added to the vspanset. */
    if (!findorgl(taskptr, granf, homedoc /*&sporglptr->sporgladdress*/, &orgl, type))
        return;
    ispan.itemid = ISPANID;
    ispan.next = NULL;
    movetumbler(&sporglptr->sporglorigin, &ispan.stream);
    movetumbler(&sporglptr->sporglwidth, &ispan.width);
    vspansetptr = ispan2vspanset(taskptr, orgl, &ispan, vspansetptr);
    for (;;) {
        sporglptr = sporglptr->next;
        if (!sporglptr || !(sporglptr->itemid == SPORGLID) ||
            !tumblereq(&((typesporgl *)sporglptr)->sporgladdress,
                       &((typesporgl *)(*sporglsetptr))->sporgladdress))
            return;
        *sporglsetptr = (typesporglset)sporglptr;
        movetumbler(&sporglptr->sporglorigin, &ispan.stream);
        if (iszerotumbler(&sporglptr->sporglwidth))
            gerror("2 sporgl ispan width 0 in sporglset2vspanset\n");
        movetumbler(&sporglptr->sporglwidth, &ispan.width);
        vspansetptr = ispan2vspanset(taskptr, orgl, &ispan, vspansetptr);
    }
}

void unpacksporgl(typesporglset sporglptr, tumbler *streamptr, tumbler *widthptr,
                  type2dbottomcruminfo *infoptr) {
    if (((typeitemheader *)sporglptr)->itemid == ISPANID) {
        movetumbler(&((typeispan *)sporglptr)->stream, streamptr);
        movetumbler(&((typeispan *)sporglptr)->width, widthptr);
        tumblerclear(&infoptr->homedoc);
    }
    else if (((typeitemheader *)sporglptr)->itemid == SPORGLID) {
        movetumbler(&((typesporgl *)sporglptr)->sporglorigin, streamptr);
        movetumbler(&((typesporgl *)sporglptr)->sporglwidth, widthptr);
        movetumbler(&((typesporgl *)sporglptr)->sporgladdress,
                    &infoptr->homedoc /* should be sourcedoc */);
    }
    /* Fixed: a bad itemid used to print a message and carry on with the
     * outputs unset (often uninitialized); it is now fatal like the other
     * consistency checks here. */
    else {
        gerror("unpacksporgl - bad itemid\n");
    }
    if (iszerotumbler(widthptr)) {
#if DEBUG_LINKS
        fprintf(stderr, "sporglitemid = %d\n", ((typeitemheader *)sporglptr)->itemid);
#endif
        qerror("zero width in unpacksporgl\n");
    }
}

void contextintosporgl(type2dcontext *context, tumbler *linkid, typesporgl *sporglptr, INT index) {
    sporglptr->itemid = SPORGLID;
    sporglptr->next = NULL;
    movetumbler(/*linkid*/ &context->context2dinfo.homedoc, &sporglptr->sporgladdress);
    /* ^^^^^ zzz foo kluge 11/23/84 ^^^^^ */
    movetumbler(&context->totaloffset.dsas[index], &sporglptr->sporglorigin);
    if (iszerotumbler(&context->contextwid.dsas[index])) {
        gerror("zero wid in contextintosporgl");
    }
    movetumbler(&context->contextwid.dsas[index], &sporglptr->sporglwidth);
}

/* The links with an end of type `spantype` overlapping the sporgls, whose
   address lies in one of the I-spans of `homeset`; all of them if there is
   no home set.
   Fixed: the home set was ignored (`TRUE ||` made every call search the
   default range, span keys from `spantype` to `spantype + 0.100`, and
   findlinksfromtothree() passed NULL), so FINDLINKSFROMTOTHREE and its
   count and next-N variants returned links outside the home set; and the
   default range left out links whose address starts with a digit of 100
   or more.  Without a home set the whole range of `spantype` is searched
   now (behaviour change). */
void sporglset2linkset(typetask *taskptr, typecuc *spanfptr, typesporglset sporglset,
                       typelinkset *linksetptr, typeispan *homeset, INT spantype) {
    typespan range;

    *linksetptr = NULL;
    if (!homeset) {
        tumblerclear(&range.stream);
        tumblerclear(&range.width);
        range.stream.mantissa[0] = spantype;
        range.width.mantissa[0] = 1;
        range.next = NULL;
        sporglset2linksetinrange(taskptr, spanfptr, sporglset, linksetptr, &range);
        return;
    }
    for (; homeset; homeset = homeset->next) {
        prefixtumbler(&homeset->stream, spantype, &range.stream);
        prefixtumbler(&homeset->width, 0, &range.width);
        range.next = NULL;
        sporglset2linksetinrange(taskptr, spanfptr, sporglset, linksetptr, &range);
    }
}

/* Add to the link set the links whose span key (span type, then link
   address) lies in `range` and that have an end overlapping the sporgls. */
void sporglset2linksetinrange(typetask *taskptr, typecuc *spanfptr, typesporglset sporglset,
                              typelinkset *linksetptr, typespan *range) {
    typecontext *context, *c;
    typeisa linksa;

    for (; sporglset; sporglset = (typesporglset)((typeitemheader *)sporglset)->next) {
        context = retrieverestricted(spanfptr, (typespan *)sporglset, SPANRANGE, range, ORGLRANGE,
                                     (typeisa *)NULL);
        for (c = context; c; c = c->nextcontext) {
            beheadtumbler(&c->totaloffset.dsas[ORGLRANGE], &linksa);
            onlinklist(taskptr, linksetptr, &linksa);
        }
        contextfree(context);
    }
}
