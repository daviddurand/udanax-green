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
   they are converted to I-spans through the POOM, one-story already.  A
   request with another width fails (code 1). */
static void checkispanwidths(typespecset specset) {
    typespan *span;

    for (; specset; specset = (typespecset)((typeitemheader *)specset)->next) {
        if (((typeitemheader *)specset)->itemid != ISPANID)
            continue;
        span = (typespan *)specset;
        if (span->width.sign || iszerotumbler(&span->width) || !is1story(&span->width))
            xu_fail(XU_EINPUT, "an I-span whose width is zero or reaches across levels");
    }
}

/* Fixed: the cuts were not checked.  A cut before the text (1, i.e. 1.0),
   at 0, a displacement (0.5) or in another subspace (2.1, the link
   subspace) moved text there and left the document corrupt; a cut below a
   character (1.5.3) aborted the backend in slicecbcpm().  Such a request
   now fails (code 1) and leaves the document alone; rearranging across
   subspaces is not supported. */
bool dorearrange(typetask *taskptr, typeisa *docisaptr, typecutseq *cutseqptr) {
    typeorgl docorgl;

    if (!rearrangecutsok(cutseqptr))
        xu_fail(XU_EINPUT, "a cut that is not a V-position subspace.position in the subspace of "
                           "the first");
    docorgl = requireorgl(taskptr, docisaptr, WRITEBERT, "document");
    (void)xu_changephase(); /* the checks are done */
    return (rearrangepm(docisaptr, docorgl, cutseqptr) /*&& TRUE*/ /* ht stuff */);
}

/* Fixed: the widths of I-spans in the specset were not checked, so an
   I-span reaching across levels (from a document's text into its links,
   say) made a POOM crum whose V width was only the last digit of its I
   width (an abort under CHECK_ENF, a corrupt document otherwise), and a
   zero width aborted the backend.  Such a request now fails (code 1) before
   anything changes; see checkispanwidths(). */
