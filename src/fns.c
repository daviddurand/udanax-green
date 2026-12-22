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

extern int backenddaemon;

void finddocscontaining(typetask *taskptr) {
    typespecset specset;
    typelinkset addressset;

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

#ifdef UnDEfined
void copy(/* kluged unix version for speed */
          typetask *taskptr) {
    typeisa docisa, vsa;
    typespecset localspecset;

    (void)getcopy(taskptr, &docisa, &vsa, &localspecset);
    (void)putcopy(taskptr);
    if (!docopy(taskptr, &docisa, &vsa, /*& ECH according to lint*/
                &localspecset))         /* zzz aug 21 1999 reg ? this may cause trouble **/
#ifndef DISTRIBUTION
        fprintf(stderr, "copy failed \n");
#else
        ;
#endif
}
#endif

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
    putinsert(taskptr);
    if (!doinsert(taskptr, &docisa, &vsa, textset))
#ifndef DISTRIBUTION
        fprintf(stderr, "requestfailed in insert\n");
#else
        ;
#endif
}

void createlink(typetask *taskptr) {
    typeisa docisa, linkisa;
    typespecset fromspecset, tospecset, threespecset;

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

    if (getretrievedocvspanset(taskptr, &docisa) &&
        doretrievedocvspanset(taskptr, &docisa, &vspanset))
        putretrievedocvspanset(taskptr, &vspanset);
    else
        putrequestfailed(taskptr);
}

/* void rearrange (taskptr)
 typetask *taskptr;
 {
 typeisa docisa;
 typecutseq cutseq;

 if (
 getrearrange (taskptr, &docisa, &cutseq)
 && dorearrange (taskptr, &docisa, &cutseq))
 putrearrange (taskptr);
 else
 putrequestfailed (taskptr);
 }
 */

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
    putrearrange(taskptr);
    if (!dorearrange(taskptr, &docisa, &cutseq))
#ifndef DISTRIBUTION
        fprintf(stderr, "rearrange failed \n");
#else
        ;
#endif
}

void retrievev(typetask *taskptr) {
    typespecset specset;
    typevstuffset vstuffset;

    if (getretrievev(taskptr, &specset) && doretrievev(taskptr, specset, &vstuffset))
        putretrievev(taskptr, &vstuffset);
    else
        putrequestfailed(taskptr);
}

void findlinksfromtothree(typetask *taskptr) {
    typespecset fromvspecset, tovspecset, threevspecset;
    typeispanset homeset;
    typelinkset linkset;

    if (getfindlinksfromtothree(taskptr, &fromvspecset, &tovspecset, &threevspecset, &homeset) &&
        dofindlinksfromtothree(taskptr, fromvspecset, tovspecset, threevspecset,
                               (typeispan *)NULL /*homeset*/, &linkset))
        putfindlinksfromtothree(taskptr, linkset);
    else
        putrequestfailed(taskptr);
}

void findnumoflinksfromtothree(typetask *taskptr) {
    typespecset fromvspecset, tovspecset, threevspecset;
    typeispanset homeset;
    INT numberoflinks;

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
#ifndef DISTRIBUTION
    error(taskptr, "GACK !  (historical trace)\n");
#endif
    /*
     typeisa docisa, htisa;
     typehtpath turninginstructions;
     if (getnavigateonht(taskptr, &docisa, &htisa, &turninginstructions))
     donavigateonht(taskptr, &docisa, &htisa, &turninginstructions);
     */
}

void showrelationof2versions(typetask *taskptr) {
    typespecset version1, version2;
    typespanpairset relation;

    if (getshowrelationof2versions(taskptr, &version1, &version2) &&
        doshowrelationof2versions(taskptr, version1, version2, &relation))
        putshowrelationof2versions(taskptr, relation);
    else
        putrequestfailed(taskptr);
}

/*
 void showrelationof2versions (taskptr)
 typetask *taskptr;
 {
 typeisa doc1, doc2;
 INT relation;  // temp //

 if (getshowrelationof2versions(taskptr, &doc1, &doc2))
 if (doshowrelationof2versions(taskptr, &doc1, &doc2,  &relation))
 putshowrelationof2versions(taskptr, &relation);
 }
 */

void createnewdocument(typetask *taskptr) {
    typeisa newdocisa;

    getcreatenewdocument();
    if (docreatenewdocument(taskptr, &newdocisa))
        putcreatenewdocument(taskptr, &newdocisa);
    else
        putrequestfailed(taskptr);
}

void createnewversion(typetask *taskptr) {
    typeisa originaldocisa, newdocisa;

    if (getcreatenewversion(taskptr, &originaldocisa) &&
        docreatenewversion(taskptr, &originaldocisa, &originaldocisa, &newdocisa))
        putcreatenewversion(taskptr, &newdocisa);
    else
        putrequestfailed(taskptr);
}

void retrievedocvspan(typetask *taskptr) {
    typeisa docisa;
    typevspan vspan;

    if (getretrievedocvspan(taskptr, &docisa) && doretrievedocvspan(taskptr, &docisa, &vspan))
        putretrievedocvspan(taskptr, &vspan);
    else
        putrequestfailed(taskptr);
}

/*
 void deletevspan (taskptr)
 typetask *taskptr;
 {
 typeisa docisa;
 typespan vspan;

 if (
 getdeletevspan (taskptr, &docisa, &vspan)
 && dodeletevspan (taskptr, &docisa, &vspan))
 putdeletevspan (taskptr);
 else
 putrequestfailed (taskptr);
 }
 */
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
    putdeletevspan(taskptr);
    if (!dodeletevspan(taskptr, &docisa, &vspan))
#ifndef DISTRIBUTION
        fprintf(stderr, "deletevspan failed \n");
#else
        ;
#endif
}

void retrieveendsets(typetask *taskptr) {
    typespecset specset, fromset, toset, threeset;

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

    if (getopen(taskptr, &t, &type, &mode) && doopen(taskptr, &t, &newt, type, mode, user)) {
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

void quitxanadu(typetask *taskptr) {

    putquitxanadu(taskptr);
    if (!backenddaemon) {
        if (interfaceinput) {
            fprintf(interfaceinput, "%d~\n", QUIT);
            fclose(interfaceinput);
        }
        diskexit();
    }
    else
        dobertexit(user); /* Close all of the user's outstanding opens */
}
