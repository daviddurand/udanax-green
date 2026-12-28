/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* Xanadu task stuff */

#include "xanadu.h"

void *talloc(typetask *taskptr, INT nbytes);

void inittask(typetask *taskptr) {

    taskptr->inp = stdin;
    taskptr->outp = stdout;
    taskptr->errp = stderr;
    taskptr->tempspacehead = NULL;
    taskptr->tempspacetail = NULL;
    /* Fixed: the FEBE reader's one-character pushback was left uninitialized,
       so pullc() could return a garbage character first. */
    taskptr->charinbuff = FALSE;
    taskptr->charbuff = 0;
    taskptr->framed = FALSE;
    taskptr->npinned = 0;
    taskptr->interactive = FALSE;
    taskptr->reqbuf = NULL;
    taskptr->reqcap = taskptr->reqlen = taskptr->reqpos = 0;
    tumblerclear(&taskptr->account);
    tumblerclear(&taskptr->base);
    taskptr->hasbase = FALSE;
    taskptr->loginrequired = FALSE;
}

/*
 * setbase(taskptr, base) -- set the session's base address (an I-address),
 * or clear it if base is zero.  The base starts as the session's account
 * and XACCOUNT resets it to the new account (getxaccount()); BASE sets it.
 * In the daemon the connection keeps it in PLAYER.base, copied into the
 * task for each request like the account.
 */
void setbase(typetask *taskptr, tumbler *baseptr) {
    movetumbler(baseptr, &taskptr->base);
    taskptr->hasbase = !iszerotumbler(baseptr);
}

/*
 * resolverelative(taskptr, tail, result) -- the I-address that a relative
 * address ("+" and the digits of tail, getisa()) stands for: the session's
 * base address followed by tail's digits (tumblerappend()).  Refuses the
 * request -- code 1 when there is no base address, code 2 when the result
 * needs more than NPLACES digits -- and returns FALSE, so that the caller's
 * get*() function fails.
 */
bool resolverelative(typetask *taskptr, tumbler *tailptr, tumbler *resultptr) {
    if (!taskptr->hasbase) {
        /* failure: any request */
        xu_refuse(XU_EINPUT, "a relative address, but no base address is set");
        return (FALSE);
    }
    if (!tumblerappend(&taskptr->base, tailptr, resultptr)) {
        /* failure: any request */
        xu_refuse(XU_EOVERFLOW, "a relative address longer than %d digits with the base", NPLACES);
        return (FALSE);
    }
    return (TRUE);
}

/*
 * Request arguments.  The get*() functions of both front ends check the
 * kind of every tumbler a client sends (docs/tumblers.md section 7) with
 * these: one that is not of its kind is refused -- code 1, or 2 for a span
 * whose end does not fit in NPLACES digits -- and the function returns
 * FALSE, so that the caller's get*() function fails.  Everything computed
 * from the arguments then has the kinds the engine's assertions expect.
 */

/* iaddressarg(t) -- any I-address argument (a document, link or node, the
   base, a version, the last link of FINDNEXTNLINKSFROMTOTHREE); zero is
   accepted (the requests that look it up fail on it). */
bool iaddressarg(tumbler *t) {
    if (isvalidiaddress(t))
        return (TRUE);
    /* failure: any request */
    xu_refuse(XU_EINPUT, "an I-address argument that is not an I-address");
    return (FALSE);
}

/* accountarg(t) -- an account or node (XACCOUNT, CREATENODE_OR_ACCOUNT):
   documents are made under it, so it must be an I-address of at most two
   fields (node.0.account), not zero. */
bool accountarg(tumbler *t) {
    if (!iaddressarg(t))
        return (FALSE);
    if (!iszerotumbler(t) && iaddressfields(t) <= 2)
        return (TRUE);
    xu_refuse(XU_EINPUT, "not the address of an account or node");
    return (FALSE);
}

/* loginaccountarg(t) -- the account of XACCOUNT (the session's account,
   the daemon's login): exactly two fields, node.0.account, so that the
   documents made under it are node.0.account.0.N.
   Fixed: a node (one field, 1.1) was accepted: the documents made under
   it got account-shaped addresses (1.1.0.N), which isthisusersdocument()
   does not count as the user's, so CREATENEWVERSION's internal open of
   the new version was refused and the backend aborted (docreatenewversion(),
   do1.c).  It is refused (code 1); CREATENODE_OR_ACCOUNT still takes a
   node. */
bool loginaccountarg(tumbler *t) {
    if (!iaddressarg(t))
        return (FALSE);
    if (iaddressfields(t) == 2)
        return (TRUE);
    xu_refuse(XU_EINPUT, "not the address of an account (node.0.account)");
    return (FALSE);
}

/* documentarg(t) -- a document that a request makes new addresses under
   (INSERT: text atoms, CREATELINK: link atoms, CREATENEWVERSION: the
   version): an I-address of at most three fields (node.0.account.0.doc),
   not zero, so that the new addresses (doc.0.atomtype.N, doc.N) are
   I-addresses. */
bool documentarg(tumbler *t) {
    if (!iaddressarg(t))
        return (FALSE);
    if (!iszerotumbler(t) && iaddressfields(t) <= 3)
        return (TRUE);
    /* failure: any request */
    xu_refuse(XU_EINPUT, "not the address of a document");
    return (FALSE);
}

/* openarg(type, mode) -- the type and mode of OPEN: type NOBERTREQUIRED,
   READBERT or WRITEBERT, mode BERTMODEONLY, BERTMODECOPYIF or
   BERTMODECOPY (sent, and checked, for every type, though doopen() does
   not use it with NOBERTREQUIRED). */
