/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
#include "crum.h"
#include "engine.h"
#include "stats.h"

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
            recombinepm(father);
            break;
    }
}

/* GRANfilade recombine */

void recombineseq(typecuc *father) {
    typecorecrum *sptr;
    typecuc *ptr;
    if (father->height < 3 || !crumchanged(father)) {
        return;
    }
    /* Fixed: the first loop recursed on 'ptr', which was uninitialized there
       (it meant sptr), and the second loop's condition tested ptr->rightbro
       before ptr was assigned. */
    for (sptr = getleftson(father); sptr; sptr = sptr->rightbro) {
        recombineseq((typecuc *)sptr);
    }
    for (sptr = getleftson(father); sptr && sptr->rightbro; sptr = sptr->rightbro) {
        ptr = (typecuc *)sptr;

        if (ptr->reserved)
            continue;
        /* By bytes (TODO 36a): merge when the two together fit within the
           fill target; otherwise a crum under half full takes over its
           brother's leftmost sons up to the target.  (By count, a crum
           with any room took sons until it was full, which undid the
           split that had just made room.) */
        /* Two brothers this request has not changed are as they were when
           they were last looked at; their sizes cost their sons (TODO
           36a). */
        if (!crumchanged(ptr) && !crumchanged(ptr->rightbro))
            continue;
        if (ptr->leftson && ((typecuc *)ptr->rightbro)->leftson) {
            INT mine = sonsbytes(ptr), bros = sonsbytes((typecuc *)ptr->rightbro);

            if (mergefits(mine + bros,
                          ptr->numberofsons + ((typecuc *)ptr->rightbro)->numberofsons)) {
                eatbrossubtreeseq(ptr);
                break;
            }
            if (mine < SONSPAYLOAD / 2 &&
                roomforson(ptr, ((typecuc *)ptr->rightbro)->leftson, MERGEPAYLOAD)) {
                takeovernephewsseq((typecorecrum *)ptr);
                break;
            }
        }
    }
    if (father->isapex)
        levelpull();
}

void takeovernephewsseq(typecorecrum *me) {
    typecuc *ptr;
    typecorecrum *next;

    for (ptr = (typecuc *)getleftson((typecuc *)(routinegetrightbro(me)));
         ptr && roomforson((typecuc *)me, (typecorecrum *)ptr, MERGEPAYLOAD);
         ptr = (typecuc *)next) {
        next = (typecorecrum *)routinegetrightbro((typecorecrum *)ptr);
        if (ptr->reserved)
            continue;
        disown((typecorecrum *)ptr);
        adopt((typecorecrum *)ptr, RIGHTMOSTSON, me);
        ivemodified((typecorecrum *)ptr);
        ++xustats.work[W_NEPHEW];
    }
    setwispupwards((typecuc *)(getrightbro(me)), 0);
    setwispupwards((typecuc *)me, 1);
}

void eatbrossubtreeseq(typecuc *me) {
    typecuc *bro;

    ++xustats.work[W_MERGE];
    bro = (typecuc *)getrightbro(me);
    getleftson(bro)->leftbroorfather = getrightmostbro(getleftson(me));
    getrightmostbro(getleftson(me))->rightbro = bro->leftson;
    bro->leftson->isleftmost = FALSE;

    me->numberofsons += bro->numberofsons;
    nodemerge(me, bro);
    releaseorphans((typecorecrum *)bro, FALSE); /* bro's loaf is an orphan */
    disown((typecorecrum *)bro);
    freecrum((typecorecrum *)bro);
    setwispupwards(me, 1);
}

/* 2d recombine: the spanfilade (POOMs: recombinepm()) */

