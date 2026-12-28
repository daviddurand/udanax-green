/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

/* Routines for comparing versions --- lower level */

#include "xanadu.h"

/* spanintersection(a, b, c): c = the part of span a that is in span b
   (spans of one kind, as tumblers); FALSE, c zero, if they do not overlap. */
bool spanintersection(typespan *aptr, typespan *bptr, typespan *cptr) {
    tumbler aend, bend;

    tumblerclear(&cptr->stream);
    tumblerclear(&cptr->width);
    tumbleradd(&bptr->stream, &bptr->width, &bend);
    if (tumblercmp(&aptr->stream, &bend) >= EQUAL)
        return (FALSE);
    tumbleradd(&aptr->stream, &aptr->width, &aend);
    if (tumblercmp(&bptr->stream, &aend) >= EQUAL)
        return (FALSE);
    /* these following assignments are clearly wrong 12/4/84 */
    switch (tumblercmp(&aptr->stream, &bptr->stream)) {
        case EQUAL: /* this ones probably ok*/
            movetumbler(&aptr->stream, &cptr->stream);
            switch (tumblercmp(&aend, &bend)) {
                case EQUAL:
                case LESS:
                    movetumbler(&aptr->width, &cptr->width);
                    break;
                case GREATER:
                    movetumbler(&bptr->width, &cptr->width);
            }
            break;
        case GREATER:
            movetumbler(&aptr->stream, &cptr->stream);
            switch (tumblercmp(&aend, &bend)) {
                case EQUAL:
                case LESS: /*ok*/
                    movetumbler(&aptr->width, &cptr->width);
                    break;
                case GREATER: /*????*/
                    tumblersub(&bend, &aptr->stream, &cptr->width);
            }
            break;
        case LESS:
            movetumbler(&bptr->stream, &cptr->stream);
            switch (tumblercmp(&aend, &bend)) {
                case EQUAL:
                case GREATER: /*ok*/
                    movetumbler(&bptr->width, &cptr->width);
                    break;
                case LESS: /*???*/
                    tumblersub(&aend, &bptr->stream, &cptr->width);
            }
    }
#if DEBUG_LINKS
    foospan("in spanintersection \n aspan = ", aptr);
    foospan("\n bspan = ", bptr);
    foospan("\n cspan = ", cptr);
#endif
    return (TRUE);
}

/* A piece of a version: a V-span of a document and the I-span it shows
   (the same number of units), cut out of one POOM bottom crum by the
   V-span asked about. */
struct versionpiece {
    struct versionpiece *next;
    typeisa *doc;
    typespan v, i;
};

/* The pieces of the content of `specset`, a list of V-specs; I-span items
   are ignored (there is no V-position to report for them).  The V-spans
   asked about in each document are merged first, so that content asked
   about twice is one piece.  A document that is not open for reading, or
   does not exist, fails the request (requireorgl()). */
static bool versionpieces(typetask *taskptr, typespecset specset, struct versionpiece **listptr) {
    typeorgl orgl;
    typevspec *docs = NULL, *doc, **docptr;
    typespan *vs, vone;
    typecontext *context, *c;
    struct versionpiece *piece;

    *listptr = NULL;
    for (; specset; specset = (typespecset)((typeitemheader *)specset)->next) {
        if (((typeitemheader *)specset)->itemid != VSPECID)
            continue;
        for (docptr = &docs; *docptr; docptr = &(*docptr)->next) {
            if (tumblereq(&(*docptr)->docisa, &((typevspec *)specset)->docisa))
                break;
        }
        if (!*docptr) {
            *docptr = (typevspec *)taskalloc(taskptr, sizeof(typevspec));
            (*docptr)->itemid = VSPECID;
            (*docptr)->next = NULL;
            movetumbler(&((typevspec *)specset)->docisa, &(*docptr)->docisa);
            (*docptr)->vspanset = NULL;
        }
        for (vs = ((typevspec *)specset)->vspanset; vs; vs = vs->next) {
            if (!iszerotumbler(&vs->width))
                addtospanset(taskptr, &(*docptr)->vspanset, vs, VSPANID);
        }
    }
    for (doc = docs; doc; doc = doc->next) {
        orgl = requireorgl(taskptr, &doc->docisa, READBERT, "document");
        for (vs = doc->vspanset; vs; vs = vs->next) {
            vone = *vs;
            vone.next = NULL;
            context =
                retrieverestricted((typecuc *)orgl, &vone, V, (typespan *)NULL, I, (typeisa *)NULL);
            for (c = context; c; c = c->nextcontext) {
                piece = (struct versionpiece *)taskalloc(taskptr, sizeof(struct versionpiece));
                piece->doc = &doc->docisa;
                context2span(c, &vone, V, &piece->v, V);
                context2span(c, &vone, V, &piece->i, I);
                if (iszerotumbler(&piece->v.width) || iszerotumbler(&piece->i.width))
                    continue;
                piece->next = *listptr;
                *listptr = piece;
            }
            contextfree(context);
        }
    }
    return (TRUE);
}

/* A pair before merging: doc1 start1 and doc2 start2 are the same content,
   width long. */
struct rawpair {
    typeisa *doc1, *doc2;
    tumbler start1, start2, width;
};

