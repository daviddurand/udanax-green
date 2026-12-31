/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

/* Routines for comparing versions --- lower level */

#include <assert.h>
#include "xanadu.h"
#include "stats.h"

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

/* An item of a specset while its V-specs are grouped by document: a V-span
   of the V-spec number `order`, or (span NULL) the V-spec itself, so that a
   document asked about with no V-span of any width is still required. */
struct specentry {
    typeisa *doc;
    typespan *span;
    INT order;
};

static int comparespecentries(const void *a, const void *b) {
    const struct specentry *p = a, *q = b;
    INT cmp;

    if ((cmp = tumblercmp(p->doc, q->doc)) != EQUAL)
        return (cmp == LESS ? -1 : 1);
    if (!p->span != !q->span) /* the V-spec markers first */
        return (p->span ? 1 : -1);
    if (p->span && (cmp = tumblercmp(&p->span->stream, &q->span->stream)) != EQUAL)
        return (cmp == LESS ? -1 : 1);
    return ((p->order > q->order) - (p->order < q->order));
}

/* A document of a specset and the V-spans asked about in it, merged. */
struct specdoc {
    typeisa *doc;
    typespanset vspans;
    INT first; /* the number of its first V-spec in the specset */
};

static int comparespecdocs(const void *a, const void *b) {
    const struct specdoc *p = a, *q = b;

    return ((p->first > q->first) - (p->first < q->first));
}

/* The pieces of the content of `specset`, a list of V-specs; I-span items
   are ignored (there is no V-position to report for them).  The V-spans
   asked about in each document are merged first (where they overlap or
   touch), so that content asked about twice is one piece: all of them are
   sorted by document and V-position and merged in one pass.  A document
   that is not open for reading, or does not exist, fails the request
   (requireorgl()); the documents are required in the order of their first
   V-spec.  *countptr is the number of pieces. */
static bool versionpieces(typetask *taskptr, typespecset specset, struct versionpiece **listptr,
                          INT *countptr) {
    typeorgl orgl;
    typespecset s;
    typevspec *vspec;
    typespan *vs, *a, vone;
    typespanset *tail;
    typecontext *context, *c;
    struct versionpiece *piece;
    struct specentry *entries;
    struct specdoc *docs;
    tumbler aend, bend;
    INT nentries, ndocs, nvspecs, e, d;

    *listptr = NULL;
    *countptr = 0;
    nentries = 0;
    for (s = specset; s; s = (typespecset)((typeitemheader *)s)->next) {
        if (((typeitemheader *)s)->itemid != VSPECID)
            continue;
        ++nentries;
        for (vs = ((typevspec *)s)->vspanset; vs; vs = vs->next) {
            if (!iszerotumbler(&vs->width))
                ++nentries;
        }
    }
    if (nentries == 0)
        return (TRUE);
    entries = (struct specentry *)taskalloc(taskptr, nentries * (INT)sizeof(struct specentry));
    e = 0;
    nvspecs = 0;
    for (s = specset; s; s = (typespecset)((typeitemheader *)s)->next) {
        if (((typeitemheader *)s)->itemid != VSPECID)
            continue;
        vspec = (typevspec *)s;
        entries[e].doc = &vspec->docisa;
        entries[e].span = NULL;
        entries[e++].order = nvspecs;
        for (vs = vspec->vspanset; vs; vs = vs->next) {
            if (iszerotumbler(&vs->width))
                continue;
            entries[e].doc = &vspec->docisa;
            entries[e].span = vs;
            entries[e++].order = nvspecs;
        }
        ++nvspecs;
    }
    assert(e == nentries);
    qsort(entries, (size_t)nentries, sizeof(struct specentry), comparespecentries);
    /* Each document's entries now begin with its V-spec markers (the first
       of them the lowest numbered), then its V-spans by V-position, which
       are merged as addtospanset() would. */
    docs = (struct specdoc *)taskalloc(taskptr, nvspecs * (INT)sizeof(struct specdoc));
    ndocs = 0;
    a = NULL;
    tail = NULL;
    for (e = 0; e < nentries; ++e) {
        if (ndocs == 0 || !tumblereq(docs[ndocs - 1].doc, entries[e].doc)) {
            assert(!entries[e].span);
            docs[ndocs].doc = entries[e].doc;
            docs[ndocs].vspans = NULL;
            docs[ndocs].first = entries[e].order;
            tail = &docs[ndocs++].vspans;
            a = NULL;
        }
        if (!entries[e].span)
            continue;
        if (a) {
            tumbleradd(&a->stream, &a->width, &aend);
            if (tumblercmp(&entries[e].span->stream, &aend) != GREATER) {
                tumbleradd(&entries[e].span->stream, &entries[e].span->width, &bend);
                tumblermax(&aend, &bend, &aend);
                tumblersub(&aend, &a->stream, &a->width);
                continue;
            }
        }
        a = (typespan *)taskalloc(taskptr, sizeof(typespan));
        *a = *entries[e].span;
        a->itemid = VSPANID;
        a->next = NULL;
        *tail = a;
        tail = &a->next;
    }
    qsort(docs, (size_t)ndocs, sizeof(struct specdoc), comparespecdocs);
    for (d = 0; d < ndocs; ++d) {
        orgl = requireorgl(taskptr, docs[d].doc, READBERT, "document");
        for (vs = docs[d].vspans; vs; vs = vs->next) {
            vone = *vs;
            vone.next = NULL;
            context =
                retrieverestricted((typecuc *)orgl, &vone, V, (typespan *)NULL, I, (typeisa *)NULL);
            for (c = context; c; c = c->nextcontext) {
                piece = (struct versionpiece *)taskalloc(taskptr, sizeof(struct versionpiece));
                piece->doc = docs[d].doc;
                context2span(c, &vone, V, &piece->v, V);
                context2span(c, &vone, V, &piece->i, I);
                if (iszerotumbler(&piece->v.width) || iszerotumbler(&piece->i.width))
                    continue;
                piece->next = *listptr;
                *listptr = piece;
                ++*countptr;
            }
            contextfree(context);
        }
    }
    return (TRUE);
}