void recombinend(typecuc *father) {

    typecorecrum *ptr;
    /* Fixed: sons[MAXUCINLOAF] had no room for the NULL terminator, nor for a
     * crum that is transiently over-full.  With the fan-out by bytes (TODO
     * 36a) there is no fixed bound: getorderedsons() allocates the array. */
    typecorecrum **sons;
    INT *bytes;
    INT i, j, n;

    if (father->height < 2 || !crumchanged(father))
        return;
    for (ptr = getleftson(father); ptr; ptr = (typecorecrum *)getrightbro(ptr)) {
        recombinend((typecuc *)ptr);
    }

    sons = getorderedsons(father, &n);
    /* The sons' sizes, computed when first needed (-2: not yet; -1: sons
       not in memory, which are not merged) and kept up to date as brothers
       merge, so that the pairs cost O(n^2) comparisons rather than O(n^3)
       packed sizes.  A pair of brothers this request has not changed
       (crumchanged()) is skipped: they are as they were when they were
       last looked at (TODO 36a). */
    /* Fixed: the test was "unmodified", which stood for "not changed by
       this request" while every changing request ended with a checkpoint.
       With the request log (TODO 4) crums stay modified until the next
       checkpoint, so every request recursed into and sized all the nodes
       changed since then, and the work per edit grew through the interval
       (recombinepm(): 139 us an insert became 556 us), and which pairs were
       merged depended on when the last checkpoint was.  Crums record the
       request that last changed them (changedin, ivemodified()). */
    if (!(bytes = malloc((size_t)(n > 0 ? n : 1) * sizeof(*bytes))))
        gerror("recombinend: out of memory\n");
    for (i = 0; i < n; i++)
        bytes[i] = -2;
    for (i = 0; i < n - 1; i++) {
        for (j = i + 1; sons[i] && j < n; j++) {
            if (!sons[j] || (!crumchanged(sons[i]) && !crumchanged(sons[j])))
                continue;
            if (bytes[i] == -2)
                bytes[i] = ((typecuc *)sons[i])->leftson ? sonsbytes((typecuc *)sons[i]) : -1;
            if (bytes[j] == -2)
                bytes[j] = ((typecuc *)sons[j])->leftson ? sonsbytes((typecuc *)sons[j]) : -1;
            if (ishouldbother((typecuc *)sons[i], (typecuc *)sons[j], bytes[i], bytes[j])) {
                takeovernephewsnd((typecuc **)&sons[i], (typecuc **)&sons[j]);
                if (sons[i])
                    bytes[i] = sonsbytes((typecuc *)sons[i]);
                if (sons[j])
                    bytes[j] = sonsbytes((typecuc *)sons[j]);
            }
        }
    }
    free(bytes);
    free(sons);
    if (father->isapex)
        levelpull();
}
/* POOM recombine: sort by V. */
static int comparevdsps(const void *a, const void *b) {
    return (int)tumblercmp(&(*(typecorecrum *const *)a)->cdsp.dsas[V],
                           &(*(typecorecrum *const *)b)->cdsp.dsas[V]);
}

/* A POOM's recombine (TODO 39): the sons are sorted by V, and each is
   merged with its neighbour in V when their sons fit together within the
   fill target (ishouldbother()).  A POOM's bottom crums never overlap in V
   (a document maps each V-address once), and splitting (splitcrumnd(), by
   V) and cutting (cutdownpm(), edit.c) divide sons by V, so merging only
   neighbours keeps the crums of each level apart in V: a cut passes
   through one crum per level.  recombinend()'s diagonal order (V + I),
   with any pair merged, made merged POOM crums span wide, overlapping V
   ranges -- in a document edited at random places, I grows with time
   while V does not -- so that each insert's cut split several crums per
   level and recombine merged them again: 3 leaves cut per insert in the
   long benchmark at 1 KB, 12 at 4 KB.  The price: a POOM's crums are
   grouped by V only, so a lookup by I may visit more of them.  As in
   recombinend(), a pair of brothers this request has not changed is
   skipped. */
/* Fixed: as in recombinend(), the test was "unmodified", and crums stay
   modified from one checkpoint to the next (the request log, TODO 4), so
   each insert re-examined every POOM node changed since the last
   checkpoint: in the long benchmark (8,000 inserts into one document, no
   syncs) an insert took 139 us with a checkpoint per request and 556 us
   with one every 1,000 requests.  It asks crumchanged() now. */
