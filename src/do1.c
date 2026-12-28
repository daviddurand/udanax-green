/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* xudo1.d - Xanadu document handling routines */

#include "xanadu.h"
#include "players.h"

bool dofinddocscontaining(typetask *taskptr, typespecset specset, typelinkset *addresssetptr) {
    typeispanset ispanset;

    return (specset2ispanset(taskptr, specset, &ispanset, NOBERTREQUIRED) &&
            finddocscontainingsp(taskptr, ispanset, addresssetptr));
}

bool doappend(typetask *taskptr, typeisa *docptr, typetextset textset) {
    /*zzz dies this put in granf?*/

    return (appendpm(taskptr, docptr, textset) /*&&
     appendpm includes insertspanf!  insertspanf(taskptr,spanf,docptr,textset,DOCISPAN)*/
    );
}

/* Whether the cuts of a rearrangement are V-positions of one subspace:
   not negative, no leading zeros, exactly two nonzero digits (subspace and
   position).  Cuts past the end of the text are allowed (docs/TODO.md item
   27). */
static bool rearrangecutsok(typecutseq *cutseqptr) {
    INT i;
    tumbler *c;

    for (i = 0; i < cutseqptr->numberofcuts; ++i) {
        c = &cutseqptr->cutsarray[i];
        if (c->sign || c->exp != 0 || nstories(c) != 2 || c->mantissa[0] == 0 ||
            c->mantissa[1] == 0 || c->mantissa[0] != cutseqptr->cutsarray[0].mantissa[0])
            return (FALSE);
    }
    return (TRUE);
}

/* The I-spans of a client's specset that are to be inserted into a POOM
   (COPY, the endsets of CREATELINK): each width must be positive and
   one-story, the count of a run of addresses at one level, since a POOM
   crum's V width is made from it (insertpm()).  V-specs are not checked:
   they are converted to I-spans through the POOM, one-story already. */
static bool ispanwidthsok(typespecset specset) {
    typespan *span;

    for (; specset; specset = (typespecset)((typeitemheader *)specset)->next) {
        if (((typeitemheader *)specset)->itemid != ISPANID)
            continue;
        span = (typespan *)specset;
        if (span->width.sign || iszerotumbler(&span->width) || !is1story(&span->width))
            return (FALSE);
    }
    return (TRUE);
}

/* Fixed: the cuts were not checked.  A cut before the text (1, i.e. 1.0),
   at 0, a displacement (0.5) or in another subspace (2.1, the link
   subspace) moved text there and left the document corrupt; a cut below a
   character (1.5.3) aborted the backend in slicecbcpm().  Such a request
   now fails (code 7) and leaves the document alone; rearranging across
   subspaces is not supported. */
bool dorearrange(typetask *taskptr, typeisa *docisaptr, typecutseq *cutseqptr) {
    typeorgl docorgl;
    ;

    return (rearrangecutsok(cutseqptr) &&
            findorgl(taskptr, granf, docisaptr, &docorgl, WRITEBERT) &&
            rearrangepm(taskptr, docisaptr, docorgl, cutseqptr)
            /*&& TRUE*/ /* ht stuff */);
}

/* Fixed: the widths of I-spans in the specset were not checked, so an
   I-span reaching across levels (from a document's text into its links,
   say) made a POOM crum whose V width was only the last digit of its I
   width (an abort under CHECK_ENF, a corrupt document otherwise), and a
   zero width aborted the backend.  Such a request now fails (code 7) before
   anything changes; see ispanwidthsok(). */
