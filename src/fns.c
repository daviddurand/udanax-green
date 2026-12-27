/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* Fns.d -  Xanadu Back-end Top Level Functions */
/* Created  7/25/80 */

#include "xanadu.h"
#include "players.h"
#include "requests.h"

void finddocscontaining(typetask *taskptr) {
    typespecset specset;
    typelinkset addressset;

    xu_readphase(); /* reads and checks only; no change */
    if (getfinddocscontaining(taskptr, &specset) &&
        dofinddocscontaining(taskptr, specset, &addressset))
        putfinddocscontaining(taskptr, (typeitemset)addressset);
    else
        putrequestfailed(taskptr);
}

void copy(typetask *taskptr) {
    typeisa docisa, vsa;
    typespecset localspecset;

    if (getcopy(taskptr, &docisa, &vsa, &localspecset) &&
        docopy(taskptr, &docisa, &vsa, localspecset))
        putcopy(taskptr);
    else
        putrequestfailed(taskptr);
}

/*void insert (taskptr)
 typetask *taskptr;
 {
 typeisa docisa, vsa;
 typetextset textset;

 if (
 getinsert (taskptr, &docisa, &vsa, &textset)
 && doinsert (taskptr, &docisa, &vsa, textset))
 putinsert (taskptr);
 else
 putrequestfailed (taskptr);
 }*/

void insert(/* cheating version for unix zzz */
            typetask *taskptr) {
    typeisa docisa, vsa;
    typetextset textset;

    /* Fixed: a getinsert() failure was ignored and the request carried out on
       uninitialized arguments (and reported as successful). */
    if (!getinsert(taskptr, &docisa, &vsa, &textset)) {
        putrequestfailed(taskptr);
        return;
    }
    /* REVIEW(c17): the success reply is written before doinsert() runs, so
       an insert that fails (no such document, not open for writing) is
       reported as done ("0~") -- the client believes text is there that is
       not.  As rearrange() was before it was fixed (docs/TODO.md item 25).
       deletevspan() below has the same problem. */
    putinsert(taskptr);
    if (!doinsert(taskptr, &docisa, &vsa, textset)) {
#if DEBUG_FEBE
        fprintf(stderr, "requestfailed in insert\n");
#endif
    }
}

void createlink(typetask *taskptr) {
    typeisa docisa, linkisa;
    typespecset fromspecset, tospecset, threespecset;

    xu_readphase(); /* until the new address is known (createorglgr()) */
    if (getcreatelink(taskptr, &docisa, &fromspecset, &tospecset, &threespecset) &&
        docreatelink(taskptr, &docisa, fromspecset, tospecset, threespecset, &linkisa)) {
        putcreatelink(taskptr, &linkisa);
    }
    else
        putrequestfailed(taskptr);
}

void followlink(typetask *taskptr) {
    typeisa linkisa;
    typespecset specset;
    INT whichend;

    xu_readphase(); /* reads and checks only; no change */
    if (getfollowlink(taskptr, &linkisa, &whichend) &&
        dofollowlink(taskptr, &linkisa, &specset, whichend)) {
        putfollowlink(taskptr, specset);
    }
    else
        putrequestfailed(taskptr);
}

void retrievedocvspanset(typetask *taskptr) {
    typeisa docisa;
    typevspanset vspanset;

    xu_readphase(); /* reads and checks only; no change */
    if (getretrievedocvspanset(taskptr, &docisa) &&
        doretrievedocvspanset(taskptr, &docisa, &vspanset))
        putretrievedocvspanset(taskptr, &vspanset);
    else
        putrequestfailed(taskptr);
}

