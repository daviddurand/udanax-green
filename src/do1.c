/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* xudo1.d - Xanadu document handling routines */

#include <assert.h>
#include "xanadu.h"
#include "engine.h"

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
   27).  The request fails on another (code 1). */
static void checkcuts(typecutseq *cutseqptr) {
    INT i;
    tumbler *c;

    for (i = 0; i < cutseqptr->numberofcuts; ++i) {
        c = &cutseqptr->cutsarray[i];
        if (c->sign || c->exp != 0 || nstories(c) != 2 || tumblerdigit(c, 0) == 0 ||
            tumblerdigit(c, 1) == 0 ||
            tumblerdigit(c, 0) != tumblerdigit(&cutseqptr->cutsarray[0], 0))
            xu_fail(XU_EINPUT,
                    "bad argument: cuts, item %" XU_PRId ": not a V-position subspace.position "
                    "in the first cut's subspace",
                    i + 1);
        tumblertag(c, ROLE_VP); /* TODO 7 */
    }
}

/* The I-spans of a client's specset that are to be inserted into a POOM
   (COPY, the endsets of CREATELINK): each width must be positive and
   one-story, the count of a run of addresses at one level, since a POOM
   crum's V width is made from it (insertpm()).  V-specs are not checked:
   they are converted to I-spans through the POOM, one-story already.  A
   request with another width fails (code 1); `what` names the argument. */
static void checkispanwidths(typespecset specset, const char *what) {
    typespan *span;
    INT i = 0;

    for (; specset; specset = (typespecset)((typeitemheader *)specset)->next) {
        ++i;
        if (((typeitemheader *)specset)->itemid != ISPANID)
            continue;
        span = (typespan *)specset;
        if (span->width.sign || iszerotumbler(&span->width) || !is1story(&span->width))
            xu_fail(XU_EINPUT,
                    "bad argument: %s, item %" XU_PRId ": an I-span whose width is zero or "
                    "reaches across levels",
                    what, i);
    }
}

/* The number of atoms in a set of I-spans or sporgls (each width
   one-story: a count of atoms at one level, checkispanwidths()); a total
   beyond XU_INT_MAX is a tumbler overflow (code 2). */
static INT totalwidth(typesporglset set) {
    tumbler *w;
    INT total = 0, n;

    for (; set; set = (typesporglset)((typeitemheader *)set)->next) {
        w = ((typeitemheader *)set)->itemid == SPORGLID ? &set->xxxxsporgl.sporglwidth
                                                        : &set->xxxxispan.width;
        assert(is1story(w) && !w->sign);
        n = lastdigitintumbler(w);
        if (n > XU_INT_MAX - total)
            /* failure: any request */
            xu_fail(XU_EOVERFLOW, "tumbler overflow: an insertion of more than %" XU_PRId " atoms",
                    (INT)XU_INT_MAX);
        total += n;
    }
    return (total);
}

/* Refuse (code 2) an insertion of `width` atoms at the V-position *vsaptr
   (subspace.position) of orgl that would need a V-position digit beyond
   XU_INT_MAX, the largest a digit may be: what is in the subspace from the
   insertion point on moves up by width, and the new content ends at
   position + width.  Before any change. */
static void checkvroom(typetask *taskptr, typeorgl orgl, tumbler *vsaptr, INT width) {
    typevspanset vspanset = NULL, v;
    tumbler end;
    INT reach;

    assert(nstories(vsaptr) == 2 && vsaptr->exp == 0);
    /* digits of valid V-positions are at most XU_INT_MAX, so the casts keep
       them */
    reach = (INT)tumblerdigit(vsaptr, 1);
    if (!isemptyorgl(orgl))
        (void)retrievevspansetpm(taskptr, orgl, &vspanset);
    for (v = vspanset; v; v = v->next) {
        tumbleradd(&v->stream, &v->width, &end);
        if (end.exp == 0 && nstories(&end) == 2 &&
            tumblerdigit(&end, 0) == tumblerdigit(vsaptr, 0) && (INT)tumblerdigit(&end, 1) > reach)
            reach = (INT)tumblerdigit(&end, 1);
    }
    if (width > XU_INT_MAX - reach)
        xu_fail(XU_EOVERFLOW, "tumbler overflow: an insertion past V-position %" XU_PRId,
                (INT)XU_INT_MAX);
}

/* An end of a new link goes in at subspace.1 (setlinkvsas()); refuse one
   that would reach past V-position XU_INT_MAX (code 2). */
static void checkendroom(typesporglset set, const char *what) {
    if (totalwidth(set) > XU_INT_MAX - 1)
        xu_fail(XU_EOVERFLOW, "tumbler overflow: the %s would reach past V-position %" XU_PRId,
                what, (INT)XU_INT_MAX);
}

