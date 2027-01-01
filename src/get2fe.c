/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* get2fe.d - Xanadu bottom-level input routines - front end version */
/* as of Jul 12 19:55:45 */

#include <assert.h>
#include <string.h>
#include "xanadu.h"
#include "requests.h"

#define WORDELIM '~'
#define TUMDELIM '.'
#define SPANFLAG 's'
#define VSPECFLAG 'v'
#define TEXTFLAG 't'
#define RELATIVEFLAG '+'

void pushc(typetask *taskptr, int c) {
    if (taskptr->charinbuff)
        error(taskptr, "charbuff occupied\n");
    else {
        taskptr->charinbuff = TRUE;
        taskptr->charbuff = (char)c; /* a character pullc() returned */
    }
}

/* Read one byte of the FEBE stream, outside any request buffer: EOF means
   the front end has gone; the FEBE transcript (-l) records every byte. */
static char readbyte(typetask *taskptr) {
    int temp; /* a character from getc() */

    temp = getc(taskptr->inp);
    if (temp == EOF) {
        fprintf(stderr, "EOF on connection %" PRIu32 " in pullc\n", taskptr->connection);
        frontenddied(); /* does longjmp in backenddaemon, exit in backend */
    }
    /* Fixed: bit 7 was stripped here, so 8-bit text (UTF-8 among it) was
       silently corrupted: "\xc3\xa9" was stored as "\x43\x29" ("C)").
       Every byte is now passed on as it is; text is counted, so any byte
       may occur in it, and the syntax around it is ASCII. */
    if (febelog && febelog != nulllog) {
        putc(temp, febelog);
    }
    return ((char)temp); /* a byte, 0 .. 255 (negative if char is signed) */
}

/*
 * pullc(taskptr) -- the next character of the request.  Inside a request
 * read by getrequest() it comes from the request's buffer, and past its
 * end pullc() returns '\0' (which no parser accepts), so a request that is
 * too short fails instead of reading the next one.  Outside a request (the
 * handshake) it reads the stream.
 */
char pullc(typetask *taskptr) {
    char c;

    if (taskptr->charinbuff) {
        taskptr->charinbuff = FALSE;
        return (taskptr->charbuff);
    }
    if (taskptr->framed) {
        if (taskptr->reqpos >= taskptr->reqlen) {
            return ('\0');
        }
        c = taskptr->reqbuf[taskptr->reqpos++];
    }
    else {
        c = readbyte(taskptr);
    }
    return (c);
}

/* A FEBE stream that cannot be read as requests: give up on the client. */
static void protocolviolation(typetask *taskptr, const char *what) {
    fprintf(stderr, "FEBE protocol violation from connection %" PRIu32 ": %s\n",
            taskptr->connection, what);
    frontenddied(); /* does longjmp in backenddaemon, exit in backend */
}

/*
 * framefeed(taskptr, buf, n, why) -- read the bytes buf[0 .. n) of the FEBE
 * stream into the next request's frame: "LENGTH:" followed by LENGTH bytes,
 * or, for an upload, "LENGTH/SIZE:" followed by LENGTH bytes and a body of
 * SIZE bytes; newlines before LENGTH are skipped.  The request goes into the
 * task's request buffer, which grows to its length; an upload's body is
 * streamed into a staging file as it comes (uploadbegin(), uploadwrite(),
 * import.c), never held in memory.  Returns how many bytes it took: all of
 * them, or fewer when the frame became whole (frameready: the next
 * getrequest() takes it, and the rest of the stream waits for the frame
 * after it).  A stream that is not a frame -- a malformed prefix, a request
 * longer than MAXREQUESTSIZE -- returns -1 with *why saying what is wrong:
 * the stream can no longer be followed.
 */
