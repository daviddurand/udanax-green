/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/

/* retrie.d - integrated enfilade retrieve routines */

#include "xanadu.h"
#include "enf.h"
#include "stats.h"

typecrumcontext *retrievecrums(typecuc *fullcrumptr, tumbler *address) {
    typedsp offset;
    originwisp(&offset, (INT)fullcrumptr->cenftype);
    if (fullcrumptr->cenftype == GRAN)
        return (findcbcseqcrum((typecorecrum *)fullcrumptr, &offset, address));
    else {
        gerror("retrivecrum - bad enftype\n");
        return (NULL); /* for lint*/
    }
}

typecontext *retrieve(typecuc *fullcrumptr, tumbler *address,
                      INT index /* used when enftype == SPAN or POOM */
) {
    typedsp offset;

    originwisp(&offset, (INT)fullcrumptr->cenftype);
    switch (fullcrumptr->cenftype) {
        case GRAN:
            return (findcbcseq((typecorecrum *)fullcrumptr, &offset, address));
        case SPAN:
        case POOM:
            return (findcbcnd((typecorecrum *)fullcrumptr, &offset, address, index));
        default:
            gerror("retrieve - bad enftype\n");
            return (NULL);
    }
}

typecontext *retrieverestricted(typecuc *fullcrumptr, typespan *span1ptr, INT index1,
                                typespan *span2ptr, INT index2, typeisa *docisaptr) {
    tumbler span1start, span1end, span2start, span2end;
    /* the union, not type2dbottomcruminfo: retrieveinarea() takes it as
       one, which needs a pointer's alignment where a tumbler of 32-bit
       digits needs only 4 bytes' (TODO 69; gcc's -Wcast-align) */
    typebottomcruminfo info, *infoptr;
    typecontext *temp;

    if (span1ptr) {
        movetumbler(&span1ptr->stream, &span1start);
        tumbleradd(&span1start, &span1ptr->width, &span1end);
    }
    else {
        tumblerclear(&span1start);
        tumblerclear(&span1end);
    }
    if (span2ptr) {
        movetumbler(&span2ptr->stream, &span2start);
        tumbleradd(&span2start, &span2ptr->width, &span2end);
    }
    else {
        tumblerclear(&span2start);
        tumblerclear(&span2end);
    }
    if (docisaptr) {
        movetumbler(docisaptr, &info.x2dbottomcruminfo.homedoc /*shouldberestrictiondoc*/);
        infoptr = &info;
    }
    else {
        infoptr = NULL;
    }
    temp = retrieveinarea(fullcrumptr, &span1start, &span1end, index1, &span2start, &span2end,
                          index2, infoptr);
    return (temp);
}

typecontext *retrieveinarea(typecuc *fullcrumptr, tumbler *span1start, tumbler *span1end,
                            INT index1, tumbler *span2start, tumbler *span2end, INT index2,
                            typebottomcruminfo *infoptr) {
    typedsp offset;
    typecontext *context;
    /*foo("entering retrieveinarea\n");*/
    originwisp(&offset, (INT)fullcrumptr->cenftype);
    context = NULL;
    switch (fullcrumptr->cenftype) {
        case SPAN:
        case POOM:
            findcbcinarea2d((typecorecrum *)fullcrumptr, &offset, span1start, span1end, index1,
                            span2start, span2end, index2, &context, infoptr);
            sortcontextlistnd(&context, index1);
            break;
        default:
            gerror("retrieveinarea - wrong enftype\n");
    }
    /*foo("leaving retrieveinarea\n");*/

    return (context);
}

/* The list in the opposite order. */
static typecontext *reversecontextlist(typecontext *c) {
    typecontext *r = NULL, *next;

    for (; c; c = next) {
        next = c->nextcontext;
        c->nextcontext = r;
        r = c;
    }
    return (r);
}

typecontext *retrieveinspan(typecuc *fullcrumptr, tumbler *spanstart, tumbler *spanend) {
    typedsp offset;
    typecontext *context, *c;
    tumbler reach; /* of the whole granfilade */

    originwisp(&offset, (INT)fullcrumptr->cenftype);
    context = NULL;
    switch (fullcrumptr->cenftype) {
        case GRAN:
            findcbcinspanseq((typecorecrum *)fullcrumptr, &offset, spanstart, spanend, &context);
            context = reversecontextlist(context);
            tumblerfromorigin(&fullcrumptr->cwid.dsas[WIDTH], ROLE_IA, &reach);
            if (tumblercmp(spanend, &reach) == GREATER) {
                c = findlastcbcseq((typecorecrum *)fullcrumptr);
                oncontextlistseq(&context, c);
            }
            return (context);
        default:
            gerror("retrieveinspan - wrong enftype\n");
            return (NULL);
    }
}

