/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
#include "xanadu.h"
#include "enf.h"

INT contextnum = 0;
INT c2dontextnum = 0;
static INT crumcontextnum = 0;

typecontext *createcontext(SINT type) {
    typecontext *ret;

    if (type == GRAN) {
        ret = (typecontext *)eallocwithtag(sizeof(typecontext), CONTEXTTAG);
        clear(ret, sizeof(typecontext));
        ++contextnum;
    }
    else {
        /* Fixed: a 2D context was allocated with sizeof(type2dcontext), which is
         * much smaller than typecontext (whose contextinfo union holds ~950 bytes
         * of text), but it is returned and passed around as typecontext *, so any
         * access to ->contextinfo (or a copy of the whole typecontext) on a
         * POOM/SPAN context went past the end of the allocation.  Every context
         * now gets a full typecontext; the 2D one is still used through
         * type2dcontext, which is a prefix of it (checked in enf.h). */
        ret = (typecontext *)eallocwithtag(sizeof(typecontext), CONTEXT2DTAG);
        clear(ret, sizeof(typecontext));
        ++c2dontextnum;
    }
    ret->contexttype = type;
    return (ret);
}

void contextfree(typecontext *context) {
    typecontext *c;

    for (; c = context;) {
        if (c->contexttype == GRAN) {
            --contextnum;
        }
        else {
            --c2dontextnum;
        }

        context = context->nextcontext;
        ;
        efree((char *)c);
    }
}

typecrumcontext *createcrumcontext(typecorecrum *crumptr, typedsp *offsetptr) {
    typecrumcontext *ret;

    reserve(crumptr);
    ret = (typecrumcontext *)eallocwithtag(sizeof(typecrumcontext), CRUMCONTEXTTAG);
    ret->nextcrumcontext = NULL;
    ret->corecrum = (typecbc *)crumptr;
    movewisp(offsetptr, &ret->totaloffset);
    ++crumcontextnum;
    return (ret);
}

void crumcontextfree(typecrumcontext *context) {
    typecrumcontext *c;

    for (; c = context; context = context->nextcrumcontext, efree((char *)c)) {
        rejuvinate((typecorecrum *)c->corecrum);
        --crumcontextnum;
    }
}

/* put c on clist in index order */
void incontextlistnd(typecontext **clistptr, typecontext *c, INT index) {
    typecontext *clist, *nextc;
    typedsp grasp;

    prologuecontextnd(c, &grasp, (typedsp *)NULL);
    c->nextcontext = NULL;
    clist = *clistptr;
    /* 1st insertion */
    if (!clist) {
        /*if (debug) fprintf (stderr, "first insertion\n");*/
        *clistptr = c;
        return;
    }
    /* on beginning */
    if (whereoncontext(clist, &grasp.dsas[index], index) < THRUME) {
        /*if (debug) fprintf (stderr, "beginning\n");  */
        c->nextcontext = clist;
        *clistptr = c;
        return;
    }
    else {
        for (; nextc = clist->nextcontext; clist = nextc) {
            /* in middle */
            /* REVIEW(c17): if c's start equals nextc's start, whereoncontext(nextc) is
             * ONMYLEFTBORDER, which fails "< ONMYLEFTBORDER"; on the next iteration clist==nextc
             * also gives ONMYLEFTBORDER, failing "> ONMYLEFTBORDER", and so on, so c falls
             * through and is appended at the END of the list, out of index order.  Likely
             * should be "<= ONMYLEFTBORDER" for nextc. */
            if ((whereoncontext(clist, &grasp.dsas[index], index) > ONMYLEFTBORDER) &&
                (whereoncontext(nextc, &grasp.dsas[index], index) < ONMYLEFTBORDER)) {
                /*if (debug) fprintf (stderr, "middle\n"); */
                c->nextcontext = nextc;
                clist->nextcontext = c;
                return;
            }
        }
    }
    /* on end */
    /*if (debug) fprintf (stderr, "end\n"); */
    c->nextcontext = NULL;
    clist->nextcontext = c;
}

void oncontextlistseq(typecontext **clistptr, typecontext *c) {
    typecontext *clist, *nextc;

    c->nextcontext = NULL;
    clist = *clistptr;
    /* 1st insertion */
    if (!clist) {
        (*clistptr = c)->nextcontext = NULL;
    }
    else { /* on end */
        for (; nextc = clist->nextcontext; clist = nextc)
            ;
        (clist->nextcontext = c)->nextcontext = NULL;
    }
}

