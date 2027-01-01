/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

/* xudo2.d - miscellaneous bottom-of-the-top routines */

#include "xanadu.h"

/* The I-spans of a specset, in its order: I-span items as they are (copied),
   V-specs converted through their documents.  The caller's specset is not
   changed.
   Fixed: I-span items were linked into the result in place, and
   vspanset2ispanset() returns the pointer it was given, not the end of
   what it added; so a V-spec followed by an I-span item lost its I-spans
   (RETRIEVEV of "hello" (v) then "abc" (s) returned only "abc", and
   FINDDOCSCONTAINING missed documents), an I-span item followed by a V-spec
   read the V-spec as an I-span, and the caller's list was changed. */
bool specset2ispanset(typetask *taskptr, typespec *specset, typeispanset *ispansetptr, int type) {
    typeorgl docorgl;
    typeispan *ispan;
#if DEBUG_FEBE
    typeispanset *save = ispansetptr;
#endif

    *ispansetptr = NULL;
    for (; specset; specset = (typespec *)((typeitemheader *)specset)->next) {
        if (((typeitemheader *)specset)->itemid == ISPANID) {
            ispan = (typeispan *)taskalloc(taskptr, sizeof(typeispan));
            movmem(specset, ispan, sizeof(typeispan));
            ispan->next = NULL;
            *ispansetptr = ispan;
        }
        else if (((typeitemheader *)specset)->itemid == VSPECID) {
            /* Fixed: a client-supplied zero docisa reached qerror(), which
               abort()s -- one bad request killed the multi-user daemon.  It
               is now a failed request (code 1, requireorgl()). */
            docorgl = requireorgl(taskptr, &((typevspec *)specset)->docisa, type, "document");
            (void)vspanset2ispanset(taskptr, docorgl, ((typevspec *)specset)->vspanset,
                                    ispansetptr);
        }
        while (*ispansetptr)
            ispansetptr = &(*ispansetptr)->next;
    }
#if DEBUG_FEBE
    fooitemset("specset2ispanset\nISPANSET\n", (typeitemset)(*save));
#endif
    return (TRUE);
}

bool tumbler2spanset(typetask *taskptr, typeisa *tumblerptr, typespanset *spansetptr) {
    typespan *spanptr;

    spanptr = (typespan *)taskalloc(taskptr, sizeof(typespan));
    spanptr->next = NULL;
    spanptr->itemid = ISPANID;
    movetumbler(tumblerptr, &spanptr->stream);
    tumblerclear(&spanptr->width);
    tumblerincrement(&spanptr->width, tumblerlength(tumblerptr) - 1 /*zzzzz*/, 1, &spanptr->width);
    tumblertag(&spanptr->stream, ROLE_IA); /* TODO 7 */
    tumblertag(&spanptr->width, ROLE_ID);
    *spansetptr = spanptr;
    return (TRUE);
}

/*  bool
 spanset2tumbler (taskptr, spanset, tmblptr)
 typetask *taskptr;
 typespanset spanset;
 tumbler *tmblptr;
 {

 if (spanset->next || !iszerotumbler(&spanset->width))
 return (FALSE);
 tmblptr = (tumbler *) eallocwithtag(sizeof(tumbler),TUMBLERTAG);
 movetumbler (&spanset->stream, tmblptr// SUSPECT //);
 return (TRUE);
 }*/

void makehint(INT typeabove, INT typebelow, INT typeofatom, typeisa *isaptr, typehint *hintptr) {
    hintptr->supertype = typeabove;
    hintptr->subtype = typebelow;
    hintptr->atomtype = typeofatom;
    movetumbler(isaptr, &hintptr->hintisa);
}

/*
 * validhint(hint) -- a hint is one makehint() can make: from a node, an
 * account or a document (supertype) to the same kind or the next one down
 * (subtype: node, account, document or atom), an atom type (TEXTATOM,
 * LINKATOM) exactly when the subtype is ATOM, and an I-address
 * (docs/tumblers.md section 7.3).  gerror() otherwise.  Called under
 * CHECK_GRANF by findisatoinsertgr().  (It was long unused, and refused
 * the subtype NODE of CREATENODE_OR_ACCOUNT's NODE, NODE hint.)
 */
