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

    *sporglsetptr = NULL;
    for (; specset; specset = (typespecset)((typeitemheader *)specset)->next) {
        if (((typeitemheader *)specset)->itemid == ISPANID) {
            /* REVIEW(c17): the caller's ISPANID item is spliced into the result list in place,
             * so the next "*sporglsetptr = ..." (from a following VSPECID, or the final NULL)
             * overwrites that item's ->next and corrupts/truncates the caller's specset. */
            *sporglsetptr = (typesporglset)specset;
            sporglsetptr = (typesporglset *)&((typeitemheader *)specset)->next;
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
        return (FALSE);
    }
}

bool linksporglset2specset(typetask *taskptr, typeisa *homedoc, typesporglset sporglset,
                           typespecset *specsetptr, int type) {
    typespecset specset;

    *specsetptr = NULL;
    for (; sporglset; sporglset = (typesporglset)((typeitemheader *)sporglset)->next) {
        /* REVIEW(c17): allocates sizeof(typevspec) but the ISPANID branch writes it as a
         * typeispan, which is larger (two tumblers vs. one tumbler + pointer: ~128 vs ~80
         * bytes on LP64, ~112 vs ~64 on ILP32), so ->width is written past the end of the
         * allocation (heap overrun).  Should be sizeof(typespec). */
        specset = (typespecset)taskalloc(taskptr, sizeof(typevspec));
        if (iszerotumbler(&((typesporgl *)sporglset)->sporgladdress)) {
            if (iszerotumbler(&((typesporgl *)sporglset)->sporglwidth))
#ifndef DISTRIBUTION
                gerror("zero wid I span in linksporglset2specset\n");
#else
                gerror("");
#endif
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
    /*  typesporglset sporglset;

     sporglset = *sporglsetptr;*/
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
    /*  tumbler zero; */
    typesporgl *sporglptr;

    sporglptr = (typesporgl *)*sporglsetptr;
    /*  tumblerclear (&zero); */
    /* REVIEW(c17): findorgl's result is ignored; on failure (non-DISTRIBUTION build)
     * it returns FALSE without setting orgl, so ispan2vspanset below runs on an
     * uninitialized orgl pointer. */
    (void)findorgl(taskptr, granf, homedoc /*&sporglptr->sporgladdress*/, &orgl, type);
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
#ifndef DISTRIBUTION
            gerror("2 sporgl ispan width 0 in sporglset2vspanset\n");
#else
            gerror("");
#endif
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
    /* REVIEW(c17): on a bad itemid nothing is stored, so *streamptr, *widthptr and
     * infoptr->homedoc keep whatever the caller had (often uninitialized) and the
     * iszerotumbler(widthptr) test below reads them. */
    else {
#ifndef DISTRIBUTION
        fprintf(stderr, "unpacksporgl - bad itemid\n");
#else
        ;
#endif
    }
    if (iszerotumbler(widthptr)) {
#ifndef DISTRIBUTION
        fprintf(stderr, "sporglitemid = %d\n", ((typeitemheader *)sporglptr)->itemid);
        qerror("zero width in unpacksporgl\n");
#else
        gerror("");
#endif
    }
}

void contextintosporgl(type2dcontext *context, tumbler *linkid, typesporgl *sporglptr, INT index) {
    sporglptr->itemid = SPORGLID;
    sporglptr->next = NULL;
    movetumbler(/*linkid*/ &context->context2dinfo.homedoc, &sporglptr->sporgladdress);
    /* ^^^^^ zzz foo kluge 11/23/84 ^^^^^ */
    movetumbler(&context->totaloffset.dsas[index], &sporglptr->sporglorigin);
    if (iszerotumbler(&context->contextwid.dsas[index])) {
#ifndef DISTRIBUTION
        gerror("zero wid in contextintosporgl");
#else
        gerror("");
#endif
    }
    movetumbler(&context->contextwid.dsas[index], &sporglptr->sporglwidth);
}

void sporglset2linkset(typetask *taskptr, typecuc *spanfptr, typesporglset sporglset,
                       typelinkset *linksetptr, typeispan *homeset, INT spantype) {
    typeispan nullhomeset;

    *linksetptr = NULL;
    if (TRUE || !homeset) {
        tumblerclear(&nullhomeset.stream);
        tumblerclear(&nullhomeset.width);
        nullhomeset.width.mantissa[0] = 100;
        nullhomeset.next = NULL;
        homeset = &nullhomeset;
    }
    for (; homeset; homeset = homeset->next) {
        sporglset2linksetinrange(taskptr, spanfptr, sporglset, linksetptr, homeset, spantype);
    }
}

void sporglset2linksetinrange(typetask *taskptr, typecuc *spanfptr, typesporglset sporglset,
                              typelinkset *linksetptr, typeispan *orglrange, INT spantype) {
    typespan range;
    type2dbottomcruminfo linfo;
    type2dbottomcruminfo *infoptr;
    typecontext *context, *c;
    typeisa linksa;

    infoptr = &linfo;
    for (; sporglset; sporglset = (typesporglset)((typeitemheader *)sporglset)->next) {
        if (FALSE /*trying to kluge links followable thru versions */
            && ((typeitemheader *)sporglset)->itemid == SPORGLID) {
            infoptr = &linfo;
            movetumbler(&((typesporgl *)sporglset)->sporgladdress, &linfo.homedoc);
        }
        else
            infoptr = NULL;
        if (orglrange) {
            prefixtumbler(&orglrange->stream, spantype, &range.stream);
            prefixtumbler(&orglrange->width, 0, &range.width);
            context = retrieverestricted(spanfptr, (typespan *)sporglset, SPANRANGE, &range,
                                         ORGLRANGE, (typeisa *)infoptr);
        }
        else {
            context = retrieverestricted(spanfptr, (typespan *)sporglset, SPANRANGE,
                                         (typespan *)NULL, ORGLRANGE, (typeisa *)infoptr);
        }
        for (c = context; c; c = c->nextcontext) {
            beheadtumbler(&c->totaloffset.dsas[ORGLRANGE], &linksa);
            onlinklist(taskptr, linksetptr, &linksa);
        }
        contextfree(context);
    }
}