void rearrange(/* speed hack for unix */
               typetask *taskptr) {
    typeisa docisa;
    typecutseq cutseq;

    /* Fixed: a getrearrange() failure was ignored and the request carried out on
       uninitialized arguments (and reported as successful). */
    if (!getrearrange(taskptr, &docisa, &cutseq)) {
        putrequestfailed(taskptr);
        return;
    }
    /* Fixed: the success reply went out before dorearrange() ran, so a
       rearrangement that failed (no such document, or not open for
       writing) was reported as done. */
    if (dorearrange(taskptr, &docisa, &cutseq)) {
        putrearrange(taskptr);
    }
    else {
#if DEBUG_FEBE
        fprintf(stderr, "rearrange failed \n");
#endif
        putrequestfailed(taskptr);
    }
}

void retrievev(typetask *taskptr) {
    typespecset specset;
    typevstuffset vstuffset;

    xu_readphase(); /* reads and checks only; no change */
    if (getretrievev(taskptr, &specset) && doretrievev(taskptr, specset, &vstuffset))
        putretrievev(taskptr, &vstuffset);
    else
        putrequestfailed(taskptr);
}

void findlinksfromtothree(typetask *taskptr) {
    typespecset fromvspecset, tovspecset, threevspecset;
    typeispanset homeset;
    typelinkset linkset;

    xu_readphase(); /* reads and checks only; no change */
    if (getfindlinksfromtothree(taskptr, &fromvspecset, &tovspecset, &threevspecset, &homeset) &&
        dofindlinksfromtothree(taskptr, fromvspecset, tovspecset, threevspecset, homeset, &linkset))
        putfindlinksfromtothree(taskptr, linkset);
    else
        putrequestfailed(taskptr);
}

void findnumoflinksfromtothree(typetask *taskptr) {
    typespecset fromvspecset, tovspecset, threevspecset;
    typeispanset homeset;
    INT numberoflinks;

    xu_readphase(); /* reads and checks only; no change */
    if (getfindnumoflinksfromtothree(taskptr, &fromvspecset, &tovspecset, &threevspecset,
                                     &homeset) &&
        dofindnumoflinksfromtothree(taskptr, (typespecset *)fromvspecset, (typespecset *)tovspecset,
                                    (typespecset *)threevspecset, homeset, &numberoflinks))
        putfindnumoflinksfromtothree(taskptr, numberoflinks);
    else
        putrequestfailed(taskptr);
}

void findnextnlinksfromtothree(typetask *taskptr) {
    typespecset fromvspecset, tovspecset, threevspecset;
    typeispanset homeset;
    typeisa lastlink;
    typelinkset nextlinkset;
    INT n;

    xu_readphase(); /* reads and checks only; no change */
    if (getfindnextnlinksfromtothree(taskptr, &fromvspecset, &tovspecset, &threevspecset, &homeset,
                                     &lastlink, &n) &&
        dofindnextnlinksfromtothree(taskptr, (typevspec *)fromvspecset, (typevspec *)tovspecset,
                                    (typevspec *)threevspecset, homeset, &lastlink, &nextlinkset,
                                    &n))
        putfindnextnlinksfromtothree(taskptr, n, nextlinkset);
    else
        putrequestfailed(taskptr);
}

void navigateonht(typetask *taskptr) {
#if DEBUG_FEBE
    error(taskptr, "GACK !  (historical trace)\n");
#endif
}

void showrelationof2versions(typetask *taskptr) {
    typespecset version1, version2;
    typespanpairset relation;

    xu_readphase(); /* reads and checks only; no change */
    if (getshowrelationof2versions(taskptr, &version1, &version2) &&
        doshowrelationof2versions(taskptr, version1, version2, &relation))
        putshowrelationof2versions(taskptr, relation);
    else
        putrequestfailed(taskptr);
}

void createnewdocument(typetask *taskptr) {
    typeisa newdocisa;

    xu_readphase(); /* until the new address is known (createorglgr()) */
    getcreatenewdocument();
    if (docreatenewdocument(taskptr, &newdocisa))
        putcreatenewdocument(taskptr, &newdocisa);
    else
        putrequestfailed(taskptr);
}

