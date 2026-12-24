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

    /* REVIEW(c17): possible: this reads the orglstuff arm of the granstuff union before
     * infotype is checked.  For a GRANTEXT crum it reinterprets text bytes as a pointer
     * and a disk block number, so text that happens to start with zero bytes (and the
     * right pattern after) aborts with a bogus "No orgl core ptr" error.  Move this
     * check inside the GRANORGL branch. */
    if (!context->corecrum->cinfo.granstuff.orglstuff.orglptr &&
        context->corecrum->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber == DISKPTRNULL) {
        gerror("No orgl core ptr when diskptr is null.\n");
    }

    if (context->corecrum->cinfo.infotype == GRANORGL) {
        if (!context->corecrum->cinfo.granstuff.orglstuff.orglincore) {
            if (context->corecrum->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber ==
                DISKPTRNULL) {
                gerror("fetchorglgr null diskorglptr\n");
            }
            inorgl(context->corecrum);
        }
        ret = context->corecrum->cinfo.granstuff.orglstuff.orglptr;
        if (!ret) {
            gerror("fetchorglgr null orglptr\n");
        }
    }
    else {
        /* REVIEW(c17): reachable from a client request: a document address
           that names text (or a non-orgl crum) of the granfilade, e.g.
           RETRIEVEDOCVSPANSET of doc.0.1.1 after opening it (opening does
           not look at the granfilade), ends here and qerror() aborts the
           backend.  It should return NULL, so that findorgl() fails the
           request. */
#if DEBUG_GRANF
        dump((typecorecrum *)context->corecrum);
#endif
        qerror("I should have found an orgl in fetchorglgr\n");
    }
    crumcontextfree(context);
    rejuvinate((typecorecrum *)ret);
    return ((typeorgl)ret);
}

bool inserttextgr(typetask *taskptr, typegranf fullcrumptr, typehint *hintptr, typetextset textset,
                  typeispanset *ispansetptr) {
    tumbler lsa, spanorigin;
    typegranbottomcruminfo locinfo;
    typeispan *ispanptr;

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
        movmem(textset->string, locinfo.granstuff.textstuff.textstring,
               locinfo.granstuff.textstuff.textlength);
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
    locinfo.granstuff.orglstuff.diskorglptr.diskblocknumber = DISKPTRNULL;
    locinfo.granstuff.orglstuff.diskorglptr.insidediskblocknumber = 0;
    insertseq((typecuc *)fullcrumptr, isaptr, &locinfo);
    rejuvinate((typecorecrum *)locinfo.granstuff.orglstuff.orglptr);
    return (TRUE);
}

bool findisatoinsertgr(typecuc *fullcrumptr, typehint *hintptr, typeisa *isaptr) {

    if (!isaexistsgr(fullcrumptr, &hintptr->hintisa)) {
        if (hintptr->subtype != ATOM) {

            klugefindisatoinsertnonmolecule(fullcrumptr, hintptr, isaptr);
            tumblerjustify(isaptr);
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
   REVIEW(c17): a document created under any other account that has no
   entry still gets the account's own address -- in backenddaemon, whose
   clients log in with any account (XACCOUNT) and need not create it
   first.  Creating documents should require the account to exist (or
   create it). */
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
