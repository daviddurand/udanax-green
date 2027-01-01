/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* inwisp.d - integrated wid and dsp arithmetic routines */

#include <assert.h>
#include "xanadu.h"
#include "enf.h"
#include "stats.h"

/* GRAN dsps across, POOM and SPAN dsp down */
void dspadd(typedsp *a,  /* adds a dsp */
            typewisp *b, /* to either a wid or a dsp */
            typedsp *c,  /* to get another dsp */
            INT enftype) {
    lockadd(a->dsas, b->dsas, c->dsas, (unsigned)dspsize(enftype));
}

void dspsub(typedsp *a, typewisp *b, typedsp *c, INT enftype) {
    locksubtract(a->dsas, b->dsas, c->dsas, (unsigned)dspsize(enftype));
}

/*
 * dimrole(enftype, dim) -- the role of a crum's dsp and wid in dimension
 * dim of an enfilade of type enftype (docs/tumblers.md section 3; TODO
 * 7): displacements of the dimension's space -- I-displacements in the
 * granfilade, a POOM's I and the spanfilade's SPANRANGE, V-displacements
 * in a POOM's V, span-key displacements in the spanfilade's ORGLRANGE.
 */
unsigned dimrole(INT enftype, INT dim) {
    if (enftype == POOM && dim == V)
        return (ROLE_VD);
    if (enftype == SPAN && dim == ORGLRANGE)
        return (ROLE_SD);
    return (ROLE_ID);
}

/*
 * originwisp(w, enftype) -- w = the origin of an enfilade of type enftype:
 * zero in each dimension, tagged as a point of the dimension's space (an
 * I-address, a V-position or a span key), where a walk from the root
 * starts (TODO 7).
 */
void originwisp(typewisp *w, INT enftype) {
    INT i;

    clear(w, sizeof(*w));
    for (i = 0; i < widsize(enftype); ++i)
        tumblertag(&w->dsas[i], rolespace(dimrole(enftype, i)) | ROLE_POINT);
}

/*
 * diagonalkey(c, key) -- the sum of 2-D crum c's dsps in its two
 * dimensions, by which its brothers are sorted "diagonally" (the
 * recombination and the split of POOMs and the spanfilade): an addition
 * across two spaces (I and V, or span keys and I), so the key has no role
 * (TODO 7).
 */
void diagonalkey(typecorecrum *c, tumbler *key) {
    tumbler a = c->cdsp.dsas[0], b = c->cdsp.dsas[1];

    a.role = b.role = ROLE_NONE;
    tumbleradd(&a, &b, key);
}

/*
 * tagwisp(w, enftype) -- tag the dimensions of dsp or wid w of an
 * enfilade of type enftype with their roles (dimrole()): a new crum's,
 * one read from disk (the roles are not stored).
 */
void tagwisp(typewisp *w, INT enftype) {
    INT i;

    for (i = 0; i < widsize(enftype); ++i)
        tumblertag(&w->dsas[i], dimrole(enftype, i));
}

/*              These two routines are presently macros
 INT
 dspsize (enftype)
 SINT enftype;
 {
 switch (enftype) {
 case GRAN:
 return (DSPSIZEGR);
 case POOM:
 return (DSPSIZEPM);
 case SPAN:
 return (DSPSIZESP);
 default:
 gerror ("dspsize: bad enftype\n");
 }
 return (-1);
 }

 INT
 widsize (enftype)
 SINT enftype;
 {
 switch (enftype) {
 case GRAN:
 return (WIDSIZEGR);
 case POOM:
 return (WIDSIZEPM);
 case SPAN:
 return (WIDSIZESP);
 default:
 gerror ("widsize: bad enftype\n");
 }
 return (-1);
 }
 */

/* Should be called whenever the wisp of a crum may need to
 **   be recalculated by looking at its son.
 */
int setwispupwards(typecuc *ptr, INT testflag) {
    (void)testflag;
    typecuc *father, *oldptr;
    bool changed;
    INT ntimeschanged;
    ntimeschanged = 0;
    /*checkwholesubtree(ptr);*/
    /*asserttreeisok(ptr);*/
    if (!ptr)
        return (0);
    oldptr = ptr;
    for (changed = TRUE; changed && ptr; ptr = father) {
        father = findfather((typecorecrum *)ptr);
        changed = setwisp((typecorecrum *)ptr);
        if (changed) {
            ntimeschanged += 1;
        }
    }
    if (ntimeschanged) {
        ivemodified((typecorecrum *)oldptr);
    }
#if CHECK_ENF
    if (testflag) {
        asserttreeisok((typecorecrum *)oldptr);
    }
#endif
    return /**/ (0 != ntimeschanged) /**/;
}

