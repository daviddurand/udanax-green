/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* put.d - Xanadu output routines - no front end version */
/* as of Jul 12 19:00:00 */

#include <fcntl.h>
#include "xanadu.h"

#define MINEXP -10

void prompt(typetask *taskptr, char *string) {
    fprintf(taskptr->outp, "%s", string);
}

void error(typetask *taskptr, char *string) {
    fprintf(taskptr->errp, "%s", string);
}

void puttumbler(FILE *outfile, tumbler *tumblerptr) {
    INT i, place;

    /* Fixed: infinite recursion on an invalid tumbler: tumblercheck() ->
       tumblercheckptr() calls dumptumbler(), which (with debug == 0, the
       default) calls puttumbler() again, so xumain overflowed the stack
       instead of reaching gerror(); the dumptumbler() call that was here
       recursed the same way for a valid tumbler with exp < MINEXP.  Such a
       tumbler is now printed in raw form, without checking or aborting (an
       invalid one reached through tumblercheckptr() still ends in its
       gerror()). */
    if (!tumblerisvalid(tumblerptr) || tumblerptr->exp < MINEXP) {
        fprintf(outfile, "<%s%d:", tumblerptr->sign ? "-" : "", tumblerptr->exp);
        for (i = 0; i < NPLACES; ++i)
            fprintf(outfile, "%s%" XU_PRIu, i ? "." : "", (UINT)tumblerptr->mantissa[i]);
        fprintf(outfile, ">");
        return;
    }
    if (tumblerptr->sign)
        fprintf(outfile, "-");
    for (i = tumblerptr->exp; i < 0; ++i)
        fprintf(outfile, "0.");
    place = NPLACES;
    do {
        --place;
    }
    while (place > 0 && tumblerptr->mantissa[place] == 0);
    for (i = 0; i <= place; ++i) {
        putnum(outfile, (INT)tumblerptr->mantissa[i]); /* at most XU_INT_MAX in a valid tumbler */
        if (i < place)
            putc('.', outfile);
    }
}

void putnum(FILE *outfile, INT num) {
    fprintf(outfile, "%" XU_PRId "", num);
}

void putisa(typetask *taskptr, typeisa *isaptr) {
    puttumbler(taskptr->outp, isaptr);
}

void putitemset(typetask *taskptr, typeitemset itemset) {
    if (itemset == NULL) {
        fprintf(taskptr->outp, "  \nitemset empty\n");
        return;
    }
    for (; itemset; itemset = (typeitemset)((typeitemheader *)itemset)->next) {
        putitem(taskptr, itemset);
        if (!(((typeitemheader *)itemset)->next && ((typeitemheader *)itemset)->itemid == TEXTID &&
              ((typeitemheader *)itemset)->next->itemid == TEXTID))
            putc('\n', taskptr->outp);
    }
}

void putitem(typetask *taskptr, typeitem *itemptr) {
    switch (((typeitemheader *)itemptr)->itemid) {
        case ISPANID:
            fprintf(taskptr->outp, "  ispan\n");
            putspan(taskptr, (typespan *)itemptr);
            break;
        case VSPANID:
            fprintf(taskptr->outp, "  vspan\n");
            putspan(taskptr, (typespan *)itemptr);
            break;
        case VSPECID:
            fprintf(taskptr->outp, "document: ");
            putisa(taskptr, &((typevspec *)itemptr)->docisa);
            fprintf(taskptr->outp, "\nspans");
            putitemset(taskptr, (typeitemset)(((typevspec *)itemptr)->vspanset));
            break;
        case TEXTID:
            puttext(taskptr, (typetext *)itemptr);
            break;
        case LINKID:
            putisa(taskptr, &((typelink *)itemptr)->/*link*/ address);
            break;
        case SPORGLID:
            fprintf(taskptr->outp, "sporgl address: ");
            putisa(taskptr, &((typesporgl *)itemptr)->sporgladdress);
            fprintf(taskptr->outp, "\n   sporgl origin: ");
            putisa(taskptr, &((typesporgl *)itemptr)->sporglorigin);
            fprintf(taskptr->outp, "\n   sporgl width: ");
            putisa(taskptr, &((typesporgl *)itemptr)->sporglwidth);
            fprintf(taskptr->outp, "\n");
            break;
        default:
            error(taskptr, "illegal item id for putitem ");
            fprintf(taskptr->outp, "%p  %d\nd", itemptr, ((typeitemheader *)itemptr)->itemid);
            return;
    }
}

void putspan(typetask *taskptr, typespan *spanptr) {
    fprintf(taskptr->outp, "   span address: ");
    puttumbler(taskptr->outp, &spanptr->stream);
    fprintf(taskptr->outp, "\n   span width: ");
    puttumbler(taskptr->outp, &spanptr->width);
}

void puttext(typetask *taskptr, typetext *textptr) {
    /* Fixed: the text was written with write() to outp's file descriptor,
       bypassing the stdio buffer all other output goes through, so it could
       appear before earlier, still-buffered output (always when outp was a
       pipe or a file).  A short write is ignored, as for every other line
       xumain prints. */
    (void)fwrite(textptr->string, 1, (size_t)textptr->length, taskptr->outp);
}

void putspanpairset(typetask *taskptr, typespanpairset spanpairset) {
    if (!spanpairset)
        fprintf(taskptr->outp, "NULL relationship\n");
    else
        for (; spanpairset; spanpairset = spanpairset->nextspanpair)
            putspanpair(taskptr, spanpairset);
}

