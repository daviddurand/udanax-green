/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

/* putfe.d - Xanadu output routines -  front end version */
/* as of Jul 12 19:00:00 */

#include <assert.h>
#include "xanadu.h"
#include "requests.h"

#define WORDELIM '~'
#define TUMDELIM '.'
#define SPANFLAG 's'
#define VSPECFLAG 'v'
#define TEXTFLAG 't'
#define FAILFLAG '?'

/* Write c of a reply: into the request's reply buffer (dorequest(),
   xuerror.c), which also records it in the FEBE transcript (-l) when it is
   sent.  Only the handshake writes to the front end directly; an output
   error there stays recorded in the stream (ferror()). */
void xuputc(int c, FILE *fd) {
    putc(c, fd);
}

void xuputstring(const char *string, FILE *fd) {
    fwrite(string, 1, strlen(string), fd);
}

void putnum(FILE *outfile, INT num) {
    char digits[32];
    INT i;

    if (num == 0)
        xuputc('0', outfile);
    else {
        if (num < 0) {
            num = -num;
            xuputc('-', outfile);
        }
        for (i = 0; num != 0;) {
            digits[i++] = (char)(num % 10 + (INT)'0');
            num /= 10;
        }
        while (i > 0)
            xuputc(digits[--i], outfile);
    }
}

void sendresultoutput(typetask *taskptr) {
    fflush(taskptr->outp);
}

void error(typetask *taskptr, char *string) {
    xuputstring(string, taskptr->errp);
}

void prompt(typetask *taskptr, char *string) {
    xuputstring(string, taskptr->outp);
}

void putnumber(FILE *outfile, INT num) {
    putnum(outfile, num);
    xuputc(WORDELIM, outfile);
}

void puttumbler(FILE *outfile, tumbler *tumblerptr) {
    INT i, place;

    putnum(outfile, -tumblerptr->exp);
    place = NPLACES;
    do {
        --place;
    }
    while (place > 0 && tumblerptr->mantissa[place] == 0);
    for (i = 0; i <= place; ++i) {
        xuputc(TUMDELIM, outfile);
        putnum(outfile, (INT)tumblerptr->mantissa[i]);
    }
    xuputc(WORDELIM, outfile);
}

/* The answer to a good handshake (docs/protocol.md section 1): "\nP2~" and
   the store's default account, 0.1.1.0.1~ (be.c, socketbe.c). */
void puthandshake(FILE *outfile, tumbler *account) {
    xuputstring("\nP2~", outfile);
    puttumbler(outfile, account);
}

void putisa(typetask *taskptr, typeisa *isaptr) {
    puttumbler(taskptr->outp, isaptr);
}

void putitemset(typetask *taskptr, typeitemset itemset) {
    INT i;
    typeitemset temp;

    for (temp = itemset, i = 0; temp; temp = (typeitemset)((typeitemheader *)temp)->next, ++i) {
        while (((typeitemheader *)temp)->itemid == TEXTID && ((typeitemheader *)temp)->next &&
               ((typeitemheader *)temp)->next->itemid == TEXTID)
            temp = (typeitemset)((typeitemheader *)temp)
                       ->next; /* count lots of textitems as one item */
    }
    putnumber(taskptr->outp, i);
    /* fprintf (taskptr->errp, "X putitemset  nitems is %d\n", i); */
    for (; itemset; itemset = (typeitemset)((typeitemheader *)itemset)->next) {
        if (((typeitemheader *)itemset)->itemid == TEXTID)
            puttextset(taskptr, (typetext **)&itemset);
        else
            putitem(taskptr, itemset);
    }
}

void putitem(typetask *taskptr, typeitem *itemptr) {
    FILE *outfile;

    outfile = taskptr->outp;
    switch (((typeitemheader *)itemptr)->itemid) {
        case ISPANID:
            xuputc(SPANFLAG, outfile);
            xuputc(WORDELIM, outfile);
            putspan(taskptr, (typespan *)itemptr);
            break;
        case VSPANID:
            putspan(taskptr, (typespan *)itemptr);
            break;
        case VSPECID:
            xuputc(VSPECFLAG, outfile);
            xuputc(WORDELIM, outfile);
            puttumbler(outfile, &((typevspec *)itemptr)->docisa);
            putitemset(taskptr, (typeitemset)((typevspec *)itemptr)->vspanset);
            break;
        case TEXTID:
            /* fprintf (taskptr->errp, "X put text %d characters\n",itemptr->length); */
            puttext(taskptr, (typetext *)itemptr);
            break;
        case ADDRESSID:
            puttumbler(outfile, &((typeaddress *)itemptr)->address);
            break;

        default:
            error(taskptr, "illegal item id for senditem");
            return;
    }
}

