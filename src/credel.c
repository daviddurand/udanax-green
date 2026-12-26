/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* credel.d -  enfilade creation and deletion routines */
#include <assert.h>
#include "xanadu.h"
#include "settings.h"
#include "enf.h"
#include "alloc.h"
#include "stats.h"

typecorecrum *allcrums; /* every crum in memory: circular, through nextcrum / prevcrum */
INT ingrimreaper = FALSE;
static INT crumnumber = 0;
static typecuc *candidates; /* the reaper's clock hand (see grimlyreap()); NULL if none */
static INT ncandidates;

INT reservnumber = 0;

INT *eallocwithtag(unsigned nbytes, tagtype tag) {
    char *ret;
    if (tag == CBCTAG || tag == CUCTAG) {
        ret = (char *)ealloc(nbytes);
    }
    else {
        /* Fixed: the malloc() result was not checked (a NULL + TAGSLOTSIZE
           pointer was then written through). */
        ret = (char *)malloc(nbytes + TAGSLOTSIZE);
        if (ret == NULL)
            gerror("eallocwithtag: out of memory\n");
        ret += TAGSLOTSIZE;
    }
    *(ret - TAGSLOTSIZE) = tag;
    return ((INT *)ret);
}

/*
 * Crum memory: each crum is its own malloc() block, preceded by a HEADER
 * that records its size class (in HEADER units, header included); a freed
 * crum goes onto the queue of its size class and is reused for the next
 * crum of that size (small, common sizes; larger blocks are free()d).
 * crumbytesinuse counts the blocks in use (not the queued ones).  During a
 * request it only grows (up to memory.crum_max, beyond which the request
 * fails); after each request reaptobudget() frees crums down to
 * memory.crum_budget.
 * Fixed: crums came from arenas of our own (alloc.c), whose size was what
 * made the reaper run; the arenas hid crum memory from AddressSanitizer (a
 * crum used after it was freed went unnoticed) and limited pools to 32 bits.
 * Fixed: the queues hid it too -- a freed crum went onto a queue, not back
 * to malloc, so ASan could not see it used after it was freed.  Built with
 * AddressSanitizer (make sanitize), every crum is now malloc()ed and
 * free()d.
 */
#include "queues.h"
#if defined(__SANITIZE_ADDRESS__)
#define XU_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define XU_ASAN 1
#endif
#endif
#ifndef XU_ASAN
#define XU_ASAN 0
#endif
#define MAXALLOCQUEUEARRAY (XU_ASAN ? 0 : 500)
static struct queue allocqueuearray[500];
static size_t crumbytesinuse;
static size_t crumbytespeak; /* the most since crummemoryresetpeak() */

size_t crummemoryinuse(void) {
    return crumbytesinuse;
}

size_t crummemorypeak(void) {
    return crumbytespeak;
}

void crummemoryresetpeak(void) {
    crumbytespeak = crumbytesinuse;
}

INT *ealloc(/* with tag*/
            unsigned nbytes) {
    size_t units = 1 + (nbytes + TAGSLOTSIZE + sizeof(HEADER) - 1) / sizeof(HEADER);
    size_t need = units * sizeof(HEADER);
    HEADER *h;
    char *ret;

    /* No reaping here: a request may have modified crums, and writing them
       out mid-request is what TODO 2 removed (docs/storage.md).  Memory
       grows during a request; reaptobudget() trims it after the request's
       checkpoint, when reaping only frees.  (This reaped -- writing crums
       out -- whenever memory.crum_budget was exceeded.) */
    if (crummaxbytes > 0 && crumbytesinuse + need > (size_t)crummaxbytes)
        xu_fail(XU_ELIMIT, "crum memory limit (memory.crum_max = %lld bytes) reached",
                crummaxbytes);
    if (units - 1 < MAXALLOCQUEUEARRAY && (ret = (char *)qremove(&allocqueuearray[units - 1]))) {
        h = (HEADER *)ret - 1;
    }
    else {
        if (!(h = malloc(need)))
            gerror("ealloc: out of memory\n");
        h->s.ptr = NULL;
        h->s.size = units;
        ret = (char *)(h + 1);
    }
    crumbytesinuse += need;
    if (crumbytesinuse > crumbytespeak)
        crumbytespeak = crumbytesinuse;
    *(tagtype *)ret = 0;
    return (INT *)(ret + TAGSLOTSIZE);
}