typecontext *findlastcbcseq(typecorecrum *fullcrumptr) {
    typecorecrum *ptr;
    typecontext *c;
    /* Fixed: offset was a single tumbler passed as a typewid (two tumblers);
       makecontextfromcbc()'s movewisp() read a whole typewid from it,
       overrunning this stack variable (found by AddressSanitizer on
       re-open).  The granf uses just the first dimension. */
    typewid offset;
    originwisp(&offset, (INT)fullcrumptr->cenftype);
    for (ptr = fullcrumptr; ptr; ptr = findleftson((typecuc *)ptr)) {
        for (; getrightbro(ptr); ptr = ptr->rightbro)
            tumbleradd(&offset.dsas[WIDTH], &ptr->cwid.dsas[WIDTH], &offset.dsas[WIDTH]);
        if (ptr->height == 0) {
            c = makecontextfromcbc((typecbc *)ptr, &offset);
            return (c);
        }
    }
    gerror("in findlastcbcseq couldn't find anything \n");
    return (NULL); /* for lint*/
}

/* all findcbc* routines are recursive with depth of
**   recursion == height of enfilade being searched
*/

/*
 * seqstart(rel, sum, offset, address) -- rel = address - offset: address
 * relative to the grasp of a granfilade node's first son, once for all
 * the sons (TODO 70).  The sons' grasps and reaches relative to it are
 * running sums of their widths, from zero: offset + s compares with
 * address as s with rel (addition is monotonic in the displacement, and
 * rel is the displacement that takes offset to address; if address is
 * before offset, rel is negative and below every sum), and offset + s is
 * the son's absolute grasp (the addition of displacements is
 * associative), docs/tumblers.md section 4.  The sums are as short as
 * the sons' widths -- within a document, the text's one digit --
 * where the absolute addresses are doc.0.1.N, most of their digits
 * shared.  sum is set to zero, the first son's grasp.
 */
void seqstart(tumbler *rel, tumbler *sum, tumbler *offset, tumbler *address) {
    tumblersub(address, offset, rel);
    tumblerclear(sum);
    tumblertag(sum, ROLE_ID);
}

#if CHECK_ENF
/* Under CHECK_ENF: does son, at offset + sum, say the same of address
   absolutely (whereoncrum()) as where, found relative to offset? */
static void checkseqwhere(typecorecrum *son, tumbler *offset, tumbler *sum, tumbler *address,
                          INT where) {
    typewid grasp;

    clear(&grasp, sizeof(grasp));
    tumbleradd(offset, sum, &grasp.dsas[WIDTH]);
    if (whereoncrum(son, &grasp, address, WIDTH) != where)
        gerror("granfilade walk: relative to the node is elsewhere\n");
    --xustats.work[W_WHERE]; /* the check's call */
}
#endif

/*
 * findsonseq(ptr, offset, address) -- the first of ptr and its right
 * brothers, in a granfilade node whose first son ptr is at *offset, that
 * ends after address, or the last of them; *offset is moved to its
 * grasp.  One subtraction per node and one addition and one compare per
 * son, on values relative to the node (seqstart()), where comparing each
 * son absolutely (whereoncrum()) took two of each on absolute addresses.
 */
static typecorecrum *findsonseq(typecorecrum *ptr, typedsp *offset, tumbler *address) {
    tumbler rel, sums[2];
    tumbler *sum = &sums[0], *next = &sums[1], *t;

    if (!getrightbro(ptr))
        return (ptr);
    seqstart(&rel, sum, &offset->dsas[WIDTH], address);
    for (; getrightbro(ptr); ptr = ptr->rightbro) {
        ++xustats.work[W_WHERE];
        tumbleradd(sum, &ptr->cwid.dsas[WIDTH], next);
#if CHECK_ENF
        {
            INT where = intervalcmp(sum, next, &rel);

            checkseqwhere(ptr, &offset->dsas[WIDTH], sum, address, where);
        }
#endif
        if (tumblercmp(&rel, next) == LESS) /* whereoncrum() <= THRUME */
            break;
        t = sum;
        sum = next;
        next = t;
    }
    if (!iszerotumbler(sum))
        tumbleradd(&offset->dsas[WIDTH], sum, &offset->dsas[WIDTH]);
    return (ptr);
}