bool docopy(typetask *taskptr, typeisa *docisaptr, tumbler *vsaptr, typespecset specset) {
    typeispanset ispanset;
    /*  typeisa htisa;      */ typeorgl docorgl;

    /* REVIEW(c17): a client can abort the backend with one COPY: a span
       whose address arithmetic overflows (e.g. width 16.1~, a displacement
       beyond NPLACES digits) reaches tumbleradd()'s xu_fail() while the
       span is inserted, and COPY has no read phase (copy(), fns.c), so the
       failure aborts instead of being answered with code 2.  The checkpoint makes
       the abort safe, but every daemon client loses its session.  The spans
       should be checked before anything changes (docs/TODO.md item 3). */
    return (ispanwidthsok(specset) &&
            specset2ispanset(taskptr, specset, &ispanset, NOBERTREQUIRED) &&
            findorgl(taskptr, granf, docisaptr, &docorgl, WRITEBERT) &&
            acceptablevsa(vsaptr, docorgl) &&
            (!CHECK_ENF || asserttreeisok((typecorecrum *)docorgl))

            /* the meat of docopy: */
            && insertpm(taskptr, docisaptr, docorgl, vsaptr, (typesporglset)ispanset)

            && insertspanf(taskptr, spanf, docisaptr, (typesporglset)ispanset, DOCISPAN) &&
            (!CHECK_ENF || asserttreeisok((typecorecrum *)docorgl))
            /*      &&  ht stuff */);
}
bool docopyinternal(typetask *taskptr, typeisa *docisaptr, tumbler *vsaptr, typespecset specset) {
    typeispanset ispanset;
    /*  typeisa htisa;      */ typeorgl docorgl;

    return (specset2ispanset(taskptr, specset, &ispanset, NOBERTREQUIRED) &&
            findorgl(taskptr, granf, docisaptr, &docorgl, NOBERTREQUIRED) &&
            acceptablevsa(vsaptr, docorgl) &&
            (!CHECK_ENF || asserttreeisok((typecorecrum *)docorgl))

            /* the meat of docopy: */
            && insertpm(taskptr, docisaptr, docorgl, vsaptr, (typesporglset)ispanset)

            && insertspanf(taskptr, spanf, docisaptr, (typesporglset)ispanset, DOCISPAN) &&
            (!CHECK_ENF || asserttreeisok((typecorecrum *)docorgl))
            /*      &&  ht stuff */);
}

bool doinsert(typetask *taskptr, typeisa *docisaptr, tumbler *vsaptr, typetextset textset) {
    typehint hint;
    typespanset ispanset;
    /* these defs for debug*/
    /*  typespan thisspan;*/ bool ret;
    /*  INT temp;*/

    makehint(DOCUMENT, ATOM, TEXTATOM, docisaptr, &hint);
    ret = (inserttextingranf(taskptr, granf, &hint, textset, &ispanset) &&
           docopy(taskptr, docisaptr, vsaptr, (typespecset)ispanset)
           /* no ht stuff here, 'cause it's taken care of in */
           /*   docopy */);
    return (ret);
}

bool dodeletevspan(typetask *taskptr, typeisa *docisaptr, typevspan *vspanptr) {
    typeorgl docorgl;

    /* REVIEW(c17): as in docopy(): a span whose arithmetic overflows
       (width 16.1~) aborts the backend from deletevspanpm(); DELETEVSPAN has
       no read phase (docs/TODO.md item 3). */
    return (findorgl(taskptr, granf, docisaptr, &docorgl, WRITEBERT) &&
            deletevspanpm(taskptr, docisaptr, docorgl, vspanptr)
            /*&& TRUE*/ /* ht stuff */);
}

bool docreatelink(typetask *taskptr, typeisa *docisaptr, typespecset fromspecset,
                  typespecset tospecset, typespecset threespecset, typeisa *linkisaptr) {
    typehint hint;
    tumbler linkvsa, fromvsa, tovsa, threevsa;
    typespanset ispanset;
    typesporglset fromsporglset;
    typesporglset tosporglset;
    typesporglset threesporglset;
    typeorgl link;

    makehint(DOCUMENT, ATOM, LINKATOM, docisaptr, &hint);
    /* REVIEW(c17): an endset span whose arithmetic overflows (width 16.1~)
       is found only by specset2sporglset(), after createorglingranf() has
       entered the change phase, so the xu_fail() aborts the backend instead
       of being answered with code 2 (docs/TODO.md item 3): the endsets should be
       converted, or at least checked, before the link is made. */
    return (ispanwidthsok(fromspecset) && ispanwidthsok(tospecset) &&
            ispanwidthsok(threespecset) && /* as for docopy(), before any change */
            createorglingranf(taskptr, granf, &hint, linkisaptr) &&
            tumbler2spanset(taskptr, linkisaptr, &ispanset) &&
            findnextlinkvsa(taskptr, docisaptr, &linkvsa) &&
            docopy(taskptr, docisaptr, &linkvsa, (typespecset)ispanset) &&
            findorgl(taskptr, granf, linkisaptr, &link, /*WRITEBERT ECH 7-1*/
                     NOBERTREQUIRED) &&
            specset2sporglset(taskptr, fromspecset, &fromsporglset, NOBERTREQUIRED) &&
            specset2sporglset(taskptr, tospecset, &tosporglset, NOBERTREQUIRED) &&
            specset2sporglset(taskptr, threespecset, &threesporglset, NOBERTREQUIRED) &&
            setlinkvsas(&fromvsa, &tovsa, &threevsa) &&
            insertendsetsinorgl(taskptr, linkisaptr, link, &fromvsa, fromsporglset, &tovsa,
                                tosporglset, &threevsa, threesporglset) &&
            insertendsetsinspanf(taskptr, spanf, linkisaptr, fromsporglset, tosporglset,
                                 threesporglset));
}

