/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* get1.d - Xanadu top-level input routines */
/* as of Jul 12 19:00:00 */

#include "xanadu.h"
#include "alloc.h"

bool getfinddocscontaining(typetask *taskptr, typespecset *specsetptr) {
    return (getspecset(taskptr, specsetptr));
}

bool getcopy(typetask *taskptr, typeisa *docisaptr, typeisa *vsaptr, typespecset *localspecsetptr) {
    prompt(taskptr, "copy to this document=> ");
    if (!getisa(taskptr, docisaptr))
        return (FALSE);
    prompt(taskptr, "at this address=> ");
    if (!(getvsa(taskptr, vsaptr) && vpositionarg(vsaptr) && getspecset(taskptr, localspecsetptr)))
        return (FALSE);
    return (TRUE);
}

/* A file's name for IMPORT and IMPORTDOCUMENT: a line, without its
   newline. */
static bool getimportname(typetask *taskptr, typetext *nameptr) {
    prompt(taskptr, "file=> ");
    if (!gettext(taskptr, nameptr))
        return (FALSE);
    if (nameptr->string[nameptr->length - 1] == '\n')
        --nameptr->length; /* gettext() took more than the newline */
    return (TRUE);
}

/* UPLOAD: the document and the address; a terminal sends no body, so the
   request then fails (uploadopen()). */
bool getupload(typetask *taskptr, tumbler *docisaptr, tumbler *vsaptr) {
    prompt(taskptr, "document=> ");
    if (!(getisa(taskptr, docisaptr) && documentarg(docisaptr)))
        return (FALSE);
    prompt(taskptr, "address=> ");
    return (getvsa(taskptr, vsaptr) && vpositionarg(vsaptr));
}

bool getimport(typetask *taskptr, tumbler *docisaptr, tumbler *vsaptr, typetext *nameptr) {
    prompt(taskptr, "document=> ");
    if (!(getisa(taskptr, docisaptr) && documentarg(docisaptr)))
        return (FALSE);
    prompt(taskptr, "address=> ");
    if (!(getvsa(taskptr, vsaptr) && vpositionarg(vsaptr)))
        return (FALSE);
    return (getimportname(taskptr, nameptr));
}

bool getimportdocument(typetask *taskptr, typetext *nameptr) {
    return (getimportname(taskptr, nameptr));
}

bool getinsert(typetask *taskptr, tumbler *docisaptr, tumbler *vsaptr, typetextset *textsetptr) {
    prompt(taskptr, "text=>\n\n");
    if (!gettextset(taskptr, textsetptr))
        return (FALSE);
    prompt(taskptr, "document=> ");
    if (!(getisa(taskptr, docisaptr) && documentarg(docisaptr)))
        return (FALSE);
    prompt(taskptr, "address=> ");
    if (!(getvsa(taskptr, vsaptr) && vpositionarg(vsaptr)))
        return (FALSE);
    return (TRUE);
}

bool getcreatelink(typetask *taskptr, typeisa *docisaptr, typespecset *fromspecsetptr,
                   typespecset *tospecsetptr, typespecset *threespecsetptr) {
    prompt(taskptr, "home document=> ");
    if (!(getisa(taskptr, docisaptr) && documentarg(docisaptr)))
        return (FALSE);
    prompt(taskptr, "fromset\n");
    if (!getspecset(taskptr, fromspecsetptr))
        return (FALSE);
    prompt(taskptr, "toset\n");
    if (!getspecset(taskptr, tospecsetptr))
        return (FALSE);
    prompt(taskptr, "threeset\n");
    if (!getspecset(taskptr, threespecsetptr))
        return (FALSE);
    return (TRUE);
}

bool getfollowlink(typetask *taskptr, typeisa *linkisaptr, INT *whichendptr) {
    prompt(taskptr, "enter link=> ");
    if (!getisa(taskptr, linkisaptr))
        return (FALSE);
    prompt(taskptr, "enter endset=> ");
    if (!(getnumber(taskptr, whichendptr) &&
          (*whichendptr == 1 || *whichendptr == 2 || *whichendptr == 3)))
        return (FALSE);
    return (TRUE);
}

bool getcreatenewversion(typetask *taskptr, typeisa *docisaptr) {
    prompt(taskptr, "enter document=> ");
    return (getisa(taskptr, docisaptr) && documentarg(docisaptr));
}

bool getretrievedocvspanset(typetask *taskptr, typeisa *docisaptr) {
    prompt(taskptr, "enter document=> ");
    return (getisa(taskptr, docisaptr));
}

bool getretrievedocvspan(typetask *taskptr, typeisa *docisaptr) {
    prompt(taskptr, "enter document=> ");
    return (getisa(taskptr, docisaptr));
}

bool getrearrange(typetask *taskptr, typeisa *docisaptr, typecutseq *cutseqptr) {
    prompt(taskptr, "enter document=> ");
    if (!getisa(taskptr, docisaptr))
        return (FALSE);
    prompt(taskptr, "enter cutseq=>\n");
    if (!getcutseq(taskptr, cutseqptr))
        return (FALSE);
    return (TRUE);
}

