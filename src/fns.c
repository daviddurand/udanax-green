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
#include "requests.h"
#include "reqlog.h"
#include "engine.h"

/*
 * A handler answers with its put*() function when the request succeeds.
 * When its get*() function finds the arguments malformed it refuses the
 * request (xu_refuse(), code 1; dorequest() sends the failure reply).  Its
 * do*() function checks everything else before it changes anything and
 * fails the request with xu_fail() and the code (headers/xuerror.h), so
 * once the arguments are parsed it returns TRUE: FALSE is an internal
 * error (failed()).
 */
/* Unless a reader refused it already (the first refusal counts): the
   argument being read is missing or does not parse. */
static void malformed(void) {
    /* failure: any request */
    refusearg(XU_EINPUT, "missing or malformed");
}

_Noreturn static void failed(INT request) {
    fprintf(stderr, "%s: ", requestname(request));
    gerror("the do*() function returned FALSE after its checks\n");
}

void finddocscontaining(typetask *taskptr) {
    typespecset specset;
    typelinkset addressset;

    xu_readphase(); /* reads and checks only; no change */
    if (!getfinddocscontaining(taskptr, &specset))
        malformed();
    else if (dofinddocscontaining(taskptr, specset, &addressset))
        putfinddocscontaining(taskptr, (typeitemset)addressset);
    else
        failed(FINDDOCSCONTAINING);
}

void copy(typetask *taskptr) {
    typeisa docisa, vsa;
    typespecset localspecset;

    xu_readphase(); /* until the copy is inserted (docopy()) */
    if (!getcopy(taskptr, &docisa, &vsa, &localspecset))
        malformed();
    else if (docopy(taskptr, &docisa, &vsa, localspecset))
        putcopy(taskptr);
    else
        failed(COPY);
}

void insert(typetask *taskptr) {
    typeisa docisa, vsa;
    typetextset textset;

    xu_readphase(); /* until the text is stored (inserttextgr()) */
    /* Fixed: a getinsert() failure was ignored and the request carried out on
       uninitialized arguments (and reported as successful). */
    /* Fixed: the success reply was written before doinsert() ran, so an
       insert that failed (no such document, not open for writing) was
       reported as done ("0~"); with replies collected by dorequest() there
       is no speed to gain by answering first (docs/TODO.md item 25). */
    if (!getinsert(taskptr, &docisa, &vsa, &textset))
        malformed();
    else if (doinsert(taskptr, &docisa, &vsa, textset))
        putinsert(taskptr);
    else
        failed(INSERT);
}

/* IMPORT and IMPORTDOCUMENT (TODO 45): the file is opened (importopen())
   and its bytes stored in the read phase, which a failure ends; then
   importdone() closes it. */
void import(typetask *taskptr) {
    typeisa docisa, vsa;
    typetext name;
    int64_t size;
    INT length;

    xu_readphase();          /* until the bytes are committed (importtextgr()) */
    reqlogforcecheckpoint(); /* its file may be gone by a replay (reqlog.c) */
    if (!getimport(taskptr, &docisa, &vsa, &name))
        malformed();
    else {
        size = importopen(name.string, name.length);
        if (!doimport(taskptr, &docisa, &vsa, size, &length))
            failed(IMPORT);
        importdone();
        putimport(taskptr, IMPORT, length);
    }
}

void importdocument(typetask *taskptr) {
    typeisa newdocisa;
    typetext name;
    int64_t size;
    INT length;

    xu_readphase();          /* until the new address is known (createorglgr()) */
    reqlogforcecheckpoint(); /* its file may be gone by a replay (reqlog.c) */
    if (!getimportdocument(taskptr, &name))
        malformed();
    else {
        size = importopen(name.string, name.length);
        if (!doimportdocument(taskptr, size, &newdocisa, &length))
            failed(IMPORTDOCUMENT);
        importdone();
        putimportdocument(taskptr, IMPORTDOCUMENT, &newdocisa, length);
    }
}

/* UPLOAD and UPLOADDOCUMENT (TODO 61): as IMPORT and IMPORTDOCUMENT, the
   file being the request's body, which has arrived in a staging file
   (uploadopen(), import.c). */
void upload(typetask *taskptr) {
    typeisa docisa, vsa;
    int64_t size;
    INT length;

    xu_readphase();          /* until the bytes are committed (importtextgr()) */
    reqlogforcecheckpoint(); /* its body is not in the request (reqlog.c) */
    if (!getupload(taskptr, &docisa, &vsa))
        malformed();
    else {
        size = uploadopen(taskptr);
        if (!doimport(taskptr, &docisa, &vsa, size, &length))
            failed(UPLOAD);
        importdone();
        putimport(taskptr, UPLOAD, length);
    }
}

void uploaddocument(typetask *taskptr) {
    typeisa newdocisa;
    int64_t size;
    INT length;

    xu_readphase();          /* until the new address is known (createorglgr()) */
    reqlogforcecheckpoint(); /* its body is not in the request (reqlog.c) */
    size = uploadopen(taskptr);
    if (!doimportdocument(taskptr, size, &newdocisa, &length))
        failed(UPLOADDOCUMENT);
    importdone();
    putimportdocument(taskptr, UPLOADDOCUMENT, &newdocisa, length);
}