void efree(/* with tag */
           char *ptr) {
    HEADER *h;

    if (*(ptr - TAGSLOTSIZE) == CBCTAG || *(ptr - TAGSLOTSIZE) == CUCTAG) {
        h = (HEADER *)(ptr - TAGSLOTSIZE) - 1;
        crumbytesinuse -= h->s.size * sizeof(HEADER);
        if (h->s.size - 1 < MAXALLOCQUEUEARRAY)
            qpush(&allocqueuearray[h->s.size - 1], (struct queue *)(ptr - TAGSLOTSIZE));
        else
            free(h);
    }
    else {
        free(ptr - TAGSLOTSIZE);
    }
}
/*
 * The text of a text crum (typegrantext, enf.h) is its own allocation of
 * exactly its length, counted as crum memory like the crum itself, and
 * freed with it (freecrum()).
 */
static void crumtextaccount(size_t oldlength, size_t newlength) {
    if (newlength > oldlength && crummaxbytes > 0 &&
        crumbytesinuse + (newlength - oldlength) > (size_t)crummaxbytes)
        xu_fail(XU_ELIMIT, "crum memory limit (memory.crum_max = %lld bytes) reached",
                crummaxbytes);
    crumbytesinuse = crumbytesinuse - oldlength + newlength;
    if (crumbytesinuse > crumbytespeak)
        crumbytespeak = crumbytesinuse;
}

/* ptr's text becomes the length bytes at text (copied). */
void crumtextset(typecbc *ptr, const char *text, unsigned length) {
    typegrantext *t = &ptr->cinfo.granstuff.textstuff;
    char *p = NULL;

    if (length > GRANTEXTLENGTH)
        gerror("crumtextset: text crum too long\n");
    crumtextaccount(t->textlength, length);
    if (length > 0) {
        if (!(p = malloc(length)))
            gerror("crumtextset: out of memory\n");
        movmem(text, p, length);
    }
    free(t->textstring);
    t->textstring = p;
    t->textlength = length;
}

/* Append the length bytes at text to ptr's text. */
void crumtextappend(typecbc *ptr, const char *text, unsigned length) {
    typegrantext *t = &ptr->cinfo.granstuff.textstuff;
    char *p;

    if (length == 0)
        return;
    if (t->textlength + length > GRANTEXTLENGTH)
        gerror("crumtextappend: text crum too long\n");
    crumtextaccount(t->textlength, t->textlength + length);
    if (!(p = realloc(t->textstring, t->textlength + length)))
        gerror("crumtextappend: out of memory\n");
    movmem(text, p + t->textlength, length);
    t->textstring = p;
    t->textlength += length;
}

void initgrimreaper(void) {
    allcrums = NULL;
    candidates = NULL;
    ncandidates = 0;
}

/*
 * The grim reaper by node (docs/storage.md 2.8, TODO 35).  The unit of
 * reaping is a node: the sons of an upper crum, which loaffree() frees and
 * findleftson() reads back, or for a POOM apex its whole orgl, which
 * orglfree() frees and fetchorglgr() reads back.  A node's data lives in its
 * father (typecuc): busysons counts the sons with something in memory below
 * them (crumhasnode()), and a node can be freed only when that count is 0,
 * since freeing a son would free what is below it.  Such nodes are the
 * candidates, kept on a circular list (nodenext / nodeprev); freeing one
 * lowers its father's count, which may make the father a candidate.  So a
 * reap costs the nodes it frees, whatever the fan-out or the memory size.
 *
 * The order is a clock: descending into a node (findleftson(),
 * getleftson()) sets its reference bit, and the reaper's hand, going round
 * the candidates, clears a set bit and passes on (a second chance) and
 * frees the first node whose bit is clear.  A node that becomes a candidate
 * joins just behind the hand, so it is looked at last.
 *
 * The counts are kept where sons come and go: adopt(), disownnomodify()
 * and transferloaf() (genf.c), the brothers' merges in recombine.c
 * (nodemerge()), inorgl() and orglfree() for orgls; freecrum() takes a
 * freed node off the list.  checkreapernodes() (CHECK_ALLOC) recounts them.
 */
/* Something in memory hangs below this crum (as a son of its father): its
   sons, or, for an orgl crum of the granfilade, its orgl. */
bool crumhasnode(typecorecrum *ptr) {
    if (ptr->height > 0)
        return ((typecuc *)ptr)->leftson != NULL;
    return ptr->cenftype == GRAN && ((typecbc *)ptr)->cinfo.infotype == GRANORGL &&
           ((typecbc *)ptr)->cinfo.granstuff.orglstuff.orglincore;
}