long framefeed(typetask *taskptr, const char *buf, size_t n, const char **why) {
    size_t i = 0, take;

    assert(!taskptr->frameready);
    while (i < n) {
        char c = buf[i];

        switch (taskptr->framestate) {
            case FRAMESTART:
                if (c == '\n') {
                    ++i;
                    continue;
                }
                taskptr->framestate = FRAMELENGTH;
                if (!isdigit((unsigned char)c)) {
                    *why = "expected a request length (\"LENGTH:\")";
                    return -1;
                }
                continue;
            case FRAMELENGTH:
                ++i;
                if (isdigit((unsigned char)c)) {
                    taskptr->framelen = taskptr->framelen * 10 + (c - '0');
                    if (taskptr->framelen > MAXREQUESTSIZE) {
                        *why = "request too long";
                        return -1;
                    }
                    continue;
                }
                if (c == '/') {
                    assert(taskptr->bodysize == 0 && taskptr->bodyfd < 0);
                    taskptr->framestate = FRAMESIZE;
                    continue;
                }
                if (c != ':') {
                    *why = "expected a request length (\"LENGTH:\")";
                    return -1;
                }
                break;
            case FRAMESIZE:
                ++i;
                if (isdigit((unsigned char)c)) {
                    if (taskptr->bodysize > (INT64_MAX - 9) / 10) {
                        *why = "upload size too large";
                        return -1;
                    }
                    taskptr->bodysize = taskptr->bodysize * 10 + (c - '0');
                    continue;
                }
                if (c != ':' || taskptr->bodysize == 0) {
                    *why = "expected an upload size (\"LENGTH/SIZE:\")";
                    return -1;
                }
                break;
            case FRAMEBODY:
                take = (size_t)(taskptr->framelen - taskptr->framefill);
                if (take > n - i)
                    take = n - i;
                memcpy(taskptr->reqbuf + taskptr->framefill, buf + i, take);
                taskptr->framefill += (INT)take; /* <= framelen, an INT */
                i += take;
                break;
            case FRAMEUPLOAD:
                take = (size_t)min((int64_t)(n - i), taskptr->bodysize - taskptr->bodyfill);
                uploadwrite(taskptr, buf + i, take);
                i += take;
                break;
        }
        if (taskptr->framestate == FRAMELENGTH || taskptr->framestate == FRAMESIZE) {
            /* the ':' after the length (and size): the request comes next */
            if (taskptr->framelen > taskptr->reqcap) {
                char *p = realloc(taskptr->reqbuf, (size_t)taskptr->framelen);

                if (p == NULL)
                    gerror("no memory for a FEBE request\n");
                taskptr->reqbuf = p;
                taskptr->reqcap = taskptr->framelen;
            }
            taskptr->framestate = FRAMEBODY;
        }
        if (taskptr->framestate == FRAMEBODY && taskptr->framefill == taskptr->framelen) {
            if (taskptr->bodysize > 0) { /* an upload: its body comes next */
                uploadbegin(taskptr);
                taskptr->framestate = FRAMEUPLOAD;
                continue;
            }
            taskptr->frameready = TRUE;
            break;
        }
        if (taskptr->framestate == FRAMEUPLOAD && taskptr->bodyfill == taskptr->bodysize) {
            taskptr->frameready = TRUE;
            break;
        }
    }
    return (long)i; /* <= n, the size of a buffer */
}

/*
 * readrequest(taskptr) -- make the next request, "LENGTH:" followed by
 * LENGTH bytes (newlines before LENGTH are skipped), the one pullc() reads
 * from.  The daemon has read its frame already (framefeed(), as the bytes
 * arrived); otherwise it is read here from the stream, a byte at a time.
 * Whatever a handler does not read of a request is discarded, so a request
 * that fails to parse (or has extra arguments) cannot make the rest of it
 * be read as further requests.  A malformed prefix or a request longer than
 * MAXREQUESTSIZE ends the connection: the stream can no longer be followed.
 */
static void readrequest(typetask *taskptr) {
    char c;
    const char *why = NULL;

    if (taskptr->framed && taskptr->reqpos < taskptr->reqlen) {
        fprintf(stderr,
                "connection %" PRIu32 ": %" XU_PRId
                " unread bytes at the end of a request ignored\n",
                taskptr->connection, taskptr->reqlen - taskptr->reqpos);
    }
    taskptr->framed = FALSE;
    taskptr->charinbuff = FALSE;
    while (!taskptr->frameready) {
        if (taskptr->framestate == FRAMEUPLOAD) { /* a body: in chunks */
            char chunk[65536];
            size_t got =
                fread(chunk, 1,
                      (size_t)min((int64_t)sizeof(chunk), taskptr->bodysize - taskptr->bodyfill),
                      taskptr->inp);

            if (got == 0) {
                fprintf(stderr, "EOF on connection %" PRIu32 " in an upload\n",
                        taskptr->connection);
                frontenddied();
            }
            (void)framefeed(taskptr, chunk, got, &why); /* a body cannot be malformed */
            continue;
        }
        c = readbyte(taskptr);
        if (framefeed(taskptr, &c, 1, &why) < 0)
            protocolviolation(taskptr, why);
    }
    taskptr->reqlen = taskptr->framelen;
    taskptr->reqpos = 0;
    taskptr->framed = TRUE;
    framereset(taskptr);
}

