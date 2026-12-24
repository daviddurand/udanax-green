/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/*
 * diskspace.c -- space accounting for enf.enf (docs/storage.md).
 *
 * A block of enf.enf is free (its bitmap bit is set), fresh (allocated
 * since the last checkpoint: nothing the last checkpoint names is in it) or
 * committed (the last checkpoint may use it).  The rule that makes a crash
 * harmless: a committed block is never written.  New loaves are packed
 * only into fresh blocks (partialdiskalloc() calls spacenewloaf(); at a
 * checkpoint, the fresh blocks become committed and the partial-allocation
 * tables are emptied), and writeloaf() refuses a committed block.
 *
 * When a node is rewritten (uniqueoutloaf(), orglwritepart2()), its old
 * loaf is dead: no loaf is shared except a son's, by the old and the new
 * copy of its father, so nothing else points at it (docs/storage.md).
 * spacekillloaf() records that.  A block whose loaves are all dead is
 * freed: a fresh one at once (the last checkpoint does not know it), a
 * committed one only once the next checkpoint is durable
 * (spacecheckpointed()), since until then the last checkpoint may still
 * use it.
 *
 * So every block the bitmap lists as free is used by neither the last
 * checkpoint nor the next one, and writecheckpoint() may write the bitmap
 * in place before the slot: a torn bitmap can only leak blocks.
 *
 * The table below knows every block in use: the blocks written since the
 * last checkpoint (spacenewloaf()) and, from the space map read at opening
 * (spacemapload()), the committed ones.  Each checkpoint saves it
 * (spacemapsave(), diskalloc.c), leaving out the blocks whose loaves are
 * all dead, which are freed once the slot is durable.
 */
#include "crum.h"
#include "coredisk.h"

/* REVIEW(c17): disk space leaks: a block is freed only when all its
   loaves are dead, and loaves are never moved, so a block with one live
   loaf keeps all its dead ones (compaction: docs/TODO.md item 28).  It
   settles: in engine-disk.txt, repeated rewrites of a small document hold
   2 blocks of dead space and no more (disk-space-is-reused, xfail
   NEW-diskspace.c:space-leaks).  (Loaves orphaned by deletion are found by
   the owner sweep, disksweep.c.) */

_Static_assert(MAXLOAVESPERBLOCK < 128, "the dead-loaf mask has 128 bits");

enum { SPACEFRESH = 1, SPACECOMMITTED = 2 };

typedef struct spaceentry {
    struct spaceentry *next;
    INT block;
    int state;        /* SPACEFRESH or SPACECOMMITTED */
    int loaves;       /* loaves in the block (its header's count) */
    uint64_t dead[2]; /* bit i set: loaf i is dead */
    INT livebytes;    /* bytes of live loaves */
    typeblockowner owner;
    uint64_t reached[2]; /* bit i set: the last sweep reached loaf i */
} spaceentry;

static INT ownerpack(const typeblockowner *owner, char *p);

#define SPACEBUCKETS 4096
static spaceentry *spacetable[SPACEBUCKETS];

static spaceentry **spaceslot(INT block) {
    spaceentry **pp = &spacetable[(UINT)block % SPACEBUCKETS];

    while (*pp && (*pp)->block != block)
        pp = &(*pp)->next;
    return pp;
}

static bool isdead(const spaceentry *e, int i) {
    return (e->dead[i / 64] >> (i % 64)) & 1;
}

static int deadcount(const spaceentry *e) {
    int i, n = 0;

    for (i = 0; i < e->loaves; ++i)
        n += isdead(e, i);
    return n;
}

static void dropentry(spaceentry **pp) {
    spaceentry *e = *pp;

    *pp = e->next;
    free(e);
}

static spaceentry *newentry(spaceentry **pp, INT block, int state) {
    spaceentry *e = calloc(1, sizeof(*e));

    if (e == NULL)
        gerror("diskspace: out of memory\n");
    e->block = block;
    e->state = state;
    e->next = *pp;
    *pp = e;
    return e;
}

/* Forget everything (a new run: every block is committed or free). */
void spacereset(void) {
    INT i;

    for (i = 0; i < SPACEBUCKETS; ++i)
        while (spacetable[i])
            dropentry(&spacetable[i]);
}

/* partialdiskalloc() has given out a loaf of size bytes at p: in a block
   it just allocated (newblock), or after the last loaf of a fresh one. */
