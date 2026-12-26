/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

/* xudo2.d - miscellaneous bottom-of-the-top routines */

#include "xanadu.h"

bool specset2ispanset(typetask *taskptr, typespec *specset, typeispanset *ispansetptr, int type) {
    typeorgl docorgl;
#if DEBUG_FEBE
    typeispanset *save = ispansetptr;
#endif

    *ispansetptr = NULL;
    for (; specset; specset = (typespec *)((typeitemheader *)specset)->next) {
        /* REVIEW(c17): ISPAN items from the caller's specset are linked
           into the result in place, and vspanset2ispanset() (permute())
           returns the pointer it was given, not the end of what it added.
           So a VSPEC followed by an ISPAN loses the VSPEC's ispans (the
           ISPAN item overwrites the head they were put at); an ISPAN
           followed by a VSPEC appends the VSPEC's ispans at the end of the
           caller's list, after the VSPEC itself, which is then read as an
           ispan; and the caller's list is changed either way
           (doshowrelationof2versions() reads version1/version2 again).
           RETRIEVEV of "hello" (v) then "abc" (s) returns only "abc". */
        if (((typeitemheader *)specset)->itemid == ISPANID) {
            *ispansetptr = (typeispanset)specset;
            ispansetptr = (typeispanset *)&((typeitemheader *)specset)->next;
        }
        else if (((typeitemheader *)specset)->itemid == VSPECID) {
            /* Fixed: a client-supplied zero docisa reached qerror(), which
               abort()s -- one bad request killed the multi-user daemon.  It
               is now a failed request. */
            if (iszerotumbler(&((typevspec *)specset)->docisa)) {
#if DEBUG_FEBE
                fprintf(stderr, "retrieve called with docisa 0\n");
#endif
                return (FALSE);
            }
            if (!(findorgl(taskptr, granf, &((typevspec *)specset)->docisa, &docorgl, type) /*BERT*/
                  && (ispansetptr = vspanset2ispanset(
                          taskptr, docorgl, ((typevspec *)specset)->vspanset, ispansetptr)))) {
                return (FALSE); /*zzzz*/
            }
        }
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

/* Not called anywhere: a ready-made hint validator for docs/TODO.md item 6
   (validators and debug assertions). */
void validhint(typehint *hintptr) {
    if ((hintptr->supertype < NODE) || (hintptr->supertype > DOCUMENT) ||
        (hintptr->subtype < ACCOUNT) || (hintptr->subtype > ATOM) || (hintptr->atomtype < 0) ||
        (hintptr->atomtype > 2) || (hintptr->subtype < hintptr->supertype) ||
        ((hintptr->subtype - hintptr->supertype) > 1) ||
        ((hintptr->subtype == ATOM) == !hintptr->atomtype)) {
        gerror("bad hint");
    }
}

bool acceptablevsa(tumbler *vsaptr, typeorgl orglptr) {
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
    if (threevsaptr) {
        tumblerclear(threevsaptr);
        tumblerincrement(threevsaptr, 0, 3, threevsaptr);
        tumblerincrement(threevsaptr, 1, 1, threevsaptr);
    }
    return (TRUE);
}

bool ispansetandspecsets2spanpairset(typetask *taskptr, typeispanset ispanset, typespecset specset1,
                                     typespecset specset2, typespanpairset *pairsetptr) {
#if DEBUG_FEBE
    fprintf(stderr, "entering ispansetandspecsets2spanpairset\n");
#endif
    if (ispanset == NULL) {
        *pairsetptr = NULL;
#if DEBUG_FEBE
        fprintf(stderr, "ispanset NULL, no relation\n");
#endif
    }
    else {
        restrictspecsetsaccordingtoispans(taskptr, ispanset, &specset1, &specset2);
        makespanpairset(taskptr, ispanset, specset1, specset2, pairsetptr);
#if DEBUG_FEBE
        foo("after makespanpairset\n");
        if (debug)
            dumpspanpairset(*pairsetptr);
#endif
    }
#if DEBUG_FEBE
    fprintf(stderr, "leaving ispansetandspecsets2spanpairset\n");
#endif
    return (TRUE);
}