INT whereoncontext(register typecontext *ptr, tumbler *address,
                   INT index /* used when enftype == SPAN or POOM */
) {
    tumbler left, right;

    switch (ptr->contexttype) {
        case GRAN:
            movetumbler(&ptr->totaloffset.dsas[WIDTH], &left);
            tumbleradd(&left, &ptr->contextwid.dsas[WIDTH], &right);
            break;
        case SPAN:
            /*zzz       if (iszerotumbler (&ptr->contextwid.dsas[SPANRANGE])) {
         qerror ("zero spanrange in whereoncontext\n");
         }  */
        case POOM:
            movetumbler(&ptr->totaloffset.dsas[index], &left);
            tumbleradd(&left, &ptr->contextwid.dsas[index], &right);
            break;
        default:
#ifndef DISTRIBUTION
            gerror("whereoncontext: bad enftype\n");
#else
            gerror("");
#endif
    }
    return (intervalcmp(&left, &right, address));
}

typecontext *makecontextfromcbc(typecbc *crumptr, typewid *offsetptr) {
    typecontext *context;

#ifndef DISTRIBUTION
    if (debug) {
        foo("make contextfromcbc crum is ");
        dump((typecorecrum *)crumptr);
    }
#endif
    reserve((typecorecrum *)crumptr);
    context = createcontext(crumptr->cenftype);
    movewisp(offsetptr, &context->totaloffset);
    movewisp(&crumptr->cwid, &context->contextwid);
    if (is2dcrum((typecorecrum *)crumptr))
        move2dinfo(&((type2dcbc *)crumptr)->c2dinfo, &((type2dcontext *)context)->context2dinfo);
    else
        moveinfo(&crumptr->cinfo, &context->contextinfo);
    if (crumptr->cenftype != GRAN)
        dspadd(&context->totaloffset, &crumptr->cdsp, &context->totaloffset,
               (INT)crumptr->cenftype);
    context->nextcontext = NULL;
    rejuvinate((typecorecrum *)crumptr);
#ifndef DISTRIBUTION
    if (debug) {
        dumpcontext(context);
    }
#endif
    return (context);
}

void context2span(typecontext *context, typespan *restrictionspanptr, INT idx1,
                  typespan *foundspanptr, INT idx2) {
    tumbler upperbound, lowerbound;
    typedsp grasp, reach;
    /*  INT i; */

    /*foo("entering context2span\n");*/
    /*foocontext("context = \n",context);*/
    /*foospanset("restrictionspan = \n",restrictionspanptr);*/

    movetumbler(&restrictionspanptr->stream, &lowerbound);
    tumbleradd(&lowerbound, &restrictionspanptr->width, &upperbound);
    prologuecontextnd(context, &grasp, &reach);
    /*footumbler("lowerbound = \n",&lowerbound);*/
    /*footumbler("upperbound = \n",&upperbound);*/
    if (tumblercmp(&grasp.dsas[idx1], &lowerbound) == LESS) {
        /*foo("LESSER\n");*/
        /*foodsp("grasp = \n",&grasp,POOM);*/
        tumblerincrement(&grasp.dsas[idx2], 0, (INT)tumblerintdiff(&lowerbound, &grasp.dsas[idx1]),
                         &grasp.dsas[idx2]);
        /*foodsp("grasp = \n",&grasp,POOM);*/
    }
    if (tumblercmp(&reach.dsas[idx1], &upperbound) == GREATER) {
        /*foo("GREATER\n");*/
        /*foodsp("reach = \n",&reach,POOM);*/
        tumblerincrement(&reach.dsas[idx2], 0, /*i=*/
                         -tumblerintdiff(&reach.dsas[idx1], &upperbound), &reach.dsas[idx2]);
        /*foodec("tumblerintdiff = ",i);*/
        /*foodsp("reach = \n",&reach,POOM);*/
    }
    /*foodsp("grasp = \n",&grasp,POOM);*/
    /*foodsp("reach = \n",&reach,POOM);*/
    movetumbler(&grasp.dsas[idx2], &foundspanptr->stream);
    tumblersub(&reach.dsas[idx2], &grasp.dsas[idx2], &foundspanptr->width);
    /*footumbler("foundspanwidth = \n",&foundspanptr->width);*/
    foundspanptr->itemid = index2itemid(idx2, context);
    foundspanptr->next = NULL;
    /*foospanset("leaving context2span with foundspan =  \n",foundspanptr);*/
}

/* sets grasp & reach from ptr */
/*  reach may be NULL so that we won't set it */
void prologuecontextnd(typecontext *ptr, typedsp *grasp, typedsp *reach) {
    movewisp(&ptr->totaloffset, grasp);
    if (reach)
        dspadd(grasp, &ptr->contextwid, reach, ptr->contexttype);
}