bool dofollowlink(typetask *taskptr, typeisa *linkisaptr, typespecset *specsetptr, INT whichend) {
    typesporglset sporglset;

    return (link2sporglset(taskptr, linkisaptr, &sporglset, whichend, NOBERTREQUIRED) &&
            linksporglset2specset(taskptr, sporglset, specsetptr,
                                  /* ECH 6-29 READBERT */ NOBERTREQUIRED));
}

bool docreatenewdocument(typetask *taskptr, typeisa *isaptr) {
    typehint hint;

    makehint(ACCOUNT, DOCUMENT, 0, &taskptr->account, &hint);
    return (createorglingranf(taskptr, granf, &hint, isaptr));
}

bool docreatenode_or_account(typetask *taskptr, typeisa *isaptr) {
    typeisa isa;
    typehint hint;

    tumblercopy(isaptr, &isa);
    makehint(NODE, NODE, 0, /*&taskptr->account*/ &isa, &hint);
    return createorglingranf(taskptr, granf, &hint, &isa);
}

bool docreatenewversion(typetask *taskptr, typeisa *isaptr, typeisa *wheretoputit,
                        typeisa *newisaptr) {
    typehint hint;
    typeorgl docorgl;
    typevspanset vspanset, vspan;
    typevspec vspec;
    tumbler newtp; /* for internal open */

    /* ECH 7-13 introduced test for ownership to do right thing for explicit creation
     of new version of someone else's document */
    if (tumbleraccounteq(isaptr, wheretoputit) && isthisusersdocument(isaptr)) {
        makehint(DOCUMENT, DOCUMENT, 0, isaptr /*wheretoputit*/, &hint);
    }
    else {
        /* This does the right thing for new version of someone else's document, as it
         duplicates the behavior of docreatenewdocument */
        makehint(ACCOUNT, DOCUMENT, 0, wheretoputit, &hint);
    }
    if (!createorglingranf(taskptr, granf, &hint, newisaptr)) {
        return (FALSE);
    }

    if (!findorgl(taskptr, granf, isaptr, &docorgl, NOBERTREQUIRED))
        return FALSE;
    vspanset = NULL;
    if (!isemptyorgl(docorgl))
        (void)retrievevspansetpm(taskptr, docorgl, &vspanset);

    /* BERTMODEONLY to prevent recursive createnewversions */
    if (!doopen(taskptr, newisaptr, &newtp, WRITEBERT, BERTMODEONLY, user)) {
#if DEBUG_FEBE
        fprintf(stderr, "\nisaptr-> ");
        dumptumbler(isaptr);
        fprintf(stderr, "\nwheretoputit-> ");
        dumptumbler(wheretoputit);
        fprintf(stderr, "\nnewisaptr-> ");
        dumptumbler(newisaptr);
        fprintf(stderr, "\nnewtp: ");
        dumptumbler(&newtp);
#endif
        /* REVIEW(c17): this gerror() is reachable from a client request
           (createnewversion of the first document of a fresh enf.enf, see
           klugefindisatoinsertnonmolecule()) and aborts the backend; it
           should fail the request.  The new orgl has already been inserted
           by then, so that needs the change-phase rules of docs/TODO.md
           item 3.  Also, the debugging output above prints newtp, which
           doopen() leaves uninitialized when it fails. */
        gerror("Couldn't do internal doopen for new doc in docreatenewversion\n");
    }
    /* Fixed: the whole V extent of the original was copied as one span,
       laid out from 1.1, so the references of a document's links (at 2.x)
       ended up in the version's text subspace, right after the text.  Each
       span of the original's V-span set (one per subspace, and one per
       piece if there are gaps) is now copied to the same V-address. */
    /* REVIEW(c17): possible: docopyinternal()'s result is ignored, so a
       failed copy still reports a successful (empty) new version. */
    vspec.next = NULL;
    vspec.itemid = VSPECID;
    movetumbler(isaptr, &vspec.docisa);
    for (vspan = vspanset; vspan; vspan = vspan->next) {
        typevspan one = *vspan;

        one.next = NULL;
        vspec.vspanset = &one;
        docopyinternal(taskptr, newisaptr, &one.stream, (typespecset)&vspec);
    }
    doclose(taskptr, newisaptr, user);

    return (TRUE);
}