void createlink(typetask *taskptr) {
    typeisa docisa, linkisa;
    typespecset fromspecset, tospecset, threespecset;

    xu_readphase(); /* until the new address is known (createorglgr()) */
    if (!getcreatelink(taskptr, &docisa, &fromspecset, &tospecset, &threespecset))
        malformed();
    else if (docreatelink(taskptr, &docisa, fromspecset, tospecset, threespecset, &linkisa))
        putcreatelink(taskptr, &linkisa);
    else
        failed(CREATELINK);
}

void followlink(typetask *taskptr) {
    typeisa linkisa;
    typespecset specset;
    INT whichend;

    xu_readphase(); /* reads and checks only; no change */
    if (!getfollowlink(taskptr, &linkisa, &whichend))
        malformed();
    else if (dofollowlink(taskptr, &linkisa, &specset, whichend))
        putfollowlink(taskptr, specset);
    else
        failed(FOLLOWLINK);
}

void retrievedocvspanset(typetask *taskptr) {
    typeisa docisa;
    typevspanset vspanset;

    xu_readphase(); /* reads and checks only; no change */
    if (!getretrievedocvspanset(taskptr, &docisa))
        malformed();
    else if (doretrievedocvspanset(taskptr, &docisa, &vspanset))
        putretrievedocvspanset(taskptr, &vspanset);
    else
        failed(RETRIEVEDOCVSPANSET);
}

void rearrange(/* speed hack for unix */
               typetask *taskptr) {
    typeisa docisa;
    typecutseq cutseq;

    xu_readphase(); /* until the rearrangement (dorearrange()) */
    /* Fixed: a getrearrange() failure was ignored and the request carried out on
       uninitialized arguments (and reported as successful). */
    if (!getrearrange(taskptr, &docisa, &cutseq)) {
        malformed();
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
        failed(REARRANGE);
    }
}

void retrievev(typetask *taskptr) {
    typespecset specset;
    typevstuffset vstuffset;

    xu_readphase(); /* reads and checks only; no change */
    if (!getretrievev(taskptr, &specset))
        malformed();
    else if (doretrievev(taskptr, specset, &vstuffset))
        putretrievev(taskptr, &vstuffset);
    else
        failed(RETRIEVEV);
}

void findlinksfromtothree(typetask *taskptr) {
    typespecset fromvspecset, tovspecset, threevspecset;
    typeispanset homeset;
    typelinkset linkset;

    xu_readphase(); /* reads and checks only; no change */
    if (!getfindlinksfromtothree(taskptr, &fromvspecset, &tovspecset, &threevspecset, &homeset))
        malformed();
    else if (dofindlinksfromtothree(taskptr, fromvspecset, tovspecset, threevspecset, homeset,
                                    &linkset))
        putfindlinksfromtothree(taskptr, linkset);
    else
        failed(FINDLINKSFROMTOTHREE);
}

void findnumoflinksfromtothree(typetask *taskptr) {
    typespecset fromvspecset, tovspecset, threevspecset;
    typeispanset homeset;
    INT numberoflinks;

    xu_readphase(); /* reads and checks only; no change */
    if (!getfindnumoflinksfromtothree(taskptr, &fromvspecset, &tovspecset, &threevspecset,
                                      &homeset))
        malformed();
    else if (dofindnumoflinksfromtothree(taskptr, (typespecset *)fromvspecset,
                                         (typespecset *)tovspecset, (typespecset *)threevspecset,
                                         homeset, &numberoflinks))
        putfindnumoflinksfromtothree(taskptr, numberoflinks);
    else
        failed(FINDNUMOFLINKSFROMTOTHREE);
}

void findnextnlinksfromtothree(typetask *taskptr) {
    typespecset fromvspecset, tovspecset, threevspecset;
    typeispanset homeset;
    typeisa lastlink;
    typelinkset nextlinkset;
    INT n;

    xu_readphase(); /* reads and checks only; no change */
    if (!getfindnextnlinksfromtothree(taskptr, &fromvspecset, &tovspecset, &threevspecset, &homeset,
                                      &lastlink, &n))
        malformed();
    else if (dofindnextnlinksfromtothree(taskptr, (typevspec *)fromvspecset,
                                         (typevspec *)tovspecset, (typevspec *)threevspecset,
                                         homeset, &lastlink, &nextlinkset, &n))
        putfindnextnlinksfromtothree(taskptr, n, nextlinkset);
    else
        failed(FINDNEXTNLINKSFROMTOTHREE);
}

void navigateonht(typetask *taskptr) {
    (void)taskptr;
#if DEBUG_FEBE
    error(taskptr, "GACK !  (historical trace)\n");
#endif
}

void showrelationof2versions(typetask *taskptr) {
    typespecset version1, version2;
    typespanpairset relation;

    xu_readphase(); /* reads and checks only; no change */
    if (!getshowrelationof2versions(taskptr, &version1, &version2))
        malformed();
    else if (doshowrelationof2versions(taskptr, version1, version2, &relation))
        putshowrelationof2versions(taskptr, relation);
    else
        failed(SHOWRELATIONOF2VERSIONS);
}