/* A pair before merging: doc1 start1 and doc2 start2 are the same content,
   width long.  `merged`: it continues another pair, and has been added to
   it. */
struct rawpair {
    typeisa *doc1, *doc2;
    tumbler start1, start2, width;
    bool merged;
};

/* The order of the answer: by the second position, then the first. */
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

/* The order of the table of starts: by the documents, then the first
   position, then the second. */
static int comparestarts(typeisa *doc1, typeisa *doc2, tumbler *start1, tumbler *start2,
                         const struct rawpair *q) {
    INT cmp;

    if ((cmp = tumblercmp(doc1, q->doc1)) != EQUAL || (cmp = tumblercmp(doc2, q->doc2)) != EQUAL ||
        (cmp = tumblercmp(start1, (tumbler *)&q->start1)) != EQUAL ||
        (cmp = tumblercmp(start2, (tumbler *)&q->start2)) != EQUAL)
        return (cmp == LESS ? -1 : 1);
    return (0);
}

static int comparerawpairstarts(const void *a, const void *b) {
    struct rawpair *p = *(struct rawpair *const *)a;

    return (comparestarts(p->doc1, p->doc2, &p->start1, &p->start2, *(struct rawpair *const *)b));
}

/* The pair in starts[0 .. n-1] (sorted by comparerawpairstarts()) that
   starts at start1 in doc1 and start2 in doc2, or NULL. */
