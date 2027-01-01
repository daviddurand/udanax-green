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
#include "engine.h"

void *eallocwithtag(unsigned nbytes, tagtype tag) {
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
    *(ret - TAGSLOTSIZE) = (char)tag; /* tags are small (common.h) */
    return ret;
}

/*
 * Crum memory comes in slabs (docs/storage.md 2.8, TODO 36b).  A slab is
 * one malloc() block holding one or more crums, each preceded by a HEADER
 * that names its slab, and the slab counts the crums in it not yet freed;
 * the last one freed frees the slab.  inloaf() (varunpackloaf()) reads a
 * node's sons into one slab sized for them and what they own (slabopen(),
 * slabclose()), so freeing a node that is as it was read -- what the reaper
 * does -- is one free().  Crums that move to another node keep their slab
 * alive; crums made otherwise are on their own: their own malloc() block,
 * its HEADER naming no slab but the block's size.  crumbytesinuse
 * counts the slabs (whole, while any crum in them lives) and what crums
 * own outside them (an orgl crum's apex record and inline node).  Text
 * crums hold no text (TODO 43: it is in the segment files).  During a request it only grows
 * (up to memory.crum_max, beyond which the request fails); after each
 * request reaptobudget() frees nodes down to memory.crum_budget.
 * Fixed: crums came from arenas of our own (alloc.c), whose size was what
 * made the reaper run; the arenas hid crum memory from AddressSanitizer (a
 * crum used after it was freed went unnoticed) and limited pools to 32 bits.
 * Fixed: per-size free queues hid it too (a freed crum went onto a queue,
 * not back to malloc); they are gone.  Built with AddressSanitizer (make
 * sanitize), every crum is on its own, so ASan sees each one freed.
 */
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
typedef union slab {
    struct {            /* offsets and sizes in bytes; a slab is one node's sons, far below 4 GB */
        uint32_t bytes; /* of the malloc() block, this header included */
        uint32_t used;  /* bytes of crums handed out, this header included */
        uint32_t crumsend; /* the crums' room ends here (slabopen()) */
        uint32_t extra;    /* apex records and inline nodes are handed out from here */
        INT live;          /* crums in it not yet freed */
    } s;
    ALIGN x;
} typeslab;

size_t crummemoryinuse(void) {
    return xu.crum.crumbytesinuse;
}

size_t crummemorypeak(void) {
    return xu.crum.crumbytespeak;
}

void crummemoryresetpeak(void) {
    xu.crum.crumbytespeak = xu.crum.crumbytesinuse;
}

static size_t alignup(size_t n) {
    return (n + sizeof(ALIGN) - 1) / sizeof(ALIGN) * sizeof(ALIGN);
}

/* The bytes a crum of nbytes takes in a slab (its HEADER and tag slot
   included). */
static size_t slabunit(size_t nbytes) {
    return sizeof(HEADER) + alignup(TAGSLOTSIZE + nbytes);
}

/* Fail if n more bytes of crum memory would pass memory.crum_max. */
static void crumlimit(size_t n) {
    if (crummaxbytes > 0 && xu.crum.crumbytesinuse + n > (size_t)crummaxbytes)
        /* failure: any request */
        xu_fail(XU_ELIMIT, "limit exceeded: crum memory (memory.crum_max, %lld bytes)",
                crummaxbytes);
}

/* Count n more bytes of crum memory (fail beyond memory.crum_max, except
   while a node is read: slabopen() checked the limit for all of it). */
static void crumaccount(size_t n) {
    if (!xu.crum.nodeloading)
        crumlimit(n);
    xu.crum.crumbytesinuse += n;
    if (xu.crum.crumbytesinuse > xu.crum.crumbytespeak)
        xu.crum.crumbytespeak = xu.crum.crumbytesinuse;
}

static typeslab *slabnew(size_t bytes) {
    typeslab *slab;

    bytes += sizeof(typeslab);
    if (bytes > UINT32_MAX)
        gerror("crum memory: a slab of 4 GB or more\n");
    crumaccount(bytes);
    if (!(slab = malloc(bytes)))
        gerror("crum memory: out of memory\n");
    slab->s.bytes = (uint32_t)bytes;
    slab->s.used = sizeof(typeslab);
    slab->s.crumsend = slab->s.extra = (uint32_t)bytes; /* slabopen() sets the room for crums */
    slab->s.live = 0;
    return slab;
}

