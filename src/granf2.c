/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* granf2.d - granfilade interface routines */

#include "xanadu.h"
#include "enf.h"
#include "segment.h"
#include "reqlog.h"
#include "stats.h"

static void klugefindisatoinsertnonmolecule(typehint *hintptr, typeisa *isaptr);
static void findisatoinsertmolecule(typecuc *fullcrumptr, typehint *hintptr, typeisa *isaptr);
static void findisatoinsertnonmolecule(typecuc *fullcrumptr, typehint *hintptr, typeisa *isaptr);
typeorgl fetchorglgr(typegranf fullcrumptr, typeisa *address) {
    typecrumcontext *context;
    typecuc *ret;
    tumbler reach; /* of the whole granfilade */

#if DEBUG_GRANF
    if (debug) {
        fprintf(stderr, "fetchorglgr ");
        dumptumbler(address);
        fprintf(stderr, "\n");
    }
#endif

    tumblerfromorigin(&((typecuc *)fullcrumptr)->cwid.dsas[WIDTH], ROLE_IA, &reach);
    if (tumblercmp(&reach, address) == LESS)
        return (NULL);

    if ((context = retrievecrums((typecuc *)fullcrumptr, address)) == NULL)
        return NULL;

    if (!tumblereq((tumbler *)&context->totaloffset, address)) {
        crumcontextfree(context);
        return (NULL);
    }

    /* Fixed: a check here read the orglstuff arm of the granstuff union
       before infotype was checked, so for a text crum it took text bytes for
       an orgl pointer and a disk block number.  The checks below, made for
       orgl crums only, cover the same cases. */
    if (context->corecrum->cinfo.infotype == GRANORGL) {
        if (!context->corecrum->cinfo.granstuff.orglstuff.orglincore) {
            if (!context->corecrum->cinfo.granstuff.orglstuff.apex) {
                gerror("fetchorglgr: an orgl neither in memory nor written\n");
            }
            inorgl(context->corecrum);
        }
        ret = context->corecrum->cinfo.granstuff.orglstuff.orglptr;
        if (!ret) {
            gerror("fetchorglgr null orglptr\n");
        }
    }
    else {
        /* Fixed: a document address that names text (or another non-orgl
           crum) of the granfilade -- e.g. RETRIEVEDOCVSPANSET of doc.0.1.1
           after opening it, which does not look at the granfilade -- ended
           here in qerror(), aborting the backend.  It is not a document:
           NULL, and findorgl() fails the request. */
#if DEBUG_GRANF
        dump((typecorecrum *)context->corecrum);
#endif
        crumcontextfree(context);
        return (NULL);
    }
    crumcontextfree(context);
    unreserve((typecorecrum *)ret);
    return ((typeorgl)ret);
}