void putspan(typetask *taskptr, typespan *spanptr) {
    fprintf(logfile, "putspan\n");
    puttumbler(taskptr->outp, &spanptr->stream);
    puttumbler(taskptr->outp, &spanptr->width);
}

void puttextset(typetask *taskptr, typetext **textptrptr) {
    typetext *textptr, *last;
    INT i;

    assert(*textptrptr && (*textptrptr)->itemid == TEXTID); /* so last is not NULL */
    for (i = 0, textptr = *textptrptr; textptr && textptr->itemid == TEXTID;
         textptr = textptr->next) {
        i += textptr->length;
    }
    xuputc(TEXTFLAG, taskptr->outp);
    putnumber(taskptr->outp, i);
    last = NULL;
    for (textptr = *textptrptr; textptr && textptr->itemid == TEXTID; textptr = textptr->next) {
        for (i = 0; i < textptr->length; ++i)
            xuputc(textptr->string[i], taskptr->outp);
        last = textptr;
    }
    *textptrptr = last;
}

void puttext(typetask *taskptr, typetext *textptr) {
    INT i;
    fprintf(logfile, "puttext\n");
    /* fprintf (taskptr->errp, "X puttext %d characters\n", textptr->length); */
    xuputc(TEXTFLAG, taskptr->outp);
    putnumber(taskptr->outp, textptr->length);

    for (i = 0; i < textptr->length; ++i)
        xuputc(textptr->string[i], taskptr->outp);
}

void putspanpairset(typetask *taskptr, typespanpairset spanpairset) {
    typespanpair *ptr;
    INT n;

    for (n = 0, ptr = spanpairset; ptr; ++n, ptr = ptr->nextspanpair)
        ;
    putnumber(taskptr->outp, n);
    for (; spanpairset; spanpairset = spanpairset->nextspanpair)
        putspanpair(taskptr, spanpairset);
}

void putspanpair(typetask *taskptr, typespanpair *spanpair) {
    puttumbler(taskptr->outp, &spanpair->stream1);
    puttumbler(taskptr->outp, &spanpair->stream2);
    puttumbler(taskptr->outp, &spanpair->widthofspan);
}

/* ---------------- top level put routines --------------- */

void putinsert(typetask *taskptr) {
    putnumber(taskptr->outp, INSERT);
}

/* IMPORT's and UPLOAD's reply (request says which) */
void putimport(typetask *taskptr, INT request, INT length) {
    putnumber(taskptr->outp, request);
    putnumber(taskptr->outp, length);
}

/* IMPORTDOCUMENT's and UPLOADDOCUMENT's reply */
void putimportdocument(typetask *taskptr, INT request, typeisa *newdocisaptr, INT length) {
    putnumber(taskptr->outp, request);
    putisa(taskptr, newdocisaptr);
    putnumber(taskptr->outp, length);
}

void putretrievedocvspanset(typetask *taskptr, typespanset *spansetptr) {
    putnumber(taskptr->outp, RETRIEVEDOCVSPANSET);
    putitemset(taskptr, (typeitemset)*spansetptr);
}

void putcopy(typetask *taskptr) {
    putnumber(taskptr->outp, COPY);
}

void putrearrange(typetask *taskptr) {
    putnumber(taskptr->outp, REARRANGE);
}

void putcreatelink(typetask *taskptr, typeisa *istreamptr) {
    putnumber(taskptr->outp, CREATELINK);
    putisa(taskptr, istreamptr);
}

void putretrievev(typetask *taskptr, typevstuffset *vstuffsetptr) {
    /* fprintf (taskptr->errp, "X putretrievev\n"); */
    putnumber(taskptr->outp, RETRIEVEV);
    putitemset(taskptr, (typeitemset)*vstuffsetptr);
}

