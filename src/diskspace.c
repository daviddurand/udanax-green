/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/*
 * diskspace.c -- space accounting for enf.enf (docs/TODO.md item 1).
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
 * copy of its father, so nothing else points at it (docs/TODO.md item 1).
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
 * The table below knows only the blocks this run has written or killed a
 * loaf in.  For a committed block first seen in this run, every loaf is
 * assumed live, so loaves that died in an earlier run keep their block
 * allocated (a leak, never a premature free).  Saving the table at each
 * checkpoint (the space map) is the next step.
 */
#include "crum.h"
#include "coredisk.h"

/* REVIEW(c17): disk space leaks: three kinds of dead space are never
   reused.  (1) A block is freed only when all its loaves are dead, and
   loaves are never moved, so a block with one live loaf keeps all its
   dead ones (compaction: docs/TODO.md item 28).  (2) Which loaves are dead
   is known only in memory: after a restart, loaves that died before it
   keep their blocks (the space map saved at each checkpoint, item 1).
   (3) Loaves orphaned other than by a rewrite -- a deleted subtree, a
   recombined node -- are never found (the owner sweep, item 1).  So
   enf.enf still grows slowly under editing: 20 rewrites of a document
   leave 1 block more, 2 after a restart. */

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
} spaceentry;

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
    if (!e) {
        /* A committed block first seen in this run: assume every loaf in it
           is live (see the comment at the top). */
        e = newentry(pp, p.diskblocknumber, SPACECOMMITTED);
        e->loaves = (int)(unsigned short)diskntohs(loaf.xuberdiskloaf.numberofunterloafs);
        if (e->loaves > MAXLOAVESPERBLOCK || !(lp = findendofunterloafs((typeuberdiskloaf *)&loaf)))
            gerror("spacekillloaf: corrupt block\n");
        e->livebytes = (INT)(lp - ((char *)&loaf + blockloavesoffset((typeuberdiskloaf *)&loaf)));
        if (!blockowner((typeuberdiskloaf *)&loaf, &e->owner))
            gerror("spacekillloaf: corrupt block\n");
    }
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

/* The address of a granfilade crum: the sum of its and its ancestors'
   displacements. */
static void granfaddress(typecorecrum *crum, tumbler *t) {
    typecorecrum *p;

    tumblerclear(t);
    for (p = crum; p; p = isfullcrum(p) ? NULL : (typecorecrum *)weakfindfather(p))
        tumbleradd(t, &p->cdsp.dsas[WIDTH], t);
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