bool inserttextgr(typetask *taskptr, typegranf fullcrumptr, typehint *hintptr, typetextset textset,
                  typeispanset *ispansetptr) {
    tumbler lsa, spanorigin;
    typegranbottomcruminfo locinfo;
    typeispan *ispanptr;
    typetextset t;
    INT room, total;

    /* Fixed: a client could abort the backend by inserting text into a
       document whose address has more than NPLACES - 3 digits: the text's
       I-address doc.0.1.N does not fit, and findisatoinsertmolecule()'s
       tumblerincrement() called xu_fail(XU_EOVERFLOW), which aborted
       because INSERT had no read phase, although nothing had changed yet.
       INSERT is in its read phase until the xu_changephase() below, so the
       request would fail with code 2; and such documents are no longer
       made (createorglgr()). */
    if (!findisatoinsertgr((typecuc *)fullcrumptr, hintptr, &lsa))
        return (FALSE);
    movetumbler(&lsa, &spanorigin);
    /* The text's I-addresses, doc.0.1.N on, need digits up to XU_INT_MAX,
       or below 2^32 in an address too long to be wide (tumblerincrement()
       below would only stop at the tdigit's wrap, in the change phase). */
    room = tumblerdigitroom(&lsa);
    total = 0;
    for (t = textset; t; t = t->next) {
        if (t->length < 0)
            gerror("inserttextgr: a text item of negative length\n");
        if (t->length > room)
            /* failure: any request */
            xu_fail(XU_EOVERFLOW,
                    "tumbler overflow: no I-addresses left in document %s for the text",
                    tumblerstring(&hintptr->hintisa));
        room -= t->length;
        total += t->length; /* at most XU_INT_MAX: room */
    }
    /* full segments are sealed and new ones made: the numbers must last */
    if (!segcanappend(total))
        /* failure: any request */
        xu_fail(XU_ELIMIT, "limit exceeded: no segment numbers left for the text");
    (void)xu_changephase(); /* the checks are done; now insert */
    /* Each item's bytes go to the active segment -- in pieces if it fills
       and the next one starts: an extent never spans segments -- and the
       granfilade gets each piece's extent, which widens the text crum before
       it if it continues it in I-space and in the stream (insertseq()). */
    for (; textset; textset = textset->next) {
        INT done, n;

        for (done = 0; done < textset->length; done += n) {
            locinfo.infotype = GRANTEXT;
            locinfo.granstuff.textstuff.streamaddr =
                segappend(textset->string + done, textset->length - done, &n);
            locinfo.granstuff.textstuff.textlength = n;
            insertseq((typecuc *)fullcrumptr, &lsa, &locinfo);
            tumblerincrement(&lsa, 0, n, &lsa);
        }
    }
    ispanptr = (typeispan *)taskalloc(taskptr, sizeof(typeispan));
    ispanptr->itemid = ISPANID;
    ispanptr->next = NULL;
    movetumbler(&spanorigin, &ispanptr->stream);
    tumblersub(&lsa, &spanorigin, &ispanptr->width);
    *ispansetptr = ispanptr;
    return (TRUE);
}

/*
 * importtextgr(taskptr, granf, hint, length, &ispanset) -- as inserttextgr()
 * for an import (TODO 45): its length bytes are in the segment files already
 * (segimport(), in the read phase); the granfilade gets their extents, one
 * per segment they are in -- one for a file appended to the active segment
 * or as long as a segment's range at most.  The I-address room is checked
 * here (the caller has made sure it suffices once the change phase has
 * begun: IMPORTDOCUMENT).
 */
bool importtextgr(typetask *taskptr, typegranf fullcrumptr, typehint *hintptr, INT length,
                  typeispanset *ispansetptr) {
    tumbler lsa, spanorigin;
    typegranbottomcruminfo locinfo;
    typeispan *ispanptr;
    typestreamaddr a;
    INT done, n;

    if (!findisatoinsertgr((typecuc *)fullcrumptr, hintptr, &lsa))
        return (FALSE);
    movetumbler(&lsa, &spanorigin);
    if (length > tumblerdigitroom(&lsa))
        /* failure: any request */
        xu_fail(XU_EOVERFLOW, "tumbler overflow: no I-addresses left in document %s for the text",
                tumblerstring(&hintptr->hintisa));
    (void)xu_changephase(); /* the checks are done; now insert */
    a = segimportcommit();
    reqlogimport(a, length); /* the request's record names the bytes */
    for (done = 0; done < length; done += n) {
        n = min(length - done, segextentroom(a + done));
        locinfo.infotype = GRANTEXT;
        locinfo.granstuff.textstuff.streamaddr = a + done;
        locinfo.granstuff.textstuff.textlength = n;
        insertseq((typecuc *)fullcrumptr, &lsa, &locinfo);
        tumblerincrement(&lsa, 0, n, &lsa);
    }
    ispanptr = (typeispan *)taskalloc(taskptr, sizeof(typeispan));
    ispanptr->itemid = ISPANID;
    ispanptr->next = NULL;
    movetumbler(&spanorigin, &ispanptr->stream);
    tumblersub(&lsa, &spanorigin, &ispanptr->width);
    *ispansetptr = ispanptr;
    return (TRUE);
}