/* Model-T like retrieves */
typecrumcontext *findcbcseqcrum(typecorecrum *ptr, typedsp *offsetptr, tumbler *address) {

    if (!ptr)
        gerror("findcbcseqcrum called with NULL ptr.");
    ptr = findsonseq(ptr, offsetptr, address);
    if (ptr->height != 0) {
        ptr = findleftson((typecuc *)ptr);
        return (findcbcseqcrum(ptr, offsetptr, address));
    }
    else {
        return (createcrumcontext(ptr, offsetptr));
    }
}

typecontext *findcbcseq(typecorecrum *ptr, typedsp *offsetptr, tumbler *address) {

    ptr = findsonseq(ptr, offsetptr, address);
    if (ptr->height != 0) {
        ptr = findleftson((typecuc *)ptr);
        return (findcbcseq(ptr, offsetptr, address));
    }
    else {
        return (makecontextfromcbc((typecbc *)ptr, (typewid *)offsetptr));
    }
}

typecontext *findcbcnd(typecorecrum *father, typewid *offsetptr, tumbler *address, INT index) {

    typecorecrum *ptr;
    typewid grasp;
    typecontext *retr;
    INT cmp;
    if ((cmp = whereoncrum(father, offsetptr, address, index)) < ONMYLEFTBORDER || cmp > THRUME)
        return (NULL);

    if (father->height != 0) {
        prologuend(father, offsetptr, &grasp, (typedsp *)NULL);
        /* Fixed: retr was uninitialized when father had no sons. */
        retr = NULL;
        for (ptr = findleftson((typecuc *)father); ptr; ptr = getrightbro(ptr))
            if (retr = findcbcnd(ptr, &grasp, address, index))
                break;
    }
    else { /* FOUND IT! */
        retr = makecontextfromcbc((typecbc *)father, offsetptr);
    }
    return (retr);
}

/* An area of a 2-D enfilade relative to the grasp of a node's sons (the
   node's offset): its bounds less the offset in their dimensions, once
   for all the sons, as whereonson() (TODO 70); an end of zero is no
   bound. */
typedef struct {
    tumbler start1, end1, start2, end2;
    bool bounded1, bounded2;
} typerelarea;

static void relativearea(typerelarea *a, typedsp *offset, tumbler *span1start, tumbler *span1end,
                         INT index1, tumbler *span2start, tumbler *span2end, INT index2) {
    tumblersub(span1start, &offset->dsas[index1], &a->start1);
    a->bounded1 = !iszerotumbler(span1end);
    if (a->bounded1)
        tumblersub(span1end, &offset->dsas[index1], &a->end1);
    tumblersub(span2start, &offset->dsas[index2], &a->start2);
    a->bounded2 = !iszerotumbler(span2end);
    if (a->bounded2)
        tumblersub(span2end, &offset->dsas[index2], &a->end2);
}

/* Does son lie in area a (relative to the grasp of son's father,
   relativearea())?  crumqualifies2d() without the addition of the grasp
   to son's displacement, and with son's reach computed once per
   dimension: the area's end must be after son's grasp in the first
   dimension, and not before it in the second; its start before son's
   reach, or at son's grasp if son is empty. */
static bool sonqualifies2d(typecorecrum *son, typerelarea *a, INT index1, INT index2,
                           type2dbottomcruminfo *infoptr) {
    tumbler reach;

    if ((son->height == 0) && infoptr &&
        !tumblereq(&infoptr->homedoc, &(((type2dcbc *)son)->c2dinfo.homedoc)))
        return (FALSE);
    if (a->bounded1) {
        ++xustats.work[W_WHERE];
        if (tumblercmp(&a->end1, &son->cdsp.dsas[index1]) != GREATER)
            return (FALSE);
    }
    ++xustats.work[W_WHERE];
    tumbleradd(&son->cdsp.dsas[index1], &son->cwid.dsas[index1], &reach);
    if (tumblercmp(&a->start1, &reach) != LESS &&
        tumblercmp(&a->start1, &son->cdsp.dsas[index1]) == GREATER)
        return (FALSE);
    if (a->bounded2) {
        ++xustats.work[W_WHERE];
        if (tumblercmp(&a->end2, &son->cdsp.dsas[index2]) == LESS)
            return (FALSE);
    }
    ++xustats.work[W_WHERE];
    tumbleradd(&son->cdsp.dsas[index2], &son->cwid.dsas[index2], &reach);
    if (tumblercmp(&a->start2, &reach) != LESS &&
        tumblercmp(&a->start2, &son->cdsp.dsas[index2]) == GREATER)
        return (FALSE);
    return (TRUE);
}