static bool ispoomapex(typecuc *ptr) {
    return ptr->isapex && ptr->cenftype == POOM;
}

/* Whether ptr's node belongs on the candidate list: nothing in memory below
   its sons, and something to free -- its sons, or a POOM apex's orgl. */
static bool iscandidate(typecuc *ptr) {
    return ptr->busysons == 0 && (ptr->leftson || ispoomapex(ptr));
}

static void nodeunlink(typecuc *ptr) {
    if (ptr->nodenext == ptr) {
        candidates = NULL;
    }
    else {
        if (candidates == ptr)
            candidates = ptr->nodenext;
        ptr->nodenext->nodeprev = ptr->nodeprev;
        ptr->nodeprev->nodenext = ptr->nodenext;
    }
    ptr->nodenext = ptr->nodeprev = NULL;
    --ncandidates;
}

/* Put ptr's node on the candidate list (just behind the hand) or take it
   off, as iscandidate() now says. */
void nodeupdate(typecuc *ptr) {
    bool want = iscandidate(ptr);

    if (want && !ptr->nodenext) {
        if (candidates) {
            ptr->nodenext = candidates;
            ptr->nodeprev = candidates->nodeprev;
            candidates->nodeprev->nodenext = ptr;
            candidates->nodeprev = ptr;
        }
        else {
            candidates = ptr->nodenext = ptr->nodeprev = ptr;
        }
        ++ncandidates;
    }
    else if (!want && ptr->nodenext) {
        nodeunlink(ptr);
    }
}

/* One of father's sons gained (delta 1) or lost (-1) what hangs below it. */
void nodebusysons(typecuc *father, INT delta) {
    father->busysons += delta;
    assert(father->busysons >= 0 && father->busysons <= father->numberofsons);
    nodeupdate(father);
}

/* ptr has just gained its first son in memory (sonsin) or lost its last
   (!sonsin): it counts in its father's busysons.  A POOM apex counts in
   its father through its orgl crum's orglincore instead (inorgl(),
   orglfree()), and the other apexes have no father. */
void nodesonschanged(typecuc *ptr, bool sonsin) {
    typecuc *father;

    if (sonsin)
        ptr->referenced = TRUE;
    if (!ptr->isapex && (father = weakfindfather(ptr)))
        nodebusysons(father, sonsin ? 1 : -1);
    nodeupdate(ptr);
}

/* recombine.c spliced from's sons onto into's (from is freed next): their
   counts go with them.  from's leftson still points at them, so disowning
   from still finds it busy and corrects its father's count. */
void nodemerge(typecuc *into, typecuc *from) {
    into->busysons += from->busysons;
    from->busysons = 0;
    nodeupdate(into);
}

/* The node of ptr may be freed now: unmodified (between requests every
   crum is, and the reaper may not write), not reserved, and nothing in it
   reserved.  Reservations exist only during a request (reservnumber), so
   the test that climbs to the apex for a pinned orgl and scans the sons
   runs only then; between requests this is O(1). */
static bool isreapable(typecuc *ptr) {
    typecorecrum *p;

    if (ptr->modified || ptr->reserved)
        return FALSE;
    if (ispoomapex(ptr) && !ptr->leftbroorfather)
        return FALSE; /* a new orgl not yet in the granfilade */
    if (reservnumber == 0)
        return TRUE;
    /* Nothing in an enfilade whose apex is reserved (an orgl a request is
       using, pinorgl()), nor an orgl whose granfilade crum is reserved (by a
       request working next to it, e.g. insertseq(); orglwritepart2()'s
       reserve() of that crum then aborted). */
    for (p = (typecorecrum *)ptr; p && !p->isapex; p = (typecorecrum *)weakfindfather(p))
        ;
    if (p && p->reserved)
        return FALSE;
    if (ispoomapex(ptr) && ptr->leftbroorfather->reserved)
        return FALSE;
    for (p = ptr->leftson; p; p = p->rightbro) {
        if (p->reserved || p->modified)
            return FALSE;
    }
    return TRUE;
}

/* Free ptr's node: its sons, or a POOM apex's whole orgl.  The father's
   count goes down (disownnomodify(), orglfree()). */
