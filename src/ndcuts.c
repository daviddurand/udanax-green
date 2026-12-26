/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
#include "crum.h"
#include "players.h"

void makecutsnd(typecuc *fullcrumptr, typeknives *knives) {
    typewid offset;

    /* Cuts are made only in POOMs (deletend(), rearrangend() and
       makegappm() are called on documents only): slicecbcpm() splits a
       bottom crum as one whose widths in both dimensions are the same
       count, which a granfilade or spanfilade crum is not. */
    if (fullcrumptr->cenftype != POOM)
        gerror("makecutsnd: cuts are made only in POOMs\n");
    logbertmodifiedforcrum(fullcrumptr, user);
    clear(&offset, sizeof(offset));
    makecutsdownnd(fullcrumptr, &offset, knives);
    clear(&offset, sizeof(offset));
    /*clears ARE redundant*/
    for (fullcrumptr = findfullcrum((typecorecrum *)fullcrumptr);
         sonsarecut(fullcrumptr, &offset, knives);
         fullcrumptr = findfullcrum((typecorecrum *)fullcrumptr)) {
        clear(&offset, sizeof(offset));
        makecutsdownnd(fullcrumptr, &offset, knives);
    }
#if CHECK_ENF
    asserttreeisok((typecorecrum *)fullcrumptr);
#endif
}

void makecutsdownnd(typecuc *fullcrumptr, typewid *offset, typeknives *knives) {
    typecuc *ptr;

    ptr = fullcrumptr;
    makecutsbackuptohere(ptr, offset, knives);
    /* Fixed (TODO 36a): after the cuts every son of the apex lies between
       two cuts, so the apex needs a son for each of the up to nblades + 1
       sections; a levelpush cannot give it fewer.  With a fan-out of 6
       there was always room for 5, but by bytes there need not be (five
       sons with very long tumblers, or test.max_sons below 5), and this
       pushed a level and cut again forever.  An apex with no more sons
       than sections is left over-full: it is split after the edit
       (splitcrumupwards(), or fitsubtree() before it is written). */
    if (toomanysons(ptr) && ptr->numberofsons > knives->nblades + 1) {
        /*fprintf(stderr,"found toomany sons in makecutsdownnd\n");*/
        if (isfullcrum((typecorecrum *)ptr)) {
            /*fprintf(stderr,"and was fullcrum\n");*/
            levelpush(ptr);
            makecutsnd(fullcrumptr, knives);
            /*fprintf(stderr,"returningfrom makecutsnd\n"); */
        }
        else {
            makecutsnd(fullcrumptr, knives);
        }
    }
}

void makecutsbackuptohere(typecuc *ptr, typewid *offset, typeknives *knives) {
    typewid grasp;
    INT i;
    typecuc *son, *new, *nextson;
    typecuc *hint; /* the uncle that took the last son (peelsoncorrectly()) */

    if (ptr->height == 0) {
        for (i = 0; i < knives->nblades; i++) {
            if (whereoncrum((typecorecrum *)ptr, offset, &knives->blades[i], knives->dimension) ==
                THRUME) {
                new = (typecuc *)createcrum((INT)ptr->height, (INT)ptr->cenftype);
                /* Fixed: a GRAN case here copied only the info type and
                 * then sliced the crum as a 2D one, never splitting its
                 * text.  Cuts are now made only in POOMs (makecutsnd()). */
                slicecbcpm((typecorecrum *)ptr, offset, (typecorecrum *)new, &knives->blades[i],
                           knives->dimension);
                ivemodified((typecorecrum *)ptr);
                ivemodified((typecorecrum *)new);
                /**/ setwisp((typecorecrum *)ptr); /**/
                                                   /*asserttreeisok(ptr);*/
            }
        }
        return;
    }
    else {
        for (i = 0; i < knives->nblades; ++i) {
            cutsons(ptr, offset, knives);

            if (!isfullcrum((typecorecrum *)ptr)) {
                /**/ setwispupwards(ptr, 0); /**/
                if (crumiscutbyithknife(ptr, offset, knives, i)) {
                    hint = NULL;
                    for (son = (typecuc *)findleftson(ptr); son; son = nextson) {
                        nextson = (typecuc *)findrightbro((typecorecrum *)son);
                        prologuend((typecorecrum *)ptr, offset, &grasp, (typedsp *)NULL);

                        makeithcutonson((typecorecrum *)ptr, offset, (typecorecrum *)son, &grasp,
                                        knives, i, &hint);
                        if (!crumiscutbyithknife(ptr, offset, knives, i)) {
                            if (ptr->numberofsons == 0) {
                                return;
                            }
                            break;
                        }
                    }
                }
                /**/ setwispupwards(ptr, 0); /**/
            }
            /*asserttreeisok(ptr);*/
        }
    }
    if (!isfullcrum((typecorecrum *)ptr)) {
        if (toomanysons(ptr)) {
            while (toomanysons(ptr)) {
#if DEBUG_ENF
                fprintf(stderr, "setwispupwards 4\n");
#endif
                /**/ setwispupwards(ptr, 0); /**/
#if DEBUG_ENF
                fprintf(stderr, "toomanysons peel\n");
#endif
                peeloffcorrectson((typecorecrum *)ptr, knives);
            }
#if DEBUG_ENF
            fprintf(stderr, "calling makecutsbackuptohere\n");
#endif
            makecutsbackuptohere(ptr, offset, knives);
        }
    }
    else if (toomanysons(ptr)) {
#if DEBUG_ENF
        fprintf(stderr, "________________toomanysons in fullcrum\n");
#endif
    }
    /**/ setwispupwards(ptr, 1); /**/
}

