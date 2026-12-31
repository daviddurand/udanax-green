/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* edit.d -  crum rearrange and deletion routines */

#include "xanadu.h"
#include "enf.h"
#include "stats.h"

/* use with SPAN and POOM */
/* Fixed: when the deletion covered every son of the father (always the
   fullcrum: newfindintersectionnd() returns it), e.g. DELETEVSPAN of a
   document's whole text, case 1 freed them all and setwispupwards() then
   aborted in setwispnd() ("in setwispnd null findleftson").  An emptied
   fullcrum is now given the shape createenf() gives a new, empty
   enfilade: height 1, one empty bottom crum. */
void deletend(typecuc *fullcrumptr, tumbler *origin, tumbler *width, INT index) {
    typeknives knives;
    typewid offset, grasp, reach;
    typecuc *father, *ptr, *next;
    typewid foffset, fgrasp;

    clear(&offset, sizeof(offset));
    /* fullcrum alway has zero offset */
    prologuend((typecorecrum *)fullcrumptr, &offset, &grasp, &reach);
    movetumbler(origin, &knives.blades[0]);
    tumbleradd(origin, width, &knives.blades[1]);
    knives.nblades = 2;
    knives.dimension = index;
#if XU_MEASURE
    measureedit(fullcrumptr, &knives);
#endif
    makecutsnd(fullcrumptr, &knives);
    newfindintersectionnd(fullcrumptr, &father, &foffset);
    prologuend((typecorecrum *)father, &foffset, &fgrasp, (typedsp *)NULL);
    for (ptr = (typecuc *)findleftson(father); ptr; ptr = next) {
        next = (typecuc *)findrightbro((typecorecrum *)ptr);
        switch (deletecutsectionnd((typecorecrum *)ptr, &fgrasp, &knives)) {
            case -1:
                gerror("deletend can't classify crum\n");
            case 0:
                break;
            case 1:
                releaseorphans((typecorecrum *)ptr, TRUE); /* its loaves are orphans */
                disown((typecorecrum *)ptr);
                subtreefree((typecorecrum *)ptr);
                break;
            case 2:
                tumblersub(&ptr->cdsp.dsas[index], width, &ptr->cdsp.dsas[index]);
                ++xustats.work[W_SHIFT];
                /* This will get set to modified in setwisp */
                break;
            default:
                gerror("unexpected cutsection\n");
        }
    }
    if (father->numberofsons == 0 && isfullcrum((typecorecrum *)father)) {
        father->height = 1;
        clear(&father->cdsp, sizeof(father->cdsp));
        clear(&father->cwid, sizeof(father->cwid));
        /* RIGHTMOSTSON, not SON (LEFTMOSTSON): with no son in core, that
           would read the sons just deleted back from father's (old)
           sonorigin -- of the old height. */
        adopt(createcrum(0, (INT)father->cenftype), RIGHTMOSTSON, (typecorecrum *)father);
        ivemodified((typecorecrum *)father);
        return;
    }
    setwispupwards(father, 1);
    recombine(father);
}

void rearrangend(typecuc *fullcrumptr, typecutseq *cutseqptr, INT index) {
    typecuc *father, *ptr;
    typewid foffset, fgrasp;
    typeknives knives;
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
#if XU_MEASURE
    measureedit(fullcrumptr, &knives);
#endif
    makecutsnd(fullcrumptr, &knives);
    newfindintersectionnd(fullcrumptr, &father, &foffset);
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
    setwispupwards(father, 1); /* should do nothing, */
    /* but, just on general principles.. */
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

INT insertcutsectionnd(typecorecrum *ptr, typewid *offset, typeknives *knives) {
    INT i, cmp; /*hacked from delete*/

    if (knives->nblades == 2) {
        i = 1;
        cmp = whereoncrum(ptr, offset, &knives->blades[i], knives->dimension);
        if (/*FALSE&&*/ cmp == THRUME) {
            dumpwid((typewid *)&ptr->cwid.dsas[i], ptr->cenftype);
            return (-1);
        }
        else if (cmp <= ONMYLEFTBORDER) /* compare last to first */ {
            return (2);
        }
    }
    i = 0;
    cmp = whereoncrum(ptr, offset, &knives->blades[i], knives->dimension);
    if (cmp == THRUME) {
        dumpwid((typewid *)&ptr->cwid.dsas[i], ptr->cenftype);
        return (-1);
    }
    else if (cmp <= ONMYLEFTBORDER) /* compare last to first */ {
        return (1);
    }

    return (0);
}

INT deletecutsectionnd(typecorecrum *ptr, typewid *offset, typeknives *knives) {
    INT i, cmp;

    for (i = knives->nblades - 1; i >= 0; --i) /* unique to delete */ {
        cmp = whereoncrum(ptr, offset, &knives->blades[i], knives->dimension);
        if (cmp == THRUME) {
            return (-1);
        }
        else if (cmp <= ONMYLEFTBORDER) /* compare last to first */ {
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