void spacenewloaf(typediskloafptr p, INT size, bool newblock, const typeblockowner *owner) {
    spaceentry **pp = spaceslot(p.diskblocknumber), *e = *pp;

    if (newblock) {
        if (e || p.insidediskblocknumber != 0)
            gerror("spacenewloaf: a new block that is already in use\n");
        e = newentry(pp, p.diskblocknumber, SPACEFRESH);
        e->owner = *owner;
    }
    else if (!e || e->state != SPACEFRESH) {
        gerror("spacenewloaf: packing into a committed block\n");
    }
    else if (!ownerequal(&e->owner, owner)) {
        gerror("spacenewloaf: packing into another owner's block\n");
    }
    else if (p.insidediskblocknumber != e->loaves) {
        gerror("spacenewloaf: the new loaf is not the block's next\n");
    }
    e->loaves++;
    e->livebytes += size;
}

/* TRUE if block is fresh and holds owner's loaves (packing may add one). */
bool spaceownedby(INT block, const typeblockowner *owner) {
    spaceentry *e = *spaceslot(block);

    return e && e->state == SPACEFRESH && ownerequal(&e->owner, owner);
}

/* TRUE if block was allocated since the last checkpoint. */
bool spaceisfresh(INT block) {
    spaceentry *e = *spaceslot(block);

    return e && e->state == SPACEFRESH;
}

/* The loaf at p is dead (its node now has a new loaf).  A fresh block
   whose loaves are all dead is freed now; a committed one at the next
   checkpoint. */
void spacekillloaf(typediskloafptr p) {
    typeuberrawdiskloaf loaf;
    spaceentry **pp, *e;
    char *lp, *end = (char *)&loaf + sizeof(loaf);
    int i = (int)p.insidediskblocknumber;

    if (p.diskblocknumber == DISKPTRNULL)
        return;
    actuallyreadrawloaffromhash(&loaf, p.diskblocknumber);
    pp = spaceslot(p.diskblocknumber);
    e = *pp;
    if (!e)
        gerror("spacekillloaf: a loaf in a block not in use\n");
    if (i < 0 || i >= e->loaves)
        gerror("spacekillloaf: no such loaf\n");
    if (isdead(e, i))
        gerror("spacekillloaf: a loaf killed twice\n");
    if (!(lp = findinsideloaf((typeuberdiskloaf *)&loaf, i)))
        gerror("spacekillloaf: corrupt block\n");
    e->dead[i / 64] |= (uint64_t)1 << (i % 64);
    e->livebytes -= (INT)unterloafsize(lp, end);
    if (e->state == SPACEFRESH && deadcount(e) == e->loaves) {
        dropentry(pp);
        diskfree(p.diskblocknumber);
    }
}

/* A checkpoint is durable: the committed blocks whose loaves are all dead
   are free now, and the fresh blocks are committed (no more packing into
   them). */
void spacecheckpointed(void) {
    INT i;
    spaceentry **pp, *e;

    for (i = 0; i < SPACEBUCKETS; ++i) {
        for (pp = &spacetable[i]; (e = *pp);) {
            if (e->loaves > 0 && deadcount(e) == e->loaves) {
                INT block = e->block;

                dropentry(pp);
                diskfree(block);
            }
            else {
                e->state = SPACECOMMITTED;
                pp = &e->next;
            }
        }
    }
    emptyfreediskstructures();
}

/* ------------------------------------------------------------ sweeping */

/* Start a sweep (disksweep.c): no loaf reached yet. */
void spacesweepstart(void) {
    INT i;
    spaceentry *e;

    for (i = 0; i < SPACEBUCKETS; ++i)
        for (e = spacetable[i]; e; e = e->next)
            e->reached[0] = e->reached[1] = 0;
}

/* The loaf at p is part of owner's tree on disk: it must be a live loaf
   of a block in use, of that owner, and reached only once (no loaf is
   shared).  Any of these failing means the space accounting is wrong. */
void spacereach(typediskloafptr p, const typeblockowner *owner) {
    spaceentry *e = *spaceslot(p.diskblocknumber);
    int i = (int)p.insidediskblocknumber;

    if (!e) {
        fprintf(stderr, "sweep: loaf %" XU_PRId ".%d is in a block not in use\n",
                (INT)p.diskblocknumber, i);
        gerror("sweep: a reachable loaf in a free block\n");
    }
    if (i < 0 || i >= e->loaves)
        gerror("sweep: a reachable loaf past the end of its block\n");
    if (isdead(e, i)) {
        fprintf(stderr, "sweep: loaf %" XU_PRId ".%d is dead\n", (INT)p.diskblocknumber, i);
        gerror("sweep: a reachable loaf is dead\n");
    }
    if ((e->reached[i / 64] >> (i % 64)) & 1)
        gerror("sweep: a loaf reached twice (shared)\n");
    if (!ownerequal(&e->owner, owner))
        gerror("sweep: a reachable loaf in another owner's block\n");
    e->reached[i / 64] |= (uint64_t)1 << (i % 64);
}