void cutsons(typecuc *ptr, typewid *offset, typeknives *knives) {
    typewid grasp;
    typecorecrum *son, *nextson;

    while (sonsarecut(ptr, offset, knives)) {
        /**/ setwispupwards(ptr, 1); /**/
        for (son = findleftson(ptr); son; son = nextson) {
            nextson = findrightbro(son);
            prologuend((typecorecrum *)ptr, offset, &grasp, (typedsp *)NULL);
            for (; crumiscut((typecuc *)son, &grasp, knives);
                 prologuend((typecorecrum *)ptr, offset, &grasp, (typedsp *)NULL)) {
                makecutsbackuptohere((typecuc *)son, &grasp, knives);
            }
        }
    }
}

void makeithcutonson(typecorecrum *ptr, typewid *offset, typecorecrum *son, typewid *grasp,
                     typeknives *knives, INT i, typecuc **hint) {
    INT temp;
    if (!crumiscutbyithknife((typecuc *)ptr, offset, knives, i)) {
#if DEBUG_ENF
        fprintf(stderr, "foo return in makeithcutonson\n");
#endif
        return;
    }
    if ((temp = whereoncrum(son, grasp, &knives->blades[i], knives->dimension)) < THRUME) {
        peelsoncorrectly(ptr, offset, son, grasp, knives, i, hint);
        /**/ setwispupwards((typecuc *)ptr, 1); /**/
        if (!crumiscutbyithknife((typecuc *)ptr, offset, knives, i)) {
            /**/ setwispupwards((typecuc *)ptr, 1); /**/
            if (((typecuc *)ptr)->numberofsons == 0) {
#if DEBUG_ENF
                displaycutspm(knives);
                dumpwid(offset, ptr->cenftype);
                fprintf(stderr, "sons went away\n");
                /*dump(ptr);*/ /*dumpwholetree(ptr);*/
                check((typecuc *)ptr);
#endif
                return;
            }
            return;
        }
        (void)findleftson((typecuc *)ptr); /* make sure its in core*/
        if (((typecuc *)ptr)->numberofsons == 0) {
#if DEBUG_ENF
            displaycutspm(knives);
            dumpwid(offset, ptr->cenftype);
            fprintf(stderr, "____sons went away\n");
            dump(ptr);
            check((typecuc *)ptr);
#endif
            gerror("sons went away");
        }
    }
    else if (temp == THRUME) {
        gerror("makecutsbackuptohere crum not cut");
    }
}

/* Put son in the leftest uncle with room that is left of the cut, or in a
   new uncle.  *hint (NULL at first) is the uncle that took the previous son
   of ptr: it is tried first, since it usually has room for the next one.
   With the fan-out by bytes (TODO 36a) the test for room costs the uncle's
   sons, and looking through every uncle for each son moved made cutting
   cubic in the fan-out (the medium edit benchmark took three times as long);
   only the side of the cut is cheap. */