bool createorglgr(typegranf fullcrumptr, typehint *hintptr, typeisa *isaptr) {
    typegranbottomcruminfo locinfo;

    if (!findisatoinsertgr((typecuc *)fullcrumptr, hintptr, isaptr))
        return (FALSE);
    /* A new document needs 4 places for its content's addresses: its
       text's and its links' I-addresses (doc.0.1.N, doc.0.2.N) and the
       spanfilade keys, one digit before the document (its content) and
       before each link (its endsets, doc.0.2.N).  One with more than
       NPLACES - 4 digits (NWIDEPLACES - 4 with a digit of 2^32 or more,
       tumblerplaces()) could not hold them all, so it is refused when it
       is allocated, before anything changes (decided 2026-12-27,
       docs/history/protocol.md; 4 places since 2027-01-01). */
    /* Fixed: the limit was NPLACES - 3, which left no room for a link's
       key: in a document of NPLACES - 3 digits a link has NPLACES digits
       and its endsets' key NPLACES + 1, so CREATELINK's prefixtumbler()
       (insertspanf()) failed with XU_EOVERFLOW in its change phase, after
       the link's orgl was inserted -- an internal error (a restart, code
       7, or an abort) where the request should have been refused.  Such a
       document is now refused when it is made (code 2): a behaviour
       change, documents of NPLACES - 3 digits can no longer be created. */
    /* Fixed: the limit counted NPLACES places even when the address has a
       digit of 2^32 or more, and so holds only NWIDEPLACES: in an account
       such as 1.1.0.4294967296 a version of NWIDEPLACES digits was made,
       and copying its content overflowed its spanfilade key in
       insertspanf()'s prefixtumbler() -- XU_EOVERFLOW in CREATENEWVERSION's
       change phase, an internal error (a restart, code 7, or an abort).
       The limit is now the places of the address's width
       (tumblerplaces()) less 4: such a version is refused (code 2) when it
       is allocated.  A behaviour change: in an account with a wide digit,
       documents of more than NWIDEPLACES - 4 digits can no longer be
       made. */
    if (hintptr->subtype == DOCUMENT && tumblerlength(isaptr) > tumblerplaces(isaptr) - 4)
        xu_fail(XU_EOVERFLOW,
                "tumbler overflow: a new document of %" XU_PRId " digits, more than %" XU_PRId
                ", would have no room for its content's addresses",
                tumblerlength(isaptr), tumblerplaces(isaptr) - 4);
    (void)xu_changephase(); /* the new address is known; now insert it */
    locinfo.infotype = GRANORGL;
    locinfo.granstuff.orglstuff.orglptr = createenf(POOM);
    reserve((typecorecrum *)locinfo.granstuff.orglstuff.orglptr);
    locinfo.granstuff.orglstuff.orglincore = TRUE;
    locinfo.granstuff.orglstuff.apex = NULL; /* not written yet */
    insertseq((typecuc *)fullcrumptr, isaptr, &locinfo);
    unreserve((typecorecrum *)locinfo.granstuff.orglstuff.orglptr);
    return (TRUE);
}

bool findisatoinsertgr(typecuc *fullcrumptr, typehint *hintptr, typeisa *isaptr) {
#if CHECK_GRANF
    validhint(hintptr);
#endif

    if (!isaexistsgr(fullcrumptr, &hintptr->hintisa)) {
        if (hintptr->supertype == NODE && hintptr->subtype == NODE) {
            klugefindisatoinsertnonmolecule(hintptr, isaptr);
            tumblerjustify(isaptr);
#if CHECK_TUMBLER
            asserttumbler(isvalidiaddress(isaptr) && !iszerotumbler(isaptr), isaptr,
                          "a new node or account: an I-address");
#endif
            return (TRUE);
        }
        /* the account of a new document, the document of a new version or
           atom (whose existence the requests check before, requireorgl()) */
        xu_fail(XU_ENOTFOUND, "not found: no such %s %s",
                hintptr->supertype == ACCOUNT ? "account" : "document",
                tumblerstring(&hintptr->hintisa));
    }

    if (hintptr->subtype == ATOM)
        findisatoinsertmolecule(fullcrumptr, hintptr, isaptr);
    else
        findisatoinsertnonmolecule(fullcrumptr, hintptr, isaptr);
    tumblerjustify(isaptr);
    tumblertag(isaptr, ROLE_IA); /* a new address (TODO 7) */
#if CHECK_TUMBLER
    {
        tumbler prefix;

        /* a new address is an I-address under (and not equal to) the hint's */
        asserttumbler(isvalidiaddress(isaptr), isaptr, "a new address: an I-address");
        tumblertruncate(isaptr, tumblerlength(&hintptr->hintisa), &prefix);
        asserttumbler(tumblereq(&prefix, &hintptr->hintisa) &&
                          !tumblereq(isaptr, &hintptr->hintisa),
                      isaptr, "a new address under the hint's address");
    }
#endif
    return (TRUE);
}

