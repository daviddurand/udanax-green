/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* split.d - routines to split overfull loaves */

#include "crum.h"
#include "stats.h"

/*
 * Splitting is by bytes (TODO 36a; docs/algorithms.md 3.2): a crum has too
 * many sons when they no longer fit a loaf (toomanysons(), genf.c), and a
 * split moves about half of its sons' bytes to a new right brother.
 */

/* Should be called whenever a crum may have too many sons
 **  if it does, it is split, and its father is checked, etc...
 */
bool splitcrumupwards(typecuc *father) {
    bool splitsomething;

    splitsomething = FALSE;
    if (father->height <= 0)
        gerror("splitcrumupwards on bottom crum\n");
    for (; toomanysons(father); father = (typecuc *)findfather((typecorecrum *)father)) {
        if (isfullcrum((typecorecrum *)father)) {
            splitfullcrum(father);
#if DEBUG_ENF
            fprintf(stderr, "splitcrumupwards split something\n");
#endif
#if CHECK_ENF
            asserttreeisok((typecorecrum *)father);
#endif
            return (TRUE);
        }
        /* Fixed: for SPAN and POOM, splitcrum() peeled off only one son,
         * yet it was called once, so a crum more than one son over the
         * limit stayed overfull.  splitcrumtofit() splits until it and
         * the brothers split off it fit. */
        splitcrumtofit(father);
        splitsomething = TRUE;
    }
#if CHECK_ENF
    asserttreeisok((typecorecrum *)father);
#endif
    return (splitsomething);
}

/* The apex has too many sons: make the tree one level taller (levelpush():
   a new crum takes all the apex's sons) and split that crum.  This is the
   only way a tree grows in height. */
void splitfullcrum(typecuc *fullcrum) {
    while (toomanysons(fullcrum)) {
        levelpush(fullcrum);
        splitcrumtofit((typecuc *)findleftson(fullcrum));
    }
}

/* Split crum (not the apex) until it fits, and the brothers split off it
   too.  They are adopted as its right brothers, between it and its old
   right brother.  A crum with one son too big for a loaf cannot be split:
   only a very long tumbler (or a text crum near GRANTEXTLENGTH with a long
   width) makes one, and it is refused as a limit -- after the request has
   changed something, so the request aborts and the last checkpoint stays
   (TODO 17). */
void splitcrumtofit(typecuc *crum) {
    typecorecrum *stop = crum->rightbro;
    typecuc *c;

    for (c = crum; c && (typecorecrum *)c != stop; c = (typecuc *)c->rightbro) {
        while (toomanysons(c)) {
            if (c->numberofsons < 2)
                /* failure: any request */
                xu_fail(XU_ELIMIT,
                        "limit exceeded: a %s crum of %" XU_PRId
                        " bytes does not fit in a loaf of %d bytes "
                        "(a tumbler is too long)",
                        enftypestring(c->cenftype), sonsbytes(c), (int)SONSPAYLOAD);
            splitcrum(c);
        }
    }
}

/* splits an individual crum */
void splitcrum(typecuc *father) {
    ++xustats.work[W_SPLIT];
    switch (father->cenftype) {
        case GRAN:
            splitcrumseq(father);
            break;
        case POOM:
        case SPAN:
            splitcrumnd(father);
            break;
        default:
            gerror("splitcrum: bad enftype\n");
    }
    setwispupwards(father, 0);
}

/* Move the sons of father that come first in sons[] to new, until father
   keeps at most half of its sons' bytes (total) and at least one son.  A
   son's own loaf does not change, so it is not marked modified: father and
   new are. */
static void movesonstonew(typecuc *father, typecuc *new, typecorecrum **sons, INT n, INT total) {
    INT i, moved = 0;

    for (i = 0; i < n && father->numberofsons > 1 && total - moved > total / 2; ++i) {
        moved += packedsonsize(sons[i], FALSE);
        disown(sons[i]);
        adopt(sons[i], LEFTMOSTSON, (typecorecrum *)new);
    }
}

static typecorecrum **allocsons(INT n) {
    typecorecrum **sons;

    if (!(sons = malloc((size_t)(n > 0 ? n : 1) * sizeof(*sons))))
        gerror("splitcrum: out of memory\n");
    return (sons);
}

/* splits a crum for sequential enfilades: the rightmost sons, about half
   the bytes, move to a new right brother (Fixed, TODO 36a: half the sons,
   by count) */
void splitcrumseq(typecuc *father) {
    typecorecrum *new, *ptr, **sons;
    INT n;

    ivemodified((typecorecrum *)father);
    new = createcrum((INT)father->height, (INT)father->cenftype);
    reserve(new);
    adopt(new, RIGHTBRO, (typecorecrum *)father);
    unreserve(new);
    ivemodified(new);
    (void)findleftson(father); /* numberofsons is right once the sons are in memory */
    sons = allocsons(father->numberofsons);
    for (n = 0, ptr = findrightmostson(father); ptr; ptr = findleftbro(ptr)) {
        if (n >= father->numberofsons)
            gerror("splitcrumseq: numberofsons is wrong\n");
        sons[n++] = ptr; /* rightmost first: each is adopted as the new leftmost */
    }
    movesonstonew(father, (typecuc *)new, sons, n, sonsbytes(father));
    free(sons);
    setwispupwards(father, 0);
    setwispupwards((typecuc *)new, 0);
}