/* Fixed: the tumbler was not checked to be well formed: a first digit 0
   ("0.0.5~" is exponent 0 with the digits 0.5) left its first digit 0,
   which iszerotumbler() takes for zero although other digits follow, so
   the argument was zero to some code and not to other; and a digit >= 2^31
   is negative as an INT (tumblercheck()).  Such a tumbler is now refused
   (code 1). */
bool gettumbler(typetask *taskptr, tumbler *tumblerptr) {
    char c;
    INT i, num, value;
    /*fprintf(taskptr->errp,"X gettumbler\n"); */
    tumblerclear(tumblerptr);
    getnum(taskptr, &num);
    /* Fixed: exp is a short and num was not range-checked, so an exponent
       beyond SHRT_MAX was silently truncated (found by -Wconversion):
       "65537.1~" was read as exponent -65537 -> -1, the tumbler 0.1, and
       "65536.1.1.0.1.0.1~" as exponent 0 -- a different address than the
       client sent.  Such a tumbler is now refused (code 1). */
    if (num > SHRT_MAX) {
        /* failure: any request */
        refusearg(XU_EINPUT, "a tumbler exponent above %d", SHRT_MAX);
        return (FALSE);
    }
    tumblerptr->exp = (short)-num;
    for (i = 0; gettdigit(taskptr, &value); i++) {
        /* Fixed: was "i > NPLACES", so a client sending NPLACES+1 digits wrote
           mantissa[NPLACES], one past the end of the tumbler. */
        if (i >= NPLACES) {
            /* failure: any request */
            refusearg(XU_EOVERFLOW, "a tumbler of more than %d digits", NPLACES);
            return (FALSE);
        }
        if (!tumblersetdigit(tumblerptr, i, (tdigit)value)) { /* >= 0: digits only */
            /* failure: any request */
            refusearg(XU_EOVERFLOW, "a tumbler of more than %d digits with one of 2^32 or more",
                      NWIDEPLACES);
            return (FALSE);
        }
    }
    /*fprintf (logfile, " "); puttumbler (logfile, tumblerptr); */
    if (!((c = pullc(taskptr)) == WORDELIM || c == '\n'))
        return (FALSE);
    if (!tumblerisvalid(tumblerptr)) {
        /* failure: any request */
        refusearg(XU_EINPUT, "a tumbler that is not normalized");
        return (FALSE);
    }
    return (TRUE);
}

/*
 * getisa(taskptr, isaptr) -- an I-address argument (a document, link,
 * account or node, the start of an I-span): a full tumbler, or a relative
 * address, "+" followed by ".digit" for each further digit and "~", which
 * stands for the session's base address followed by those digits
 * (resolverelative()): with the base 1.1.0.1, "+.0.1~" is 1.1.0.1.0.1 and
 * "+~" the base itself.  Other arguments (V-addresses, widths) are read with
 * gettumbler(), which does not accept "+".
 */
bool getisa(typetask *taskptr, typeisa *isaptr) {
    char c;
    INT i, value;
    tumbler tail;

    if ((c = pullc(taskptr)) != RELATIVEFLAG) {
        pushc(taskptr, c);
        return (gettumbler(taskptr, isaptr) && iaddressarg(isaptr));
    }
    /* zero on failure: getopen(), getclose() and getcreatenode_or_account()
       carry on with what they read (their REVIEW notes) */
    tumblerclear(isaptr);
    tumblerclear(&tail);
    for (i = 0; gettdigit(taskptr, &value); i++) {
        if (i >= NPLACES) {
            /* failure: any request */
            refusearg(XU_EOVERFLOW, "a relative address of more than %d digits", NPLACES);
            return (FALSE);
        }
        if (!tumblersetdigit(&tail, i, (tdigit)value)) { /* >= 0: digits only */
            /* failure: any request */
            refusearg(XU_EOVERFLOW,
                      "a relative address of more than %d digits with one of 2^32 or more",
                      NWIDEPLACES);
            return (FALSE);
        }
    }
    if (!((c = pullc(taskptr)) == WORDELIM || c == '\n'))
        return (FALSE);
    tumblerjustify(&tail); /* leading zero digits are kept, as the exponent */
    return (resolverelative(taskptr, &tail, isaptr) && iaddressarg(isaptr));
}

