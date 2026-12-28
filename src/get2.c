/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* get2.d - Xanadu input routines - file #2 - no front end version */
/* as of Jul 12 19:00:00 */

#include "xanadu.h"

bool getnum(
    /* inside temporary */
    typetask *taskptr, INT *numptr) {
    metachar c;
    INT num;
    bool flag;

    flag = FALSE; /* should check for minus */
    for (num = 0; (c = getc(taskptr->inp)) != EOF && isdigit(c);) {
        num = num * 10 + c - '0';
        flag = TRUE;
    }
    if (!flag) {
        fprintf(taskptr->errp, "no number\n");
    }
    else {
        ungetc(c, taskptr->inp);
        *numptr = num;
    }
    return (flag);
}

bool eatchar(typetask *taskptr, int c) {
    metachar m;

    if ((m = getc(taskptr->inp)) != c) {
        ungetc(m, taskptr->inp);
        return (FALSE);
    }
    else
        return (TRUE);
}

bool needchar(typetask *taskptr, int c) {
    if (!eatchar(taskptr, c)) {
        fprintf(taskptr->errp, "needed a ");
        if (c == '\n')
            fprintf(taskptr->errp, "newline\n");
        else
            fprintf(taskptr->errp, "%c\n", c); /* Fixed: the character was missing */
        return (FALSE);
    }
    return (TRUE);
}

bool getnumber(typetask *taskptr, INT *numptr) {
    return (getnum(taskptr, numptr) && needchar(taskptr, '\n'));
}

bool gettumbler(typetask *taskptr, tumbler *tumblerptr) {
    INT i;

    tumblerclear(tumblerptr);
    if (eatchar(taskptr, '-'))
        tumblerptr->sign = 1;
    for (i = 0; i < NPLACES; ++i) {
        if (!getnum(taskptr, (INT *)&tumblerptr->mantissa[i])) /* tdigit is UINT, same width */
            return (FALSE);
        if (tumblerptr->mantissa[i] == 0 && i == 0) {
            --tumblerptr->exp;
            --i;
        }
        if (!eatchar(taskptr, '.'))
            break;
    }
    if (eatchar(taskptr, '.')) {
        fprintf(taskptr->errp, "tumbler overflow\n");
        return (FALSE);
    }
    for (i = 0; i < NPLACES && tumblerptr->mantissa[i] == 0; ++i)
        ;
    if (i == NPLACES)
        tumblerptr->exp = 0;

    if (!needchar(taskptr, '\n'))
        return (FALSE);
    if (!tumblerisvalid(tumblerptr)) { /* a digit >= 2^31 with a 32-bit INT, -0 */
        refusearg(XU_EINPUT, "a tumbler that is not normalized");
        return (FALSE);
    }
    return (TRUE);
}

bool getbool(typetask *taskptr, bool *boolptr) {
    int c;

    prompt(taskptr, "(y/n) ");
    c = (getc(taskptr->inp));
    if (isupper(c))
        c = tolower(c);
    eatchar(taskptr, '\n');
    if (c == 'y') {
        *boolptr = TRUE;
        return (TRUE);
    }
    else if (c == 'n') {
        *boolptr = FALSE;
        return (TRUE);
    }
    else {
        error(taskptr, "need 'y' or 'n'");
        return (FALSE);
    }
}

/*
 * getisa(taskptr, isaptr) -- an I-address: a full tumbler, or a relative
 * address, "+" followed by ".digit" for each further digit, which stands
 * for the session's base address followed by those digits
 * (resolverelative()): with the base 1.1.0.1, "+.0.1" is 1.1.0.1.0.1 and
 * "+" the base itself.  As in FEBE (get2fe.c).
 */