void createnewdocument(typetask *taskptr) {
    typeisa newdocisa;

    xu_readphase(); /* until the new address is known (createorglgr()) */
    if (docreatenewdocument(taskptr, &newdocisa))
        putcreatenewdocument(taskptr, &newdocisa);
    else
        failed(CREATENEWDOCUMENT);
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
    if (!getcreatenewversion(taskptr, &originaldocisa))
        malformed();
    else if (docreatenewversion(taskptr, &originaldocisa, &taskptr->account, &newdocisa))
        putcreatenewversion(taskptr, &newdocisa);
    else
        failed(CREATENEWVERSION);
}

void retrievedocvspan(typetask *taskptr) {
    typeisa docisa;
    typevspan vspan;

    xu_readphase(); /* reads and checks only; no change */
    if (!getretrievedocvspan(taskptr, &docisa))
        malformed();
    else if (doretrievedocvspan(taskptr, &docisa, &vspan))
        putretrievedocvspan(taskptr, &vspan);
    else
        failed(RETRIEVEDOCVSPAN);
}

void deletevspan(typetask *taskptr) {
    typeisa docisa;
    typespan vspan;

    xu_readphase(); /* until the deletion (dodeletevspan()) */
    /* Fixed: a getdeletevspan() failure was ignored and the request carried out on
       uninitialized arguments (and reported as successful). */
    /* Fixed: the success reply was written before dodeletevspan() ran, so a
       deletion that failed (no such document, not open for writing) was
       reported as done ("12~"). */
    if (!getdeletevspan(taskptr, &docisa, &vspan))
        malformed();
    else if (dodeletevspan(taskptr, &docisa, &vspan))
        putdeletevspan(taskptr);
    else
        failed(DELETEVSPAN);
}

void retrieveendsets(typetask *taskptr) {
    typespecset specset, fromset, toset, threeset;

    xu_readphase(); /* reads and checks only; no change */
    if (!getretrieveendsets(taskptr, &specset))
        malformed();
    else if (doretrieveendsets(taskptr, specset, &fromset, &toset, &threeset))
        putretrieveendsets(taskptr, fromset, toset, threeset);
    else
        failed(RETRIEVEENDSETS);
}

void xaccount(typetask *taskptr) {

    xu_readphase(); /* changes only the session */
    if (getxaccount(taskptr)) {
        taskptr->loginrequired = FALSE; /* the daemon's login (bed.c) */
        putxaccount(taskptr);
    }
    else
        malformed();
}

/* BASE: set (or clear, with 0) the session's base address for relative
   addresses, and answer the new base; "+" reports it unchanged. */
void sessionbase(typetask *taskptr) {
    tumbler t;

    xu_readphase(); /* changes only the session */
    if (!getbase(taskptr, &t))
        malformed();
    else {
        setbase(taskptr, &t);
        putbase(taskptr, &t);
    }
}

void createnode_or_account(typetask *taskptr) {
    tumbler t;

    xu_readphase(); /* until the new address is known (createorglgr()) */
    if (!getcreatenode_or_account(taskptr, &t))
        malformed();
    else if (docreatenode_or_account(taskptr, &t))
        putcreatenode_or_account(taskptr, &t);
    else
        failed(CREATENODE_OR_ACCOUNT);
}

void myopen(typetask *taskptr) {
    tumbler t, newt;
    INT type, mode;

    xu_readphase(); /* until doopen() changes bert or makes a version */
    if (!getopen(taskptr, &t, &type, &mode)) {
        malformed();
        return;
    }
    /* Fixed: nothing checked that the document exists: an OPEN of any
       tumbler (a document never made, 0) succeeded and was recorded in bert
       until CLOSE, so a client could fill bert with entries for nothing.
       An address with no orgl is now refused (code 4).  (A node or an
       account has an orgl, like a document, and can be opened.) */
    if (fetchorglgr(xu.enf.granf, &t) == NULL)
        xu_fail(XU_ENOTFOUND, "not found: no such document %s", tumblerstring(&t));
    /* type and mode are in range (openarg()), so the casts keep them */
    if (doopen(taskptr, &t, &newt, (int)type, (int)mode, taskptr->connection))
        putopen(taskptr, &newt);
    else
        failed(OPEN);
}

void myclose(typetask *taskptr) {
    tumbler t;

    xu_readphase(); /* until doclose() removes the bert entry */
    if (!getclose(taskptr, &t))
        malformed();
    else if (doclose(&t, taskptr->connection))
        putclose(taskptr);
    else
        failed(CLOSE);
}

/* The front end ends the session once the reply is out (be.c, bed.c,
   xumain.c).  (backend exited here, through diskexit(), so the reply left
   only because exit() flushed stdout, and never once it was buffered.) */
void quitxanadu(typetask *taskptr) {

    xu_readphase(); /* changes only the session; cannot fail */
    putquitxanadu(taskptr);
    if (backenddaemon)
        dobertexit(taskptr->connection); /* close the connection's opens */
}