/* After a sweep of owner's tree: mark every live loaf of owner's blocks
   that it did not reach dead (orphans: a deleted subtree, a recombined
   node).  They are freed like any dead loaf -- at once in a fresh block,
   after the next checkpoint otherwise.  Only right after a complete sweep
   of a complete tree (after writeenfilades()): a loaf the walk missed
   would be freed while in use.  Returns the number killed. */
INT spacekillunreached(const typeblockowner *owner) {
    INT i, n = 0, count = 0;
    spaceentry *e;
    typediskloafptr *list = NULL;
    int k;

    for (i = 0; i < SPACEBUCKETS; ++i)
        for (e = spacetable[i]; e; e = e->next)
            for (k = 0; k < e->loaves && ownerequal(&e->owner, owner); ++k)
                if (!isdead(e, k) && !((e->reached[k / 64] >> (k % 64)) & 1)) {
                    if (!(list = realloc(list, (size_t)(n + 1) * sizeof(*list))))
                        gerror("spacekillunreached: out of memory\n");
                    list[n].diskblocknumber = e->block;
                    list[n].insidediskblocknumber = k;
                    ++n;
                }
    for (i = 0; i < n; ++i, ++count)
        spacekillloaf(list[i]); /* may free the block: entries change */
    free(list);
    return count;
}

/* After a sweep: the number of live loaves it did not reach (orphans), and
   of blocks holding them. */
INT spacesweepunreached(INT *blocks) {
    INT i, n = 0;
    spaceentry *e;
    int k;
    bool any;

    *blocks = 0;
    for (i = 0; i < SPACEBUCKETS; ++i) {
        for (e = spacetable[i]; e; e = e->next) {
            any = FALSE;
            for (k = 0; k < e->loaves; ++k) {
                if (!isdead(e, k) && !((e->reached[k / 64] >> (k % 64)) & 1)) {
                    ++n;
                    any = TRUE;
                }
            }
            *blocks += any;
        }
    }
    return n;
}

/* ------------------------------------------------------- the space map */

/*
 * The space map, saved at each checkpoint: for each block in use, as
 * humbers, its number, loaves, live bytes, the number of bytes of its
 * dead-loaf mask and those bytes, then its owner (as in the block
 * header).  A block whose loaves are all dead is left out: it is freed
 * once the checkpoint is durable.
 */
static unsigned char *mapput(unsigned char *p, INT n) {
    UINT len;

    (void)humberput(n, (humber)p, &len);
    return p + len;
}

size_t spacemapsave(unsigned char **bufp) {
    size_t size = 4096, used = 0;
    unsigned char *buf = malloc(size), *p;
    spaceentry *e;
    INT i;
    int k, nmask;

    if (!buf)
        gerror("spacemapsave: out of memory\n");
    for (i = 0; i < SPACEBUCKETS; ++i) {
        for (e = spacetable[i]; e; e = e->next) {
            if (e->loaves > 0 && deadcount(e) == e->loaves)
                continue;
            if (size - used < 64 + MAXBLOCKOWNERBYTES) {
                size *= 2;
                if (!(buf = realloc(buf, size)))
                    gerror("spacemapsave: out of memory\n");
            }
            p = buf + used;
            p = mapput(p, e->block);
            p = mapput(p, e->loaves);
            p = mapput(p, e->livebytes);
            nmask = (e->loaves + 7) / 8;
            p = mapput(p, nmask);
            for (k = 0; k < nmask; ++k)
                *p++ = (unsigned char)(e->dead[k / 8] >> (8 * (k % 8)));
            p += ownerpack(&e->owner, (char *)p);
            used = (size_t)(p - buf);
        }
    }
    *bufp = buf;
    return used;
}

/* Read one humber of the map at *pp (before end); FALSE if it is cut off. */
static bool mapget(const unsigned char **pp, const unsigned char *end, INT *n) {
    UINT len;

    if (*pp >= end || (len = lengthof((humber)*pp)) > (UINT)(end - *pp) || len > MAXPACKEDHUMBER)
        return FALSE;
    *n = (INT)intof((humber)*pp);
    *pp += len;
    return TRUE;
}

/* Load the space map read at opening: every block it lists is in use and
   committed.  A map that does not parse means enf.enf is damaged. */