void peelsoncorrectly(typecorecrum *ptr, typewid *offset, typecorecrum *son, typewid *grasp,
                      typeknives *knives, INT i, typecuc **hint) {
    typecuc *uncle;

    if (*hint && *hint != (typecuc *)ptr &&
        crumleftofithcut((typecorecrum *)*hint, offset, knives, i) &&
        roomforson(*hint, son, SONSPAYLOAD)) {
        newpeelcrumoffnd(son, (typecorecrum *)*hint);
        return;
    }
    uncle = (typecuc *)findleftmostbro(ptr);
    for (; uncle; uncle = (typecuc *)findrightbro((typecorecrum *)uncle)) {
        if (uncle == (typecuc *)ptr || uncle == *hint) {
            continue;
        }
        if (crumleftofithcut((typecorecrum *)uncle, offset, knives, i) &&
            roomforson(uncle, son, SONSPAYLOAD)) {
            newpeelcrumoffnd((typecorecrum *)son, (typecorecrum *)uncle);
            *hint = uncle;
            return;
        }
    }
    uncle = (typecuc *)createcrum((INT)ptr->height, (INT)ptr->cenftype);
    adopt((typecorecrum *)uncle, RIGHTBRO, findrightmostbro(ptr));
    movewisp(&ptr->cdsp, &uncle->cdsp);
    newpeelcrumoffnd((typecorecrum *)son, (typecorecrum *)uncle);
    *hint = uncle;
}

bool crumleftofithcut(typecorecrum *ptr, typewid *offset, typeknives *knives, INT i) {
    if (whereoncrum(ptr, offset, &knives->blades[i], knives->dimension) > THRUME) {
        return (FALSE);
    }
    else {
        return (TRUE);
    }
}

int peeloffcorrectson(typecorecrum *ptr, typeknives *knives) {
    typecorecrum *bro, *uncle;

    if (toomanysons((typecuc *)ptr)) {
        /* Fixed: 'bro' was never advanced -- the loop stepped 'ptr' instead, so
         * if the first brother had no room the test kept examining the same bro
         * while ptr walked off the end and findrightbro(NULL) dereferenced NULL;
         * and ptr no longer referred to the crum with too many sons, so the
         * uncle/peel below acted on the wrong crum.
         * The original note also doubted whether peeling ptr's LEFTMOST son
         * onto a RIGHT brother keeps the enfilade ordered.  It does: the
         * sons of a 2D crum are in no particular order (getorderedsons()
         * sorts them where it matters), and newpeelcrumoffnd() makes room
         * in the new father before adopting the son and recomputes its
         * displacement relative to it. */
        for (bro = findrightbro(ptr); bro; bro = findrightbro(bro)) {
            if (roomforson((typecuc *)bro, findleftson((typecuc *)ptr), SONSPAYLOAD)) {
                newpeelcrumoffnd(findleftson((typecuc *)ptr), bro);
                return (TRUE);
            }
        }
        uncle = createcrum((INT)ptr->height, (INT)ptr->cenftype);
        adopt(uncle, RIGHTBRO, ptr);
        movewisp(&ptr->cdsp, &uncle->cdsp);
        newpeelcrumoffnd(findleftson((typecuc *)ptr), uncle);
    }
    return (TRUE);
}