static void findisatoinsertmolecule(typecuc *fullcrumptr, typehint *hintptr, typeisa *isaptr) {
    typeisa upperbound, lowerbound;

    tumblerincrement(&hintptr->hintisa, 2, hintptr->atomtype + 1, &upperbound);
    clear(&lowerbound, sizeof(lowerbound));
    findpreviousisagr((typecorecrum *)fullcrumptr, &upperbound, &lowerbound);
    if (tumblerlength(&hintptr->hintisa) == tumblerlength(&lowerbound)) {
        tumblerincrement(&lowerbound, 2, hintptr->atomtype, isaptr);
        tumblerincrement(isaptr, 1, 1, isaptr);
    }
    else if (hintptr->atomtype == TEXTATOM) {
        tumblerincrement(&lowerbound, 0, 1, isaptr);
    }
    else if (hintptr->atomtype == LINKATOM) {
        tumblerincrement(&hintptr->hintisa, 2, 2, isaptr);
        if (tumblercmp(&lowerbound, isaptr) == LESS)
            tumblerincrement(isaptr, 1, 1, isaptr);
        else
            tumblerincrement(&lowerbound, 0, 1, isaptr);
    }
    /* Fixed: the else branch only existed in non-DISTRIBUTION builds, so an
     * unknown atomtype left *isaptr unset in DISTRIBUTION builds. */
    else
        gerror("findisatoinsertmoleculegr\n");
}

/* When the hint's address has no entry in the granfilade, the new orgl gets
   the hint's address itself: this is how CREATENODE_OR_ACCOUNT puts a node
   or account at the address asked for.
   Fixed: a fresh enf.enf had no entry for the default account 1.1.0.1, so
   its first document got the account's own address 1.1.0.1 (and
   createnewversion of it aborted); a new enf.enf now gets the default
   account's entry (createdefaultaccount() in entexit.c).
   Fixed: a document created under any other account that had no entry
   got the account's own address -- in backenddaemon, whose clients log in
   with any account (XACCOUNT) and need not create it first -- and a
   version of a document that did not exist got that document's address.
   Only CREATENODE_OR_ACCOUNT (a NODE, NODE hint) uses a missing address
   now; anything else fails before changing anything (findisatoinsertgr()):
   a document's account must exist. */
static void klugefindisatoinsertnonmolecule(typehint *hintptr, typeisa *isaptr) {
    tumblercopy(&hintptr->hintisa, isaptr);
}

static void findisatoinsertnonmolecule(typecuc *fullcrumptr, typehint *hintptr, typeisa *isaptr) {
    typeisa upperbound, lowerbound;
    INT depth, hintlength;

    depth = hintptr->supertype == hintptr->subtype ? 1 : 2;

    hintlength = tumblerlength(&hintptr->hintisa);

    tumblerincrement(&hintptr->hintisa, depth - 1, 1, &upperbound);

    clear(&lowerbound, sizeof(lowerbound));

    findpreviousisagr((typecorecrum *)fullcrumptr, &upperbound, &lowerbound);

    tumblertruncate(&lowerbound, hintlength + depth, isaptr);

    tumblerincrement(isaptr, tumblerlength(isaptr) == hintlength ? depth : 0, 1, isaptr);
}