static void reap(typecuc *ptr) {
    if (ispoomapex(ptr)) {
        orglfree(ptr);
        return;
    }
    if (ptr->sonorigin.diskblocknumber == DISKPTRNULL) {
#if DEBUG_ALLOC
        dump((typecorecrum *)ptr);
#endif
        gerror("reap: sons that were never written\n");
    }
    loaffree(ptr);
}

/* Free one node; FALSE if nothing could be reaped. */
bool grimlyreap(void) {
    typecuc *ptr;
    INT visits;

    /* Fixed: a recursion counter here could never report a recursive call
       (it was tested after its post-increment) and was decremented only on
       the successful path, so it grew forever.  The reaper is never
       re-entered, and that is asserted. */
    assert(!ingrimreaper);
    ingrimreaper = TRUE;
    /* Two laps: the first may only clear reference bits. */
    for (visits = 0; candidates && visits <= 2 * ncandidates; ++visits) {
        ptr = candidates;
        candidates = ptr->nodenext; /* ptr is now just behind the hand */
        ++xustats.reapvisits;
        if (ptr->referenced) {
            ptr->referenced = FALSE;
            continue;
        }
        if (!isreapable(ptr))
            continue;
        ++xustats.reaps;
        reap(ptr);
        ingrimreaper = FALSE;
        return (TRUE);
    }
    ingrimreaper = FALSE;
    return (FALSE); /* nothing can be reaped now */
}

/*
 * Between requests: once crum memory exceeds memory.crum_budget, free nodes
 * until it is within memory.crum_low_water percent of the budget or nothing
 * more can be reaped.  It runs after the request's checkpoint, so every
 * crum is unmodified and reaping only frees memory; a write to enf.enf here
 * aborts (diskwritesforbidden).
 */
void reaptobudget(void) {
    bool forbidden = diskwritesforbidden;
    size_t lowwater = crumbudget / 100 * (size_t)crumlowwater;

#if CHECK_ALLOC
    checkreapernodes();
#endif
    if (!crumbudget || crumbytesinuse <= crumbudget)
        return;
    diskwritesforbidden = TRUE;
    while (crumbytesinuse > lowwater && grimlyreap())
        ;
    diskwritesforbidden = forbidden;
#if CHECK_ALLOC
    checkreapernodes();
#endif
}

/* CHECK_ALLOC: recount every node's busysons and check the candidate list
   against iscandidate(). */
void checkreapernodes(void) {
    typecorecrum *ptr, *son;
    typecuc *n;
    INT busy, sons, expected = 0, listed = 0;

    if (allcrums) {
        ptr = allcrums;
        do {
            if (ptr->height > 0) {
                n = (typecuc *)ptr;
                busy = sons = 0;
                for (son = n->leftson; son; son = son->rightbro) {
                    ++sons;
                    if (crumhasnode(son))
                        ++busy;
                }
                if (busy != n->busysons || (n->leftson && sons != n->numberofsons)) {
#if DEBUG_ALLOC
                    dump(ptr);
                    fprintf(stderr, "busysons %" XU_PRId ", counted %" XU_PRId "\n", n->busysons,
                            busy);
#endif
                    gerror("checkreapernodes: a node's count of busy sons is wrong\n");
                }
                if (iscandidate(n) != (n->nodenext != NULL)) {
#if DEBUG_ALLOC
                    dump(ptr);
#endif
                    gerror("checkreapernodes: a node is wrongly on or off the candidate list\n");
                }
                if (iscandidate(n))
                    ++expected;
            }
            ptr = ptr->nextcrum;
        }
        while (ptr != allcrums);
    }
    if ((n = candidates)) {
        do {
            if (n->nodenext->nodeprev != n || n->height <= 0)
                gerror("checkreapernodes: the candidate list is broken\n");
            ++listed;
            n = n->nodenext;
        }
        while (n != candidates && listed <= expected);
    }
    if (listed != expected || ncandidates != expected)
        gerror("checkreapernodes: the candidate list has the wrong length\n");
}

/* Release a reserve()d crum (unreserve()). */
void unreservecrum(typecorecrum *ptr) {
    if (ptr->reserved) {
        if (!reservnumber) {
#if DEBUG_ALLOC
            dump(ptr);
#endif
            gerror("There shouldn't be any more reserved.\n");
        }
        --reservnumber;
    }
    ptr->reserved = FALSE;
}