/* Fixed: the cuts were not checked.  A cut before the text (1, i.e. 1.0),
   at 0, a displacement (0.5) or in another subspace (2.1, the link
   subspace) moved text there and left the document corrupt; a cut below a
   character (1.5.3) aborted the backend in slicecbcpm().  Such a request
   now fails (code 1) and leaves the document alone; rearranging across
   subspaces is not supported. */
bool dorearrange(typetask *taskptr, typeisa *docisaptr, typecutseq *cutseqptr) {
    typeorgl docorgl;

    checkcuts(cutseqptr);
    docorgl = requireorgl(taskptr, docisaptr, WRITEBERT, "document");
    (void)xu_changephase(); /* the checks are done */
    return (rearrangepm(taskptr, docisaptr, docorgl, cutseqptr) /*&& TRUE*/ /* ht stuff */);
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
    /* Fixed: nothing bounded the V-positions an insertion made: a COPY at
       1.2147483647 of an I-span 2147483640 wide (or one that shifted
       content already in the subspace past XU_INT_MAX; INSERT and the
       endsets of CREATELINK likewise) made V digits beyond XU_INT_MAX,
       which no V-position may have, and the backend aborted in the change
       phase.  checkvroom() refuses it (code 2) before anything changes. */
    checkispanwidths(specset, "spec set"); /* COPY's; INSERT's and CREATELINK's own are fine */
    (void)specset2ispanset(taskptr, specset, &ispanset, NOBERTREQUIRED);
    docorgl = requireorgl(taskptr, docisaptr, WRITEBERT, "document");
    checkvroom(taskptr, docorgl, vsaptr, totalwidth((typesporglset)ispanset));
    (void)xu_changephase(); /* the checks are done; now insert */
    return (acceptablevsa() &&
            (!CHECK_ENF || asserttreeisok((typecorecrum *)docorgl))

            /* the meat of docopy: */
            && insertpm(taskptr, docisaptr, docorgl, vsaptr, (typesporglset)ispanset)

            && insertspanf(taskptr, xu.enf.spanf, docisaptr, (typesporglset)ispanset, DOCISPAN) &&
            (!CHECK_ENF || asserttreeisok((typecorecrum *)docorgl))
            /*      &&  ht stuff */);
}
bool docopyinternal(typetask *taskptr, typeisa *docisaptr, tumbler *vsaptr, typespecset specset) {
    typeispanset ispanset;
    /*  typeisa htisa;      */ typeorgl docorgl;

    return (specset2ispanset(taskptr, specset, &ispanset, NOBERTREQUIRED) &&
            findorgl(taskptr, xu.enf.granf, docisaptr, &docorgl, NOBERTREQUIRED) &&
            acceptablevsa() &&
            (!CHECK_ENF || asserttreeisok((typecorecrum *)docorgl))

            /* the meat of docopy: */
            && insertpm(taskptr, docisaptr, docorgl, vsaptr, (typesporglset)ispanset)

            && insertspanf(taskptr, xu.enf.spanf, docisaptr, (typesporglset)ispanset, DOCISPAN) &&
            (!CHECK_ENF || asserttreeisok((typecorecrum *)docorgl))
            /*      &&  ht stuff */);
}

bool doinsert(typetask *taskptr, typeisa *docisaptr, tumbler *vsaptr, typetextset textset) {
    typehint hint;
    typespanset ispanset;
    typeorgl docorgl;
    typetextset t;
    INT total = 0;

    makehint(DOCUMENT, ATOM, TEXTATOM, docisaptr, &hint);
    /* Fixed: an INSERT into a document this connection did not have open
       for writing was refused only by docopy()'s findorgl(), after
       inserttextingranf() had put the text into the granfilade: the request
       failed, but the text stayed (and was checkpointed) at I-addresses no
       document referred to, and the next INSERT into the document got the
       addresses after it.  The document is looked up first. */
    docorgl = requireorgl(taskptr, docisaptr, WRITEBERT, "document");
    for (t = textset; t; t = t->next) {
        if (t->length > XU_INT_MAX - total)
            /* failure: any request */
            xu_fail(XU_EOVERFLOW, "tumbler overflow: an insertion of more than %" XU_PRId " bytes",
                    (INT)XU_INT_MAX);
        total += t->length;
    }
    checkvroom(taskptr, docorgl, vsaptr, total); /* as in docopy(), before the text is stored */
    return (inserttextingranf(taskptr, xu.enf.granf, &hint, textset, &ispanset) &&
            docopy(taskptr, docisaptr, vsaptr, (typespecset)ispanset)
            /* no ht stuff here, 'cause it's taken care of in */
            /*   docopy */);
}