void putspanpair(typetask *taskptr, typespanpair *spanpair) {
    fprintf(taskptr->outp, "start1:  ");
    puttumbler(taskptr->outp, &spanpair->stream1);
    fprintf(taskptr->outp, "\nstart2:  ");
    puttumbler(taskptr->outp, &spanpair->stream2);
    fprintf(taskptr->outp, "\nwidth:  ");
    puttumbler(taskptr->outp, &spanpair->widthofspan);
    fprintf(taskptr->outp, "\n");
}

void putcreatelink(typetask *taskptr, typeisa *istreamptr) {
    fprintf(taskptr->outp, "\nlink made: ");
    putisa(taskptr, istreamptr);
    fprintf(taskptr->outp, "\n");
}

void putfollowlink(typetask *taskptr, typespecset specset) {
    fprintf(taskptr->outp, "link endset is:\n");
    putitemset(taskptr, (typeitemset)specset);
}

void putretrievedocvspanset(typetask *taskptr, typespanset *spansetptr) {
    fprintf(taskptr->outp, "docvspans are:\n");
    putitemset(taskptr, (typeitemset)(*spansetptr));
}

void putretrievedocvspan(typetask *taskptr, typespan *vspanptr) {
    fprintf(taskptr->outp, "docvspan is:\n");
    putspan(taskptr, vspanptr);
}

void putretrievev(typetask *taskptr, typevstuffset *vstuffsetptr) {
    fprintf(taskptr->outp, "\nvstuff is:\n");
    putitemset(taskptr, (typeitemset)(*vstuffsetptr));
}

void putfindlinksfromtothree(typetask *taskptr, typelinkset linkset) {
    fprintf(taskptr->outp, "\nlinks\n");
    putitemset(taskptr, (typeitemset)linkset);
}

void putfindnumoflinksfromtothree(typetask *taskptr, INT num) {
    fprintf(taskptr->outp, "\nnumber of links: %" XU_PRId "\n", num);
}

void putfindnextnlinksfromtothree(typetask *taskptr, INT n, typelinkset nextlinkset) {
    fprintf(taskptr->outp, "next number of links: %" XU_PRId "\n", n);
    putitemset(taskptr, (typeitemset)nextlinkset);
}

void putshowrelationof2versions(typetask *taskptr, typespanpairset relation) {
    fprintf(taskptr->outp, "relation between versions:\n");
    putspanpairset(taskptr, relation);
}

void putcreatenewdocument(typetask *taskptr, typeisa *newdocisaptr) {
    fprintf(taskptr->outp, "new document: ");
    putisa(taskptr, newdocisaptr);
    fprintf(taskptr->outp, "\n\n");
}

void putcreatenewversion(typetask *taskptr, typeisa *newdocisaptr) {
    fprintf(taskptr->outp, "new version: ");
    putisa(taskptr, newdocisaptr);
    fprintf(taskptr->outp, "\n");
}

void putfinddocscontaining(typetask *taskptr, typeitemset addressset) {
    fprintf(taskptr->outp, "\ndocuments\n");
    putitemset(taskptr, addressset);
}

void putretrieveendsets(typetask *taskptr, typespecset fromset, typespecset toset,
                        typespecset threeset) {
    fprintf(taskptr->outp, "\nfromset\n");
    putitemset(taskptr, (typeitemset)fromset);
    fprintf(taskptr->outp, "\ntoset\n");
    putitemset(taskptr, (typeitemset)toset);
    fprintf(taskptr->outp, "\nthreeset\n");
    putitemset(taskptr, (typeitemset)threeset); /* Fixed: printed toset again */
}

void putimport(typetask *taskptr, INT request, INT length) {
    (void)request; /* (the FEBE reply's: putfe.c) */
    fprintf(taskptr->outp, "imported %" XU_PRId " bytes\n", length);
}

void putimportdocument(typetask *taskptr, INT request, typeisa *newdocisaptr, INT length) {
    (void)request; /* (the FEBE reply's: putfe.c) */
    fprintf(taskptr->outp, "new document: ");
    putisa(taskptr, newdocisaptr);
    fprintf(taskptr->outp, ", %" XU_PRId " bytes imported\n\n", length);
}

void putinsert(typetask *taskptr) {
    (void)taskptr;
}

void putcopy(typetask *taskptr) {
    (void)taskptr;
}

void putdeletevspan(typetask *taskptr) {
    (void)taskptr;
}

void putrearrange(typetask *taskptr) {
    (void)taskptr;
}

void putrequestfailed(typetask *taskptr, xu_status code, const char *message) {
    fprintf(taskptr->outp, "? %d: %s\n", (int)code, message);
}
bool kluge(void) {
    return (TRUE);
}
void putxaccount(typetask *taskptr) {
    (void)taskptr;
}
void putcreatenode_or_account(typetask *taskptr, tumbler *tp) {
    puttumbler(taskptr->outp, tp);
}

void putbase(typetask *taskptr, tumbler *baseptr) {
    puttumbler(taskptr->outp, baseptr);
}

void putopen(typetask *taskptr, tumbler *tp)

{
    puttumbler(taskptr->outp, tp);
}
void putclose(typetask *taskptr) {
    (void)taskptr;
}

void putquitxanadu(typetask *taskptr) {
    fprintf(taskptr->outp, "Good Bye.\n");
}
