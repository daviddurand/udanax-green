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
    /*  tumblerclear(&taskptr->account);*/
}

bool getaccount(typetask *taskptr, typeisa *accountptr) {
    tumblerclear(accountptr);
    return (TRUE);

    /* prompt (taskptr, "account? ");*/

    /*           gettumbler (taskptr, accountptr)
     && validaccount(taskptr, accountptr);
     fprintf(stderr,"in get account \n");
     return(TRUE); */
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
}

void tfreeexplicit(typetask *taskptr, char *ptr) {
    typetthingheader *header;

#if CHECK_ALLOC
    checkpointer("tfreeexplicit: ", ptr);
#endif
    /*return;*/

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
