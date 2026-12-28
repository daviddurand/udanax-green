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

static void klugefindisatoinsertnonmolecule(typecuc *fullcrumptr, typehint *hintptr,
                                            typeisa *isaptr);
static void findisatoinsertmolecule(typecuc *fullcrumptr, typehint *hintptr, typeisa *isaptr);
static void findisatoinsertnonmolecule(typecuc *fullcrumptr, typehint *hintptr, typeisa *isaptr);
typeorgl fetchorglgr(typetask *taskptr, typegranf fullcrumptr, typeisa *address) {
    typecrumcontext *context;
    typecuc *ret;

#if DEBUG_GRANF
    if (debug) {
        fprintf(stderr, "fetchorglgr ");
        dumptumbler(address);
        fprintf(stderr, "\n");
    }
#endif

    if (tumblercmp(&((typecuc *)fullcrumptr)->cwid.dsas[WIDTH], address) == LESS)
        return (NULL);

    if ((context = retrievecrums((typecuc *)fullcrumptr, address, WIDTH)) == NULL)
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

    /* REVIEW(c17): a client can abort the backend by inserting text into a
       document whose address has more than NPLACES - 3 digits: the text's
       I-address doc.0.1.N does not fit, and findisatoinsertmolecule()'s
       tumblerincrement() calls xu_fail(XU_EOVERFLOW), which aborts because
       INSERT has no read phase (docs/TODO.md item 3), although nothing has
       changed yet.  Such documents are easy to make: CREATENEWVERSION of a
       version of a version ... -- with NPLACES 16 the 8th version in a
       chain from 1.1.0.1.0.1 has 14 digits -- and they can never hold text
       (nor links, doc.0.2.N).  Decided: the allocation refuses such
       addresses, before anything changes (docs/TODO.md item 3). */
    if (!findisatoinsertgr((typecuc *)fullcrumptr, hintptr, &lsa))
        return (FALSE);
    movetumbler(&lsa, &spanorigin);
    for (; textset; textset = textset->next) {
        /* Fixed: the length was not checked against GRANTEXTLENGTH, so a longer
         * one overran the stack-allocated locinfo.textstring.  (Both front ends
         * now limit text items to GRANTEXTLENGTH; this is a backstop.) */
        if (textset->length < 0 || textset->length > GRANTEXTLENGTH)
            return (FALSE);
        locinfo.infotype = GRANTEXT;
        locinfo.granstuff.textstuff.textlength = (unsigned)textset->length;
        locinfo.granstuff.textstuff.textstring = textset->string; /* borrowed */
        insertseq((typecuc *)fullcrumptr, &lsa, &locinfo);
        tumblerincrement(&lsa, 0, textset->length, &lsa);
    }
    ispanptr = (typeispan *)taskalloc(taskptr, sizeof(typeispan));
    ispanptr->itemid = ISPANID;
    ispanptr->next = NULL;
    movetumbler(&spanorigin, &ispanptr->stream);
    tumblersub(&lsa, &spanorigin, &ispanptr->width);
    *ispansetptr = ispanptr;
    return (TRUE);
}

bool createorglgr(typetask *taskptr, typegranf fullcrumptr, typehint *hintptr, typeisa *isaptr) {
    typegranbottomcruminfo locinfo;

    if (!findisatoinsertgr((typecuc *)fullcrumptr, hintptr, isaptr))
        return (FALSE);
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
            klugefindisatoinsertnonmolecule(fullcrumptr, hintptr, isaptr);
            tumblerjustify(isaptr);
#if CHECK_TUMBLER
            asserttumbler(isvalidiaddress(isaptr) && !iszerotumbler(isaptr), isaptr,
                          "a new node or account: an I-address");
#endif
            return (TRUE);
        }
#if DEBUG_GRANF
        fprintf(stderr, "nothing at hintisa\n");
#endif
        return (FALSE);
    }

    if (hintptr->subtype == ATOM)
        findisatoinsertmolecule(fullcrumptr, hintptr, isaptr);
    else
        findisatoinsertnonmolecule(fullcrumptr, hintptr, isaptr);
    tumblerjustify(isaptr);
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
static void klugefindisatoinsertnonmolecule(typecuc *fullcrumptr, typehint *hintptr,
                                            typeisa *isaptr) {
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

void findpreviousisagr(typecorecrum *crumptr, typeisa *upperbound, typeisa *offset) {
    RECURSIVE /* findpreviousisagr*/ INT tmp;
    typecorecrum *ptr;

    if (crumptr->height == 0) {
        findlastisaincbcgr((typecbc *)crumptr, offset);
        return;
    }
    for (ptr = findleftson((typecuc *)crumptr); ptr; ptr = findrightbro(ptr)) {
        if ((tmp = whereoncrum(ptr, (typewid *)offset, upperbound, WIDTH)) == THRUME ||
            tmp == /*ONMYLEFTBORDER*/ ONMYRIGHTBORDER || !ptr->rightbro) {
            findpreviousisagr(ptr, upperbound, offset);
            return;
        }
        else {
            tumbleradd(offset, &ptr->cwid.dsas[WIDTH], offset);
        }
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
    context = retrieveinspan((typecuc *)fullcrumptr, &lowerbound, &upperbound, WIDTH);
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