/* Put the contexts of the bottom crums under crumptr, at offsetptr, in
   the area at the head of *headptr (findcbcinarea2d()). */
static void findcbcinarea2dcrum(typecorecrum *crumptr, typedsp *offsetptr, tumbler *span1start,
                                tumbler *span1end, INT index1, tumbler *span2start,
                                tumbler *span2end, INT index2, typecontext **headptr,
                                typebottomcruminfo *infoptr) {
    typedsp localoffset;
    typecontext *context;

    if (crumptr->height != 0) {
        dspadd(offsetptr, &crumptr->cdsp, &localoffset, (INT)crumptr->cenftype);
        findcbcinarea2d(findleftson((typecuc *)crumptr), &localoffset, span1start, span1end, index1,
                        span2start, span2end, index2, headptr, infoptr);
    }
    else {
        context = makecontextfromcbc((typecbc *)crumptr, (typewid *)offsetptr);
        context->nextcontext = *headptr; /* sorted by retrieveinarea() */
        *headptr = context;
    }
}

/* Put a context for each bottom crum under crumptr (and its right
   brothers) in the area at the head of *headptr, in no particular order:
   the caller sorts them (retrieveinarea()).  The area is made relative
   to the brothers' grasp once (relativearea()). */
void findcbcinarea2d(typecorecrum *crumptr, typedsp *offsetptr, tumbler *span1start,
                     tumbler *span1end, INT index1, tumbler *span2start, tumbler *span2end,
                     INT index2, typecontext **headptr, typebottomcruminfo *infoptr) {

    typerelarea area;
    bool qualifies;

    /* Fixed: any non-NULL infoptr aborted the server here (both build modes),
     * yet retrieverestricted() turns any non-NULL docisaptr into one.  No
     * current caller passes one (sporgl.c's homedoc restriction is disabled
     * with "FALSE &&"), but re-enabling that would have been a hard crash.
     * The restriction is implemented: sonqualifies2d() skips bottom crums
     * whose homedoc differs from infoptr->homedoc. */
    /* The apex, which has no brothers, is compared absolutely (at the
       origin the two are the same): its dsp may carry a point's role (the
       note in firstinsertionnd(), insertnd.c), which a compare with a
       relative bound would refuse. */
    if (isfullcrum(crumptr)) {
        if (crumqualifies2d(crumptr, offsetptr, span1start, span1end, index1, span2start, span2end,
                            index2, (type2dbottomcruminfo *)infoptr))
            findcbcinarea2dcrum(crumptr, offsetptr, span1start, span1end, index1, span2start,
                                span2end, index2, headptr, infoptr);
        return;
    }
    relativearea(&area, offsetptr, span1start, span1end, index1, span2start, span2end, index2);
    for (; crumptr; crumptr = getrightbro(crumptr)) {
        qualifies = sonqualifies2d(crumptr, &area, index1, index2, (type2dbottomcruminfo *)infoptr);
#if CHECK_ENF
        {
            uint64_t where = xustats.work[W_WHERE];

            if (qualifies != crumqualifies2d(crumptr, offsetptr, span1start, span1end, index1,
                                             span2start, span2end, index2,
                                             (type2dbottomcruminfo *)infoptr))
                gerror("findcbcinarea2d: relative to the grasp is elsewhere\n");
            xustats.work[W_WHERE] = where; /* the check's calls */
        }
#endif
        if (qualifies)
            findcbcinarea2dcrum(crumptr, offsetptr, span1start, span1end, index1, span2start,
                                span2end, index2, headptr, infoptr);
    }
}

/* Whether crumptr, at offset, lies in the area (absolutely; the check of
   findcbcinarea2d()'s relative sonqualifies2d() under CHECK_ENF). */