static void slabfree(typeslab *slab) {
    xu.crum.crumbytesinuse -= slab->s.bytes;
    free(slab);
}

/* Take n bytes (a multiple of sizeof(ALIGN)) for a crum from the open
   slab; NULL if there is none or its room for crums is full. */
static void *slabtake(size_t n) {
    char *p;

    if (!xu.crum.openslab || xu.crum.openslab->s.crumsend - xu.crum.openslab->s.used < n)
        return NULL;
    p = (char *)xu.crum.openslab + xu.crum.openslab->s.used;
    xu.crum.openslab->s.used += (uint32_t)n;
    return p;
}

static typeslab *crumslab(void *ptr);

size_t slabextraunit(size_t n) {
    return alignup(n);
}

/* Take n bytes for the apex record or the inline node of the crum ptr
   from the open slab, after the room for crums; NULL if there is no open
   slab, if ptr is not in it (it did not fit: what it owns must go with it, not keep
   another slab alive or be freed as if it were its own), or if it is full. */
static void *slabtakeextra(void *ptr, size_t n) {
    char *p;

    n = slabextraunit(n);
    if (!xu.crum.openslab || crumslab(ptr) != xu.crum.openslab ||
        xu.crum.openslab->s.bytes - xu.crum.openslab->s.extra < n)
        return NULL;
    p = (char *)xu.crum.openslab + xu.crum.openslab->s.extra;
    xu.crum.openslab->s.extra += (uint32_t)n;
    return p;
}

/*
 * slabopen(crums, crumbytes, extra) -- the next crums (up to crums of
 * crumbytes each, and extra bytes of their apex records and inline nodes,
 * each slabextraunit()) are a node's sons, read together: allocate them
 * from one slab until slabclose(), the crums from the front, what they own
 * after them.  A crum that does not fit is on its own, and so is what it
 * owns; a record or an inline node that does not fit gets its own
 * allocation.  (No-op under
 * AddressSanitizer.)  memory.crum_max is checked here, for the whole node,
 * and not again until slabclose(): a node is read whole or not at all.
 * Fixed: a crum that did not fit the slab could hit the limit in the
 * middle of the node, and xu_fail() then left the node half read -- its
 * other sons silently missing from memory -- once a read-phase failure no
 * longer aborted (docs/TODO.md item 25).
 * Fixed: the crums and what they own came from the same room, so in a
 * granfilade leaf of text and orgl crums whose text and records took more
 * than the extra, a later crum got a slab of its own while its text or
 * record still fitted into the open slab; freeing it then free()d a
 * pointer into another slab (an abort; the medium edit benchmark with a
 * 3 MB budget), and the other slab could be freed under it.
 */
void slabopen(INT crums, size_t crumbytes, size_t extra) {
    size_t bytes;

    if (xu.crum.openslab || xu.crum.nodeloading)
        gerror("slabopen: a slab is open already\n");
    bytes = crums > 0 ? (size_t)crums * slabunit(crumbytes) + alignup(extra) : 0;
    crumlimit(sizeof(typeslab) + bytes);
    xu.crum.nodeloading = TRUE;
    if (XU_ASAN || crums <= 0)
        return;
    xu.crum.openslab = slabnew(bytes);
    xu.crum.openslab->s.crumsend = xu.crum.openslab->s.extra =
        (uint32_t)(sizeof(typeslab) + (size_t)crums * slabunit(crumbytes));
}

void slabclose(void) {
    if (xu.crum.openslab && xu.crum.openslab->s.live == 0)
        slabfree(xu.crum.openslab); /* nothing came from it */
    xu.crum.openslab = NULL;
    xu.crum.nodeloading = FALSE;
}

/* The HEADER of the crum at ptr (a pointer ealloc() returned): it comes
   before the tag slot, and both are multiples of max_align_t, so it is
   aligned (hence the cast through void *). */