/*
 * doimport(taskptr, &doc, &vsa, size, &length) -- IMPORT (TODO 45): as
 * doinsert() with the request's file (importopen(); size bytes when
 * opened) for the text.
 * Every check comes first, the file's bytes going into the segment files
 * the last of them (importstore(): a failure there refuses the request, and
 * one after it takes them back, importdone()); *lengthptr is the bytes
 * imported.
 */
bool doimport(typetask *taskptr, typeisa *docisaptr, tumbler *vsaptr, int64_t size,
              INT *lengthptr) {
    typehint hint;
    typespanset ispanset;
    typeorgl docorgl;
    int64_t n = size;

    makehint(DOCUMENT, ATOM, TEXTATOM, docisaptr, &hint);
    docorgl = requireorgl(taskptr, docisaptr, WRITEBERT, "document");
    importcheck(n, XU_INT_MAX);
    checkvroom(taskptr, docorgl, vsaptr, (INT)n); /* n <= XU_INT_MAX: checked */
    importstore(&n);                              /* n can only get smaller */
    *lengthptr = (INT)n;
    return (importtextingranf(taskptr, xu.enf.granf, &hint, (INT)n, &ispanset) &&
            docopy(taskptr, docisaptr, vsaptr, (typespecset)ispanset));
}

/*
 * doimportdocument(taskptr, size, &newdoc, &length) -- IMPORTDOCUMENT
 * (TODO 45): a new document in the session's account, as
 * CREATENEWDOCUMENT makes, with the request's file's bytes at V-position 1.1,
 * as doimport() puts them.  The file's bytes go into the segment files
 * before the document is made (createorglgr(), which begins the change
 * phase); a new document's text starts at I-address doc.0.1.1 and at
 * V-position 1.1, so it has room for XU_INT_MAX - 1 bytes.
 */
bool doimportdocument(typetask *taskptr, int64_t size, typeisa *newdocisaptr, INT *lengthptr) {
    typehint hint;
    typespanset ispanset;
    tumbler vsa;
    int64_t n = size;

    importcheck(n, XU_INT_MAX - 1);
    importstore(&n);
    *lengthptr = (INT)n; /* n <= XU_INT_MAX - 1: checked */
    makehint(ACCOUNT, DOCUMENT, 0, &taskptr->account, &hint);
    if (!createorglingranf(taskptr, xu.enf.granf, &hint, newdocisaptr))
        return (FALSE);
    makehint(DOCUMENT, ATOM, TEXTATOM, newdocisaptr, &hint);
    tumblerclear(&vsa);
    if (!tumblersetdigit(&vsa, 0, 1) || !tumblersetdigit(&vsa, 1, 1)) /* 1.1 */
        assert(FALSE);
    return (importtextingranf(taskptr, xu.enf.granf, &hint, (INT)n, &ispanset) &&
            docopyinternal(taskptr, newdocisaptr, &vsa, (typespecset)ispanset));
}