bool crumqualifies2d(typecorecrum *crumptr, typedsp *offset, tumbler *span1start, tumbler *span1end,
                     INT index1, tumbler *span2start, tumbler *span2end, INT index2,
                     type2dbottomcruminfo *infoptr) {
    INT startcmp, endcmp;
    /*foocrum("entering crumqualifies2d\n",crumptr);*/
    if ((crumptr->height == 0) && infoptr &&
        !tumblereq(&infoptr->homedoc, &(((type2dcbc *)crumptr)->c2dinfo.homedoc))) {
#if DEBUG_ENF
        fprintf(stderr, "mumble homedoc");
#endif
        /*foo("returningfalse case a");*/
        return (FALSE);
    }

    endcmp = iszerotumbler(span1end) ? TOMYRIGHT : whereoncrum(crumptr, offset, span1end, index1);
    if (endcmp <= /*=*/ONMYLEFTBORDER) {
        return (FALSE);
    }
    startcmp = whereoncrum(crumptr, offset, span1start, index1);
    if ((startcmp > THRUME /*&& endcmp > THRUME*/)) {
        /*foo("returningfalse case d");*/
        return (FALSE);
    }

    endcmp = iszerotumbler(span2end) ? TOMYRIGHT : whereoncrum(crumptr, offset, span2end, index2);
    if (endcmp < ONMYLEFTBORDER) /* <= was < 12/20/84 */ {
        /*foo("returningfalse case e");*/
        return (FALSE);
    }
    startcmp = whereoncrum(crumptr, offset, span2start, index2);
    if ((startcmp > THRUME /*&& endcmp > THRUME*/)) {
        /*foo("returningfalse case f");*/
        return (FALSE);
    }

    /*foo("crumqualifies2d returning TRUE\n");*/
    return (TRUE);
}

/* Put a context for each bottom crum under crumptr (and its right
   brothers) that meets the span at the head of *headptr: the list is in
   the reverse of the granfilade's order (retrieveinspan() turns it
   round).  The span is made relative to the node once (seqstart()), and
   each son compared with it by the running sum of its brothers' widths;
   the sons are in address order, so the walk stops at the first son
   that ends at or after the span's end. */
void findcbcinspanseq(typecorecrum *crumptr, typewid *offsetptr, tumbler *spanstart,
                      tumbler *spanend, typecontext **headptr) {

    typewid localoffset;
    typecontext *context;
    tumbler relstart, relend, sums[2];
    tumbler *sum = &sums[0], *next = &sums[1], *t;
    bool meets;

    movewisp(offsetptr, &localoffset);
    seqstart(&relstart, sum, &offsetptr->dsas[WIDTH], spanstart);
    tumblersub(spanend, &offsetptr->dsas[WIDTH], &relend);
    for (; crumptr; crumptr = getrightbro(crumptr)) {
        tumbleradd(sum, &crumptr->cwid.dsas[WIDTH], next);
        /* as crumintersectsspanseq(): not empty, and the span starts
           before the son's reach and ends after its grasp */
        xustats.work[W_WHERE] += 2;
        meets = !iszerotumbler(&crumptr->cwid.dsas[WIDTH]) && tumblercmp(&relstart, next) == LESS &&
                tumblercmp(&relend, sum) == GREATER;
#if CHECK_ENF
        tumbleradd(&offsetptr->dsas[WIDTH], sum, &localoffset.dsas[WIDTH]);
        if (meets != crumintersectsspanseq(crumptr, (tumbler *)&localoffset, spanstart, spanend))
            gerror("findcbcinspanseq: relative to the node is elsewhere\n");
        xustats.work[W_WHERE] -= 2; /* the check's calls */
#endif
        if (meets) {
            tumbleradd(&offsetptr->dsas[WIDTH], sum, &localoffset.dsas[WIDTH]);
            if (crumptr->height == 0) {
                /* Fixed: this used offsetptr (the offset of the FIRST
                 * sibling) instead of localoffset (this crum's), so every
                 * bottom crum after the first of its brothers got the wrong
                 * totaloffset.  Masked while MAXBCINLOAF was 1 (one
                 * granfilade bottom crum per loaf); since the fan-out by
                 * bytes (TODO 36a) a granfilade leaf holds many, and this is
                 * what keeps their offsets right. */
                context = makecontextfromcbc((typecbc *)crumptr, &localoffset);
                context->nextcontext = *headptr; /* reversed by retrieveinspan() */
                *headptr = context;
            }
            else {
                findcbcinspanseq(findleftson((typecuc *)crumptr), &localoffset, spanstart, spanend,
                                 headptr);
            }
        }
        if (tumblercmp(&relend, next) != GREATER)
            break; /* no later brother meets the span */
        t = sum;
        sum = next;
        next = t;
    }
}