bool docopy(typetask *taskptr, typeisa *docisaptr, tumbler *vsaptr, typespecset specset) {
    typeispanset ispanset;
    /*  typeisa htisa;      */ typeorgl docorgl;

    /* Fixed: a client could abort the backend with one COPY: a span whose
       end overflows (e.g. width 16.1~, a displacement beyond NPLACES
       digits) reached tumbleradd()'s xu_fail() while the span was inserted,
       and COPY has no read phase (copy(), fns.c), so the failure aborted
       instead of being answered with code 2.  The front ends now refuse
       such a span when they read it (spanarg(), task.c: code 2). */
    /* REVIEW(c17): nothing bounds the V-positions an insertion makes: a
       COPY at 1.2147483647 of an I-span 2147483640 wide (or one that
       shifts content already in the subspace past XU_INT_MAX; INSERT and
       the endsets of CREATELINK likewise) makes V digits beyond XU_INT_MAX,
       which no V-position may have, and the backend aborts in the change
       phase (assertpointsareok() under CHECK_ENF; a wrapped digit
       otherwise).  The request should be refused (code 2) before anything
       changes (docs/TODO.md item 3). */
    checkispanwidths(specset);
    (void)specset2ispanset(taskptr, specset, &ispanset, NOBERTREQUIRED);
    docorgl = requireorgl(taskptr, docisaptr, WRITEBERT, "document");
    (void)xu_changephase(); /* the checks are done; now insert */
    return (acceptablevsa() &&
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
            findorgl(taskptr, granf, docisaptr, &docorgl, NOBERTREQUIRED) && acceptablevsa() &&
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

    makehint(DOCUMENT, ATOM, TEXTATOM, docisaptr, &hint);
    /* Fixed: an INSERT into a document this connection did not have open
       for writing was refused only by docopy()'s findorgl(), after
       inserttextingranf() had put the text into the granfilade: the request
       failed, but the text stayed (and was checkpointed) at I-addresses no
       document referred to, and the next INSERT into the document got the
       addresses after it.  The document is looked up first. */
    (void)requireorgl(taskptr, docisaptr, WRITEBERT, "document");
    return (inserttextingranf(taskptr, granf, &hint, textset, &ispanset) &&
            docopy(taskptr, docisaptr, vsaptr, (typespecset)ispanset)
            /* no ht stuff here, 'cause it's taken care of in */
            /*   docopy */);
}

bool dodeletevspan(typetask *taskptr, typeisa *docisaptr, typevspan *vspanptr) {
    typeorgl docorgl;

    /* Fixed: as in docopy(): a span whose end overflows (width 16.1~)
       aborted the backend from deletevspanpm(); DELETEVSPAN has no read
       phase.  spanarg() refuses it (code 2). */
    if (iszerotumbler(&vspanptr->width))
        xu_fail(XU_EINPUT, "a V-span of width 0");
    docorgl = requireorgl(taskptr, docisaptr, WRITEBERT, "document");
    (void)xu_changephase(); /* the checks are done */
    return (deletevspanpm(docisaptr, docorgl, vspanptr) /*&& TRUE*/ /* ht stuff */);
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
    /* Fixed: an endset span whose end overflows (width 16.1~) was found
       only by specset2sporglset(), after createorglingranf() had entered
       the change phase, so the xu_fail() aborted the backend instead of
       being answered with code 2.  spanarg() refuses it when the request
       is read (code 2). */
    /* Fixed: the link's orgl was allocated (createorglingranf()) before
       anything checked that the document was open for writing
       (findnextlinkvsa()'s READBERT, docopy()'s WRITEBERT) or that the
       documents of the endsets existed (specset2sporglset()): when one of
       those failed, the request failed but the link orgl stayed and was
       checkpointed, and the document's next link got the next address.
       Both are checked first now, the endsets converted to sporgls before
       the link is made (the conversion only reads; the endsets' I-addresses
       are the same before and after). */
    checkispanwidths(fromspecset); /* as for docopy(), before any change */
    checkispanwidths(tospecset);
    checkispanwidths(threespecset);
    (void)requireorgl(taskptr, docisaptr, WRITEBERT, "document");
    return (specset2sporglset(taskptr, fromspecset, &fromsporglset, NOBERTREQUIRED) &&
            specset2sporglset(taskptr, tospecset, &tosporglset, NOBERTREQUIRED) &&
            specset2sporglset(taskptr, threespecset, &threesporglset, NOBERTREQUIRED) &&
            createorglingranf(taskptr, granf, &hint, linkisaptr) &&
            tumbler2spanset(taskptr, linkisaptr, &ispanset) &&
            findnextlinkvsa(taskptr, docisaptr, &linkvsa) &&
            docopy(taskptr, docisaptr, &linkvsa, (typespecset)ispanset) &&
            findorgl(taskptr, granf, linkisaptr, &link, /*WRITEBERT ECH 7-1*/
                     NOBERTREQUIRED) &&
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
    /* Fixed: the original was looked up only after the new orgl had been
       allocated, so a version of another account's document that did not
       exist failed but left a new, empty document under the requester's
       account (checkpointed).  It is looked up first. */
    docorgl = requireorgl(taskptr, isaptr, NOBERTREQUIRED, "document");
    if (!createorglingranf(taskptr, granf, &hint, newisaptr)) {
        return (FALSE);
    }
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
           and aborts the backend: logged in as a node (XACCOUNT 1.1, which
           getxaccount() accepts), the version goes under the node
           (1.1.0.N), which isthisusersdocument() does not count as the
           user's, so the WRITEBERT, BERTMODEONLY doopen() refuses it.  The
           new orgl has already been inserted by then (docs/TODO.md item 3).
           Also, the debugging output above prints newtp, which doopen()
           leaves uninitialized when it fails. */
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
    doclose(newisaptr, user);

    return (TRUE);
}

bool doretrievedocvspanfoo(
    /* Internal routine, no open required */
    typetask *taskptr, typeisa *docisaptr,
    typevspan *vspanptr) { /* this routine is a kluge not yet kluged*/
    typeorgl docorgl;

    return (findorgl(taskptr, granf, docisaptr, &docorgl, NOBERTREQUIRED) &&
            retrievedocumentpartofvspanpm(docorgl, vspanptr));
}

bool doretrievedocvspan(typetask *taskptr, typeisa *docisaptr, typevspan *vspanptr) {
    typeorgl docorgl;

    docorgl = requireorgl(taskptr, docisaptr, READBERT, "document");
    return (retrievevspanpm(docorgl, vspanptr));
}

bool doretrievedocvspanset(typetask *taskptr, typeisa *docisaptr, typevspanset *vspansetptr) {
    typeorgl docorgl;

    /* Fixed: an empty document was a failure; its V-span set is empty
       (behaviour change). */
    docorgl = requireorgl(taskptr, docisaptr, READBERT, "document");
    if (isemptyorgl(docorgl)) {
        *vspansetptr = NULL;
        return (TRUE);
    }
    return (retrievevspansetpm(taskptr, docorgl, vspansetptr));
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
