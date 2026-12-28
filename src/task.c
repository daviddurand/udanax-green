/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* Xanadu task stuff */

#include "xanadu.h"

INT *talloc(typetask *taskptr, INT nbytes);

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
        xu_refuse(XU_EINPUT, "a relative address, but no base address is set");
        return (FALSE);
    }
    if (!tumblerappend(&taskptr->base, tailptr, resultptr)) {
        xu_refuse(XU_EOVERFLOW, "a relative address longer than %d digits with the base", NPLACES);
        return (FALSE);
    }
    return (TRUE);
}

bool getaccount(typetask *taskptr, typeisa *accountptr) {
    tumblerclear(accountptr);
    return (TRUE);
}

INT *taskalloc(typetask *taskptr, INT nbytes) {
    return (talloc(taskptr, nbytes));
}

/* lint will go crazy */ INT *talloc(typetask *taskptr, INT nbytes) {
    typetthingheader *this, *head;

    head = taskptr->tempspacehead;
    this =
        (typetthingheader *)eallocwithtag((unsigned)(sizeof(typetthingheader) + nbytes), TASKEDTAG);
    this->tnext = head;
    this->tlast = NULL;
    if (head)
        head->tlast = this;
    taskptr->tempspacehead = this;
    ++this;
    return ((INT *)this);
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

void tfreeexplicit(typetask *taskptr, char *ptr) {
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
        tfreeexplicit(taskptr, (char *)itemset);
    }
}
