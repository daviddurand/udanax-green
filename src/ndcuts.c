/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
#include <assert.h>
#include "crum.h"
#include "stats.h"

/* A bottom crum of a POOM that a knife passes through is sliced in two
   there (the edits by descent, edit.c: editdownpm(), cutdownpm();
   docs/algorithms.md 3.4 and 3.5). */
void slicecbcpm(typecorecrum *ptr, typewid *offset, typecorecrum *new, tumbler *cut, INT index) {
    typedsp grasp /*, reach*/;
    tumbler localcut;
    typewid newwid;
    INT enftype, i;

    ++xustats.work[W_SLICE];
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
     * ORGLRANGE width.  Only POOMs are cut (cutdownpm(), editdownpm()). */
    for (i = 0; i < widsize(enftype); i++) {
        /* one-story widths: digit 0 is the count */
        if (!tumblersetdigit(&newwid.dsas[i], 0, tumblerdigit(&localcut, 0)))
            assert(FALSE);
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