/* The order in which the sons of a 2D crum are split off: for a POOM by V
   displacement, for the spanfilade diagonally (cdsp[0] + cdsp[1]), the
   largest first, as splitcrumpm() and splitcrumsp() peeled them off. */
typedef struct {
    tumbler key;
    INT index; /* the son's place among its brothers: equal keys keep their order */
    typecorecrum *son;
} typesplitkey;

static int comparesplitkeys(const void *a, const void *b) {
    const typesplitkey *x = a, *y = b;
    INT c = tumblercmp((tumbler *)&y->key, (tumbler *)&x->key); /* the largest first */

    if (c != EQUAL)
        return (int)c;
    return x->index < y->index ? -1 : x->index > y->index;
}

/* splits a crum of a 2D enfilade (POOM, spanfilade): its sons with the
   largest keys, about half the bytes, move to a new right brother with
   father's displacement, so that their displacements stay valid; then both
   are fitted to their sons (setwispnd()).  (Fixed, TODO 36a: one son was
   peeled off per split (peelcrumoffnd()), which with a byte fan-out would
   leave father full and fill the grandfather with one-son crums; even with
   4 sons it made trees of 50 to 190 levels in the benchmarks.) */
void splitcrumnd(typecuc *father) {
    typecorecrum *new, *ptr, **sons;
    typesplitkey *keys;
    INT i, n;
    bool fatherwasreserved;

    (void)findleftson(father); /* numberofsons is right once the sons are in memory */
    n = father->numberofsons;
    if (!(keys = malloc((size_t)(n > 0 ? n : 1) * sizeof(*keys))))
        gerror("splitcrumnd: out of memory\n");
    for (i = 0, ptr = findleftson(father); ptr && i < n; ptr = findrightbro(ptr), ++i) {
        if (father->cenftype == POOM)
            movetumbler(&ptr->cdsp.dsas[V], &keys[i].key);
        else
            tumbleradd(&ptr->cdsp.dsas[0], &ptr->cdsp.dsas[1], &keys[i].key);
        keys[i].index = i;
        keys[i].son = ptr;
    }
    if (ptr || i != n)
        gerror("splitcrumnd: numberofsons is wrong\n");
    qsort(keys, (size_t)n, sizeof(*keys), comparesplitkeys);
    sons = allocsons(n);
    for (i = 0; i < n; ++i)
        sons[i] = keys[i].son;
    free(keys);

    fatherwasreserved = father->reserved;
    if (!fatherwasreserved)
        reserve((typecorecrum *)father);
    ivemodified((typecorecrum *)father);
    new = createcrum((INT)father->height, (INT)father->cenftype);
    reserve(new);
    adopt(new, RIGHTBRO, (typecorecrum *)father);
    movewisp(&father->cdsp, &new->cdsp);
    ivemodified(new);
    movesonstonew(father, (typecuc *)new, sons, n, sonsbytes(father));
    free(sons);
    unreserve(new);
    if (!fatherwasreserved)
        unreserve((typecorecrum *)father);
    setwispupwards(father, 0);
    setwispupwards((typecuc *)new, 0);
}

/*
 * Before a checkpoint writes a tree (corediskout.c): split every modified
 * crum whose sons no longer fit a loaf.  splitcrumupwards() splits where a
 * son is added, but a son also grows where its tumblers do -- a width that
 * gains a digit, a displacement moved by an edit, text appended to a text
 * crum (TODO 36a) -- so a crum can overflow without gaining a son.  Only
 * modified crums are written, and the sons of any other are as they were
 * on disk, so only modified crums with sons in memory are looked at; sons
 * first, since a split gives their father more sons.  Through a modified
 * orgl crum of the granfilade, its POOM too.
 */
void fitsubtree(typecuc *father) {
    typecorecrum *son;
    typecbc *orgl;

    if (!father->modified)
        return;
    if (father->height == 0) {
        orgl = (typecbc *)father;
        if (orgl->cenftype == GRAN && orgl->cinfo.infotype == GRANORGL &&
            orgl->cinfo.granstuff.orglstuff.orglincore && orgl->cinfo.granstuff.orglstuff.orglptr)
            fitsubtree(orgl->cinfo.granstuff.orglstuff.orglptr);
        return;
    }
    if (!father->leftson)
        return;
    /* A split adds brothers to the right of son, which this loop then
       visits too (their sons fit already). */
    for (son = father->leftson; son; son = son->rightbro)
        fitsubtree((typecuc *)son);
    (void)sonsbytesnow(father); /* not a kept size: this decides what is written */
    if (!toomanysons(father))
        return;
    if (isfullcrum((typecorecrum *)father))
        splitfullcrum(father);
    else
        splitcrumtofit(father);
}