bool getisa(typetask *taskptr, typeisa *isaptr) {
    INT i, value;
    tumbler tail;

    if (!eatchar(taskptr, '+'))
        return (gettumbler(taskptr, isaptr) && iaddressarg(isaptr));
    tumblerclear(isaptr);
    tumblerclear(&tail);
    for (i = 0; eatchar(taskptr, '.'); ++i) {
        if (!getnum(taskptr, &value))
            return (FALSE);
        if (i >= NPLACES) {
            refusearg(XU_EOVERFLOW, "a relative address of more than %d digits", NPLACES);
            return (FALSE);
        }
        tail.mantissa[i] = (tdigit)value;
    }
    if (!needchar(taskptr, '\n'))
        return (FALSE);
    tumblerjustify(&tail); /* leading zero digits are kept, as the exponent */
    return (resolverelative(taskptr, &tail, isaptr) && iaddressarg(isaptr));
}

bool getvsa(typetask *taskptr, tumbler *vsaptr) {
    return (gettumbler(taskptr, vsaptr));
}

/* xumain's help: the requests it has, by number, with their summaries
   (init.c): first those the FEBE front ends have too, then its own. */
static void printrequesthelp(typetask *taskptr) {
    INT i;
    int group;

    for (group = 0; group < 2; ++group) {
        fprintf(taskptr->outp, "%s\n",
                group == 0
                    ? "Requests (docs/operations.md); type the number, then answer the prompts:"
                    : "xumain only (debugging):");
        for (i = 0; i < NREQUESTS; ++i)
            if (requestfns[i] != nullfun && requestisfebe(i) == (group == 0))
                fprintf(taskptr->outp, "  %2" XU_PRId "  %-26s %s\n", i, requestname(i),
                        requestsummary(i) ? requestsummary(i) : "");
    }
}

/* Read a request number at the prompt.  "?" or "help" on a line of its own
   prints the requests (printrequesthelp()) and prompts again. */
bool getrequest(typetask *taskptr, typerequest *requestptr) {
    int c;
    char line[8];
    size_t n;

    for (;;) {
        prompt(taskptr, "\nrequest? ");
        c = getc(taskptr->inp);
        /* REVIEW(c17): when inp already is stdin, EOF is never resolved: the
           caller loops forever and xumain spins printing "endfile"/prompts
           instead of exiting at end of input. */
        if ((INT)c == EOF) {
            fprintf(stderr, "endfile\n");
            taskptr->inp = stdin;
        } /* else if (c == ':') {
         while ((c = getc (taskptr->inp)) != '\n');
         return (FALSE);
         }*/
        if (c != '?' && c != 'h') {
            ungetc(c, taskptr->inp);
            break;
        }
        /* the rest of the line, as much as fits */
        for (n = 0, line[n++] = (char)c; (c = getc(taskptr->inp)) != EOF && c != '\n';)
            if (n + 1 < sizeof(line))
                line[n++] = (char)c;
        line[n] = '\0';
        if (strcmp(line, "?") != 0 && strcmp(line, "help") != 0) {
            xu_refuse(XU_EINPUT, "malformed request: no request number (? or help lists them)");
            return (FALSE);
        }
        printrequesthelp(taskptr);
    }
    if (!getnumber(taskptr, requestptr)) {
        xu_refuse(XU_EINPUT, "malformed request: no request number (? or help lists them)");
        return (FALSE);
    }
    return (validrequest(taskptr, *requestptr));
}

/* A request number that has a handler in xumain; otherwise the request is
   refused as unknown (code 6). */
bool validrequest(typetask *taskptr, typerequest request) {
    (void)taskptr;
    if (request >= 0 && request < NREQUESTS && requestfns[request] != nullfun)
        return (TRUE);
    xu_refuse(XU_EUNKNOWN, "unknown request: %" XU_PRId, request);
    return (FALSE);
}

bool validaccount(typetask *taskptr, typeisa *accountptr) {
    (void)taskptr;
    return (loginaccountarg(accountptr));
}