/* son has grown -- a new bottom crum, or one whose width grew -- and
   nothing has moved towards the left: refit the crums above it by growth
   alone (TODO 67).  A 2D crum's sons have a least displacement of zero
   in each dimension (setwispnd()), and son's is not negative, so its
   father's displacement stays; its width grows to son's reach where that
   is further, and so on up while a crum grows.  One addition and one
   comparison per dimension and level, instead of a walk over all the sons
   of each crum (setwispupwards()). */
void growwispupwards(typecorecrum *son) {
    typecuc *father;
    typewid reach;
    bool grown;
    unsigned i, n;

    n = (unsigned)widsize(son->cenftype);
    for (; (father = findfather(son)) != NULL; son = (typecorecrum *)father) {
        lockadd(son->cdsp.dsas, son->cwid.dsas, reach.dsas, n);
        grown = FALSE;
        for (i = 0; i < n; ++i) {
            assert(!son->cdsp.dsas[i].sign);
            if (tumblercmp(&reach.dsas[i], &father->cwid.dsas[i]) == GREATER) {
                movetumbler(&reach.dsas[i], &father->cwid.dsas[i]);
                grown = TRUE;
            }
        }
        if (!grown)
            break;
        ivemodified((typecorecrum *)father);
    }
}

void setwispsofsons(typecuc *ptr) {
    for (ptr = (typecuc *)findleftmostbro((typecorecrum *)ptr); ptr;
         ptr = (typecuc *)getrightbro((typecorecrum *)ptr)) {
        setwisp((typecorecrum *)ptr);
    }
}

/* the widditive operation in general */
bool setwisp(typecorecrum *ptr) {
    if (ptr->height == 0)
        return (FALSE);
    switch (ptr->cenftype) {
        case GRAN:
            return (setwidseq((typecuc *)ptr));
        case SPAN:
        case POOM:
            return (setwispnd((typecuc *)ptr));
        default:
            gerror("setwisp: bad enftype\n");
            break;
    }
    return (-1); /* Oh, the things one has to do to make computers happy */
}

/* the local widditive operation in sequential enfilades */
#define widopseq(a, b, c) lockadd((a)->dsas, (b)->dsas, (c)->dsas, widsize(GRAN))
/* the widditive operation in sequential enfilades */
bool setwidseq(typecuc *father) {
    typecorecrum *ptr;
    typewid sum;

    if (father->height == 0) {
        return (FALSE);
    }
    clear(&sum, sizeof(sum));
    for (ptr = findleftson(father); ptr; ptr = getrightbro(ptr)) {
        widopseq(&sum, &ptr->cwid, &sum);
    }
    if (lockeq(sum.dsas, father->cwid.dsas, (unsigned)widsize(father->cenftype)))
        return (FALSE);
    movewisp(&sum, &father->cwid);
    ivemodified((typecorecrum *)father); /* zzzz */
    return (TRUE);
}

