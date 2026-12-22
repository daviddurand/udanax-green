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
#include "requests.h"

bool getinsert(typetask *taskptr, tumbler *docisaptr, tumbler *vsaptr, typetextset *textsetptr) {
    /*logfile = reallog;

     printf (logfile, "\nINSERT\n");

     */
    logstuff = TRUE;
    fprintf(interfaceinput, "%d~", INSERT);
    return (gettumbler(taskptr, docisaptr) && gettumbler(taskptr, vsaptr) &&
            gettextset(taskptr, textsetptr));
    /*

     if (! gettumbler (taskptr, docisaptr))

     return (FALSE);

     fprintf(stderr,"\ndocid  ");

     puttumbler(stderr,docisaptr);

     if (! gettumbler (taskptr, vsaptr))

     return (FALSE);

     fprintf(stderr,"\nvsa  ");

     puttumbler(stderr,vsaptr);

     fprintf(stderr,"\n");

     if (! gettextset (taskptr, textsetptr))

     return (FALSE);

     return (TRUE);

     */
}

bool getretrievedocvspanset(typetask *taskptr, typeisa *docisaptr) {
    /*fprintf (logfile, "\nRETRIEVEDOCVSPANSET\n"); */
    return (gettumbler(taskptr, docisaptr));
}

bool getcopy(typetask *taskptr, typeisa *docisaptr, typeisa *vsaptr, typespecset *localspecsetptr) {
    /*logfile = reallog; fprintf (logfile, "\nCOPY\n"); */
    logstuff = TRUE;
    fprintf(interfaceinput, "%d~", COPY);
    return (gettumbler(taskptr, docisaptr) && gettumbler(taskptr, vsaptr) &&
            getspecset(taskptr, localspecsetptr));
}

bool getrearrange(typetask *taskptr, typeisa *docisaptr, typecutseq *cutseqptr) {
    /*logfile = reallog; fprintf (logfile, "\nREARRANGE\n"); */
    logstuff = TRUE;
    fprintf(interfaceinput, "%d~", REARRANGE);
    return (gettumbler(taskptr, docisaptr) && getcutseq(taskptr, cutseqptr));
}

bool getcreatelink(typetask *taskptr, typeisa *docisaptr, typespecset *fromspecsetptr,
                   typespecset *tospecsetptr, typespecset *threespecsetptr) {
    logstuff = TRUE;
    fprintf(interfaceinput, "%d~", CREATELINK);
    return (gettumbler(taskptr, docisaptr) && getspecset(taskptr, fromspecsetptr) &&
            getspecset(taskptr, tospecsetptr) && getspecset(taskptr, threespecsetptr));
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
           gettumbler(taskptr, lastlinkptr) && getnumber(taskptr, nptr);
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
    /*logfile = reallog; fprintf (logfile, "\nDELETEVSPAN\n"); */
    logstuff = TRUE;
    fprintf(interfaceinput, "%d~", DELETEVSPAN);
    return (gettumbler(taskptr, docisaptr) && getspan(taskptr, vspanptr, VSPANID));
}

bool getcreatenewversion(typetask *taskptr, typeisa *docisaptr) {
    /*logfile = reallog; fprintf (logfile, "\nCREATENEWVERSION\n"); */
    logstuff = TRUE;
    fprintf(interfaceinput, "%d~", CREATENEWVERSION);
    return (gettumbler(taskptr, docisaptr));
}

bool getretrievedocvspan(typetask *taskptr, typeisa *docisaptr) {
    /*fprintf (logfile, "\nRETRIEVEDOCVSPAN\n"); */
    return (gettumbler(taskptr, docisaptr));
}

void setdebug(typetask *taskptr) {
    /* REVIEW(c17): was "return (getnumber(...))" from a function used as a
       void request handler; the result is now discarded. */
    getnumber(taskptr, &debug);
}

/* disk exit */

/* show enfilades */

bool getfollowlink(typetask *taskptr, typeisa *linkisaptr, INT *whichendptr) {
    /*fprintf (logfile, "\nFOLLOWLINK\n"); */
    return (getnumber(taskptr, whichendptr) && gettumbler(taskptr, linkisaptr));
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
    /*  fclose (reallog);

     reallog = fopen("xueditlog","a");

     */
    return (TRUE);
}

void playwithalloc(typetask *taskptr) {
    prompt(taskptr, "playwithalloc\n");
    lookatalloc();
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
    if (!(gettumbler(taskptr, &account) && validaccount(taskptr, &account)))
        return (FALSE);
    *accountptr = account;
    taskptr->account = account;
    return (TRUE);
}

bool getcreatenode_or_account(typetask *taskptr, tumbler *tp) {
    logstuff = TRUE;
    if (interfaceinput)
        fprintf(interfaceinput, "%d~", CREATENODE_OR_ACCOUNT);
    gettumbler(taskptr, tp);
    return (TRUE);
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
    gettumbler(taskptr, tp);
    return (TRUE);
}

int getopen(typetask *taskptr, tumbler *tp, INT *typep, INT *modep)

{
    logstuff = TRUE;
    if (interfaceinput)
        fprintf(interfaceinput, "%d~", OPEN);
    gettumbler(taskptr, tp);
    getnumber(taskptr, typep);
    getnumber(taskptr, modep);
    /* REVIEW(c17): parse failures are ignored, and a valid open with type
       NOBERTREQUIRED is reported as a failure, so doopen()'s
       NOBERTREQUIRED case is unreachable from the FEBE front end.  type and
       mode are otherwise unvalidated client values (see bert.c). */
    return (*typep != NOBERTREQUIRED);
}

/* historical trace */
