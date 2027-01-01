/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* edit.d -  crum rearrange and deletion routines */

#include <assert.h>
#include "xanadu.h"
#include "enf.h"
#include "stats.h"

/* Edit the subtree of father by descent (docs/algorithms.md 3.5; TODO
   67).  offset is the grasp of father's father, newoffset its grasp in
   the edited dimension once edited.  Every son of father is classified
   against the knives, the first knife first -- one a knife passes through
   is descended into, or, a bottom crum, sliced at the knife (both pieces
   are then classified in turn); any other lies wholly in a section between
   the knives and stays, is shifted (its displacement only, its subtree
   untouched) or is freed, as the section's action says -- and father is
   then refitted to its sons.  Only the crums a knife passes through are
   visited: a POOM's levels are disjoint in V, so a knife passes through
   at most one son of a node.  Nothing is split on the way down, so the
   only fragments are the sliced bottom crums; their fathers are split
   afterwards (editbydescentpm()), since a split now would give the crums
   being walked new brothers.  Only the apex can be left without sons
   (every crum below it on the path has a part outside the sections
   freed); it is not refitted then.

   A deletion (closesgap) moves what follows the span back by its width.
   A crum on the path that starts inside the span, or after it, starts
   after the deletion at the span's start, or that much earlier: its new
   grasp.  Its sons are re-expressed relative to that, so that no
   displacement becomes negative -- the sons that move back move by only
   as much as their father has not -- and it is re-expressed relative to
   its father's new grasp.  (A negative displacement would be undone
   wrongly when the father is refitted: a son in another subspace has a
   displacement one level up, "1.x", which absorbs a subtraction of "0.n"
   but not the addition that would undo it.) */