/* protect a crum and its ancestors from being grimly reaped */
void reserve(typecorecrum *ptr) {
#if DEBUG_ALLOC
    foopointer("reserve\n", ptr);
#endif
    if (!ptr->reserved) {
        ++reservnumber;
    }
    else {
        gerror("reserve already reserved \n");
    }
    ptr->reserved = TRUE;
}

void testforreservedness(char *msg) {
    typecorecrum *ptr;
    INT numreserved = 0;
    bool first;

    for (ptr = allcrums, first = TRUE; ptr && (first ? TRUE : ptr != allcrums);
         ptr = ptr->nextcrum, first = FALSE)
        if (ptr->reserved) {
            ++numreserved;
            if (TRUE || debug)
                dump(ptr);
        }

    if (numreserved) {
#if DEBUG_ALLOC
        fprintf(stderr,
                "numreserved = %s:  There are %" XU_PRId
                " reserved crums. (reservnumber = %" XU_PRId ")\n",
                msg, numreserved, reservnumber);
#endif
        gerror("This isn't supposed to be the case.\n");
    }
    if (reservnumber) {
#if DEBUG_ALLOC
        fprintf(stderr, "reservnumber = %" XU_PRId "\n", reservnumber);
#endif
        gerror("reservnumber is incorrect.\n");
    }
}

/* assumes crum is disowned */
void subtreefree(typecorecrum *ptr) {
    typecorecrum *p, *right;

    if (!ptr)
        gerror("boom in subtreefree called with ptr == NULL");
    if (ptr->height > 0) {
        for (p = ((typecuc *)ptr)->leftson; p; p = right) {
            right = p->rightbro;
            disown(p);
            subtreefree(p);
        }
    }
    else if (ptr->cenftype == GRAN && ((typecbc *)ptr)->cinfo.infotype == GRANORGL &&
             ((typecbc *)ptr)->cinfo.granstuff.orglstuff.orglincore)
        orglfree(((typecbc *)ptr)->cinfo.granstuff.orglstuff.orglptr);
    freecrum(ptr);
}

void freecrum(typecorecrum *ptr) {
    if (ptr->reserved)
        gerror("freecrum called with RESERVED crum.\n");
    if (ptr->height > 0 && ((typecuc *)ptr)->nodenext)
        nodeunlink((typecuc *)ptr);
    if (allcrums == ptr) {
        allcrums = allcrums->nextcrum;
    }
    if (allcrums == ptr) {
        allcrums = NULL;
    }
    ptr->nextcrum->prevcrum = ptr->prevcrum;
    ptr->prevcrum->nextcrum = ptr->nextcrum;
    if (ptr->height == 0 && ptr->cenftype == GRAN &&
        ((typecbc *)ptr)->cinfo.infotype == GRANTEXT) /* its text goes with it */
        crumtextset((typecbc *)ptr, NULL, 0);
    --crumnumber;
    efree((char *)ptr);
}

void loaffree(typecuc *father) {
    typecorecrum *ptr, *next;

    if (father->height <= 0 /* || !father->leftson*/) {
        gerror("bad call\n");
    }
    for (ptr = father->leftson; ptr; ptr = next) {
        next = ptr->rightbro;
        disownnomodify(ptr);
        subtreefree(ptr);
    }
    father->modified = FALSE;
}

/* Fixed: freeing an orgl marked the granfilade modified.  subtreefree()
   disown()s the apex's sons, and disown() calls ivemodified(apex); the apex
   still pointed to its orgl crum in the granfilade (leftbroorfather), so the
   mark climbed from there to the granfilade apex: when the reaper freed an
   unmodified POOM, the granfilade crums above it were rewritten at the next
   checkpoint for nothing and could not be reaped until then.  The apex is
   now detached from its orgl crum first. */
void orglfree(typecuc *ptr) {
    typecorecrum *orglcrum;
    typecuc *father;

    if (!ptr)
        qerror("orglfree called with no orglptr.\n");
    if (!ptr->isapex)
        gerror("Orglfree called with non-fullcrum.\n");
    if (((typecbc *)ptr->leftbroorfather)->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber ==
        DISKPTRNULL)
        qerror("orglfree called with unwritten-out orgl.\n");
    orglcrum = ptr->leftbroorfather;
    ((typecbc *)orglcrum)->cinfo.granstuff.orglstuff.orglincore = FALSE;
    ((typecbc *)orglcrum)->cinfo.granstuff.orglstuff.orglptr = NULL;
    ptr->leftbroorfather = NULL;
    if ((father = weakfindfather(orglcrum))) /* not for writeenfilades()'s stack crum */
        nodebusysons(father, -1);
    subtreefree((typecorecrum *)ptr);
}

