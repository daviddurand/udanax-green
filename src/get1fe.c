/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,

 which contains precisely the terms of the X11 License.  The full text of

 The Udanax Open-Source License can be found in the distribution in the file

 license.html.  If this file is absent, a copy can be found at

 http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html

*/

/* get1fe.d - Xanadu top-level input routines - front end version */
/* as of Jul 12 19:00:00 */

#include "xanadu.h"
#include "alloc.h"
#include "requests.h"

bool getinsert(typetask *taskptr, tumbler *docisaptr, tumbler *vsaptr, typetextset *textsetptr) {
    logstuff = TRUE;
    fprintf(interfaceinput, "%d~", INSERT);
    return (getisa(taskptr, docisaptr) && documentarg(docisaptr) && gettumbler(taskptr, vsaptr) &&
            vpositionarg(vsaptr) && gettextset(taskptr, textsetptr));
}

bool getretrievedocvspanset(typetask *taskptr, typeisa *docisaptr) {
    /*fprintf (logfile, "\nRETRIEVEDOCVSPANSET\n"); */
    return (getisa(taskptr, docisaptr));
}

bool getcopy(typetask *taskptr, typeisa *docisaptr, typeisa *vsaptr, typespecset *localspecsetptr) {
    logstuff = TRUE;
    fprintf(interfaceinput, "%d~", COPY);
    return (getisa(taskptr, docisaptr) && gettumbler(taskptr, vsaptr) && vpositionarg(vsaptr) &&
            getspecset(taskptr, localspecsetptr));
}

bool getrearrange(typetask *taskptr, typeisa *docisaptr, typecutseq *cutseqptr) {
    logstuff = TRUE;
    fprintf(interfaceinput, "%d~", REARRANGE);
    return (getisa(taskptr, docisaptr) && getcutseq(taskptr, cutseqptr));
}

bool getcreatelink(typetask *taskptr, typeisa *docisaptr, typespecset *fromspecsetptr,
                   typespecset *tospecsetptr, typespecset *threespecsetptr) {
    logstuff = TRUE;
    fprintf(interfaceinput, "%d~", CREATELINK);
    return (getisa(taskptr, docisaptr) && documentarg(docisaptr) &&
            getspecset(taskptr, fromspecsetptr) && getspecset(taskptr, tospecsetptr) &&
            getspecset(taskptr, threespecsetptr));
}

bool getretrievev(typetask *taskptr, typespecset *specsetptr) {
    /*fprintf (logfile, "\nRETRIEVEV\n"); */

    if (getspecset(taskptr, specsetptr)) {
        return (TRUE);
    }
    else {
        return (FALSE);
    }
}

bool getfindnumoflinksfromtothree(typetask *taskptr, typespecset *fromvspecsetptr,
                                  typespecset *tovspecsetptr, typespecset *threevspecsetptr,
                                  typeispanset *homesetptr) {

    return (getfindlinksfromtothree(taskptr, fromvspecsetptr, tovspecsetptr, threevspecsetptr,
                                    homesetptr));
}

bool getfindlinksfromtothree(typetask *taskptr, typespecset *fromvspecsetptr,
                             typespecset *tovspecsetptr, typespecset *threevspecsetptr,
                             typeispanset *homesetptr) {

    return (getspecset(taskptr, fromvspecsetptr) && getspecset(taskptr, tovspecsetptr) &&
            getspecset(taskptr, threevspecsetptr) && getspanset(taskptr, homesetptr, ISPANID) &&
            kluge());
}

bool getfindnextnlinksfromtothree(typetask *taskptr, typespecset *fromvspecsetptr,
                                  typespecset *tovspecsetptr, typespecset *threevspecsetptr,
                                  typeispanset *homesetptr, typeisa *lastlinkptr, INT *nptr) {
    return getfindlinksfromtothree(taskptr, fromvspecsetptr, tovspecsetptr, threevspecsetptr,
                                   homesetptr) &&
           getisa(taskptr, lastlinkptr) && getnumber(taskptr, nptr);
}

bool getshowrelationof2versions(typetask *taskptr, typespecset *version1ptr,
                                typespecset *version2ptr) {
    return (getspecset(taskptr, version1ptr) && getspecset(taskptr, version2ptr));
}

/* createnewdocument - no get routine */
void getcreatenewdocument(void) {
    logstuff = TRUE;
    fprintf(interfaceinput, "%d~", CREATENEWDOCUMENT);
}

bool getdeletevspan(typetask *taskptr, typeisa *docisaptr, typevspan *vspanptr) {
    logstuff = TRUE;
    fprintf(interfaceinput, "%d~", DELETEVSPAN);
    return (getisa(taskptr, docisaptr) && getspan(taskptr, vspanptr, VSPANID));
}