/* sets grasp & reach from ptr & offset */
/*  reach may be NULL so that we won't set it */
void prologuend(typecorecrum *ptr, typedsp *offset, typedsp *grasp, typedsp *reach) {
    dspadd(offset, &ptr->cdsp, grasp, (INT)ptr->cenftype);
    if (reach)
        dspadd(grasp, &ptr->cwid, reach, (INT)ptr->cenftype);
}

#define intervalcmppart1(left, address)                                                            \
    cmp = tumblercmp((address), (left));                                                           \
    if (cmp == LESS)                                                                               \
        return (TOMYLEFT);                                                                         \
    else if (cmp == EQUAL)                                                                         \
        return (ONMYLEFTBORDER);

#define intervalcmppart2(right, address)                                                           \
    cmp = tumblercmp((address), (right));                                                          \
    if (cmp == LESS)                                                                               \
        return (THRUME);                                                                           \
    else if (cmp == EQUAL)                                                                         \
        return (ONMYRIGHTBORDER);                                                                  \
    else                                                                                           \
        return (TOMYRIGHT);

INT whereoncrum(/*speed up by subsuming intervalcmp*/
                typecorecrum *ptr, typewid *offset, tumbler *address,
                register INT index /* used when enftype == SPAN or POOM */
) {
    tumbler left, right;
    INT cmp;

    ++xustats.work[W_WHERE];
    switch (ptr->cenftype) {
        case GRAN:
            tumbleradd(&offset->dsas[WIDTH], &ptr->cwid.dsas[WIDTH], &right);
            return (intervalcmp(&offset->dsas[WIDTH], &right, address));
        case SPAN:
        case POOM:
            tumbleradd(&offset->dsas[index], &ptr->cdsp.dsas[index], &left);
            cmp = tumblercmp(address, &left);
            if (cmp == LESS) {
                return (TOMYLEFT);
            }
            else if (cmp == EQUAL) {
                return (ONMYLEFTBORDER);
            }
            tumbleradd(&left, &ptr->cwid.dsas[index], &right);
            cmp = tumblercmp(address, &right);
            if (cmp == LESS) {
                return (THRUME);
            }
            else if (cmp == EQUAL) {
                return (ONMYRIGHTBORDER);
            }
            else {
                return (TOMYRIGHT);
            }
        default:
            gerror("whereoncrum: bad enftype\n");
    }
    gerror("whereoncrum: can't get here either\n");
    return (0); /* for lint */
}

/* Where the knife, relative to the grasp of son's father, is on son, in
   dimension dim: whereoncrum() without its addition of the grasp to son's
   displacement, the knife having been made relative to the grasp once
   for all the sons (editdownpm(), findsontoinsertundernd()).  grasp + d compares with the knife as
   d with knife - grasp: tumbler addition is monotonic, and the difference
   is the displacement that takes the grasp to the knife (tumblersub(),
   docs/tumblers.md section 4).  Counted as a whereoncrum() call. */
INT whereonson(typecorecrum *son, tumbler *knife, INT dim) {
    tumbler right;
    INT cmp;

    ++xustats.work[W_WHERE];
    cmp = tumblercmp(knife, &son->cdsp.dsas[dim]);
    if (cmp == LESS)
        return (TOMYLEFT);
    if (cmp == EQUAL)
        return (ONMYLEFTBORDER);
    tumbleradd(&son->cdsp.dsas[dim], &son->cwid.dsas[dim], &right);
    cmp = tumblercmp(knife, &right);
    if (cmp == LESS)
        return (THRUME);
    if (cmp == EQUAL)
        return (ONMYRIGHTBORDER);
    return (TOMYRIGHT);
}

bool crumintersectsspanseq(typecorecrum *crumptr, tumbler *offsetptr, tumbler *spanstart,
                           tumbler *spanend) {
    if (iszerotumbler(&crumptr->cwid.dsas[WIDTH])) {
        return (FALSE);
    }
    return ((whereoncrum(crumptr, (typewid *)offsetptr, spanstart, WIDTH) < ONMYRIGHTBORDER) &&
            (whereoncrum(crumptr, (typewid *)offsetptr, spanend, WIDTH) > /*=*/ONMYLEFTBORDER));
}