void createnewversion(typetask *taskptr) {
    typeisa originaldocisa, newdocisa;

    xu_readphase(); /* until the new address is known (createorglgr()) */
    /* Fixed: the original document was passed as wheretoputit, which
       docreatenewversion() takes as the account to put the version under, so
       a version of another account's document got an address inside that
       document (doc.0.1), which the requester could not open: the internal
       doopen() failed and the backend aborted.  The version now goes under
       the requester's account (a version of one's own document still goes
       under the document). */
    if (getcreatenewversion(taskptr, &originaldocisa) &&
        docreatenewversion(taskptr, &originaldocisa, &taskptr->account, &newdocisa))
        putcreatenewversion(taskptr, &newdocisa);
    else
        putrequestfailed(taskptr);
}

void retrievedocvspan(typetask *taskptr) {
    typeisa docisa;
    typevspan vspan;

    xu_readphase(); /* reads and checks only; no change */
    if (getretrievedocvspan(taskptr, &docisa) && doretrievedocvspan(taskptr, &docisa, &vspan))
        putretrievedocvspan(taskptr, &vspan);
    else
        putrequestfailed(taskptr);
}

void deletevspan(/* kluged unix version for speed */
                 typetask *taskptr) {
    typeisa docisa;
    typespan vspan;

    /* Fixed: a getdeletevspan() failure was ignored and the request carried out on
       uninitialized arguments (and reported as successful). */
    if (!getdeletevspan(taskptr, &docisa, &vspan)) {
        putrequestfailed(taskptr);
        return;
    }
    /* REVIEW(c17): the success reply is written before dodeletevspan()
       runs, so a deletion that fails (no such document, not open for
       writing) is reported as done ("12~"). */
    putdeletevspan(taskptr);
    if (!dodeletevspan(taskptr, &docisa, &vspan)) {
#if DEBUG_FEBE
        fprintf(stderr, "deletevspan failed \n");
#endif
    }
}

void retrieveendsets(typetask *taskptr) {
    typespecset specset, fromset, toset, threeset;

    xu_readphase(); /* reads and checks only; no change */
    if (getretrieveendsets(taskptr, &specset) &&
        doretrieveendsets(taskptr, specset, &fromset, &toset, &threeset)) {

        putretrieveendsets(taskptr, fromset, toset, threeset);
    }
    else
        putrequestfailed(taskptr);
}

void xaccount(typetask *taskptr) {

    if (getxaccount(taskptr, &(player[user].account))) {
        putxaccount(taskptr);
    }
    else {
        putrequestfailed(taskptr);
    }
}

void createnode_or_account(typetask *taskptr) {
    tumbler t;

    xu_readphase(); /* until the new address is known (createorglgr()) */
    if (getcreatenode_or_account(taskptr, &t) && docreatenode_or_account(taskptr, &t)) {
        putcreatenode_or_account(taskptr, &t);
    }
    else {
        putrequestfailed(taskptr);
    }
}

void myopen(typetask *taskptr) {
    tumbler t, newt;
    INT type, mode;

    if (getopen(taskptr, &t, &type, &mode) &&
        doopen(taskptr, &t, &newt, (int)type, (int)mode, user)) {
        putopen(taskptr, &newt);
    }
    else {
        putrequestfailed(taskptr);
    }
}

void myclose(typetask *taskptr) {
    tumbler t;

    if (getclose(taskptr, &t) && doclose(taskptr, &t, user)) {
        putclose(taskptr);
    }
    else {
        putrequestfailed(taskptr);
    }
}

/* The front end ends the session once the reply is out (be.c, bed.c,
   xumain.c).  (backend exited here, through diskexit(), so the reply left
   only because exit() flushed stdout, and never once it was buffered.) */
void quitxanadu(typetask *taskptr) {

    putquitxanadu(taskptr);
    if (backenddaemon)
        dobertexit(user); /* Close all of the user's outstanding opens */
}