static HEADER *crumheader(void *ptr) {
    return (HEADER *)(void *)((char *)ptr - TAGSLOTSIZE) - 1;
}

/* The slab holding the crum at ptr (a pointer ealloc() returned). */
static typeslab *crumslab(void *ptr) {
    return crumheader(ptr)->s.slab;
}

void *ealloc(/* with tag*/
             unsigned nbytes) {
    size_t unit = slabunit(nbytes);
    HEADER *h;

    /* No reaping here: a request may have modified crums, and writing them
       out mid-request is what TODO 2 removed (docs/storage.md).  Memory
       grows during a request; reaptobudget() trims it after the request's
       checkpoint, when reaping only frees.  (This reaped -- writing crums
       out -- whenever memory.crum_budget was exceeded.) */
    if ((h = slabtake(unit))) {
        h->s.slab = xu.crum.openslab;
        ++xu.crum.openslab->s.live;
    }
    else {
        /* a crum on its own: no slab, just its HEADER (slab NULL, and the
           size, for crumbytesinuse), so it costs no more than before slabs */
        crumaccount(unit);
        if (!(h = malloc(unit)))
            gerror("ealloc: out of memory\n");
        h->s.slab = NULL;
        h->s.size = unit;
    }
    *(tagtype *)(h + 1) = 0;
    return (char *)(h + 1) + TAGSLOTSIZE;
}

void efree(/* with tag */
           char *ptr) {
    typeslab *slab;
    HEADER *h;

    if (*(ptr - TAGSLOTSIZE) == CBCTAG || *(ptr - TAGSLOTSIZE) == CUCTAG) {
        h = crumheader(ptr);
        if (!(slab = h->s.slab)) { /* a crum on its own */
            xu.crum.crumbytesinuse -= h->s.size;
            free(h);
        }
        else if (--slab->s.live == 0 && slab != xu.crum.openslab) {
            slabfree(slab);
        }
    }
    else {
        free(ptr - TAGSLOTSIZE);
    }
}
/*
 * The text of a text crum (typegrantext, enf.h) is its own allocation of
 * exactly its length, counted as crum memory like the crum itself and freed
 * with it (freecrum()) -- or, for a crum read from disk, part of the slab
 * its node was read into (slabopen()), which goes with the slab.
 */
/* p is in the slab of the crum ptr. */
static bool inslab(void *ptr, const void *p) {
    typeslab *slab = crumslab(ptr);

    return p && slab && (const char *)p >= (char *)slab &&
           (const char *)p < (char *)slab + slab->s.bytes;
}

/*
 * The apex record of an orgl crum (typegranorgl, enf.h) is the crum's own
 * allocation, counted as crum memory -- or, for a crum read from disk, part
 * of its node's slab -- and freed with the crum.  crumapexrecord() returns
 * it, allocating a zeroed one the first time.
 */
typeapexrecord *crumapexrecord(typecbc *ptr) {
    typegranorgl *o = &ptr->cinfo.granstuff.orglstuff;
    size_t n = alignup(sizeof(typeapexrecord));

    if (!o->apex) {
        if (!(o->apex = slabtakeextra(ptr, n))) {
            crumaccount(n);
            if (!(o->apex = malloc(n)))
                gerror("crumapexrecord: out of memory\n");
        }
        memset(o->apex, 0, sizeof(*o->apex));
        o->apex->sonorigin.diskblocknumber = DISKPTRNULL;
    }
    return o->apex;
}

/* Release the inline node of ptr's apex record (not if it is in ptr's
   slab). */
static void crumapexinlinerelease(typecbc *ptr) {
    typeapexrecord *a = ptr->cinfo.granstuff.orglstuff.apex;

    if (!a)
        return;
    if (a->inlinenode && !inslab(ptr, a->inlinenode)) {
        xu.crum.crumbytesinuse -= a->inlinebytes;
        free(a->inlinenode);
    }
    a->inlinenode = NULL;
    a->inlinebytes = 0;
}

/* The inline node of ptr's apex record (TODO 41) becomes the n bytes at
   node (copied), or none if n is 0: into the open slab if there is room
   (a node being read), else its own allocation.  Only the node changes;
   the caller sets sonorigin. */