bool getcreatenewversion(typetask *taskptr, typeisa *docisaptr) {
    logstuff = TRUE;
    fprintf(interfaceinput, "%d~", CREATENEWVERSION);
    return (getisa(taskptr, docisaptr) && documentarg(docisaptr));
}

bool getretrievedocvspan(typetask *taskptr, typeisa *docisaptr) {
    /*fprintf (logfile, "\nRETRIEVEDOCVSPAN\n"); */
    return (getisa(taskptr, docisaptr));
}

/* disk exit */

/* show enfilades */

bool getfollowlink(typetask *taskptr, typeisa *linkisaptr, INT *whichendptr) {
    /*fprintf (logfile, "\nFOLLOWLINK\n"); */
    return (getnumber(taskptr, whichendptr) && getisa(taskptr, linkisaptr));
}

/* examine */

/* source unix command */

bool getfinddocscontaining(typetask *taskptr, typespecset *specsetptr) {
    /*fprintf (logfile, "\nFINDDOCSCONTAINING\n"); */
    return (getspecset(taskptr, specsetptr));
}

bool getretrieveendsets(typetask *taskptr, typespecset *specsetptr) {
    /*fprintf (logfile, "\nRETRIEVEENDSETS\n"); */
    return (getspecset(taskptr, specsetptr));
}

bool kluge(void) {
    return (TRUE);
}

void playwithalloc(typetask *taskptr) {
    prompt(taskptr, "playwithalloc\n");
    fprintf(stderr, "crum memory in use: %zu bytes\n", crummemoryinuse());
}

#include "players.h"

bool getxaccount(typetask *taskptr, typeisa *accountptr) {
    tumbler account;

    logstuff = TRUE;
    if (interfaceinput)
        fprintf(interfaceinput, "%d~", XACCOUNT);

    /* Fixed: the parse result was discarded and TRUE returned, so a malformed
       account was installed and reported as success.  This also stored into
       player[user].account, which is the previously served player when called
       from new_players(); callers already pass the right player's account. */
    if (!(getisa(taskptr, &account) && validaccount(taskptr, &account)))
        return (FALSE);
    *accountptr = account;
    taskptr->account = account;
    setbase(taskptr, &account); /* the base follows the account */
    return (TRUE);
}

/* Fixed: the tumbler was not checked to be an I-address of a node or an
   account: "38~2.5~" created the node 0.0.5 (a displacement), and a
   document's or an atom's address was accepted too, so that documents
   made under it (by an XACCOUNT to it) got addresses with more than three
   zeros.  accountarg() refuses them (code 1). */
bool getcreatenode_or_account(typetask *taskptr, tumbler *tp) {
    logstuff = TRUE;
    if (interfaceinput)
        fprintf(interfaceinput, "%d~", CREATENODE_OR_ACCOUNT);
    /* Fixed: the getisa() result was ignored, so a request without (or
       with a malformed) tumbler was carried out on what was parsed of it:
       "38~" alone created the node 0.0 and answered "38~0.0~" instead of
       failing.  (A relative address that could not be resolved was
       refused, but the node was still made, under 0.) */
    return (getisa(taskptr, tp) && accountarg(tp));
}

void logaccount(tumbler *tp) {
    if (interfaceinput) {
        fprintf(interfaceinput, "%d~", XACCOUNT);
        puttumbler(interfaceinput, tp);
    }
}

int getclose(typetask *taskptr, tumbler *tp) {
    logstuff = TRUE;
    if (interfaceinput)
        fprintf(interfaceinput, "%d~", CLOSE);
    /* Fixed: the getisa() result was ignored (as it was in
       getcreatenode_or_account()), so "36~" alone was a CLOSE of document 0,
       answered "36~".  It is now refused (code 1). */
    return (getisa(taskptr, tp));
}

int getopen(typetask *taskptr, tumbler *tp, INT *typep, INT *modep)

{
    logstuff = TRUE;
    if (interfaceinput)
        fprintf(interfaceinput, "%d~", OPEN);
    /* Fixed: parse failures were ignored, so an OPEN with a malformed
       tumbler, type or mode ran on what was parsed of it; a valid open with
       type NOBERTREQUIRED was reported as a failure, so doopen()'s
       NOBERTREQUIRED case was unreachable from FEBE; and type and mode
       reached doopen() unchecked (it failed them, code 7).  Each argument
       must now parse, and type and mode be in range (openarg()), or the
       request is refused (code 1). */
    return (getisa(taskptr, tp) && getnumber(taskptr, typep) && getnumber(taskptr, modep) &&
            openarg(*typep, *modep));
}

/* historical trace */

/* BASE: the new base address -- an I-address, which may itself be relative
   to the current base (getisa()) -- or 0 to clear it. */
bool getbase(typetask *taskptr, tumbler *baseptr) {
    return (getisa(taskptr, baseptr)); /* an I-address (iaddressarg()) */
}