INT index2itemid(INT index, typecontext *context) {
    switch (context->contexttype) {
        case POOM:
            return (index == I ? ISPANID : VSPANID);
        case SPAN:
            return (ISPANID);
        default:
#ifndef DISTRIBUTION
            gerror("index2itemid bad enftype");
#else
            gerror("");
#endif
            return (0 /* for lint*/);
    }
}

bool context2vstuff(typetask *taskptr, typecontext *context, typeispan *ispanptr,
                    typevstuffset *vstuffsetptr) {
    typevstuffset vstuffset;
    INT contextinfotype;

#ifndef DISTRIBUTION
    foo("context2stuff\n");
#endif
    contextinfotype = context->contextinfo.granbottomcruminfo.infotype;
    if (contextinfotype != GRANTEXT && contextinfotype != GRANORGL)
        return (FALSE);
    switch (contextinfotype) {
        case GRANTEXT:
            vstuffset = (typevstuffset)taskalloc(taskptr, sizeof(typetext));
            ((typeitemheader *)vstuffset)->next = NULL;
#ifndef DISTRIBUTION
            foocontext("context after item= ", context);
#endif
            ((typeitemheader *)vstuffset)->itemid = TEXTID;
            context2vtext(context, ispanptr, vstuffset);
            if (((typetext *)vstuffset)->length == 0)
                return (FALSE);
            break;
        case GRANORGL:
            vstuffset = (typevstuffset)taskalloc(taskptr, sizeof(typeaddress));
            ((typeitemheader *)vstuffset)->next = NULL;
#ifndef DISTRIBUTION
            foocontext("context after item= ", context);
#endif
            ((typeitemheader *)vstuffset)->itemid = ADDRESSID;
            movetumbler(&context->totaloffset.dsas[WIDTH], &((typelink *)vstuffset)->address);
            break;
        default:
            /* Fixed: any other infotype (e.g. GRANNULL) left vstuffset
               uninitialized and returned it as a success. */
            return (FALSE);
    }
    *vstuffsetptr = vstuffset;
    return (TRUE);
}

void context2vtext(typecontext *context, typeispan *ispanptr, typevstuffset vstuffset) {
    typeisa crumistart, crumiend, ispanstart, ispanend;
    INT i, vtlength, textlength;

    movetumbler(&context->totaloffset.dsas[WIDTH], &crumistart);
#ifndef DISTRIBUTION
    footumbler("crumistart = ", &crumistart);
#endif
    tumblerincrement(&crumistart, 0,
                     (INT)context->contextinfo.granbottomcruminfo.granstuff.textstuff.textlength,
                     &crumiend);
#ifndef DISTRIBUTION
    footumbler("crumiend = ", &crumiend);
#endif
    movetumbler(&ispanptr->stream, &ispanstart);
    tumbleradd(&ispanstart, &ispanptr->width, &ispanend);
    i = 0;
    vtlength = context->contextinfo.granbottomcruminfo.granstuff.textstuff.textlength;
    if (tumblercmp(&crumistart, &ispanstart) == LESS) {
#ifndef DISTRIBUTION
        foo("first if\n\ti = tumblerintdiff (&ispanstart, &crumistart)\n");
#endif
        i = tumblerintdiff(&ispanstart, &crumistart);
        vtlength -= i;
    }
    if (tumblercmp(&crumiend, &ispanend) == GREATER) {
#ifndef DISTRIBUTION
        foo("second if\n\tvtlength -= tumblerintdiff (&crumiend, &ispanend)\n");
#endif
        vtlength -= tumblerintdiff(&crumiend, &ispanend);
    }
    /* Fixed: vtlength < 0 means the crum and ispan do not overlap, but its
     * absolute value was used as the length; and i (from tumblerintdiff) was
     * not checked against textlength, so the movmem below could read past
     * textstring[] and write past string[GRANTEXTLENGTH].  Now the text copied
     * is limited to what the crum holds from i on, and no overlap gives
     * length 0 (which the caller treats as "nothing here"). */
    textlength = (INT)context->contextinfo.granbottomcruminfo.granstuff.textstuff.textlength;
    if (textlength > GRANTEXTLENGTH)
        textlength = GRANTEXTLENGTH;
    if (i < 0 || i >= textlength || vtlength <= 0) {
        i = 0;
        vtlength = 0;
    }
    else if (vtlength > textlength - i) {
        vtlength = textlength - i;
    }
    ((typetext *)vstuffset)->length = vtlength;
    movmem(&context->contextinfo.granbottomcruminfo.granstuff.textstuff.textstring[i],
           ((typetext *)vstuffset)->string, ((typetext *)vstuffset)->length);
}