void newpeelcrumoffnd(typecorecrum *ptr, typecorecrum *newuncle) {
    typedsp temp;
    typecuc *father;
    typedsp grasp;
    typewid origin;
    typedsp offset;

    /* Its callers chose newuncle for having room for ptr.  (The test that
       was here costs newuncle's sons since the fan-out by bytes, TODO
       36a.) */
    if (isfullcrum(ptr)) {
        gerror("peeloffcurmnd called with fullcrum");
    }
    ivemodified(ptr); /* to set father->modified*/
    father = findfather(ptr);
    clear(&offset, sizeof(offset));
    dspadd(&father->cdsp, &ptr->cdsp, &origin, (INT)father->cenftype);
    /* 1 ptr->cdsp */
    /*
     fprintf(stderr,"in newpeelcrumoffnd 1 \n");
     dumpwid(&father->cdsp);
     dumpwid(&ptr->cdsp);
     dumpwid(&origin);
     */
#if CHECK_ENF
    (void)tumblercheckptr((tumbler *)&origin, (INT *)ptr);
#endif

    makeroomonleftnd((typecuc *)newuncle, &offset, &origin, &grasp);
    disown(ptr);
    adopt(ptr, LEFTMOSTSON, newuncle);
    /* 2 &temp <- father->cdsp - newuncle->cdsp check this father temp stuff4/6/85 */
    dspadd(&father->cdsp, &ptr->cdsp, &temp, (INT)ptr->cenftype);
    /*
     dumpwid(&newuncle->cdsp);
     fprintf(stderr,"in newpeelcrumoffnd 2 \n");
     dumpwid(&temp);
     */
#if CHECK_ENF
    (void)tumblercheckptr((tumbler *)&temp, (INT *)ptr);
#endif

    dspsub(&temp, &newuncle->cdsp, &ptr->cdsp, (INT)ptr->cenftype);
    /* 3 ptr->cdsp  <- temp + ptr->cdsp */
    /*
     fprintf(stderr,"in newpeelcrumoffnd 3 \n");
     dumpwid(&ptr->cdsp);
     dump(ptr);
     */
#if CHECK_ENF
    (void)tumblercheckptr((tumbler *)&ptr->cdsp, (INT *)ptr);
#endif

    ivemodified(ptr);
    ivemodified(newuncle);
    /*setwispsofsons(newuncle);// to fix makeroomonleftnd//*/
    setwispupwards((typecuc *)ptr, 0);
    setwispupwards((typecuc *)newuncle, 0);
    setwispupwards(father, 1);
    /* Fixed (TODO 36a): with the fan-out by bytes, newuncle can end up too
       big although it had room for ptr: making room on its left
       (makeroomonleftnd()) moves its other sons' displacements, and ptr's
       is re-expressed for it, which can lengthen their tumblers.  That was
       a gerror() here; such a crum is now split before it is written
       (fitsubtree(), split.c), like any crum whose sons grew. */
    /*fprintf(stderr,"calling fixincoresubtreewids\n");*/
}

bool crumiscut(typecuc *ptr, typewid *offset, typeknives *knives) {
    INT i;

    for (i = 0; i < knives->nblades; ++i) {
        if (whereoncrum((typecorecrum *)ptr, offset, &knives->blades[i], knives->dimension) ==
            THRUME) {
            return (TRUE);
        }
    }
    return (FALSE);
}

bool crumiscutbyithknife(typecuc *ptr, typewid *offset, typeknives *knives, INT i) {
    if (whereoncrum((typecorecrum *)ptr, offset, &knives->blades[i], knives->dimension) == THRUME) {
        return (TRUE);
    }
    return (FALSE);
}

bool sonsarecut(typecuc *ptr, typewid *offset, typeknives *knives) {
    typecuc *son;
    typewid grasp;

    prologuend((typecorecrum *)ptr, offset, &grasp, (typedsp *)NULL);
    for (son = (typecuc *)findleftson(ptr); son;
         son = (typecuc *)findrightbro((typecorecrum *)son)) {
        if (crumiscut(son, &grasp, knives))
            return (TRUE);
    }
    return (FALSE);
}