void recombinepm(typecuc *father) {
    typecorecrum **sons, *ptr;
    INT *bytes;
    INT i, j, n;

    if (father->height < 2 || !crumchanged(father))
        return;
    for (ptr = getleftson(father); ptr; ptr = (typecorecrum *)getrightbro(ptr)) {
        recombinepm((typecuc *)ptr);
    }
    n = father->numberofsons;
    sons = malloc((size_t)(n > 0 ? n : 1) * sizeof(*sons));
    bytes = malloc((size_t)(n > 0 ? n : 1) * sizeof(*bytes));
    if (!sons || !bytes)
        gerror("recombinepm: out of memory\n");
    for (ptr = getleftson(father), i = 0; ptr; ptr = (typecorecrum *)getrightbro(ptr)) {
        if (i >= n)
            gerror("recombinepm: too many sons\n");
        sons[i] = ptr;
        bytes[i++] = -2; /* as in recombinend() */
    }
    n = i;
    qsort(sons, (size_t)n, sizeof(*sons), comparevdsps);
    /* sons[i] is the crum before sons[j] in V that is still there */
    for (i = 0, j = 1; j < n; j++) {
        if (!crumchanged(sons[i]) && !crumchanged(sons[j])) {
            i = j;
            continue;
        }
        if (bytes[i] == -2)
            bytes[i] = ((typecuc *)sons[i])->leftson ? sonsbytes((typecuc *)sons[i]) : -1;
        if (bytes[j] == -2)
            bytes[j] = ((typecuc *)sons[j])->leftson ? sonsbytes((typecuc *)sons[j]) : -1;
        if (ishouldbother((typecuc *)sons[i], (typecuc *)sons[j], bytes[i], bytes[j])) {
            takeovernephewsnd((typecuc **)&sons[i], (typecuc **)&sons[j]);
            bytes[i] = sonsbytes((typecuc *)sons[i]);
            if (!sons[j]) /* eaten: sons[i] may take the next one too */
                continue;
            bytes[j] = sonsbytes((typecuc *)sons[j]);
        }
        i = j;
    }
    free(bytes);
    free(sons);
    if (father->isapex)
        levelpull();
}

bool randomness(void) {
    return (TRUE);
}

/* Should dest and src, brothers whose sons take destbytes and srcbytes (-1:
   not in memory), be merged?  When their sons fit together within the fill
   target (MERGEPAYLOAD; TODO 36a: by bytes, where the sum of the son counts
   was compared with MAXUCINLOAF or MAX2DBCINLOAF, i.e. up to a full loaf). */
bool ishouldbother(typecuc *dest, typecuc *src, INT destbytes, INT srcbytes) {
    ++noishouldbother;
    if (src->numberofsons == 0) {
        if (src->sonorigin.diskblocknumber == DISKPTRNULL) {
#if CHECK_ENF
            check(src);
#endif
        }
        else {
            return (FALSE);
        }
    }
    if (dest->reserved || src->reserved)
        return (FALSE);
    /* takeovernephewsnd() merges only brothers whose sons are in memory */
    if (destbytes < 0 || srcbytes < 0)
        return (FALSE);
    return (mergefits(destbytes + srcbytes, dest->numberofsons + src->numberofsons) &&
            randomness());
}