void spacemapload(const unsigned char *buf, size_t length) {
    const unsigned char *p = buf, *end = buf + length;
    INT block, loaves, live, nmask;
    spaceentry **pp, *e;
    int k;

    spacereset();
    while (p < end) {
        if (!mapget(&p, end, &block) || !mapget(&p, end, &loaves) || !mapget(&p, end, &live) ||
            !mapget(&p, end, &nmask) || loaves < 1 || loaves > MAXLOAVESPERBLOCK ||
            nmask != (loaves + 7) / 8 || nmask > end - p || !diskmarkinuse(block))
            gerror("enf.enf: the space map is damaged\n");
        pp = spaceslot(block);
        if (*pp)
            gerror("enf.enf: the space map lists a block twice\n");
        e = newentry(pp, block, SPACECOMMITTED);
        e->loaves = (int)loaves;
        e->livebytes = live;
        for (k = 0; k < nmask; ++k)
            e->dead[k / 8] |= (uint64_t)*p++ << (8 * (k % 8));
        if (end - p < 1 || (*p != OWNERGRANF && *p != OWNERSPANF && *p != OWNERDOCUMENT))
            gerror("enf.enf: the space map is damaged (owner)\n");
        e->owner.kind = *p++;
        if (e->owner.kind == OWNERDOCUMENT) {
            if (end - p < 1 || intof((humber)p) > (UINT)(end - p) ||
                intof((humber)p) > MAXPACKEDTUMBLER)
                gerror("enf.enf: the space map is damaged (owner)\n");
            p += tumblerptrtofixed((humber)p, &e->owner.doc);
        }
    }
}

/* For the tests: the number of different owners of the blocks in use. */
INT spacedistinctowners(void) {
    INT i, j, n = 0, count = 0;
    spaceentry *e;
    typeblockowner *seen = NULL;

    for (i = 0; i < SPACEBUCKETS; ++i)
        for (e = spacetable[i]; e; e = e->next, ++count) {
            for (j = 0; j < n && !ownerequal(&seen[j], &e->owner); ++j)
                ;
            if (j == n) {
                if (!(seen = realloc(seen, (size_t)(n + 1) * sizeof(*seen))))
                    gerror("spacedistinctowners: out of memory\n");
                seen[n++] = e->owner;
            }
        }
    free(seen);
    return n;
}

/* For the tests: the state of block ("fresh", "committed" or "unknown":
   free, or committed and untouched in this run) and its live loaves and
   bytes (0 if unknown). */
const char *spacestate(INT block, INT *liveloaves, INT *livebytes) {
    spaceentry *e = *spaceslot(block);

    *liveloaves = e ? e->loaves - deadcount(e) : 0;
    *livebytes = e ? e->livebytes : 0;
    return !e ? "unknown" : e->state == SPACEFRESH ? "fresh" : "committed";
}

/* ---------------------------------------------------------- block owners */

/* The address of a granfilade crum: the granfilade is sequential, so a
   crum starts where its left brothers end, at each level up to the full
   crum.  (Fixed: this summed the crums' dsps, which the granfilade does not
   keep, so every document's address came out zero: all documents were one
   owner, sharing blocks.) */
/* REVIEW(c17): the widths are added from the bottom level up, but tumbler
   addition is not commutative: adding a higher-level displacement after a
   lower-level one discards the lower digits (6.1 + 0.1.1.0.1.0.1.3 is
   0.1.1.0.1.0.1.3).  Once the granfilade has height 3, a document whose
   orgl crum is not the first of its family gets the address of the first
   one: with a document and four versions, versions 4-6 are given version
   3's owner, so their POOM loaves go into version 3's blocks.  The sweep
   (disksweep.c) adds top-down, gets it right, and under CHECK_DISK aborts
   at the next checkpoint ("a reachable loaf in another owner's block");
   without it, an owner sweep of version 3 would kill the other versions'
   loaves in those blocks (data loss). */
static void granfaddress(typecorecrum *crum, tumbler *t) {
    typecorecrum *p, *b;

    tumblerclear(t);
    for (p = crum; !isfullcrum(p); p = (typecorecrum *)weakfindfather(p))
        for (b = weakfindleftmostbro(p); b && b != p; b = b->rightbro)
            tumbleradd(t, &b->cwid.dsas[WIDTH], t);
}

/*
 * crumowner(crum, owner) -- whose blocks crum's sons (or, for an apex, the
 * apex) go in: climb to the apex of crum's enfilade; the granfilade and
 * the spanfilade own their own blocks, and a POOM's owner is its document,
 * whose orgl crum in the granfilade is the apex's father.  The crums on
 * the way are all in memory (a crum is only in memory with its father).
 */