static void editdownpm(typecuc *father, typewid *offset, tumbler *newoffset, typedescent *edit) {
    typeknives *knives = &edit->knives;
    INT dim = knives->dimension;
    typewid grasp;
    tumbler newgrasp, back, moved, reach, furthest, knifeat[MAXCUTS];
    typecorecrum *son, *next, *new;
    INT where, section;
    bool changed = FALSE, slicedhere = FALSE, anchored = FALSE, freed = FALSE;

    prologuend((typecorecrum *)father, offset, &grasp, (typedsp *)NULL);
    movetumbler(&grasp.dsas[dim], &newgrasp);
    movetumbler(&father->cwid.dsas[dim], &furthest);
    assert(knives->nblades <= MAXCUTS);
    for (section = 0; section < knives->nblades; ++section)
        tumblersub(&knives->blades[section], &grasp.dsas[dim], &knifeat[section]);
    tumblerclear(&back);
    if (edit->closesgap) {
        /* back = the width; father's new grasp: unchanged before the
           span, its start inside it, the width earlier after it */
        tumblersub(&knives->blades[1], &knives->blades[0], &back);
        if (tumblercmp(&grasp.dsas[dim], &knives->blades[1]) != LESS)
            tumblersub(&grasp.dsas[dim], &back, &newgrasp);
        else if (tumblercmp(&grasp.dsas[dim], &knives->blades[0]) != LESS)
            movetumbler(&knives->blades[0], &newgrasp);
        /* the sons after the span move back by the width less what
           father moves back */
        tumblersub(&grasp.dsas[dim], &newgrasp, &moved);
        tumblersub(&back, &moved, &back);
    }
    for (son = findleftson(father); son; son = next) {
        next = findrightbro(son);
        /* section: the first knife the son lies wholly before */
        where = TOMYLEFT;
        for (section = 0; section < knives->nblades; ++section) {
            where = whereonson(son, &knifeat[section], dim);
#if CHECK_ENF
            if (where != whereoncrum(son, &grasp, &knives->blades[section], dim))
                gerror("editdownpm: a knife relative to the grasp is elsewhere on a son\n");
            --xustats.work[W_WHERE]; /* the check's call */
#endif
            if (where != TOMYLEFT && where != ONMYLEFTBORDER)
                break; /* through the son, or at or past its end */
        }
        if (section == 0)
            anchored = TRUE; /* before the first knife, or through it */
        if (section < knives->nblades && where == THRUME) {
            if (son->height > 0) {
                editdownpm((typecuc *)son, &grasp, &newgrasp, edit);
                tumbleradd(&son->cdsp.dsas[dim], &son->cwid.dsas[dim], &reach);
                tumblermax(&furthest, &reach, &furthest);
                continue;
            }
            new = createcrum(0, (INT)father->cenftype);
            slicecbcpm(son, &grasp, new, &knives->blades[section], dim);
            ivemodified(son);
            ivemodified(new);
            slicedhere = TRUE;
            /* Both pieces are classified again: the one before the knife
               (it may lie past an earlier knife, in a section of its
               own) and then, its right brother, the one beyond. */
            next = son;
            continue;
        }
        if (edit->closesgap && section == 2) {
            if (!iszerotumbler(&back)) {
                tumblersub(&son->cdsp.dsas[dim], &back, &son->cdsp.dsas[dim]);
                ++xustats.work[W_SHIFT];
                changed = TRUE;
            }
            continue;
        }
        switch (edit->action[section]) {
            case SECTIONSTAYS:
                break;
            case SECTIONSHIFTS:
                tumbleradd(&son->cdsp.dsas[dim], &edit->shift[section], &son->cdsp.dsas[dim]);
                ++xustats.work[W_SHIFT];
                changed = TRUE;
                tumbleradd(&son->cdsp.dsas[dim], &son->cwid.dsas[dim], &reach);
                tumblermax(&furthest, &reach, &furthest);
                break;
            case SECTIONFREED:
                releaseorphans(son, TRUE); /* its loaves are orphans */
                disown(son);
                subtreefree(son);
                changed = TRUE;
                freed = TRUE;
                break;
        }
    }
    if (slicedhere) {
        assert(edit->nsliced < MAXCUTS);
        edit->sliced[edit->nsliced++] = father;
    }
    /* father re-expressed relative to its father's new grasp */
    if (!tumblereq(&newgrasp, &grasp.dsas[dim]) || !tumblereq(newoffset, &offset->dsas[dim])) {
        tumblersub(&newgrasp, newoffset, &father->cdsp.dsas[dim]);
        changed = TRUE;
    }
    /* An edit that only moves sons forward (an insert's gap), with a son
       that stays where it was or that the first knife passes through,
       leaves father's displacement as it is (that son, or one before it,
       is the least in the edited dimension, and nothing moves in the
       others) and can only widen it, to the reach of a son that moved or
       grew: the furthest of those, gathered above, replaces the walk
       over all the sons in all dimensions (setwispnd()). */
    if (!edit->closesgap && anchored && !freed) {
        if (tumblercmp(&furthest, &father->cwid.dsas[dim]) == GREATER) {
            movetumbler(&furthest, &father->cwid.dsas[dim]);
            changed = TRUE;
        }
        if (changed)
            ivemodified((typecorecrum *)father);
        return;
    }
    /* A shifted son's displacement is recorded in father's loaf (not
       ivemodified(son), which would have the checkpoint rewrite son's own
       sons, TODO 39); setwispnd() marks father only if its wisp changed. */
    if (changed)
        ivemodified((typecorecrum *)father);
    if (father->numberofsons == 0) {
        if (!isfullcrum((typecorecrum *)father))
            gerror("editdownpm: a crum below the apex lost all its sons\n");
        return;
    }
    (void)setwispnd(father);
}

/* Edit a POOM by descent (editdownpm(), from the apex).  Returns whether a
   crum was split; the apex is left without sons if every one was freed
   (the caller gives it its empty shape). */
bool editbydescentpm(typecuc *fullcrumptr, typedescent *edit) {
    typewid offset;
    tumbler newoffset;
    bool splitsomething = FALSE;
    INT i;

    if (fullcrumptr->cenftype != POOM)
        gerror("editbydescentpm: edits by descent are made only in POOMs\n");
    logbertmodifiedforcrum();
    edit->nsliced = 0;
    clear(&offset, sizeof(offset));
    tumblerclear(&newoffset);
    editdownpm(fullcrumptr, &offset, &newoffset, edit);
    if (fullcrumptr->numberofsons == 0)
        return (FALSE);
    for (i = 0; i < edit->nsliced; ++i) {
        if (!edit->insertfollows && splitcrumupwards(edit->sliced[i]))
            splitsomething = TRUE;
    }
#if CHECK_ENF
    asserttreeisok((typecorecrum *)fullcrumptr);
#endif
    return (splitsomething);
}