bool gettdigit(typetask *taskptr, INT *valueptr) {
    char c;
    if ((c = pullc(taskptr)) != TUMDELIM) {
        pushc(taskptr, c);
        return (FALSE);
    }
    return (getnum(taskptr, valueptr));
}

/*
 * appenddigit(nump, c) -- append the decimal digit c to *nump, or return
 * FALSE if the number would exceed XU_INT_MAX (the caller refuses the
 * request, code 1).
 * The readers below stop at such a digit and leave it unread, so the
 * argument it belongs to does not parse (no syntax has a digit there).
 */
static bool appenddigit(INT *nump, char c) {
    INT d = c - '0';

    if (*nump > (XU_INT_MAX - d) / 10)
        return (FALSE);
    *nump = *nump * 10 + d;
    return (TRUE);
}

bool getnum(typetask *taskptr, INT *numptr) {
    char c;
    INT num;
    bool flag;
    /* fprintf(taskptr->errp,"X getnum\n"); */
    num = 0;
    flag = FALSE;
    /* Fixed: there was no overflow check, here or in getnumber() and
       getrequest(): a client that sent more digits than an INT holds caused
       signed overflow (undefined behaviour; in practice the number wrapped,
       so a huge tumbler digit, count or text length silently became a
       different, possibly negative, one).  A number above XU_INT_MAX is now
       refused (code 1; appenddigit()). */
    while ((c = pullc(taskptr)) /* && putc (c,taskptr->errp) */ && isdigit((unsigned char)c)) {
        if (!appenddigit(&num, c)) {
            /* failure: any request */
            refusearg(XU_EINPUT, "a number larger than %" XU_PRId, (INT)XU_INT_MAX);
            flag = FALSE;
            break;
        }
        flag = TRUE;
    }
    /* fprintf(taskptr->errp,"\n"); */
    pushc(taskptr, c);
    *numptr = num;
    return (flag);
}

bool getnumber(typetask *taskptr, INT *numptr) {
    char c;
    INT num;
    bool flag;
    num = 0;
    flag = FALSE;
    while ((c = pullc(taskptr)) && isdigit((unsigned char)c)) {
        if (!appenddigit(&num, c)) {
            /* failure: any request */
            refusearg(XU_EINPUT, "a number larger than %" XU_PRId, (INT)XU_INT_MAX);
            return (FALSE);
        }
        flag = TRUE;
    }
    *numptr = num;
    /*fprintf (logfile, " %d", *numptr); */
    return (flag && (c == WORDELIM || c == '\n'));
}

bool eatchar(typetask *taskptr, int c) {
    metachar m;

    if ((m = pullc(taskptr)) != c) {
        pushc(taskptr, m);
        return (FALSE);
    }
    else {
        return (TRUE);
    }
}

bool getspecset(typetask *taskptr, typespecset *specsetptr) {
    INT num;
    char c, c1;
    typespecset specset;

    INT outer = argumentitems() == 0, i = 0;

    *specsetptr = NULL;
    if (!getnumber(taskptr, &num)) {
        return (FALSE);
    }
    if (num == 0)
        return (TRUE);
    while (num--) {
        argumentitem(outer, ++i);
        c = pullc(taskptr);
        if ((c != SPANFLAG) && (c != VSPECFLAG)) {
            /* failure: any request */
            refusearg(XU_EINPUT, "an item that is neither s nor v");
            return (FALSE);
        }
        /*mightn't work*/ if ((c1 = pullc(taskptr)) != WORDELIM && c1 != '\n')
            return (FALSE);

        if (c == SPANFLAG) {
            specset = (typespecset)taskalloc(taskptr, sizeof(typespan));
            if (!getspan(taskptr, (typespan *)specset, ISPANID))
                return (FALSE);
        }
        else {
            specset = (typespecset)taskalloc(taskptr, sizeof(typevspec));
            if (!getvspec(taskptr, (typevspec *)specset))
                return (FALSE);
        }
        *specsetptr = specset;
        specsetptr = (typespecset *)&((typeitemheader *)specset)->next;
    }
    return (TRUE);
}

bool getvspec(typetask *taskptr, typevspec *vspecptr) {
    /*fprintf (logfile, " vspec"); fprintf (taskptr->errp, "X getvspec\n"); */
    vspecptr->itemid = VSPECID;
    vspecptr->next = NULL;
    return (getisa(taskptr, &vspecptr->docisa) && lookuparg(&vspecptr->docisa) &&
            getspanset(taskptr, &vspecptr->vspanset, VSPANID));
}