void crumapexsetinline(typecbc *ptr, const char *node, unsigned n) {
    typeapexrecord *a = crumapexrecord(ptr);
    char *p;

    crumapexinlinerelease(ptr);
    if (n == 0)
        return;
    if (!(p = slabtakeextra(ptr, n))) {
        crumaccount(n);
        if (!(p = malloc(n)))
            gerror("crumapexsetinline: out of memory\n");
    }
    movmem(node, p, n);
    a->inlinenode = p;
    a->inlinebytes = n;
}

bool slabsinuse(void) {
    return !XU_ASAN;
}

/* For the tests: whether father's sons, as read from disk (in one slab,
   all of them, and nothing else, alive), fill their slab exactly: no room
   left over, and the apex records and inline nodes of their orgl crums in
   it.  1 if so, 0 if not, -1 if father's sons are not as read or there are
   no slabs (AddressSanitizer: every crum on its own). */
int slabfitsnode(typecuc *father) {
    typecorecrum *son = father->leftson;
    typeslab *slab;
    typegranorgl *o;
    INT n = 0;

    if (XU_ASAN || !son || !(slab = crumslab(son)))
        return -1;
    for (; son; son = son->rightbro, ++n) {
        if (crumslab(son) != slab)
            return -1;
        if (son->height == 0 && son->cenftype == GRAN &&
            ((typecbc *)son)->cinfo.infotype == GRANORGL) {
            o = &((typecbc *)son)->cinfo.granstuff.orglstuff;
            if (!inslab(son, o->apex) || (o->apex->inlinenode && !inslab(son, o->apex->inlinenode)))
                return 0;
        }
    }
    if (n != slab->s.live || n != father->numberofsons)
        return -1;
    return slab->s.used == slab->s.crumsend && slab->s.extra == slab->s.bytes;
}

static void crumapexrelease(typecbc *ptr) {
    typegranorgl *o = &ptr->cinfo.granstuff.orglstuff;

    crumapexinlinerelease(ptr);
    if (o->apex && !inslab(ptr, o->apex)) {
        xu.crum.crumbytesinuse -= alignup(sizeof(typeapexrecord));
        free(o->apex);
    }
    o->apex = NULL;
}

void initgrimreaper(void) {
    xu.crum.allcrums = NULL;
    xu.crum.candidates = NULL;
    xu.crum.ncandidates = 0;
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
        xu.crum.candidates = NULL;
    }
    else {
        if (xu.crum.candidates == ptr)
            xu.crum.candidates = ptr->nodenext;
        ptr->nodenext->nodeprev = ptr->nodeprev;
        ptr->nodeprev->nodenext = ptr->nodenext;
    }
    ptr->nodenext = ptr->nodeprev = NULL;
    --xu.crum.ncandidates;
}

/* Put ptr's node on the candidate list (just behind the hand) or take it
   off, as iscandidate() now says. */