static int comparerawpairs(const void *a, const void *b) {
    const struct rawpair *p = a, *q = b;
    INT cmp;

    if ((cmp = tumblercmp(p->doc2, q->doc2)) != EQUAL ||
        (cmp = tumblercmp((tumbler *)&p->start2, (tumbler *)&q->start2)) != EQUAL ||
        (cmp = tumblercmp(p->doc1, q->doc1)) != EQUAL ||
        (cmp = tumblercmp((tumbler *)&p->start1, (tumbler *)&q->start1)) != EQUAL ||
        (cmp = tumblercmp((tumbler *)&p->width, (tumbler *)&q->width)) != EQUAL)
        return (cmp == LESS ? -1 : 1);
    return (0);
}

/* The common part of two pieces, if any, as a raw pair. */
static bool pairofpieces(struct versionpiece *p1, struct versionpiece *p2, struct rawpair *pair) {
    typespan common;
    tumbler end;
    INT off1, off2, n;

    if (!spanintersection(&p1->i, &p2->i, &common))
        return (FALSE);
    off1 = tumblerintdiff(&common.stream, &p1->i.stream);
    off2 = tumblerintdiff(&common.stream, &p2->i.stream);
    tumbleradd(&common.stream, &common.width, &end);
    n = tumblerintdiff(&end, &common.stream);
    pair->doc1 = p1->doc;
    pair->doc2 = p2->doc;
    tumblerincrement(&p1->v.stream, 0, off1, &pair->start1);
    tumblerincrement(&p2->v.stream, 0, off2, &pair->start2);
    tumblerincrement(&pair->start1, 0, n, &end);
    tumblersub(&end, &pair->start1, &pair->width);
    return (TRUE);
}

/* SHOWRELATIONOF2VERSIONS: every piece of content common to the two
   specsets, at every position it has in each (within the V-spans asked
   about), as pairs (doc1.0.vpos1, doc2.0.vpos2, width) ordered by the second
   position (document, then V-position), then the first; pairs that are
   sequential in both documents are merged.  I-span items are ignored.
   Fixed (the whole pairing is new; behaviour changes):
   - restrictvspecsetovercommonispans() advanced its specset parameter in
     the inner loop, so only the first common I-span was looked at (masked
     because the conversion followed the I-span chain), and the pairing
     walked the two restricted V-span lists in step assuming one position per
     piece: content that appears twice in a version was mispaired or lost;
   - the pair widths were not clipped to what remained of the I-span;
   - a document of the specsets without common content got a spec with no
     V-spans, which intersectspansets() aborted on;
   - an I-span item was read as a V-spec, its stream as the document, and an
     unknown "document" aborted the backend.
   Now each specset is cut into pieces (POOM crums within the V-spans asked
   about) and every pair of pieces with common I-addresses gives a pair. */
bool showrelationof2specsets(typetask *taskptr, typespecset version1, typespecset version2,
                             typespanpairset *relation) {
    struct versionpiece *pieces1, *pieces2, *p1, *p2;
    struct rawpair *pairs, pair;
    tumbler end1, end2;
    typespanpairset *tail;
    INT n, m, k, j;

    *relation = NULL;
    if (!versionpieces(taskptr, version1, &pieces1) || !versionpieces(taskptr, version2, &pieces2))
        return (FALSE);
    n = 0;
    for (p1 = pieces1; p1; p1 = p1->next) {
        for (p2 = pieces2; p2; p2 = p2->next) {
            if (pairofpieces(p1, p2, &pair))
                ++n;
        }
    }
    if (n == 0)
        return (TRUE);
    pairs = (struct rawpair *)taskalloc(taskptr, n * (INT)sizeof(struct rawpair));
    k = 0;
    for (p1 = pieces1; p1; p1 = p1->next) {
        for (p2 = pieces2; p2; p2 = p2->next) {
            if (pairofpieces(p1, p2, &pairs[k]))
                ++k;
        }
    }
    qsort(pairs, (size_t)n, sizeof(struct rawpair), comparerawpairs);
    /* Merge each pair into an earlier one that it continues in both
       documents (not only the one just before: in sorted order, the
       continuation of a pair may come after others). */
    m = 0;
    for (k = 0; k < n; ++k) {
        for (j = 0; j < m; ++j) {
            if (tumblereq(pairs[j].doc1, pairs[k].doc1) &&
                tumblereq(pairs[j].doc2, pairs[k].doc2)) {
                tumbleradd(&pairs[j].start1, &pairs[j].width, &end1);
                tumbleradd(&pairs[j].start2, &pairs[j].width, &end2);
                if (tumblereq(&end1, &pairs[k].start1) && tumblereq(&end2, &pairs[k].start2))
                    break;
            }
        }
        if (j < m)
            tumbleradd(&pairs[j].width, &pairs[k].width, &pairs[j].width);
        else
            pairs[m++] = pairs[k];
    }
    tail = relation;
    for (k = 0; k < m; ++k) {
        *tail = makespanpair(taskptr, pairs[k].doc1, &pairs[k].start1, pairs[k].doc2,
                             &pairs[k].start2, &pairs[k].width);
        (*tail)->nextspanpair = NULL;
        tail = &(*tail)->nextspanpair;
    }
#if DEBUG_LINKS
    if (debug)
        dumpspanpairset(*relation);
#endif
    return (TRUE);
}

typespanpair *makespanpair(typetask *taskptr, tumbler *doc1, tumbler *start1, tumbler *doc2,
                           tumbler *start2, tumbler *width) {
    typespanpair *spanpair;

    spanpair = (typespanpair *)taskalloc(taskptr, sizeof(typespanpair));
    docidandvstream2tumbler(doc1, start1, &spanpair->stream1);
    docidandvstream2tumbler(doc2, start2, &spanpair->stream2);
    movetumbler(width, &spanpair->widthofspan);
    return (spanpair);
}