bool getspanset(typetask *taskptr, typespanset *spansetptr, int id) {
    typespanset spanset;
    INT num, outer = argumentitems() == 0, i = 0;
    /*fprintf (logfile, " spanset"); fprintf (taskptr->errp, "X getspanset\n"); */
    *spansetptr = NULL;
    if (!getnumber(taskptr, &num))
        return (FALSE);
    /* fprintf (taskptr->errp, "X nspans %d\n", num); fprintf (logfile, " {");*/
    while (num--) {
        argumentitem(outer, ++i);
        spanset = (typespanset)taskalloc(taskptr, sizeof(typespan));
        if (!getspan(taskptr, spanset, id))
            return (FALSE);
        *spansetptr = spanset;
        spansetptr = &spanset->next;
    }
    /*fprintf (logfile, " }"); */
    return (TRUE);
}

/* Fixed: the span's tumblers were not checked for their kinds
   (docs/tumblers.md section 2): a V-span could start at a V-address with
   zero digits (1.0.1) and an I-span at an address with adjacent zeros
   (1.1.0.0.1); they were used as given and found whatever lay at those
   positions (a RETRIEVEV of 1.0.1 for 0.3 returned "he").  spanarg()
   refuses them (code 1), and a span whose end needs more than NPLACES
   digits (code 2). */
bool getspan(typetask *taskptr, typespan *spanptr, int id) {
    /*fprintf (logfile, " span"); fprintf (taskptr->errp, "X getspan\n"); */
    spanptr->itemid = (typeitemid)id;
    spanptr->next = NULL;
    /* an I-span's start is an I-address; V-addresses and widths are not */
    return ((id == ISPANID ? getisa(taskptr, &spanptr->stream)
                           : gettumbler(taskptr, &spanptr->stream)) &&
            gettumbler(taskptr, &spanptr->width) && spanarg(spanptr));
}

/* Fixed: when a request's arguments did not parse (here: a count other
   than 3 or 4), the rest of the request stayed in the input and was read as
   further requests.  Requests are now length-prefixed and read whole by
   getrequest() (readrequest()), so the rest is discarded. */
bool getcutseq(typetask *taskptr, typecutseq *cutseqptr) {
    INT ncuts, i;
    /*fprintf (logfile, " cutseq"); */
    if (!getnumber(taskptr, &ncuts))
        return (FALSE);
    if (ncuts != 3 && ncuts != 4) {
        refusearg(XU_EINPUT, "%" XU_PRId " cuts, not 3 or 4", ncuts);
        return (FALSE);
    }
    /*fprintf (logfile, " {"); */
    cutseqptr->numberofcuts = ncuts;
    for (i = 0; i < ncuts; ++i) {
        argumentitem(TRUE, i + 1);
        if (!gettumbler(taskptr, &cutseqptr->cutsarray[i]))
            return (FALSE);
    }
    /*fprintf (logfile, " }"); */
    return (TRUE);
}

bool gettextset(typetask *taskptr, typetextset *textsetptr) {
    typetextset textset;
    INT num, i = 0;
    /*fprintf (logfile, " textset"); fprintf (taskptr->errp, "X gettextset\n"); */
    *textsetptr = NULL;
    if (!getnumber(taskptr, &num))
        return (FALSE);
    /* fprintf (taskptr->errp, "X number of texts is %d\n", num); fprintf (logfile, " {"); */
    while (num--) {
        argumentitem(TRUE, ++i);
        textset = (typetextset)taskalloc(taskptr, sizeof(typetext));
        if (!gettext(taskptr, textset))
            return (FALSE);
        *textsetptr = textset;
        textsetptr = &textset->next;
    }
    /*fprintf (logfile, " }");*/
    return (TRUE);
}