int takeovernephewsnd(typecuc **meptr, typecuc **broptr) {
    /* Fixed: same overrun as in recombinend. */
    typecorecrum **sons, *ptr;
    typecuc *me, *bro;
    INT i, n;
    bool ret;

    me = *meptr;
    bro = *broptr;
    if (!me->leftson || !bro->leftson) {
        return (FALSE);
    }
    ret = FALSE;
    if (mergefits(sonsbytes(me) + sonsbytes(bro), me->numberofsons + bro->numberofsons)) {
        eatbrossubtreend(me, bro);
        *broptr = NULL;
        return (TRUE);
    }
    else {
        sons = getorderedsons(bro, &n);
        for (i = 0; i < n && roomforson(me, sons[i], MERGEPAYLOAD); i++) {
            ptr = sons[i];
            takenephewnd(me, (typecuc *)ptr);
            ret = TRUE;
        }
        free(sons);
    }
    /* Fixed: takenephewnd() itself freed bro (disown + freecrum) once its last son
     * was taken, after which this read bro->numberofsons and then disowned and freed
     * bro a second time.  takenephewnd() now leaves an emptied bro to this code. */
    if (bro->numberofsons)
        setwispupwards(bro, 0);
    else {
        releaseorphans((typecorecrum *)bro, FALSE); /* bro's loaf is an orphan */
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

    ++noeatbrosnd;
    ++xustats.work[W_MERGE];
    reserve((typecorecrum *)bro);
    clear(&offset, sizeof(offset));
    /*fprintf(stderr,"in eatbrossubtreend calling makeroom onleftnd \n");*/
    makeroomonleftnd(me, &offset, &bro->cdsp, &grasp);
    fixdspsofbroschildren(me, bro);
    getleftson(bro)->leftbroorfather = getrightmostbro(getleftson(me));
    getrightmostbro(getleftson(me))->rightbro = getleftson(bro);
    bro->leftson->isleftmost = FALSE;

    me->numberofsons += bro->numberofsons;
    nodemerge(me, bro);
    /* Fixed (TODO 69): setwisp() was called here on every son of me, each
       of which walked its own sons -- quadratic in the fan-out, and the
       sons not in memory were read in for it.  It never changed anything:
       moving bro's sons to me re-expresses their displacements in me
       (fixdspsofbroschildren()), but a son's own wisp is relative to its
       sons, which do not move.  In the long benchmark it was 16, 45 and
       64% of the CPU at 1, 2 and 4 KB blocks (at 8 KB the POOM has two
       levels and the sons merged are bottom crums).  CHECK_ENF's
       asserttreeisok() checks that every crum fits its sons. */
    oldfather = (typecuc *)findfather((typecorecrum *)bro);
    unreserve(bro);
    releaseorphans((typecorecrum *)bro, FALSE); /* bro's loaf is an orphan */
    disown((typecorecrum *)bro);
    freecrum((typecorecrum *)bro);
    setwispupwards(me, 0);
    setwispupwards(oldfather, 1);
    ivemodified((typecorecrum *)me);
}

void takenephewnd(typecuc *me, typecuc *nephew) {
    typecuc *bro;
    typedsp grasp, offset;

    ++notakenephewnd;
    ++xustats.work[W_NEPHEW];
    bro = (typecuc *)getfather((typecorecrum *)nephew);
    disown((typecorecrum *)nephew);
    dspadd(&bro->cdsp, &nephew->cdsp, &nephew->cdsp, bro->cenftype);
    /* Fixed: 'offset' was never initialized; it is now cleared, as in
     * eatbrossubtreend, instead of passing stack garbage to makeroomonleftnd. */
    clear(&offset, sizeof(offset));
    /* Fixed: the nephew was adopted into me before makeroomonleftnd(), so
     * when me grew leftward to take it in, the nephew's dsp was shifted along
     * with me's other sons and the dspsub below left it off by the growth.
     * Room is now made first, as eatbrossubtreend() does.  (Not reached at
     * present: ishouldbother() lets recombinend() combine two crums only
     * when their sons fit in one, and then takeovernephewsnd() eats the
     * whole brother.) */
    makeroomonleftnd(me, &offset, &nephew->cdsp, &grasp);
    adopt((typecorecrum *)nephew, RIGHTMOSTSON, (typecorecrum *)me);
    dspsub(&nephew->cdsp, &me->cdsp, &nephew->cdsp, me->cenftype);
    if (bro->numberofsons) { /* an emptied bro is freed by the caller */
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
        /* Fixed (TODO 39): each nephew was marked modified, which rewrote
           its own sons at the next checkpoint; its displacement is
           recorded in me's loaf, and me is marked modified. */
    }
}

/* The sons of father, sorted diagonally (shellsort()), in a malloc()ed
   array of *np entries and a NULL; the caller frees it. */
typecorecrum **getorderedsons(typecuc *father, INT *np) {
    typecorecrum *ptr, **sons;
    INT i, n;

    (void)getleftson(father); /* numberofsons is right once the sons are in memory */
    n = father->numberofsons;
    if (!(sons = malloc((size_t)(n + 1) * sizeof(*sons))))
        gerror("getorderedsons: out of memory\n");
    for (ptr = getleftson(father), i = 0; ptr; ptr = (typecorecrum *)getrightbro(ptr)) {
        if (i >= n)
            gerror("getorderedsons: too many sons\n");
        sons[i++] = ptr;
    }
    sons[i] = NULL;
    shellsort(sons, i);
    *np = i;
    return (sons);
}

void shellsort(typecorecrum *v[], INT n) {
    typecorecrum *temp;
    INT gap, i, j;
    tumbler *tarray, **tarrayp, *temptp;

    /* Fixed (TODO 36a): fixed arrays of 100, and n > 100 was a gerror();
       with the fan-out by bytes a crum can have more sons. */
    tarray = malloc((size_t)(n > 0 ? n : 1) * sizeof(*tarray));
    tarrayp = malloc((size_t)(n > 0 ? n : 1) * sizeof(*tarrayp));
    if (!tarray || !tarrayp)
        gerror("shellsort: out of memory\n");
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
    free(tarray);
    free(tarrayp);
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
#if DEBUG_ENF
        fprintf(stderr, "fixing %p \n", ptr);
#endif
    }
}