bool doretrievedocvspanfoo(
    /* Internal routine, no open required */
    typetask *taskptr, typeisa *docisaptr,
    typevspan *vspanptr) { /* this routine is a kluge not yet kluged*/
    typeorgl docorgl;

    return (findorgl(taskptr, granf, docisaptr, &docorgl, NOBERTREQUIRED) &&
            retrievedocumentpartofvspanpm(taskptr, docorgl, vspanptr));
}

bool doretrievedocvspan(typetask *taskptr, typeisa *docisaptr, typevspan *vspanptr) {
    typeorgl docorgl;

    return findorgl(taskptr, granf, docisaptr, &docorgl, READBERT) &&
           retrievevspanpm(taskptr, docorgl, vspanptr);
}

bool doretrievedocvspanset(typetask *taskptr, typeisa *docisaptr, typevspanset *vspansetptr) {
    typeorgl docorgl;

    return findorgl(taskptr, granf, docisaptr, &docorgl, READBERT) && !isemptyorgl(docorgl) &&
           retrievevspansetpm(taskptr, docorgl, vspansetptr);
}

bool doretrievev(typetask *taskptr, typespecset specset, typevstuffset *vstuffsetptr) {
    typeispanset ispanset;

    return specset2ispanset(taskptr, specset, &ispanset, READBERT) &&
           ispanset2vstuffset(taskptr, granf, ispanset, vstuffsetptr);
}

bool dofindlinksfromtothree(typetask *taskptr, typespecset fromvspecset, typespecset tovspecset,
                            typespecset threevspecset, typeispan *orglrangeptr,
                            typelinkset *linksetptr) {

    return findlinksfromtothreesp(taskptr, spanf, fromvspecset, tovspecset, threevspecset,
                                  orglrangeptr, linksetptr);
}

bool dofindnumoflinksfromtothree(typetask *taskptr, typespecset *fromvspecset,
                                 typespecset *tovspecset, typespecset *threevspecset,
                                 typeispan *orglrangeptr, INT *numptr) {

    return findnumoflinksfromtothreesp(taskptr, spanf, (typespecset)fromvspecset,
                                       (typespecset)tovspecset, (typespecset)threevspecset,
                                       orglrangeptr, numptr);
}

bool dofindnextnlinksfromtothree(typetask *taskptr, typevspec *fromvspecptr, typevspec *tovspecptr,
                                 typevspec *threevspecptr, typeispan *orglrangeptr,
                                 typeisa *lastlinkisaptr, typelinkset *nextlinksetptr, INT *nptr) {

    return findnextnlinksfromtothreesp(taskptr, (typespecset)fromvspecptr, (typespecset)tovspecptr,
                                       (typespecset)threevspecptr, orglrangeptr, lastlinkisaptr,
                                       nextlinksetptr, nptr);
}

bool doretrieveendsets(typetask *taskptr, typespecset specset, typespecset *fromsetptr,
                       typespecset *tosetptr, typespecset *threesetptr) {

    return retrieveendsetsfromspanf(taskptr, specset, fromsetptr, tosetptr, threesetptr);
}

bool doshowrelationof2versions(typetask *taskptr, typespecset version1, typespecset version2,
                               typespanpairset *relation) {

    return showrelationof2specsets(taskptr, version1, version2, relation);
}

/* --------------- punt line ----------------- */

/* donavigateonht */
