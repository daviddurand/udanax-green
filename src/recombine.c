/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
#include "crum.h"
#include "reap.h"

long noishouldbother = 0;
long notakenephewnd = 0;
long noeatbrosnd = 0;

void recombine(typecuc *father) {
    switch (father->cenftype) {
        case GRAN:
            recombineseq(father);
            break;
        case SPAN:
            recombinend(father);
            break;
        case POOM:
            recombinend(father);
            break;
    }
}

/* GRANfilade recombine */

void recombineseq(typecuc *father) {
    typecorecrum *sptr;
    typecuc *ptr;
    if (father->height < 3 || !father->modified) {
        return;
    }
    /* REVIEW(c17): this loop recurses on 'ptr', which is uninitialized here;
       it almost certainly meant (typecuc *)sptr.  The next loop's condition
       also reads ptr->rightbro before ptr is first assigned.  (Masked in
       practice because recombineseq returns early for height < 3.) */
    for (sptr = getleftson(father); sptr; sptr = macrogetrightbro(sptr)) {
        recombineseq((typecuc *)ptr);
    }
    for (sptr = getleftson(father); sptr && ptr->rightbro; sptr = macrogetrightbro(sptr)) {
        ptr = (typecuc *)sptr;

        if (ptr->age == RESERVED)
            continue;
        if (ptr->leftson && roomformoresons(ptr)) {
            if (((typecuc *)ptr->rightbro)->leftson) {
                if (ptr->numberofsons + ((typecuc *)ptr->rightbro)->numberofsons <= MAXUCINLOAF) {
                    eatbrossubtreeseq(ptr);
                    break;
                }
                else {
                    takeovernephewsseq((typecorecrum *)ptr);
                    break;
                }
            }
        }
    }
    if (father->isapex)
        levelpull(father);
}

void takeovernephewsseq(typecorecrum *me) {
    typecuc *ptr;
    typecorecrum *next;

    for (ptr = (typecuc *)getleftson((typecuc *)(routinegetrightbro(me)));
         ptr && roomformoresons((typecuc *)me); ptr = (typecuc *)next) {
        next = (typecorecrum *)routinegetrightbro((typecorecrum *)ptr);
        if (ptr->age == RESERVED)
            continue;
        disown((typecorecrum *)ptr);
        adopt((typecorecrum *)ptr, RIGHTMOSTSON, me);
        ivemodified((typecorecrum *)ptr);
    }
    setwispupwards((typecuc *)(getrightbro(me)), 0);
    setwispupwards((typecuc *)me, 1);
}

void eatbrossubtreeseq(typecuc *me) {
    typecuc *bro;

    bro = (typecuc *)getrightbro(me);
    getleftson(bro)->leftbroorfather = getrightmostbro(getleftson(me));
    getrightmostbro(getleftson(me))->rightbro = bro->leftson;
    bro->leftson->isleftmost = FALSE;

    me->numberofsons += bro->numberofsons;
    disown((typecorecrum *)bro);
    freecrum((typecorecrum *)bro);
    setwispupwards(me, 1);
}

/* 2d recombine */

void recombinend(typecuc *father) {

    typecorecrum *ptr;
    /* REVIEW(c17): getorderedsons stores every son PLUS a NULL terminator, so a father
     * with MAXUCINLOAF sons writes sons[MAXUCINLOAF] -- one past the end of this stack
     * array.  Crums can also transiently hold more than MAXUCINLOAF sons (see
     * toomanysons handling in ndcuts.c), overrunning further.  Needs MAXUCINLOAF + 1
     * (or more) slots, or a bound check in getorderedsons. */
    typecorecrum *sons[MAXUCINLOAF];
    INT i, j, n;

    if (father->height < 2 || !father->modified)
        return;
    for (ptr = getleftson(father); ptr; ptr = (typecorecrum *)getrightbro(ptr)) {
        recombinend((typecuc *)ptr);
    }

    getorderedsons(father, sons);
    n = father->numberofsons;
    for (i = 0; i < n - 1; i++) {
        for (j = i + 1; sons[i] && j < n; j++) {
            if (i != j && sons[j] && ishouldbother((typecuc *)sons[i], (typecuc *)sons[j])) {
                takeovernephewsnd((typecuc **)&sons[i], (typecuc **)&sons[j]);
                /*break;*/
                /*break;//zzz6/16/84 reg//*/
            }
        }
    }
    if (father->isapex)
        levelpull(father);
}
bool randomness(double probability) {
    static float i = 0;
    return (TRUE);
    /*
     i += probability;
     if(i>=1.){
     while (i>1){
     i -= 1.;
     }
     return(TRUE);
     }else{
     return FALSE;
     }
     */
}