void putfindnumoflinksfromtothree(typetask *taskptr, INT num) {
    putnumber(taskptr->outp, FINDNUMOFLINKSFROMTOTHREE);
    putnumber(taskptr->outp, num);
}

void putfindlinksfromtothree(typetask *taskptr, typelinkset linkset) {
    fprintf(logfile, "putfindlinksfromtothree\n");
    putnumber(taskptr->outp, FINDLINKSFROMTOTHREE);
    putitemset(taskptr, (typeitemset)linkset);
}

void putfindnextnlinksfromtothree(typetask *taskptr, INT n, typelinkset nextlinkset) {
    (void)n;
    /* fprintf (taskptr->errp, "X putfindnextnlinksfromtothree\n"); */
    putnumber(taskptr->outp, FINDNEXTNLINKSFROMTOTHREE);
    putitemset(taskptr, (typeitemset)nextlinkset);
}

/* historical trace */

void putshowrelationof2versions(typetask *taskptr, typespanpairset relation) {
    putnumber(taskptr->outp, SHOWRELATIONOF2VERSIONS);
    putspanpairset(taskptr, relation);
}

void putcreatenewdocument(typetask *taskptr, typeisa *newdocisaptr) {
    putnumber(taskptr->outp, CREATENEWDOCUMENT);
    putisa(taskptr, newdocisaptr);
}

void putdeletevspan(typetask *taskptr) {
    putnumber(taskptr->outp, DELETEVSPAN);
}

void putcreatenewversion(typetask *taskptr, typeisa *newdocisaptr) {
    putnumber(taskptr->outp, CREATENEWVERSION);
    putisa(taskptr, newdocisaptr);
}

void putretrievedocvspan(typetask *taskptr, typespan *vspanptr) {
    putnumber(taskptr->outp, RETRIEVEDOCVSPAN);
    putspan(taskptr, vspanptr);
}

/* set debug */

/* disk exit */

/* show enfilades */

void putfollowlink(typetask *taskptr, typespecset specset) {
    putnumber(taskptr->outp, FOLLOWLINK);
    putitemset(taskptr, (typeitemset)specset);
}

/* examine */

/* source unix command */

void putfinddocscontaining(typetask *taskptr, typeitemset addressset) {
    /* fprintf (taskptr->errp, "X putfinddocscontaining\n"); */
    putnumber(taskptr->outp, FINDDOCSCONTAINING);
    putitemset(taskptr, addressset);
}

void putretrieveendsets(typetask *taskptr, typespecset fromset, typespecset toset,
                        typespecset threeset) {
    putnumber(taskptr->outp, RETRIEVEENDSETS);
    putitemset(taskptr, (typeitemset)fromset);
    putitemset(taskptr, (typeitemset)toset);
    putitemset(taskptr, (typeitemset)threeset);
}

/* A failure reply: "?CODE~MESSAGE", the message running to the end of the
   frame (dorequest(), xuerror.c, frames it). */
void putrequestfailed(typetask *taskptr, xu_status code, const char *message) {
    xuputc(FAILFLAG, taskptr->outp);
    putnumber(taskptr->outp, (INT)code);
    xuputstring(message, taskptr->outp);
}

void putxaccount(typetask *taskptr) {
    putnumber(taskptr->outp, XACCOUNT);
}

void putcreatenode_or_account(typetask *taskptr, tumbler *tp) {
    putnumber(taskptr->outp, CREATENODE_OR_ACCOUNT);
    puttumbler(taskptr->outp, tp);
}

void putopen(typetask *taskptr, tumbler *tp) {
    putnumber(taskptr->outp, OPEN);
    puttumbler(taskptr->outp, tp);
}

void putbase(typetask *taskptr, tumbler *baseptr) {
    putnumber(taskptr->outp, BASE);
    puttumbler(taskptr->outp, baseptr);
}

void putclose(typetask *taskptr) {
    putnumber(taskptr->outp, CLOSE);
}

void putquitxanadu(typetask *taskptr) {
    putnumber(taskptr->outp, QUIT);
}