bool openarg(INT type, INT mode) {
    if (type >= NOBERTREQUIRED && type <= WRITEBERT && mode >= BERTMODEONLY && mode <= BERTMODECOPY)
        return (TRUE);
    xu_refuse(XU_EINPUT,
              "OPEN type %" XU_PRId " (0 to 2) or mode %" XU_PRId " (1 to 3) out of range", type,
              mode);
    return (FALSE);
}

/* vpositionarg(t) -- the V-position to insert or copy at (INSERT, COPY):
   exactly two digits, subspace.position, neither zero; the same rule as
   for the cuts of REARRANGE (rearrangecutsok(), do1.c). */
bool vpositionarg(tumbler *t) {
    if (isvalidvposition(t) && !iszerotumbler(t) && nstories(t) == 2)
        return (TRUE);
    /* failure: any request */
    xu_refuse(XU_EINPUT, "a V-position argument that is not subspace.position");
    return (FALSE);
}

/* spanarg(span) -- an I-span (start an I-address, width an
   I-displacement) or a V-span (a V-position and a V-displacement): the
   width not negative, and the end, start + width, a point of the same
   kind, so that it does not need more than NPLACES digits (code 2) and
   does not fall between addresses (1.1 + 0.0.0.1 = 1.1.0.1 for a V-span). */
bool spanarg(typespan *spanptr) {
    tumbler end;
    bool ispan = spanptr->itemid == ISPANID;

    if (!(ispan ? isvalidiaddress(&spanptr->stream) && isvalididisplacement(&spanptr->width)
                : isvalidvposition(&spanptr->stream) && isvalidvdisplacement(&spanptr->width)) ||
        spanptr->width.sign) {
        /* failure: any request */
        xu_refuse(XU_EINPUT, "%s whose start or width is of the wrong kind",
                  ispan ? "an I-span" : "a V-span");
        return (FALSE);
    }
    if (!tumbleraddfits(&spanptr->stream, &spanptr->width)) {
        /* failure: any request */
        xu_refuse(XU_EOVERFLOW, "a span whose end needs more than %d digits", NPLACES);
        return (FALSE);
    }
    tumbleradd(&spanptr->stream, &spanptr->width, &end);
    if (!(ispan ? isvalidiaddress(&end) : isvalidvposition(&end))) {
        /* failure: any request */
        xu_refuse(XU_EINPUT, "%s that ends between %s", ispan ? "an I-span" : "a V-span",
                  ispan ? "I-addresses" : "V-positions");
        return (FALSE);
    }
    return (TRUE);
}

void *taskalloc(typetask *taskptr, INT nbytes) {
    return (talloc(taskptr, nbytes));
}

void *talloc(typetask *taskptr, INT nbytes) {
    typetthingheader *this, *head;

    head = taskptr->tempspacehead;
    this = (typetthingheader *)eallocwithtag((unsigned)(sizeof(typetthingheader) + (size_t)nbytes),
                                             TASKEDTAG);
    this->tnext = head;
    this->tlast = NULL;
    if (head)
        head->tlast = this;
    taskptr->tempspacehead = this;
    ++this;
    return this;
}

void tfree(typetask *taskptr) {
    typetthingheader *ptr;
    typetthingheader *p;

    for (ptr = taskptr->tempspacehead; ptr; ptr = p) {
        p = ptr->tnext;
#if CHECK_ALLOC
        checkpointer("tfree: ", (char *)ptr);
#endif
        /*if (ptr > (char *) 0x1b0000)
         gerror ("tfree: ptr pointing into stack region.\n");*/
        efree((char *)ptr);
    }
    taskptr->tempspacehead = NULL;
    unpinorgls(taskptr);
}

/* Keep the orgl with apex orgl (and everything in it) from the grim reaper
   until the task's request ends: tfree() releases it. */
void pinorgl(typetask *taskptr, typecorecrum *orgl) {
    if (!orgl || orgl->reserved)
        return; /* already protected (by this request or its caller) */
    if (taskptr->npinned == (int)(sizeof(taskptr->pinned) / sizeof(taskptr->pinned[0])))
        gerror("pinorgl: too many orgls in one request\n");
    reserve(orgl);
    taskptr->pinned[taskptr->npinned++] = orgl;
}

void unpinorgls(typetask *taskptr) {
    while (taskptr->npinned > 0) {
        typecorecrum *orgl = taskptr->pinned[--taskptr->npinned];
        if (orgl->reserved)
            unreserve(orgl);
    }
}

void tfreeexplicit(typetask *taskptr, void *ptr) {
    typetthingheader *header;

#if CHECK_ALLOC
    checkpointer("tfreeexplicit: ", ptr);
#endif

    header = (typetthingheader *)ptr;
    --header;
    if (header->tnext)
        header->tnext->tlast = header->tlast;
    if (header->tlast)
        header->tlast->tnext = header->tnext;

    if (header == taskptr->tempspacehead)
        taskptr->tempspacehead = header->tnext;

    efree((char *)header);
}

void tfreeitemset(typetask *taskptr, typeitemset itemset) {
    typeitem *nextitem;

    for (; itemset; itemset = nextitem) {
#if CHECK_ALLOC
        checkitem("tfreeitemset: ", itemset);
#endif
        nextitem = (typeitem *)((typeitemheader *)itemset)->next;
        if (((typeitemheader *)itemset)->itemid == VSPECID)
            tfreeitemset(taskptr, (typeitemset)((typevspec *)itemset)->vspanset);
        tfreeexplicit(taskptr, itemset);
    }
}