bool ishouldbother(typecuc *dest, typecuc *src) {
    ++noishouldbother;
    if (src->numberofsons == 0) {
        if (src->sonorigin.diskblocknumber == DISKPTRNULL) {
            check(src);
        }
        else {
            return (FALSE);
        }
    }
    if (dest->age == RESERVED || src->age == RESERVED)
        return (FALSE);
    return (dest->numberofsons + src->numberofsons <=
                (dest->height > 1 ? MAXUCINLOAF : MAX2DBCINLOAF) &&
            randomness(.3));
}

int takeovernephewsnd(typecuc **meptr, typecuc **broptr) {
    /* REVIEW(c17): same overrun as in recombinend: getorderedsons writes
     * numberofsons + 1 entries, so a bro with MAXUCINLOAF sons overflows this array. */
    typecorecrum *sons[MAXUCINLOAF], *ptr;
    typecuc *me, *bro;
    INT i, n;
    bool ret;

    me = *meptr;
    bro = *broptr;
    if (!me->leftson || !bro->leftson) {
        return (FALSE);
    }
    ret = FALSE;
    if (me->numberofsons + bro->numberofsons <= MAXUCINLOAF) {
        eatbrossubtreend(me, bro);
        *broptr = NULL;
        return (TRUE);
    }
    else {
        getorderedsons(bro, sons);
        findleftson(bro); /* to make sure its in core zzzz*/
        n = bro->numberofsons;
        for (i = 0; i < n && roomformoresons(me); i++) {
            ptr = sons[i];
            takenephewnd(me, (typecuc *)ptr);
            /*fixincoresubtreewids(me);*/
            ret = TRUE;
        }
    }
    /* REVIEW(c17): possible use-after-free / double free: takenephewnd() itself frees
     * bro (disown + freecrum) once its last son is taken, after which this reads
     * bro->numberofsons and then disowns and frees bro a second time.  (Appears hard to
     * reach from recombinend, since ishouldbother normally routes to the eat path.) */
    if (bro->numberofsons)
        setwispupwards(bro, 0);
    else {
        disown((typecorecrum *)bro);
        freecrum((typecorecrum *)bro);
        *broptr = NULL;
    }
    setwispupwards(me, 1);
    return (ret);
}

void eatbrossubtreend(typecuc *me, typecuc *bro) {
    typedsp offset, grasp;
    typecuc *oldfather;
    typecorecrum *son;

    ++noeatbrosnd;
    reserve((typecorecrum *)bro);
    clear(&offset, sizeof(offset));
    /*fprintf(stderr,"in eatbrossubtreend calling makeroom onleftnd \n");*/
    makeroomonleftnd(me, &offset, &bro->cdsp, &grasp);
    fixdspsofbroschildren(me, bro);
    getleftson(bro)->leftbroorfather = getrightmostbro(getleftson(me));
    getrightmostbro(getleftson(me))->rightbro = getleftson(bro);
    bro->leftson->isleftmost = FALSE;

    me->numberofsons += bro->numberofsons;
    for (son = findleftson(me); son; son = findrightbro(son)) {
        setwisp(son);
    }
    oldfather = (typecuc *)findfather((typecorecrum *)bro);
    rejuvinate(bro);
    disown((typecorecrum *)bro);
    freecrum((typecorecrum *)bro);
    setwispupwards(me, 0);
    setwispupwards(oldfather, 1);
    ivemodified((typecorecrum *)me);
    /*fixincoresubtreewids(me);*/
}