bool dodeletevspan(typetask *taskptr, typeisa *docisaptr, typevspan *vspanptr) {
    typeorgl docorgl;

    /* Fixed: as in docopy(): a span whose end overflows (width 16.1~)
       aborted the backend from deletevspanpm(); DELETEVSPAN has no read
       phase.  spanarg() refuses it (code 2). */
    if (iszerotumbler(&vspanptr->width))
        xu_fail(XU_EINPUT, "bad argument: V-span: width 0");
    docorgl = requireorgl(taskptr, docisaptr, WRITEBERT, "document");
    (void)xu_changephase(); /* the checks are done */
    return (deletevspanpm(taskptr, docisaptr, docorgl, vspanptr) /*&& TRUE*/ /* ht stuff */);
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
    typeorgl docorgl;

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
    checkispanwidths(fromspecset, "from-set"); /* as for docopy(), before any change */
    checkispanwidths(tospecset, "to-set");
    checkispanwidths(threespecset, "three-set");
    docorgl = requireorgl(taskptr, docisaptr, WRITEBERT, "document");
    (void)specset2sporglset(taskptr, fromspecset, &fromsporglset, NOBERTREQUIRED);
    (void)specset2sporglset(taskptr, tospecset, &tosporglset, NOBERTREQUIRED);
    (void)specset2sporglset(taskptr, threespecset, &threesporglset, NOBERTREQUIRED);
    /* each end goes into the new link at subspace.1; the link's reference
       into the document's link subspace (as checkvroom() in docopy()) */
    checkendroom(fromsporglset, "from-set");
    checkendroom(tosporglset, "to-set");
    checkendroom(threesporglset, "three-set");
    (void)findnextlinkvsa(taskptr, docisaptr, &linkvsa);
    checkvroom(taskptr, docorgl, &linkvsa, 1);
    return (createorglingranf(taskptr, xu.enf.granf, &hint, linkisaptr) &&
            tumbler2spanset(taskptr, linkisaptr, &ispanset) &&
            docopy(taskptr, docisaptr, &linkvsa, (typespecset)ispanset) &&
            findorgl(taskptr, xu.enf.granf, linkisaptr, &link, /*WRITEBERT ECH 7-1*/
                     NOBERTREQUIRED) &&
            setlinkvsas(&fromvsa, &tovsa, &threevsa) &&
            insertendsetsinorgl(taskptr, linkisaptr, link, &fromvsa, fromsporglset, &tovsa,
                                tosporglset, &threevsa, threesporglset) &&
            insertendsetsinspanf(taskptr, xu.enf.spanf, linkisaptr, fromsporglset, tosporglset,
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
    return (createorglingranf(taskptr, xu.enf.granf, &hint, isaptr));
}

bool docreatenode_or_account(typetask *taskptr, typeisa *isaptr) {
    typeisa isa;
    typehint hint;

    tumblercopy(isaptr, &isa);
    makehint(NODE, NODE, 0, /*&taskptr->account*/ &isa, &hint);
    return createorglingranf(taskptr, xu.enf.granf, &hint, &isa);
}

bool docreatenewversion(typetask *taskptr, typeisa *isaptr, typeisa *wheretoputit,
                        typeisa *newisaptr) {
    typehint hint;
    typeorgl docorgl;
    typevspanset vspanset, vspan;
    typevspec vspec;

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
    if (!createorglingranf(taskptr, xu.enf.granf, &hint, newisaptr)) {
        return (FALSE);
    }
    vspanset = NULL;
    if (!isemptyorgl(docorgl))
        (void)retrievevspansetpm(taskptr, docorgl, &vspanset);

    /* Fixed: the new version was opened for writing (doopen(),
       BERTMODEONLY) around the copy, and closed after it, and a refusal
       was a gerror() a client could reach: logged in as a node (XACCOUNT
       1.1, which was accepted), the version went under the node (1.1.0.N),
       which isthisusersdocument() does not count as the user's, so the
       open was refused and the backend aborted.  XACCOUNT takes only an
       account now (loginaccountarg(), task.c), and the open is gone: the
       copy needs none (docopyinternal() looks the version up with
       NOBERTREQUIRED), and the open left nothing behind once closed. */
    /* Fixed: the whole V extent of the original was copied as one span,
       laid out from 1.1, so the references of a document's links (at 2.x)
       ended up in the version's text subspace, right after the text.  Each
       span of the original's V-span set (one per subspace, and one per
       piece if there are gaps) is now copied to the same V-address. */
    /* Fixed: docopyinternal()'s result was ignored, so a failed copy would
       have reported a successful (empty or partial) new version.  Nothing
       it checks can fail once the version is made (the original exists,
       the version has room for its content: createorglgr()), so a failure
       is an internal error. */
    vspec.next = NULL;
    vspec.itemid = VSPECID;
    movetumbler(isaptr, &vspec.docisa);
    for (vspan = vspanset; vspan; vspan = vspan->next) {
        typevspan one = *vspan;

        one.next = NULL;
        vspec.vspanset = &one;
        if (!docopyinternal(taskptr, newisaptr, &one.stream, (typespecset)&vspec))
            gerror("docreatenewversion: copying the original into the version failed\n");
    }

    return (TRUE);
}

bool doretrievedocvspanfoo(
    /* Internal routine, no open required */
    typetask *taskptr, typeisa *docisaptr,
    typevspan *vspanptr) { /* this routine is a kluge not yet kluged*/
    typeorgl docorgl;

    return (findorgl(taskptr, xu.enf.granf, docisaptr, &docorgl, NOBERTREQUIRED) &&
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
           ispanset2vstuffset(taskptr, xu.enf.granf, ispanset, vstuffsetptr);
}

bool dofindlinksfromtothree(typetask *taskptr, typespecset fromvspecset, typespecset tovspecset,
                            typespecset threevspecset, typeispan *orglrangeptr,
                            typelinkset *linksetptr) {

    return findlinksfromtothreesp(taskptr, xu.enf.spanf, fromvspecset, tovspecset, threevspecset,
                                  orglrangeptr, linksetptr);
}

bool dofindnumoflinksfromtothree(typetask *taskptr, typespecset *fromvspecset,
                                 typespecset *tovspecset, typespecset *threevspecset,
                                 typeispan *orglrangeptr, INT *numptr) {

    return findnumoflinksfromtothreesp(taskptr, xu.enf.spanf, (typespecset)fromvspecset,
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