void validhint(typehint *hintptr) {
    if ((hintptr->supertype < NODE) || (hintptr->supertype > DOCUMENT) ||
        (hintptr->subtype < NODE) || (hintptr->subtype > ATOM) || (hintptr->atomtype < 0) ||
        (hintptr->atomtype > 2) || (hintptr->subtype < hintptr->supertype) ||
        ((hintptr->subtype - hintptr->supertype) > 1) ||
        ((hintptr->subtype == ATOM) == !hintptr->atomtype) || !isvalidiaddress(&hintptr->hintisa)) {
        fprintf(stderr, "bad hint: %" XU_PRId " -> %" XU_PRId ", atom type %" XU_PRId ", at ",
                hintptr->supertype, hintptr->subtype, hintptr->atomtype);
        printtumbler(stderr, &hintptr->hintisa);
        fprintf(stderr, "\n");
        gerror("bad hint");
    }
}

/* Fixed: INSERT and COPY accepted any V-address: nothing checked that it
   was a V-position subspace.position (docs/tumblers.md section 2.2), so
   text was inserted at 0.1, at 1.1.1 or at a position with leading zeros
   (a smoke test inserted at one with 12), making POOM crums at V-addresses
   that retrieval and rearrangement do not expect.  The front ends refuse
   such a V-address (vpositionarg(), task.c); this is for checks against
   the document (none yet). */
bool acceptablevsa(void) {
    return (TRUE);
}

bool insertendsetsinspanf(typetask *taskptr, typespanf spanfptr, typeisa *linkisaptr,
                          typesporglset fromsporglset, typesporglset tosporglset,
                          typesporglset threesporglset) {
    if (!(insertspanf(taskptr, spanfptr, linkisaptr, fromsporglset, LINKFROMSPAN) &&
          insertspanf(taskptr, spanfptr, linkisaptr, tosporglset, LINKTOSPAN)))
        return (FALSE);
    if (threesporglset) {
        if (!insertspanf(taskptr, spanfptr, linkisaptr, threesporglset, LINKTHREESPAN)) {
            return (FALSE);
        }
    }
    return (TRUE);
}

bool insertendsetsinorgl(typetask *taskptr, tumbler *linkisaptr, typeorgl link, tumbler *fromvsa,
                         typesporglset fromsporglset, tumbler *tovsa, typesporglset tosporglset,
                         tumbler *threevsa, typesporglset threesporglset) {
    if (!(insertpm(taskptr, linkisaptr, link, fromvsa, fromsporglset) &&
          insertpm(taskptr, linkisaptr, link, tovsa, tosporglset))) {
        return (FALSE);
    }
    if (threevsa && threesporglset) {
        if (!insertpm(taskptr, linkisaptr, link, threevsa, threesporglset)) {
            return (FALSE);
        }
    }
    else {
#if DEBUG_FEBE
        fprintf(stderr, "leaving INSERTENDSETSINORGL 4\n");
        fprintf(stderr, " threevsa ptr= %p threesporglset ptr = %p threesvsa = \n", threevsa,
                threesporglset);
        dumptumbler(threevsa);
#endif
    }
    return (TRUE);
}

bool findnextlinkvsa(typetask *taskptr, typeisa *docisaptr, tumbler *vsaptr) {
    tumbler vspanreach, firstlink;
    typevspan vspan;
    tumblerclear(&firstlink);
    tumblerincrement(&firstlink, 0, 2, &firstlink);
    tumblerincrement(&firstlink, 1, 1, &firstlink);
    tumblertag(&firstlink, ROLE_VP); /* 2.1 (TODO 7) */

    /* Fixed: doretrievedocvspan()'s failure was ignored and the
       uninitialized vspan used. */
    if (!doretrievedocvspan(taskptr, docisaptr, &vspan))
        return (FALSE);
    tumbleradd(&vspan.stream, &vspan.width, &vspanreach);
    if (tumblercmp(&vspanreach, &firstlink) == LESS)
        movetumbler(&firstlink, vsaptr);
    else
        movetumbler(&vspanreach, vsaptr);
    return (TRUE);
}

bool setlinkvsas(tumbler *fromvsaptr, tumbler *tovsaptr, tumbler *threevsaptr) {
    tumblerclear(fromvsaptr);
    tumblerincrement(fromvsaptr, 0, 1, fromvsaptr);
    tumblerincrement(fromvsaptr, 1, 1, fromvsaptr);
    tumblerclear(tovsaptr);
    tumblerincrement(tovsaptr, 0, 2, tovsaptr);
    tumblerincrement(tovsaptr, 1, 1, tovsaptr);
    tumblertag(fromvsaptr, ROLE_VP); /* TODO 7 */
    tumblertag(tovsaptr, ROLE_VP);
    if (threevsaptr) {
        tumblerclear(threevsaptr);
        tumblerincrement(threevsaptr, 0, 3, threevsaptr);
        tumblerincrement(threevsaptr, 1, 1, threevsaptr);
        tumblertag(threevsaptr, ROLE_VP);
    }
    return (TRUE);
}