void crumowner(typecorecrum *crum, typeblockowner *owner) {
    typecorecrum *p;

    memset(owner, 0, sizeof(*owner));
    for (p = crum; !isfullcrum(p); p = (typecorecrum *)weakfindfather(p))
        ;
    switch (p->cenftype) {
        case GRAN:
            owner->kind = OWNERGRANF;
            break;
        case SPAN:
            owner->kind = OWNERSPANF;
            break;
        case POOM:
            if (!p->leftbroorfather)
                gerror("crumowner: a POOM without its orgl crum\n");
            owner->kind = OWNERDOCUMENT;
            granfaddress(p->leftbroorfather, &owner->doc);
            break;
        default:
            gerror("crumowner: bad enfilade type\n");
    }
}

bool ownerequal(const typeblockowner *a, const typeblockowner *b) {
    tumbler x = a->doc, y = b->doc; /* tumblereq() takes non-const pointers */

    return a->kind == b->kind && (a->kind != OWNERDOCUMENT || tumblereq(&x, &y));
}

/* Pack owner at p (a kind byte, then for a document its address); the
   number of bytes. */
static INT ownerpack(const typeblockowner *owner, char *p) {
    tumbler t = owner->doc;

    *p = (char)owner->kind;
    return owner->kind == OWNERDOCUMENT ? 1 + tumblerfixedtoptr(&t, (humber)(p + 1)) : 1;
}

/* The bytes owner takes in a block header. */
INT ownersize(const typeblockowner *owner) {
    char buf[MAXBLOCKOWNERBYTES + 8];

    return ownerpack(owner, buf);
}

/* Write a new block's header for owner into block: the version, no loaves
   yet, the owner.  Returns the offset of its first loaf. */
INT blockstart(typeuberdiskloaf *block, const typeblockowner *owner) {
    block->versiondisknumber = diskhtonl(1);
    block->numberofunterloafs = diskhtons(0);
    return SIZEOFUBERDISKHEADER + ownerpack(owner, (char *)block + SIZEOFUBERDISKHEADER);
}

/* The offset of the first loaf in block (after its header and owner), or 0
   if the header is corrupt. */
INT blockloavesoffset(typeuberdiskloaf *block) {
    unsigned char *p = (unsigned char *)block + SIZEOFUBERDISKHEADER;
    UINT n;

    switch (*p) {
        case OWNERGRANF:
        case OWNERSPANF:
            return SIZEOFUBERDISKHEADER + 1;
        case OWNERDOCUMENT:
            if (lengthof((humber)(p + 1)) > MAXPACKEDHUMBER)
                return 0;
            n = intof((humber)(p + 1)); /* the packed tumbler's length */
            if (n < 1 || n > MAXPACKEDTUMBLER)
                return 0;
            return SIZEOFUBERDISKHEADER + 1 + (INT)n;
        default:
            return 0;
    }
}

/* The owner recorded in block's header; FALSE if it is corrupt. */
bool blockowner(typeuberdiskloaf *block, typeblockowner *owner) {
    char *p = (char *)block + SIZEOFUBERDISKHEADER;

    memset(owner, 0, sizeof(*owner));
    if (!blockloavesoffset(block))
        return FALSE;
    owner->kind = (unsigned char)*p;
    if (owner->kind == OWNERDOCUMENT)
        (void)tumblerptrtofixed((humber)(p + 1), &owner->doc);
    return TRUE;
}

/* The owner of block p's header must be crum's (CHECK_DISK, when reading
   the loaf at p into crum or its sons). */
void checkloafowner(typediskloafptr p, typecorecrum *crum) {
    typeuberrawdiskloaf loaf;
    typeblockowner have, want;

    actuallyreadrawloaffromhash(&loaf, p.diskblocknumber);
    if (!blockowner((typeuberdiskloaf *)&loaf, &have))
        gerror("checkloafowner: corrupt block header\n");
    crumowner(crum, &want);
    if (!ownerequal(&have, &want)) {
#if DEBUG_DISK
        fprintf(stderr, "block %" XU_PRId ": owner kind %" XU_PRId ", expected %" XU_PRId "\n",
                (INT)p.diskblocknumber, have.kind, want.kind);
        dumptumbler(&have.doc);
        dumptumbler(&want.doc);
#endif
        gerror("checkloafowner: the block belongs to another owner\n");
    }
}

/* The owner of a fresh block (for writing its header). */
void spaceowner(INT block, typeblockowner *owner) {
    spaceentry *e = *spaceslot(block);

    if (!e)
        gerror("spaceowner: block not known\n");
    *owner = e->owner;
}