/* Fixed: when the deletion covered every son of the apex, e.g.
   DELETEVSPAN of a document's whole text, they were all freed and
   setwispupwards() then aborted in setwispnd() ("in setwispnd null
   findleftson").  An emptied apex is now given the shape createenf()
   gives a new, empty enfilade: height 1, one empty bottom crum. */
void deletend(typecuc *fullcrumptr, tumbler *origin, tumbler *width, INT index) {
    typedescent edit;

    movetumbler(origin, &edit.knives.blades[0]);
    tumbleradd(origin, width, &edit.knives.blades[1]);
    edit.knives.nblades = 2;
    edit.knives.dimension = index;
    edit.action[0] = SECTIONSTAYS;
    edit.action[1] = SECTIONFREED;
    edit.action[2] = SECTIONSHIFTS; /* back by the width: closesgap */
    edit.closesgap = TRUE;
    edit.insertfollows = FALSE;
    (void)editbydescentpm(fullcrumptr, &edit);
    if (fullcrumptr->numberofsons == 0) {
        fullcrumptr->height = 1;
        clear(&fullcrumptr->cdsp, sizeof(fullcrumptr->cdsp));
        clear(&fullcrumptr->cwid, sizeof(fullcrumptr->cwid));
        /* RIGHTMOSTSON, not SON (LEFTMOSTSON): with no son in core, that
           would read the sons just deleted back from the apex's (old)
           sonorigin -- of the old height. */
        adopt(createcrum(0, (INT)fullcrumptr->cenftype), RIGHTMOSTSON, (typecorecrum *)fullcrumptr);
        ivemodified((typecorecrum *)fullcrumptr);
        return;
    }
    /* The crums the deletion thinned out are merged with their brothers. */
    recombine(fullcrumptr);
}

/* What cutdownpm() needs: the knives, and the crums that gained sons
   (sliced bottom crums' fathers, and the fathers of crums split at a
   knife), to be split once the edit is done if they are too big. */
#define MAXGROWN (MAXCUTS * 64) /* a knife's path per level, 64 levels */
struct cutbydescent {
    typeknives *knives;
    typecuc *grown[MAXGROWN];
    INT ngrown;
};

/* Is son at or past the knife (relative to the grasp of son's father)?
   No son straddles it (transfersons()). */
struct pastknife {
    tumbler *knife;
    INT dim;
};

static bool sonpastknife(typecorecrum *son, void *arg) {
    struct pastknife *past = arg;
    INT where = whereonson(son, past->knife, past->dim);

    if (where == THRUME)
        gerror("cutdownpm: a son straddles the knife\n");
    return (where <= ONMYLEFTBORDER);
}

/* Cut the subtree of father, whose father's grasp is offset, at the knives
   by descent (docs/algorithms.md 3.4; TODO 67), so that each of father's
   sons lies between two knives: only the crums a knife passes through are
   visited.  A bottom crum a knife passes through is sliced (both pieces
   then classified in turn); an upper one is cut below first, so that each
   of its sons lies between two knives, and then split at each knife that
   passes through it, the last first: the sons beyond the knife move, as
   one batch, to a new right brother that takes its displacement (so that
   theirs stay valid), and each piece is fitted to its sons once.  father's
   own extent does not change, so it is not refitted; it is noted if it
   gained sons, to be split afterwards if it must be (a split now would
   give the crums being walked new brothers). */
