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

/* use with GRAN */
void deleteseq(typecuc *fullcrumptr, tumbler *address, INT index) {
    typecrumcontext *context;
    typecbc *ptr;

    context = retrievecrums(fullcrumptr, address, index);
    ptr = (typecbc *)context->corecrum;
    /* REVIEW(c17): passes the ADDRESS of the context's corecrum field (a pointer inside
     * the typecrumcontext), not the crum itself, so freecrum operates on the context
     * struct.  If it were &*ptr instead, the next lines would be use-after-free:
     * crumcontextfree rejuvinates context->corecrum and findfather(ptr) walks the freed
     * crum.  Either way this is broken (deleteseq appears to be unused). */
    freecrum((typecorecrum *)&context->corecrum);
    crumcontextfree(context);
    setwispupwards(findfather((typecorecrum *)ptr), 1);
    recombine(findfather((typecorecrum *)ptr));
}

/* use with SPAN and POOM */
/* REVIEW(c17): when the deletion covers every son of the father it finds
   (e.g. DELETEVSPAN of a document's whole text, where the father is the
   apex), case 1 frees them all, and setwispupwards(father) then reaches
   setwispnd() on a crum with no sons, which aborts the backend ("in
   setwispnd null findleftson").  An empty document must be allowed (its
   width zero).  Deleting all but one character works.  Found by
   tests/unit (xfail NEW-edit.c:delete-all). */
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
    makecutsnd(fullcrumptr, &knives);
    newfindintersectionnd(fullcrumptr, &knives, &father, &foffset);
    prologuend((typecorecrum *)father, &foffset, &fgrasp, (typedsp *)NULL);
    for (ptr = (typecuc *)findleftson(father); ptr; ptr = next) {
        next = (typecuc *)findrightbro((typecorecrum *)ptr);
        switch (deletecutsectionnd((typecorecrum *)ptr, &fgrasp, &knives)) {
            case -1:
                gerror("deletend can't classify crum\n");
            case 0:
                break;
            case 1:
                disown((typecorecrum *)ptr);
                subtreefree((typecorecrum *)ptr);
                break;
            case 2:
                tumblersub(&ptr->cdsp.dsas[index], width, &ptr->cdsp.dsas[index]);
                /* This will get set to modified in setwisp */
                break;
            default:
                gerror("unexpected cutsection\n");
        }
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
    makecutsnd(fullcrumptr, &knives);
    newfindintersectionnd(fullcrumptr, &knives, &father, &foffset);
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
#if DEBUG_ENF
                if (debug) {
                    fprintf(stderr, "rearrange:     moved to ");
                    printtumbler(stderr, &ptr->cdsp.dsas[index]);
                    fprintf(stderr, "\n");
                }
#endif
                /*fprintf(stderr,"\nptr = %x i = %d ",ptr,i); dump(ptr); */
                ivemodified((typecorecrum *)ptr);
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
        /* REVIEW(c17): wrong offset.  Swapping [c0,c1) with [c2,c3), section 1
         * ([c0,c1)) should move to start c0+(c3-c2)+(c2-c1), i.e. diff c3-c1, but this
         * computes c2-c0.  The two agree only when c1-c0 == c3-c2; for unequal-length
         * swaps section 1 overlaps section 2 or the text after c3 and leaves a gap.
         * (Sections 2 and 3 are right.)  Shown by tests/unit/data/engine-edit.txt. */
        tumblersub(&knives->blades[2], &knives->blades[0], &(diff[1]));
        tumblersub(&knives->blades[1], &knives->blades[0], &a);
        tumblersub(&knives->blades[3], &knives->blades[2], &b);
        tumblersub(&b, &a, &(diff[2]));
        /*      tumblersub (&knives->blades[0], &knives->blades[2], &(diff[3]));*/ /* should be <0 */
        movetumbler(&diff[1], &diff[3]);
        diff[3].sign = !diff[1].sign;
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