bool gettext(typetask *taskptr, typetext *textptr) {
    INT i;
    /* fprintf (taskptr->errp, "X gettext\n"); */
    if (!(eatchar(taskptr, TEXTFLAG) && getnumber(taskptr, &textptr->length))) {
        fprintf(taskptr->errp, "\33[55;1fBackend receiving nothing in insert request.\n");
        return (FALSE);
    }
    textptr->itemid = TEXTID;
    textptr->next = NULL;

    /*fprintf (logfile, " \"");*/
    /* Fixed: the length comes from the client and was never checked against
       GRANTEXTLENGTH (950), so a larger value overflowed string[] (a remotely
       triggerable heap overflow).  An oversized text is now refused. */
    /* Fixed: a length that ran past the end of the request was not noticed:
       pullc() returns '\0' there, so the text was padded with NULs and
       inserted ("t5~abc" at the end of a request inserted "abc\0\0").  Now
       that text is 8-bit clean NUL is a byte like any other, so such a text
       is refused (code 1). */
    /* A text item is bounded only by its request (TODO 43: there was a
       per-item limit, GRANTEXTLENGTH, the most a text crum held, refused
       with code 3). */
    if (textptr->length < 0 || textptr->length > MAXREQUESTSIZE ||
        (taskptr->framed &&
         textptr->length > taskptr->reqlen - taskptr->reqpos + (taskptr->charinbuff ? 1 : 0))) {
        /* failure: any request */
        refusearg(XU_EINPUT, "a text of %" XU_PRId " bytes, longer than the rest of the request",
                  textptr->length);
        return (FALSE);
    }
    textptr->string = taskalloc(taskptr, textptr->length ? textptr->length : 1);
    for (i = 0; i < textptr->length; ++i) {
        textptr->string[i] = pullc(taskptr);
        /*fprintf (logfile, "%c", textptr->string[i]);*/
    }
    /*  if (! (eatchar (taskptr, WORDELIM) || eatchar (taskptr, '\n')))
     return (FALSE);   REDUNDANT */
    /*fprintf (logfile, "\""); */
    return (i != -1 && i != 0);
}

bool getrequest(typetask *taskptr, typerequest *requestptr) {
    char c;
    INT num;
    bool flag;

    /*fprintf (logfile, "\nrequest "); */
    readrequest(taskptr);
    argumentclear();
    num = 0;
    flag = FALSE;
    while (c = pullc(taskptr)) {
        fprintf(logfile, "%c", c);
        if (!isdigit((unsigned char)c))
            break;
        if (!appenddigit(&num, c)) {
            /* failure: any request */
            xu_refuse(XU_EINPUT, "malformed request: a request number larger than %" XU_PRId,
                      (INT)XU_INT_MAX);
            return (FALSE);
        }
        flag = TRUE;
    }
    *requestptr = num;
    /* Fixed: when this failed (a request number out of range or not a
       number, or an empty request) no front end replied at all, so the
       client waited forever for the answer to a well-framed request.
       dorequest(), which calls this, now sends the failure reply: code 1
       for a request that does not start with a number, 6 for a number that
       is not a request (validrequest()). */
    if (!flag || !(c == WORDELIM || c == '\n')) {
        /* failure: any request */
        xu_refuse(XU_EINPUT, taskptr->reqlen == 0 ? "malformed request: empty"
                                                  : "malformed request: no request number");
        return (FALSE);
    }
    return (validrequest(taskptr, *requestptr));
}

/* A request number that has a handler in this front end; otherwise the
   request is refused as unknown (code 6).  A daemon connection that has
   not logged in may only send XACCOUNT (code 5; bed.c then closes it). */
bool validrequest(typetask *taskptr, typerequest request) {
    if (!(request >= 0 && request < NREQUESTS && requestfns[request] != nullfun)) {
        /* failure: any request */
        xu_refuse(XU_EUNKNOWN, "unknown request: %" XU_PRId, request);
        return (FALSE);
    }
    if (taskptr->bodysize > 0 && request != UPLOAD && request != UPLOADDOCUMENT) {
        /* failure: any request ("LENGTH/SIZE:"; its body is dropped, uploaddone()) */
        xu_refuse(XU_EINPUT, "malformed request: request %" XU_PRId " takes no body", request);
        return (FALSE);
    }
    if (taskptr->loginrequired && request != XACCOUNT) {
        /* failure: any request */
        xu_refuse(XU_EDENIED, "not permitted: not logged in; the first request must be XACCOUNT");
        return (FALSE);
    }
    return (TRUE);
}

/* Fixed: any tumbler was accepted as an account.  XACCOUNT with a
   document's address (1.1.0.1.0.1) made the next new document
   1.1.0.1.0.1.0.1 -- the prefix of that document's text atoms -- and text
   inserted into it got addresses with four zeros (1.1.0.1.0.1.0.1.0.1.1),
   which are not I-addresses (docs/tumblers.md section 2.1); a
   displacement (0.0.5) was accepted too.  loginaccountarg() refuses
   them. */
bool validaccount(typetask *taskptr, typeisa *accountptr) {
    (void)taskptr;
    return (loginaccountarg(accountptr));
}