void takenephewnd(typecuc *me, typecuc *nephew) {
    typecuc *bro;
    typedsp nephewsgrasp, grasp, offset;

    ++notakenephewnd;
    bro = (typecuc *)getfather((typecorecrum *)nephew);
    disown((typecorecrum *)nephew);
    dspadd(&bro->cdsp, &nephew->cdsp, &nephew->cdsp, bro->cenftype);
    adopt((typecorecrum *)nephew, RIGHTMOSTSON, (typecorecrum *)me);
    prologuend((typecorecrum *)nephew, &bro->cdsp, &nephewsgrasp, (typedsp *)NULL);
    /*fprintf(stderr,"in takenephewnd calling makeroomnd \n");*/
    /* REVIEW(c17): 'offset' is never initialized (eatbrossubtreend clears its copy), so
     * makeroomonleftnd computes me's grasp and new dsp from stack garbage.  Also the
     * nephew has already been adopted into me, so if makeroomonleftnd expands me
     * leftward it adds 'base' to the nephew's cdsp as well -- and that cdsp is the very
     * 'origin' being passed in -- so the dspsub below leaves the nephew off by 'base'.
     * eatbrossubtreend does makeroom before relinking; this order looks wrong. */
    makeroomonleftnd(me, &offset, &nephew->cdsp, &grasp);
    dspsub(&nephew->cdsp, &me->cdsp, &nephew->cdsp, me->cenftype);
    if (!bro->numberofsons) {
        disown((typecorecrum *)bro);
        freecrum((typecorecrum *)bro);
    }
    else {
        setwispupwards(bro, 0);
    }
    ivemodified((typecorecrum *)nephew);
    setwispupwards(me, 1);
}

void fixdspsofbroschildren(typecuc *me, typecuc *bro) {
    typecorecrum *nephew;

    for (nephew = getleftson(bro); nephew; nephew = (typecorecrum *)getrightbro(nephew)) {
        dspadd(&bro->cdsp, &nephew->cdsp, &nephew->cdsp, me->cenftype);
        dspsub(&nephew->cdsp, &me->cdsp, &nephew->cdsp, me->cenftype);
        ivemodified(nephew);
    }
}

void getorderedsons(typecuc *father, typecorecrum *sons[]) {
    typecorecrum *ptr;
    INT i;

    sons[0] = NULL;
    for (ptr = getleftson(father), i = 0; ptr; ptr = (typecorecrum *)getrightbro(ptr))
        sons[i++] = ptr;
    sons[i] = NULL;
    shellsort(sons, i);
}

void shellsort(typecorecrum *v[], INT n) {
    typecorecrum *temp;
    INT gap, i, j;

    tumbler tarray[100], *tarrayp[100], *temptp;
    if (n > 100) {
#ifndef DISTRIBUTION
        gerror("fatal error in shellsort in be under recombine - n > 100");
#else
        gerror("sort crash");
#endif
    }
    for (i = 0; i < n; i++) { /* build up a list of sumps of disp[0] and dsp[1]*/
        /* for compare crums diagonally hack */
        tumbleradd(&v[i]->cdsp.dsas[0], &v[i]->cdsp.dsas[1], &tarray[i]);
        tarrayp[i] = &tarray[i];
    }
    for (gap = n / 2; gap > 0; gap /= 2)
        for (i = gap; i < n; i++)
            for (j = i - gap; j >= 0 && tumblercmp(tarrayp[j], tarrayp[j + gap]) == GREATER;
                 j -= gap) {
                temp = v[j];
                temptp = tarrayp[j];
                v[j] = v[j + gap];
                tarrayp[j] = tarrayp[j + gap];
                v[j + gap] = temp;
                tarrayp[j + gap] = temptp;
            }
}

INT comparecrumsdiagonally(typecorecrum *a, typecorecrum *b) {
    tumbler amagnitude, bmagnitude;

    tumbleradd(&a->cdsp.dsas[0], &a->cdsp.dsas[1], &amagnitude);
    tumbleradd(&b->cdsp.dsas[0], &b->cdsp.dsas[1], &bmagnitude);
    return (tumblercmp(&amagnitude, &bmagnitude));
}
void fixincoresubtreewids(typecuc *ptr) {
    typecorecrum *son;
    if (ptr->height == 0)
        return;
    for (son = (typecorecrum *)getleftson(ptr); son; son = (typecorecrum *)getrightbro(son)) {
        fixincoresubtreewids((typecuc *)son);
    }
    if (setwisp((typecorecrum *)ptr)) {
#ifndef DISTRIBUTION
        fprintf(stderr, "fixing %p \n", ptr);
#endif
    }
}