bool isaexistsgr(typecuc *crumptr, typeisa *isaptr) {
    typecontext *context;
    bool ret;

    context = retrieve(crumptr, isaptr, WIDTH);
    ret = tumblereq((tumbler *)&context->totaloffset, isaptr);
    contextfree(context);
    return (ret);
}

/* The address of the last thing before upperbound under crumptr, whose
   grasp is *offset, in *offset.  Each node's sons are compared with
   upperbound relative to the node, by the running sum of their widths
   (seqstart(), src/retrie.c). */
void findpreviousisagr(typecorecrum *crumptr, typeisa *upperbound, typeisa *offset) {
    typecorecrum *ptr;
    tumbler rel, sums[2];
    bool in;
    tumbler *sum = &sums[0], *next = &sums[1], *t;

    if (crumptr->height == 0) {
        findlastisaincbcgr((typecbc *)crumptr, offset);
        return;
    }
    seqstart(&rel, sum, offset, upperbound);
    for (ptr = findleftson((typecuc *)crumptr); ptr; ptr = findrightbro(ptr)) {
        ++xustats.work[W_WHERE];
        tumbleradd(sum, &ptr->cwid.dsas[WIDTH], next);
        /* upperbound THRUME or ONMYRIGHTBORDER (not ONMYLEFTBORDER): in
           (grasp, reach]; most sons end before it, so the reach first */
        in = tumblercmp(&rel, next) != GREATER && tumblercmp(&rel, sum) == GREATER;
#if CHECK_ENF
        {
            typewid grasp;
            INT where;

            clear(&grasp, sizeof(grasp));
            tumbleradd(offset, sum, &grasp.dsas[WIDTH]);
            where = whereoncrum(ptr, &grasp, upperbound, WIDTH);
            if ((where == THRUME || where == ONMYRIGHTBORDER) != in)
                gerror("findpreviousisagr: relative to the node is elsewhere\n");
            --xustats.work[W_WHERE]; /* the check's call */
        }
#endif
        if (in || !ptr->rightbro) {
            if (!iszerotumbler(sum))
                tumbleradd(offset, sum, offset);
            findpreviousisagr(ptr, upperbound, offset);
            return;
        }
        t = sum;
        sum = next;
        next = t;
    }
}

void findlastisaincbcgr(typecbc *ptr,
                        typeisa *offset /* offset is last isa if non-text or one char */
) {
    if (ptr->cinfo.infotype == GRANTEXT)
        tumblerincrement(offset, 0, (INT)ptr->cinfo.granstuff.textstuff.textlength - 1, offset);
}

typevstuffset *ispan2vstuffset(typetask *taskptr, typegranf fullcrumptr, typeispan *ispanptr,
                               typevstuffset *vstuffsetptr) {
    typevstuffset vstuffset;
    typeisa lowerbound, upperbound;
    typecontext *context, *temp;

    *vstuffsetptr = NULL;
    movetumbler(&ispanptr->stream, &lowerbound);
    tumbleradd(&lowerbound, &ispanptr->width, &upperbound);
    context = retrieveinspan((typecuc *)fullcrumptr, &lowerbound, &upperbound);
#if DEBUG_GRANF
    foocontextlist("retrieveinspan returning\n", context);
#endif

    for (temp = context; temp; temp = temp->nextcontext) {
#if DEBUG_GRANF
        foocontext("passing context temp =", temp);
#endif
        if (context2vstuff(taskptr, temp, ispanptr, &vstuffset)) {
#if DEBUG_GRANF
            foopointer("vstuffsetptr = ", vstuffsetptr);
            foopointer("vstuffset = ", vstuffset);
            foopointer("&vstuffset->next = ", &((typeitemheader *)vstuffset)->next);
#endif
            *vstuffsetptr = vstuffset;
            vstuffsetptr = (typevstuffset *)&((typeitemheader *)vstuffset)->next;
        }
    }
    contextfree(context);
    return (vstuffsetptr);
}