typecuc *createenf(INT enftype) {
    typecuc *fullcrumptr;
    typecorecrum *ptr;

    fullcrumptr = (typecuc *)createcrum(1, enftype);
    fullcrumptr->cenftype = enftype;
    fullcrumptr->isapex = TRUE;
    fullcrumptr->isleftmost = TRUE;
    adopt(ptr = createcrum(0, enftype), SON, (typecorecrum *)fullcrumptr);
    if (enftype == GRAN) {
        ((typecbc *)ptr)->cinfo.infotype = GRANNULL; /*KLUGE will this work?? */
    }
    ivemodified(ptr);
    return (fullcrumptr);
}

typecorecrum *createcrum(INT crumheight, INT enftype) {
    typecorecrum *ptr;

    ptr = createcruminternal(crumheight, enftype, (typecorecrum *)NULL);
    if (allcrums) {
        ptr->nextcrum = allcrums;
        ptr->prevcrum = allcrums->prevcrum;
        allcrums->prevcrum->nextcrum = ptr;
        allcrums->prevcrum = ptr;
    }
    else {
        allcrums = ptr->nextcrum = ptr->prevcrum = ptr;
    }
    return (ptr);
}

void initcrum(INT crumheight, INT enftype, typecorecrum *ptr) {

    createcruminternal(crumheight, enftype, ptr);
}

typecorecrum *createcruminternal(INT crumheight, INT enftype, typecorecrum *allocated) {
    typecorecrum *ptr;
    unsigned crumsize;

    if (crumheight == 0) {
        switch (enftype) {
            case GRAN:
                crumsize = sizeof(typecbc);
                break;
            case SPAN:
            case POOM:
                crumsize = sizeof(/*typecbc*/ type2dcbc);
                break;
            default:
#if DEBUG_ALLOC
                fprintf(stderr, " enftype = %" XU_PRId "\n", enftype);
#endif
                gerror("createcrum illegal enftype");
                break;
        }
    }
    else {
        crumsize = sizeof(typecuc);
    }
    if (!allocated) {
        ptr = (typecorecrum *)eallocwithtag(crumsize, (tagtype)(crumheight > 0 ? CUCTAG : CBCTAG));
    }
    else {
        ptr = allocated;
    }
    ptr->height = crumheight;
    ptr->isapex = FALSE;
    ptr->cenftype = enftype;
    ptr->modified = TRUE /*FALSE*/;
    ptr->isleftmost = FALSE;
    ptr->reserved = FALSE;
    ptr->leftbroorfather = NULL;
    ptr->rightbro = NULL;
    clear(&ptr->cdsp, sizeof(ptr->cdsp));
    clear(&ptr->cwid, sizeof(ptr->cwid));
    if (crumheight > 0) {
        ((typecuc *)ptr)->numberofsons = 0;
        ((typecuc *)ptr)->leftson = NULL;
        ((typecuc *)ptr)->sonorigin.diskblocknumber = DISKPTRNULL;
        ((typecuc *)ptr)->nodenext = ((typecuc *)ptr)->nodeprev = NULL;
        ((typecuc *)ptr)->busysons = 0;
        ((typecuc *)ptr)->referenced = TRUE;
    }
    else {
        if (enftype == GRAN) {
            clear(&((typecbc *)ptr)->cinfo, sizeof(((typecbc *)ptr)->cinfo));
            ((typecbc *)ptr)->cinfo.infotype = GRANCLEARLYILLEGALINFO;
        }
        else {
            clear(&((type2dcbc *)ptr)->c2dinfo, sizeof(((type2dcbc *)ptr)->c2dinfo));
        }
    }
    ++crumnumber;
    return (ptr);
}
void initqueues(void) {
    INT i;

    for (i = 0; i < MAXALLOCQUEUEARRAY; i++) {
        qinit(&allocqueuearray[i]);
    }
}
void dumptable(void) {
    INT i;
    INT tmp;
    fprintf(stderr, "dumptable\n");
    for (i = 0; i < MAXALLOCQUEUEARRAY; i++) {
        if (tmp = qlength(&allocqueuearray[i])) {
            fprintf(stderr, "len of %" XU_PRId " = %" XU_PRId "\n", i, tmp);
        }
    }
}