bool getretrievev(typetask *taskptr, typespecset *specsetptr) {
    return getspecset(taskptr, specsetptr);
}

bool getfindlinksfromtothree(typetask *taskptr, typespecset *fromvspecsetptr,
                             typespecset *tovspecsetptr, typespecset *threevspecsetptr,
                             typeispanset *homesetptr) {
    prompt(taskptr, "fromset\n");
    if (!getspecset(taskptr, fromvspecsetptr))
        return (FALSE);
    prompt(taskptr, "toset\n");
    if (!getspecset(taskptr, tovspecsetptr))
        return (FALSE);
    prompt(taskptr, "threeset\n");
    if (!getspecset(taskptr, threevspecsetptr))
        return (FALSE);
    prompt(taskptr, "home documents\n");
    if (!getspanset(taskptr, homesetptr, ISPANID))
        return (FALSE);
    return (TRUE);
}

bool getfindnumoflinksfromtothree(typetask *taskptr, typespecset *fromvspecsetptr,
                                  typespecset *tovspecsetptr, typespecset *threevspecsetptr,
                                  typeispanset *homesetptr) {
    return (getfindlinksfromtothree(taskptr, fromvspecsetptr, tovspecsetptr, threevspecsetptr,
                                    homesetptr));
}

bool getfindnextnlinksfromtothree(typetask *taskptr, typespecset *fromvspecsetptr,
                                  typespecset *tovspecsetptr, typespecset *threevspecsetptr,
                                  typeispanset *homesetptr, typeisa *lastlinkptr, INT *nptr) {
    if (!getfindlinksfromtothree(taskptr, fromvspecsetptr, tovspecsetptr, threevspecsetptr,
                                 homesetptr))
        return (FALSE);
    prompt(taskptr, "last link=> ");
    if (!getisa(taskptr, lastlinkptr))
        return (FALSE);
    prompt(taskptr, "number of links => ");
    if (!getnumber(taskptr, nptr))
        return (FALSE);
    return (TRUE);
}

/* getnavigateonht */

bool getshowrelationof2versions(typetask *taskptr, typespecset *version1ptr,
                                typespecset *version2ptr) {
    prompt(taskptr, "version1\n");
    if (!getspecset(taskptr, version1ptr))
        return (FALSE);
    prompt(taskptr, "version2\n");
    if (!getspecset(taskptr, version2ptr))
        return (FALSE);
    return (TRUE);
}

bool getdeletevspan(typetask *taskptr, typeisa *docisaptr, typevspan *vspanptr) {
    prompt(taskptr, "document=> ");
    if (!getisa(taskptr, docisaptr))
        return (FALSE);
    prompt(taskptr, "delete this part\n");
    if (!getspan(taskptr, vspanptr, VSPANID /*zzz*/))
        return (FALSE);
    return (TRUE);
}

void setdebug(typetask *taskptr) {
    prompt(taskptr, "set debug => ");
    getnumber(taskptr, &debug);
}

void playwithalloc(typetask *taskptr) {
    prompt(taskptr, "playwithalloc\n");
    fprintf(stderr, "crum memory in use: %zu bytes\n", crummemoryinuse());
}

bool getretrieveendsets(typetask *taskptr, typespecset *specsetptr) {
    return (getspecset(taskptr, specsetptr));
}

bool getxaccount(typetask *taskptr) {

    tumbler account;

    /* Fixed: the parse result was discarded and TRUE returned, so a malformed
       account was installed and reported as success.  The account is now
       only installed if it parsed. */
    if (!(getisa(taskptr, &account) && validaccount(taskptr, &account)))
        return (FALSE);
    taskptr->account = account;
    setbase(taskptr, &account); /* the base follows the account */
    fprintf(stderr, "in get xaccount \n");
    return (TRUE);
}

int getcreatenode_or_account(typetask *taskptr, tumbler *tp) {
    /* Fixed: the getisa() result was ignored (as in get1fe.c) */
    return (getisa(taskptr, tp) && accountarg(tp));
}

int getopen(typetask *taskptr, tumbler *tp, INT *typep, INT *modep)

{

    /* Fixed: parse failures were ignored (getnumber() leaves *numptr unset on
       failure), so uninitialized type/mode reached doopen(). */
    return (getisa(taskptr, tp) && getnumber(taskptr, typep) && getnumber(taskptr, modep) &&
            openarg(*typep, *modep));
}

/* Fixed: the getisa() result was ignored, as in get1fe.c. */
int getclose(typetask *taskptr, tumbler *tp) {
    return (getisa(taskptr, tp));
}

/* BASE: the new base address -- an I-address, which may itself be relative
   to the current base (getisa()) -- or 0 to clear it. */
bool getbase(typetask *taskptr, tumbler *baseptr) {
    prompt(taskptr, "base address (0 to clear)=> ");
    return (getisa(taskptr, baseptr)); /* an I-address (iaddressarg()) */
}