void nodeupdate(typecuc *ptr) {
    bool want = iscandidate(ptr);

    if (want && !ptr->nodenext) {
        if (xu.crum.candidates) {
            ptr->nodenext = xu.crum.candidates;
            ptr->nodeprev = xu.crum.candidates->nodeprev;
            xu.crum.candidates->nodeprev->nodenext = ptr;
            xu.crum.candidates->nodeprev = ptr;
        }
        else {
            xu.crum.candidates = ptr->nodenext = ptr->nodeprev = ptr;
        }
        ++xu.crum.ncandidates;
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
    if (xu.crum.reservnumber == 0)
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
    assert(!xu.crum.ingrimreaper);
    xu.crum.ingrimreaper = TRUE;
    /* Two laps: the first may only clear reference bits. */
    for (visits = 0; xu.crum.candidates && visits <= 2 * xu.crum.ncandidates; ++visits) {
        ptr = xu.crum.candidates;
        xu.crum.candidates = ptr->nodenext; /* ptr is now just behind the hand */
        ++xustats.reapvisits;
        if (ptr->referenced) {
            ptr->referenced = FALSE;
            continue;
        }
        if (!isreapable(ptr))
            continue;
        ++xustats.reaps;
        reap(ptr);
        xu.crum.ingrimreaper = FALSE;
        return (TRUE);
    }
    xu.crum.ingrimreaper = FALSE;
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
    bool forbidden = xu.disk.diskwritesforbidden;
    size_t lowwater = crumbudget / 100 * (size_t)crumlowwater;

#if CHECK_ALLOC
    checkreapernodes();
#endif
    if (!crumbudget || xu.crum.crumbytesinuse <= crumbudget)
        return;
    xu.disk.diskwritesforbidden = TRUE;
    while (xu.crum.crumbytesinuse > lowwater && grimlyreap())
        ;
    xu.disk.diskwritesforbidden = forbidden;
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

    if (xu.crum.allcrums) {
        ptr = xu.crum.allcrums;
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
        while (ptr != xu.crum.allcrums);
    }
    if ((n = xu.crum.candidates)) {
        do {
            if (n->nodenext->nodeprev != n || n->height <= 0)
                gerror("checkreapernodes: the candidate list is broken\n");
            ++listed;
            n = n->nodenext;
        }
        while (n != xu.crum.candidates && listed <= expected);
    }
    if (listed != expected || xu.crum.ncandidates != expected)
        gerror("checkreapernodes: the candidate list has the wrong length\n");
}

/* Release a reserve()d crum (unreserve()). */
void unreservecrum(typecorecrum *ptr) {
    if (ptr->reserved) {
        if (!xu.crum.reservnumber) {
#if DEBUG_ALLOC
            dump(ptr);
#endif
            gerror("There shouldn't be any more reserved.\n");
        }
        --xu.crum.reservnumber;
    }
    ptr->reserved = FALSE;
}

/* protect a crum and its ancestors from being grimly reaped */
void reserve(typecorecrum *ptr) {
#if DEBUG_ALLOC
    foopointer("reserve\n", ptr);
#endif
    if (!ptr->reserved) {
        ++xu.crum.reservnumber;
    }
    else {
        gerror("reserve already reserved \n");
    }
    ptr->reserved = TRUE;
}

/* After a request that failed in its read phase (dorequest()): release
   every crum it left reserved -- no crum is reserved between requests
   (testforreservedness()), so all of them.  Returns how many there were. */
INT unreserveall(void) {
    typecorecrum *ptr;
    INT n = 0;

    if (xu.crum.reservnumber == 0 || !xu.crum.allcrums)
        return 0;
    ptr = xu.crum.allcrums;
    do {
        if (ptr->reserved) {
            ptr->reserved = FALSE;
            ++n;
        }
        ptr = ptr->nextcrum;
    }
    while (ptr != xu.crum.allcrums);
    xu.crum.reservnumber = 0;
    return n;
}

void testforreservedness(char *msg) {
    (void)msg;
    typecorecrum *ptr;
    INT numreserved = 0;
    bool first;

    for (ptr = xu.crum.allcrums, first = TRUE; ptr && (first ? TRUE : ptr != xu.crum.allcrums);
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
                msg, numreserved, xu.crum.reservnumber);
#endif
        gerror("This isn't supposed to be the case.\n");
    }
    if (xu.crum.reservnumber) {
#if DEBUG_ALLOC
        fprintf(stderr, "reservnumber = %" XU_PRId "\n", xu.crum.reservnumber);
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
    if (xu.crum.allcrums == ptr) {
        xu.crum.allcrums = xu.crum.allcrums->nextcrum;
    }
    if (xu.crum.allcrums == ptr) {
        xu.crum.allcrums = NULL;
    }
    ptr->nextcrum->prevcrum = ptr->prevcrum;
    ptr->prevcrum->nextcrum = ptr->nextcrum;
    if (ptr->height == 0 && ptr->cenftype == GRAN &&
        ((typecbc *)ptr)->cinfo.infotype == GRANORGL) /* and its apex record */
        crumapexrelease((typecbc *)ptr);
    --xu.crum.crumnumber;
    efree((char *)ptr);
}

/* A restart (enginerestart(), entexit.c): free every crum in memory, and
   what each owns, without looking at the trees -- an internal error may
   have left them half changed -- only at the ring of all crums.  The
   reaper's lists, the reservations and the open slab go with them; crum
   memory is then empty. */
void crumfreeall(void) {
    typecorecrum *ptr;

    slabclose(); /* the open slab, if any, is freed with its last crum */
    while ((ptr = xu.crum.allcrums)) {
        xu.crum.allcrums = ptr->nextcrum == ptr ? NULL : ptr->nextcrum;
        ptr->nextcrum->prevcrum = ptr->prevcrum;
        ptr->prevcrum->nextcrum = ptr->nextcrum;
        if (ptr->height == 0 && ptr->cenftype == GRAN &&
            ((typecbc *)ptr)->cinfo.infotype == GRANORGL)
            crumapexrelease((typecbc *)ptr);
        efree((char *)ptr);
    }
    xu.crum.crumnumber = 0;
    xu.crum.reservnumber = 0;
    xu.crum.ingrimreaper = FALSE;
    initgrimreaper();
    if (xu.crum.crumbytesinuse != 0)
        gerror("crumfreeall: crum memory left after freeing every crum\n");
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
    if (!((typecbc *)ptr->leftbroorfather)->cinfo.granstuff.orglstuff.apex)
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
    fullcrumptr->cenftype = (unsigned char)enftype;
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
    if (xu.crum.allcrums) {
        ptr->nextcrum = xu.crum.allcrums;
        ptr->prevcrum = xu.crum.allcrums->prevcrum;
        xu.crum.allcrums->prevcrum->nextcrum = ptr;
        xu.crum.allcrums->prevcrum = ptr;
    }
    else {
        xu.crum.allcrums = ptr->nextcrum = ptr->prevcrum = ptr;
    }
    return (ptr);
}

/* The size of a crum of crumheight in an enfilade of enftype. */
size_t crumsize(INT crumheight, INT enftype) {
    if (crumheight > 0)
        return sizeof(typecuc);
    switch (enftype) {
        case GRAN:
            return sizeof(typecbc);
        case SPAN:
        case POOM:
            return sizeof(type2dcbc);
        default:
#if DEBUG_ALLOC
            fprintf(stderr, " enftype = %" XU_PRId "\n", enftype);
#endif
            gerror("createcrum illegal enftype");
            return 0;
    }
}

typecorecrum *createcruminternal(INT crumheight, INT enftype, typecorecrum *allocated) {
    typecorecrum *ptr;
    unsigned nbytes = (unsigned)crumsize(crumheight, enftype);

    if (!allocated) {
        ptr = (typecorecrum *)eallocwithtag(nbytes, (tagtype)(crumheight > 0 ? CUCTAG : CBCTAG));
    }
    else {
        ptr = allocated;
    }
    assert(crumheight >= 0 && crumheight <= UCHAR_MAX);
    ptr->height = (unsigned char)crumheight;
    ptr->isapex = FALSE;
    ptr->cenftype = (unsigned char)enftype; /* GRAN, SPAN or POOM */
    ptr->modified = TRUE /*FALSE*/;
    ptr->changedin = xu.genf.requeststamp;
    ptr->isleftmost = FALSE;
    ptr->reserved = FALSE;
    ptr->leftbroorfather = NULL;
    ptr->rightbro = NULL;
    clear(&ptr->cdsp, sizeof(ptr->cdsp));
    clear(&ptr->cwid, sizeof(ptr->cwid));
    tagwisp(&ptr->cdsp, enftype); /* their roles (TODO 7) */
    tagwisp(&ptr->cwid, enftype);
    if (crumheight > 0) {
        ((typecuc *)ptr)->numberofsons = 0;
        ((typecuc *)ptr)->leftson = NULL;
        ((typecuc *)ptr)->sonorigin.diskblocknumber = DISKPTRNULL;
        ((typecuc *)ptr)->nodenext = ((typecuc *)ptr)->nodeprev = NULL;
        ((typecuc *)ptr)->busysons = 0;
        ((typecuc *)ptr)->referenced = TRUE;
        ((typecuc *)ptr)->keptsonsbytes = -1;
        ((typecuc *)ptr)->keptptrbytes = 0;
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
    ++xu.crum.crumnumber;
    return (ptr);
}