static void cutdownpm(typecuc *father, typewid *offset, struct cutbydescent *cut) {
    typeknives *knives = cut->knives;
    INT dim = knives->dimension;
    typewid grasp, songrasp;
    tumbler knifeat[MAXCUTS], sonknife;
    typecorecrum *son, *next, *new;
    struct pastknife past;
    INT where, k, j;
    bool grew = FALSE;

    prologuend((typecorecrum *)father, offset, &grasp, (typedsp *)NULL);
    assert(knives->nblades <= MAXCUTS);
    for (k = 0; k < knives->nblades; ++k)
        tumblersub(&knives->blades[k], &grasp.dsas[dim], &knifeat[k]);
    for (son = findleftson(father); son; son = next) {
        next = findrightbro(son);
        /* the first knife the son does not lie wholly past */
        where = TOMYLEFT;
        for (k = 0; k < knives->nblades; ++k) {
            where = whereonson(son, &knifeat[k], dim);
            if (where != TOMYLEFT && where != ONMYLEFTBORDER)
                break;
        }
        if (k == knives->nblades || where != THRUME)
            continue; /* between two knives already */
        if (son->height == 0) {
            new = createcrum(0, (INT)father->cenftype);
            slicecbcpm(son, &grasp, new, &knives->blades[k], dim);
            ivemodified(son);
            ivemodified(new);
            grew = TRUE;
            next = son; /* both pieces classified again */
            continue;
        }
        cutdownpm((typecuc *)son, &grasp, cut);
        /* son's sons now lie between knives; son keeps those before the
           first knife through it, the rest go to new right brothers, the
           ones past the last knife first (next is after all of them) */
        prologuend(son, &grasp, &songrasp, (typedsp *)NULL);
        past.dim = dim;
        for (j = knives->nblades - 1; j >= k; --j) {
            if (whereonson(son, &knifeat[j], dim) != THRUME)
                continue;
            ++xustats.work[W_CUTSPLIT];
            new = createcrum((INT)son->height, (INT)son->cenftype);
            adopt(new, RIGHTBRO, son);
            movewisp(&son->cdsp, &new->cdsp);
            tumblersub(&knives->blades[j], &songrasp.dsas[dim], &sonknife);
            past.knife = &sonknife;
            if (!transfersons((typecuc *)son, (typecuc *)new, sonpastknife, &past) ||
                ((typecuc *)son)->numberofsons == 0)
                gerror("cutdownpm: the knife does not divide the sons\n");
            (void)setwispnd((typecuc *)new);
            grew = TRUE;
        }
        (void)setwispnd((typecuc *)son);
    }
    if (grew) {
        if (cut->ngrown >= MAXGROWN)
            gerror("cutdownpm: too many crums gained sons\n");
        cut->grown[cut->ngrown++] = father;
    }
}

void rearrangend(typecuc *fullcrumptr, typecutseq *cutseqptr, INT index) {
    typecuc *father, *ptr;
    typewid foffset, fgrasp;
    typeknives knives;
    struct cutbydescent cut;
    tumbler diff[4];
    INT i;
    /*displaycutspm(cutseqptr); */
    knives.dimension = index;
    knives.nblades = cutseqptr->numberofcuts;
    for (i = 0; i < knives.nblades; i++) {
        movetumbler(&cutseqptr->cutsarray[i], &knives.blades[i]);
    }
    sortknives(&knives);
    makeoffsetsfor3or4cuts(&knives, diff);
#if DEBUG_ENF
    if (debug) {
        fprintf(stderr, "rearrange: cuts");
        for (i = 0; i < knives.nblades; i++) {
            fprintf(stderr, " ");
            printtumbler(stderr, &knives.blades[i]);
        }
        fprintf(stderr, "; offsets");
        for (i = 1; i < 4; i++) {
            fprintf(stderr, " [%d] ", (int)i);
            printtumbler(stderr, &diff[i]);
        }
        fprintf(stderr, "\n");
    }
#endif
    /* Cut by descent: then every son of the apex lies between two knives,
       and moves by its section's offset. */
    if (fullcrumptr->cenftype != POOM)
        gerror("rearrangend: cuts are made only in POOMs\n");
    logbertmodifiedforcrum();
    cut.knives = &knives;
    cut.ngrown = 0;
    clear(&foffset, sizeof(foffset));
    cutdownpm(fullcrumptr, &foffset, &cut);
    father = fullcrumptr;
    prologuend((typecorecrum *)father, &foffset, &fgrasp, (typedsp *)NULL);
    for (ptr = (typecuc *)findleftson(father); ptr;
         ptr = (typecuc *)findrightbro((typecorecrum *)ptr)) {
        i = rearrangecutsectionnd((typecorecrum *)ptr, &fgrasp, &knives);
#if DEBUG_ENF
        if (debug) {
            fprintf(stderr, "rearrange:   section %d: dsp ", (int)i);
            printtumbler(stderr, &ptr->cdsp.dsas[index]);
            fprintf(stderr, " wid ");
            printtumbler(stderr, &ptr->cwid.dsas[index]);
            fprintf(stderr, " (father at ");
            printtumbler(stderr, &fgrasp.dsas[index]);
            fprintf(stderr, ")\n");
        }
#endif
        switch (i) {
            case -1:
                gerror("rearrangend can't classify crum\n");
            case 0:
            case 4: /* these never move */
                break;
            case 1:
            case 2:
            case 3: /* 3 only moves in 4 cuts */
                tumbleradd(&ptr->cdsp.dsas[index], &diff[i], &ptr->cdsp.dsas[index]);
                ++xustats.work[W_SHIFT];
#if DEBUG_ENF
                if (debug) {
                    fprintf(stderr, "rearrange:     moved to ");
                    printtumbler(stderr, &ptr->cdsp.dsas[index]);
                    fprintf(stderr, "\n");
                }
#endif
                /*fprintf(stderr,"\nptr = %x i = %d ",ptr,i); dump(ptr); */
                /* Fixed (TODO 39): ivemodified(ptr) made the checkpoint
                   rewrite ptr's own sons, although only its displacement,
                   recorded in father's loaf, changed. */
                ivemodified((typecorecrum *)father);
                break;
            default:
                gerror("unexpected cutsection\n");
        }
    }
    setwispupwards(father, 1); /* the apex, fitted to its moved sons */
    /* The crums that gained sons in the cut are split if they are too
       big -- after the moves: a level pushed at the apex before them
       would have put sons of different sections under one crum. */
    for (i = 0; i < cut.ngrown; ++i)
        (void)splitcrumupwards(cut.grown[i]);
    recombine(fullcrumptr);
    (void)splitcrumupwards(fullcrumptr); /* can we move this before recombine ?*/
}