bool getspecset(typetask *taskptr, typespecset *specsetptr) {
    bool any, type;
    typespec *specset;

    for (;;) {
        prompt(taskptr, "any spans or vspecs? ");
        if (!getbool(taskptr, &any))
            return (FALSE);
        if (!any) {
            *specsetptr = NULL;
            return (TRUE);
        }
        prompt(taskptr, "a span? ");
        if (!getbool(taskptr, &type))
            return (FALSE);
        if (type) {
            specset = (typespec *)taskalloc(taskptr, sizeof(typespan));
            if (!getspan(taskptr, (typespan *)specset, ISPANID))
                return (FALSE);
        }
        else {
            specset = (typespec *)taskalloc(taskptr, sizeof(typevspec));
            if (!getvspec(taskptr, (typevspec *)specset))
                return (FALSE);
        }
        *specsetptr = specset;
        specsetptr = (typespecset *)&(((typevspec *)specset)->next);
    }
    return FALSE;
}

bool getvspec(typetask *taskptr, typevspec *vspecptr) {
    vspecptr->itemid = VSPECID;
    vspecptr->next = NULL;
    prompt(taskptr, "document=> ");
    if (!(getisa(taskptr, &vspecptr->docisa) && getspanset(taskptr, &vspecptr->vspanset, VSPANID)))
        return (FALSE);
    return (TRUE);
}

bool getspanset(typetask *taskptr, typespanset *spansetptr, int id) {
    bool any;
    typespan *spanset;

    for (;;) {
        prompt(taskptr, "any spans? ");
        if (!getbool(taskptr, &any))
            return (FALSE);
        if (!any) {
            *spansetptr = NULL;
            return (TRUE);
        }
        spanset = (typespan *)taskalloc(taskptr, sizeof(typespan));
        if (!getspan(taskptr, spanset, id))
            return (FALSE);
        *spansetptr = spanset;
        spansetptr = &spanset->next;
    }
    return (FALSE);
}

bool getspan(typetask *taskptr, typespan *spanptr, int id) {
    prompt(taskptr, "enter span\n       start=> ");
    /* an I-span's start is an I-address; V-addresses and widths are not */
    if (!(id == ISPANID ? getisa(taskptr, &spanptr->stream) : getvsa(taskptr, &spanptr->stream)))
        return (FALSE);
    spanptr->itemid = (typeitemid)id;
    prompt(taskptr, "\twidth=> ");
    if (!(gettumbler(taskptr, &spanptr->width)))
        return (FALSE);
    return (spanarg(spanptr));
}

bool gettextset(typetask *taskptr, typetextset *textsetptr) {
    typetext *textset;

    for (;;) {
        textset = (typetext *)taskalloc(taskptr, sizeof(typetext));
        if (!gettext(taskptr, textset)) {
            *textsetptr = NULL;
            break;
        }
        *textsetptr = textset;
        textsetptr = &textset->next;
    }
    return (TRUE);
}

bool gettext(typetask *taskptr, typetext *textptr) {
    if (!fgets(textptr->string, GRANTEXTLENGTH, taskptr->inp)) {
        textptr->length = 0;
        return (FALSE);
    }
    textptr->length = (INT)strlen(textptr->string);
    if (textptr->length <= 1)
        return (FALSE);
    /* remove newlines */
    textptr->itemid = TEXTID;
    return (TRUE);
}

bool getcutseq(typetask *taskptr, typecutseq *cutseqptr) {
    INT i;
    bool anycuts;
    tumbler cutaddress;

    i = 0;
    cutseqptr->numberofcuts = 0; /* Fixed: was never set if no cuts were entered */
    for (;;) {
        prompt(taskptr, "any cuts? ");
        if (!getbool(taskptr, &anycuts))
            return (FALSE);
        if (!anycuts)
            break;
        prompt(taskptr, "cut address=> ");
        /* Fixed: the bound was tested after the store, so a 5th cut was written
           to cutsarray[MAXCUTS], past the array.  As before, a cut beyond
           MAXCUTS is read (to keep the input in step) and ignored. */
        if (i >= MAXCUTS) {
            if (!getvsa(taskptr, &cutaddress))
                return (FALSE);
            break;
        }
        if (!getvsa(taskptr, &cutseqptr->cutsarray[i]))
            return (FALSE);
        cutseqptr->numberofcuts = ++i;
    }
    return (TRUE);
}