static struct rawpair *findstart(struct rawpair **starts, INT n, typeisa *doc1, typeisa *doc2,
                                 tumbler *start1, tumbler *start2) {
    INT lo = 0, hi = n, mid;
    int cmp;

    while (lo < hi) {
        mid = lo + (hi - lo) / 2;
        cmp = comparestarts(doc1, doc2, start1, start2, starts[mid]);
        if (cmp == 0)
            return (starts[mid]);
        if (cmp < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return (NULL);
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
    pair->merged = FALSE;
    return (TRUE);
}

/* A piece in the sweep: which specset it is of (0 or 1) and the end of its
   I-span. */
struct sweepitem {
    struct versionpiece *piece;
    tumbler iend;
    INT side;
};

static int comparesweepitems(const void *a, const void *b) {
    const struct sweepitem *p = a, *q = b;
    INT cmp;

    cmp = tumblercmp(&p->piece->i.stream, &q->piece->i.stream);
    return (cmp == EQUAL ? 0 : cmp == LESS ? -1 : 1);
}

/* Sweep the pieces of both specsets (items[0 .. n-1], sorted by I-start)
   and give every pair of pieces, one of each, whose I-spans overlap.  Each
   specset has a list of the pieces met so far that may still overlap a
   later one (active[side], room for all its pieces); a piece is paired with
   the active pieces of the other side whose I-span reaches past its start
   (they start at or before it, so they overlap it), and the others are
   dropped from that list: no later piece starts before their end.  So every
   piece examined either gives a pair or is dropped, once.  Fills pairs[]
   unless it is NULL; returns the number of pairs. */
static INT sweeppieces(struct sweepitem *items, INT n, struct sweepitem **active[2],
                       struct rawpair *pairs) {
    INT nactive[2] = {0, 0}, k = 0, x, j, kept, other;
    struct sweepitem *it, *y;
    struct rawpair pair;
    bool common;

    for (x = 0; x < n; ++x) {
        it = &items[x];
        other = 1 - it->side;
        kept = 0;
        for (j = 0; j < nactive[other]; ++j) {
            y = active[other][j];
            ++xustats.relationsteps;
            if (tumblercmp(&y->iend, &it->piece->i.stream) != GREATER)
                continue; /* ends at or before it: dropped */
            active[other][kept++] = y;
            common = it->side == 0 ? pairofpieces(it->piece, y->piece, pairs ? &pairs[k] : &pair)
                                   : pairofpieces(y->piece, it->piece, pairs ? &pairs[k] : &pair);
            assert(common); /* they overlap */
            if (common)
                ++k;
        }
        nactive[other] = kept;
        active[it->side][nactive[it->side]++] = it;
    }
    return (k);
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
   Each specset is cut into pieces (POOM crums within the V-spans asked
   about); the pieces of both are sorted by I-start and swept together
   (sweeppieces()), so that only pieces with common I-addresses meet, each
   such pair giving a raw pair.  The raw pairs are sorted into the order of
   the answer, and each one that continues another in both documents (starts
   where it ends) is added to it, found in a table of the starts (sorted,
   searched by halving).  Each position in doc1 and in doc2 is in one piece
   of each specset, so a pair of positions is in at most one raw pair: no
   two raw pairs start (or end) at the same place, and a pair continues at
   most one other.  A continuation starts later in doc2, so it comes after
   the pair it continues: each pair not merged into an earlier one begins a
   pair of the answer, which takes in its continuations one after another.
   O(P log P + K log K) for P pieces and K raw pairs (it compared every
   piece with every other and merged by scanning all earlier pairs:
   docs/history/algorithms.md). */
bool showrelationof2specsets(typetask *taskptr, typespecset version1, typespecset version2,
                             typespanpairset *relation) {
    struct versionpiece *pieces1, *pieces2, *p;
    struct sweepitem *items, **active[2];
    struct rawpair *pairs, **starts, *next, merged;
    tumbler end1, end2;
    typespanpairset *tail;
    INT n1, n2, n, k, j;

    *relation = NULL;
    if (!versionpieces(taskptr, version1, &pieces1, &n1) ||
        !versionpieces(taskptr, version2, &pieces2, &n2))
        return (FALSE);
    if (n1 == 0 || n2 == 0)
        return (TRUE);
    n = n1 + n2;
    items = (struct sweepitem *)taskalloc(taskptr, n * (INT)sizeof(struct sweepitem));
    active[0] = (struct sweepitem **)taskalloc(taskptr, n1 * (INT)sizeof(struct sweepitem *));
    active[1] = (struct sweepitem **)taskalloc(taskptr, n2 * (INT)sizeof(struct sweepitem *));
    j = 0;
    for (p = pieces1; p; p = p->next, ++j) {
        items[j].piece = p;
        items[j].side = 0;
        tumbleradd(&p->i.stream, &p->i.width, &items[j].iend);
    }
    for (p = pieces2; p; p = p->next, ++j) {
        items[j].piece = p;
        items[j].side = 1;
        tumbleradd(&p->i.stream, &p->i.width, &items[j].iend);
    }
    assert(j == n);
    qsort(items, (size_t)n, sizeof(struct sweepitem), comparesweepitems);
    if ((k = sweeppieces(items, n, active, NULL)) == 0)
        return (TRUE);
    pairs = (struct rawpair *)taskalloc(taskptr, k * (INT)sizeof(struct rawpair));
    j = sweeppieces(items, n, active, pairs);
    assert(j == k);
    qsort(pairs, (size_t)k, sizeof(struct rawpair), comparerawpairs);
    starts = (struct rawpair **)taskalloc(taskptr, k * (INT)sizeof(struct rawpair *));
    for (j = 0; j < k; ++j)
        starts[j] = &pairs[j];
    qsort(starts, (size_t)k, sizeof(struct rawpair *), comparerawpairstarts);
    tail = relation;
    for (j = 0; j < k; ++j) {
        if (pairs[j].merged)
            continue;
        merged = pairs[j];
        for (;;) {
            tumbleradd(&merged.start1, &merged.width, &end1);
            tumbleradd(&merged.start2, &merged.width, &end2);
            ++xustats.relationsteps;
            if (!(next = findstart(starts, k, merged.doc1, merged.doc2, &end1, &end2)))
                break;
            assert(!next->merged && next > &pairs[j]);
            next->merged = TRUE;
            tumbleradd(&merged.width, &next->width, &merged.width);
        }
        *tail = makespanpair(taskptr, merged.doc1, &merged.start1, merged.doc2, &merged.start2,
                             &merged.width);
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