/* Prepares offsets for both 3 and 4 cut rearranges */

void makeoffsetsfor3or4cuts(typeknives *knives, tumbler diff[]) {
    tumbler a, b;

    /* diff[0] is simply ignored */
    if (knives->nblades == 4) {
        /* Swapping [c0,c1) with [c2,c3): section 1 moves to end at c3 (by c3 - c1),
         * section 2 by the difference of the lengths ((c3-c2) - (c1-c0)), section 3
         * to start at c0 (by -(c2 - c0)).
         * Fixed: section 1 moved by c2 - c0 (the negation of section 3's offset),
         * which is right only when c1-c0 == c3-c2; for unequal sections it
         * overlapped section 2 or the text after c3 and left a gap. */
        tumblersub(&knives->blades[3], &knives->blades[1], &(diff[1]));
        tumblersub(&knives->blades[1], &knives->blades[0], &a);
        tumblersub(&knives->blades[3], &knives->blades[2], &b);
        tumblersub(&b, &a, &(diff[2]));
        tumblersub(&knives->blades[2], &knives->blades[0], &(diff[3]));
        diff[3].sign = !diff[3].sign;
    }
    else if (knives->nblades == 3) {
        tumblersub(&knives->blades[2], &knives->blades[1], &diff[1]);
        tumblersub(&knives->blades[1], &knives->blades[0], &diff[2]); /* should be negative */
        diff[2].sign = !diff[2].sign;
        tumblerclear(&(diff[3]));
    }
    else
        gerror("Wrong number of cuts.");
}

/* Returns which between-cut slice the crum is in. Does this
 **   by finding the first cut to the right of the crum
 ** Each editting routine requires a slightly different version of
 **   this function.
 */
INT rearrangecutsectionnd(typecorecrum *ptr, typewid *offset, typeknives *knives) {
    INT i, cmp;

    for (i = knives->nblades - 1; i >= 0; --i) {
        cmp = whereoncrum(ptr, offset, &knives->blades[i], knives->dimension);
        if (cmp == THRUME) {
            return (-1);
        }
        else if (cmp <= ONMYLEFTBORDER) {
            return (i + 1);
        }
    }
    return (0);
}

/* Fixed: sortknives() did not always sort.  After a swap it did --i to step
   back, but the loop's ++i brought it straight back to the same pair, so a
   blade that had to move more than one place stayed where it was (cuts
   1.16 1.3 1.1 came out as 1.3 1.1 1.16) and rearrangend() moved the wrong
   text.  Now an insertion sort. */
void sortknives(typeknives *knifeptr) {
    tumbler temp;
    INT i, j;

    for (i = 1; i < knifeptr->nblades; ++i) {
        movetumbler(&knifeptr->blades[i], &temp);
        for (j = i; j > 0 && tumblercmp(&knifeptr->blades[j - 1], &temp) == GREATER; --j)
            movetumbler(&knifeptr->blades[j - 1], &knifeptr->blades[j]);
        movetumbler(&temp, &knifeptr->blades[j]);
    }
}