void slicecbcpm(typecorecrum *ptr, typewid *offset, typecorecrum *new, tumbler *cut, INT index) {
    typedsp grasp /*, reach*/;
    tumbler localcut;
    typewid newwid;
    INT enftype, i;
    /*fprintf(stderr,"entering slicecbcpm \n");*/
    enftype = ptr->cenftype;

    prologuend(ptr, offset, &grasp, /*&reach*/ (typedsp *)NULL);
    if (whereoncrum(ptr, offset, cut, index) != THRUME)
        gerror("Why are you trying to slice me?\n");
    if (!lockis1story(ptr->cwid.dsas, (unsigned)widsize(enftype)))
        gerror("Not one story in POOM wid\n");

    tumblersub(cut, &grasp.dsas[index], &localcut);

    if (localcut.exp != ptr->cwid.dsas[index].exp) {
#if DEBUG_ENF
        dump(ptr);
        dump(new);
        dumptumbler(cut);
        dumptumbler(&localcut);
        dumpwholetree(ptr);
#endif
        gerror("Oh well, I thought I understood this1\n");
    }
    if (!is1story(&localcut)) {
#if DEBUG_ENF
        fprintf(stderr, "\nin slicecbcpm  ptr \n");
        dump(ptr);
        fprintf(stderr, "\nin slicecbcpm new  \n");
        dump(new);
        fprintf(stderr, "\nin slicecbcpm  offset \n");
        dumpwid(offset, ptr->cenftype);
        fprintf(stderr, "\nin slicecbcpm  grasp \n");
        dumpwid(&grasp, ptr->cenftype);
        fprintf(stderr, "\nin slicecbcpm  cut \n");
        dumptumbler(cut);
        fprintf(stderr, "\nin slicecbcpm  localcut \n");
        dumptumbler(&localcut);
        fprintf(stderr, "\nin slicecbcpm wholedamn tree  \n");
        dumpwholetree(ptr);
#endif
        gerror("Oh well, I thought I understood this2\n");
    }
    if (tumblerlength(cut) != tumblerlength(&ptr->cwid.dsas[index]))
        gerror("level mismatch\n");

    movewisp(&ptr->cwid, &newwid);
    /* Fixed (by restriction): this sets the count of the width in every
     * dimension (keeping each one's exponent) to the cut offset measured in
     * dimension 'index', which is right only when the widths in all
     * dimensions are the same count -- a POOM bottom crum, whose I and V
     * widths are its length -- and would corrupt a spanfilade crum's
     * ORGLRANGE width.  Cuts are now made only in POOMs (makecutsnd()). */
    for (i = 0; i < widsize(enftype); i++) {
        newwid.dsas[i].mantissa[0] = localcut.mantissa[0];
        tumblerjustify(&newwid.dsas[i]);
    }
    locksubtract((tumbler *)&ptr->cwid, (tumbler *)&newwid, (tumbler *)&new->cwid,
                 (unsigned)widsize(enftype));
    movewisp(&newwid, &ptr->cwid);
    dspadd(&ptr->cdsp, &ptr->cwid, &new->cdsp, enftype);
    move2dinfo(&((type2dcbc *)ptr)->c2dinfo, &((type2dcbc *)new)->c2dinfo);
    adopt(new, RIGHTBRO, ptr);
    /*fprintf(stderr,"leaving slicecpcpm \n");*/
}

/*  // old code 3/5/85  //
 slicecbcpm (ptr, offset, new, cut, index)
 typecorecrum  *ptr;
 typecorecrum  *new;
 typewid *offset;
 tumbler *cut;
 INT index;
 {
 typedsp grasp//, reach//;
 tumbler localcut;
 typewid newwid;
 INT enftype, i;
 #if DEBUG_ENF
 fprintf(stderr,"entering slicecpcpm \n");
 #endif
 enftype = ptr->cenftype;

 prologuend (ptr, offset, &grasp, //&reach// NULL);
 if (whereoncrum (ptr, offset, cut, index) != THRUME)
 gerror ("Why are you trying to slice me?\n");
 if (!lockis1story (ptr->cwid.dsas, widsize(enftype)))
 gerror ("Not one story in POOM wid\n");

 tumblersub (cut, &grasp.dsas[index], &localcut);

 if (localcut.exp != ptr->cwid.dsas[index].exp ) {
 #if DEBUG_ENF
 dump(ptr);
 dump(new);
 dumptumbler(cut);
 dumptumbler(&localcut);
 dumpwholetree(ptr);
 #endif
 gerror ("Oh well, I thought I understood this1\n");
 }
 if (!is1story (&localcut)) {
 #if DEBUG_ENF
 dump(ptr);
 dump(new);
 dumptumbler(cut);
 dumptumbler(&localcut);
 dumpwholetree(ptr);
 #endif
 gerror ("Oh well, I thought I understood this2\n");
 }
 if (tumblerlength (cut) != tumblerlength (&ptr->cwid.dsas[index]))
 gerror ("level mismatch\n");

 movewisp (&ptr->cwid, &newwid);
 for (i = 0; i < widsize(enftype); i++) {// I really don't understand this loop //
 newwid.dsas[i].mantissa[0] = localcut.mantissa[0];
 tumblerjustify (&newwid.dsas[i]);
 }
 //locksubtract (&ptr->cwid, &newwid, &new->cwid, widsize (enftype));//
 locksubtract (&ptr->cwid, &newwid, &new->cwid, widsize (enftype));
 movewisp (&newwid, &ptr->cwid);
 dspadd (&ptr->cdsp, &ptr->cwid, &new->cdsp, enftype);
 move2dinfo (&ptr->c2dinfo, &new->c2dinfo);
 adopt(new,RIGHTBRO,ptr);
 }
 */