/* the widditive operation for nd */
bool setwispnd(typecuc *father) {
    typecorecrum *ptr;
    typedsp newdsp, mindsp;
    typewid newwid, tempwid;
    bool lockiszerop;
    bool somethingchangedp = FALSE; /* mindsp != 0 or some tempwid !=0 */

    if (father->height == 0) {
        return (FALSE);
        ;
    }
    ++xustats.work[W_WISPFIT];

    /* remember original so can tell if changed */
    if ((ptr = findleftson(father)) == NULL) {
        gerror("in setwispnd null findleftson\n");
        clear(&father->cdsp, sizeof(father->cdsp));
        clear(&father->cwid, sizeof(father->cwid));
        ivemodified((typecorecrum *)father);
        return (TRUE);
    }
    /* find new upper-left corner */
    movewisp(&ptr->cdsp, &mindsp);
    for (ptr = getrightbro(ptr); ptr; ptr = getrightbro(ptr)) {
        lockmin((tumbler *)&mindsp, (tumbler *)&ptr->cdsp, (tumbler *)&mindsp,
                (unsigned)dspsize(ptr->cenftype));
    }
    lockiszerop = iszerolock((tumbler *)&mindsp, (unsigned)dspsize(father->cenftype));
    if (!lockiszerop) {
        somethingchangedp = TRUE;
        dspadd(&father->cdsp, &mindsp, &newdsp, (INT)father->cenftype);
    }
    else {
        movewisp(&father->cdsp, &newdsp);
    }
    /* find new lower-right corner at the same time that */
    /*  we are readjusting the son's dsps to compensate */
    /*  for change in the father */
    clear(&newwid, sizeof(newwid));
    for (ptr = findleftson(father); ptr; ptr = getrightbro(ptr)) {
        ++xustats.work[W_WISPSTEP];
        if (!lockiszerop) {
            /* Fixed (TODO 39): this marked each son modified, which makes
               a checkpoint rewrite the son's own sons (reading them in
               first if they were not in memory), although a son's
               displacement is recorded in its father's loaf, and the
               father is marked below.  Every cut and merge shifts the
               sons of the crums it touches, so a cut rewrote a node for
               every son of every crum on its path. */
            dspsub(&ptr->cdsp, &mindsp, &ptr->cdsp, (INT)ptr->cenftype);
        }
        lockadd((tumbler *)&ptr->cdsp, (tumbler *)&ptr->cwid, (tumbler *)&tempwid,
                (unsigned)widsize(ptr->cenftype));
        lockmax((tumbler *)&newwid, (tumbler *)&tempwid, (tumbler *)&newwid,
                (unsigned)widsize(ptr->cenftype));
    }
    if (!somethingchangedp && !lockeq((tumbler *)&newwid, (tumbler *)&father->cwid,
                                      (unsigned)widsize(father->cenftype))) {
        somethingchangedp = TRUE;
    }
    /* report whether anything changed */
    if (!somethingchangedp) {
        didntchangewisps();
        return (FALSE);
    }
    movewisp(&newdsp, &father->cdsp);
    movewisp(&newwid, &father->cwid);
    ivemodified((typecorecrum *)father);
    return (TRUE);
}

void didntchangewisps(void) {
}

/* reset father's wid but leave dsp alone */
void setwidnd(typecuc *father) {
    typecorecrum *ptr;
    typewid newwid;
    /* Fixed: clear() was inside the loop, so newwid ended up as the last
       son's wid rather than the max over all sons, and was uninitialized when
       there were no sons. */
    clear(&newwid, sizeof(newwid));
    for (ptr = findleftson(father); ptr; ptr = getrightbro(ptr)) {
        lockmax((tumbler *)&newwid, (tumbler *)&ptr->cwid, (tumbler *)&newwid,
                (unsigned)widsize(ptr->cenftype));
    }
    if (!lockeq((tumbler *)&father->cwid, (tumbler *)&newwid,
                (unsigned)widsize(father->cenftype))) {
        movewisp(&newwid, &father->cwid);
        ivemodified((typecorecrum *)father); /* zzz */
    }
}

/* --------- lock routines deal with full lock ------------- */
/* a lock is an array of loxize tumblers */

bool iszerolock(tumbler *lock, unsigned loxize) {
    while (loxize--)
        if (!iszerotumbler(lock++))
            return (FALSE);
    return (TRUE);
}

bool lockeq(tumbler *lock1, tumbler *lock2, register unsigned loxize) {
    while (loxize--)
        if (!tumblereq(lock1++, lock2++))
            return (FALSE);
    return (TRUE);
}

void lockadd(register tumbler *lock1, register tumbler *lock2,
             register tumbler *lock3, /* arrays of tumblers */
             register unsigned loxize) {
    while (loxize--)
        tumbleradd(lock1++, lock2++, lock3++);
}

void locksubtract(tumbler *lock1, tumbler *lock2, tumbler *lock3, unsigned loxize) {
    while (loxize--)
        tumblersub(lock1++, lock2++, lock3++);
}

void lockmin(tumbler *lock1, tumbler *lock2, tumbler *lock3, unsigned loxize) {
    while (loxize--) {
        tumblermin(lock1, lock2, lock3);
        lock1++;
        lock2++;
        lock3++;
    }
}

void lockmax(tumbler *lock1, tumbler *lock2, tumbler *lock3, unsigned loxize) {
    while (loxize--) {
        tumblermax(lock1, lock2, lock3);
        lock1++;
        lock2++;
        lock3++;
    }
}

/* Returns whether ALL the lock is 1 story */
bool lockis1story(tumbler *lock, unsigned loxize) {
    while (loxize--)
        if (!is1story(lock++))
            return (FALSE);
    return (TRUE);
}
