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
 * A block of enf.enf is free (diskalloc.c may hand it out), fresh
 * (allocated since the last checkpoint: nothing the last checkpoint names
 * is in it) or committed (the last checkpoint may use it).  The rule that
 * makes a crash harmless: a committed block is never written.  New loaves
 * are packed only into fresh blocks (partialdiskalloc() calls
 * spacenewloaf(); at a checkpoint, the fresh blocks become committed and
 * the partial-allocation tables are emptied), and writeloaf() refuses a
 * committed block.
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
 * The table below knows every block in use: the blocks written since the
 * last checkpoint (spacenewloaf()) and, from the space map read at opening
 * (spacemapread()), the committed ones.  The blocks whose entries changed
 * since the last checkpoint -- the fresh ones and those with newly dead
 * loaves -- are on the dirty list, and a checkpoint visits only those:
 * spacemapwrite() rewrites the leaves of the space map that hold them (a
 * radix tree of map blocks, copied on write: coredisk.h), leaving out the
 * blocks whose loaves are all dead, and spacecheckpointed() frees those
 * and commits the rest once the slot is durable, with the map blocks the
 * new ones replaced.  So a checkpoint costs what changed, not the size of
 * the file (TODO 32).
 */
#include <errno.h>
#include "crum.h"
#include "coredisk.h"

/* REVIEW(c17): disk space leaks: a block is freed only when all its
   loaves are dead, and loaves are never moved, so a block with one live
   loaf keeps all its dead ones (compaction: docs/TODO.md item 28).  It
   settles: in engine-disk.txt, repeated rewrites of a small document hold
   2 blocks of dead space and no more (disk-space-is-reused, xfail
   NEW-diskspace.c:space-leaks).  (Loaves orphaned by deletion are released
   when it happens: releaseorphans(), disksweep.c.) */

_Static_assert(MAXLOAVESPERBLOCK < 128, "the dead-loaf mask has 128 bits");

enum { SPACEFRESH = 1, SPACECOMMITTED = 2 };

typedef struct spaceentry {
    struct spaceentry *next;
    INT block;
    int state;        /* SPACEFRESH or SPACECOMMITTED */
    int loaves;       /* loaves in the block (its header's count) */
    uint64_t dead[2]; /* bit i set: loaf i is dead */
    INT livebytes;    /* bytes of live loaves */
    bool dirty;       /* on the dirty list: changed since the last checkpoint */
    bool ownerknown;  /* owner is set (else read it from the block header) */
    typeblockowner owner;
    uint64_t reached[2]; /* bit i set: the last sweep reached loaf i */
} spaceentry;

static INT ownerpack(const typeblockowner *owner, char *p);

#define SPACEBUCKETS 4096
static spaceentry *spacetable[SPACEBUCKETS];

/* The blocks whose entries changed since the last checkpoint (an entry is
   listed once while its dirty flag is set; the number of a fresh block
   freed since stays behind, and is skipped). */
static INT *dirtyblocks;
static INT ndirty, dirtysize;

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

static bool alldead(const spaceentry *e) {
    return e->loaves > 0 && deadcount(e) == e->loaves;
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

static void markdirty(spaceentry *e) {
    if (e->dirty)
        return;
    if (ndirty == dirtysize) {
        dirtysize = dirtysize ? 2 * dirtysize : 256;
        if (!(dirtyblocks = realloc(dirtyblocks, (size_t)dirtysize * sizeof(*dirtyblocks))))
            gerror("diskspace: out of memory\n");
    }
    dirtyblocks[ndirty++] = e->block;
    e->dirty = TRUE;
}

/* The owner of the block of e: a committed block's is read from its header
   the first time it is asked for (the space map does not keep it). */
static const typeblockowner *entryowner(spaceentry *e) {
    typeuberrawdiskloaf loaf;

    if (!e->ownerknown) {
        actuallyreadrawloaffromhash(&loaf, e->block);
        if (!blockowner((typeuberdiskloaf *)&loaf, &e->owner)) {
            fprintf(stderr, "enf.enf: block %" XU_PRId " has a corrupt header\n", e->block);
            gerror("enf.enf: a block in use has a corrupt header\n");
        }
        e->ownerknown = TRUE;
    }
    return &e->owner;
}

/* Forget everything (a new run: every block is committed or free). */
void spacereset(void) {
    INT i;

    for (i = 0; i < SPACEBUCKETS; ++i)
        while (spacetable[i])
            dropentry(&spacetable[i]);
    ndirty = 0;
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
        e->ownerknown = TRUE;
        markdirty(e);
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
    markdirty(e);
    if (e->state == SPACEFRESH && alldead(e)) {
        dropentry(pp);
        diskfree(p.diskblocknumber);
    }
}

static void freeoldmapblocks(void);

/* A checkpoint is durable: the map blocks it replaced are free, so are the
   committed blocks whose loaves are all dead, and the fresh blocks are
   committed (no more packing into them).  Only the dirty blocks are
   visited. */
/* Fixed: this walked the whole space table at every checkpoint, a cost
   that grew with the file (TODO 32). */
void spacecheckpointed(void) {
    INT i;
    spaceentry **pp, *e;

    freeoldmapblocks();
    for (i = 0; i < ndirty; ++i) {
        pp = spaceslot(dirtyblocks[i]);
        if (!(e = *pp) || !e->dirty)
            continue; /* a fresh block freed since, or listed twice */
        e->dirty = FALSE;
        if (alldead(e)) {
            dropentry(pp);
            diskfree(dirtyblocks[i]);
        }
        else {
            e->state = SPACECOMMITTED;
        }
    }
    ndirty = 0;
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
    if (!ownerequal(entryowner(e), owner))
        gerror("sweep: a reachable loaf in another owner's block\n");
    e->reached[i / 64] |= (uint64_t)1 << (i % 64);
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
 * The space map on disk is a radix tree (coredisk.h).  In memory,
 * mapnodes[k][i] is the block holding node i of level k -- the node that
 * covers the block numbers from i * spanof(k) -- or DISKPTRNULL if nothing
 * in its range is listed.  A checkpoint rewrites, bottom up, the leaves of
 * the dirty blocks and their ancestors, each into a newly allocated block;
 * the blocks of the copies they replace are freed once the checkpoint is
 * durable, so the last checkpoint's tree is never written.
 */
#define SPACEMAXLEVELS 32 /* enough for 2^31 blocks with leaves of 1 and a fan-out of 2 */

static INT leafspan = SPACEMAXLEAFSPAN, fanout = SPACEMAXFANOUT;       /* this file's geometry */
static INT newleafspan = SPACEMAXLEAFSPAN, newfanout = SPACEMAXFANOUT; /* a new file's */
static int maplevel;                                                   /* the root's level */
static INT *mapnodes[SPACEMAXLEVELS];
static INT nmapnodes[SPACEMAXLEVELS]; /* entries of mapnodes[k] */
static INT *oldmapblocks;             /* replaced at the last checkpoint written */
static INT noldmapblocks, oldmapsize;
static INT mapwrites; /* map blocks written by the last checkpoint */

/* The number of block numbers a node of level k covers (more than 2^31 is
   all the same). */
static int64_t spanof(int k) {
    int64_t s = leafspan;

    while (k-- > 0 && s <= INT32_MAX)
        s *= fanout;
    return s;
}

static INT nodeget(int k, int64_t i) {
    return i < nmapnodes[k] ? mapnodes[k][i] : DISKPTRNULL;
}

static void nodeset(int k, INT i, INT block) {
    INT n;

    if (i >= nmapnodes[k]) {
        n = nmapnodes[k] ? nmapnodes[k] : 16;
        while (n <= i)
            n *= 2;
        if (!(mapnodes[k] = realloc(mapnodes[k], (size_t)n * sizeof(**mapnodes))))
            gerror("diskspace: out of memory\n");
        while (nmapnodes[k] < n)
            mapnodes[k][nmapnodes[k]++] = DISKPTRNULL;
    }
    mapnodes[k][i] = block;
}

/* Forget the space map (a new file, or before reading one). */
static void spacemapclear(void) {
    int k;

    for (k = 0; k < SPACEMAXLEVELS; ++k) {
        free(mapnodes[k]);
        mapnodes[k] = NULL;
        nmapnodes[k] = 0;
    }
    noldmapblocks = 0;
    maplevel = 0;
}

static void freeoldmapblocks(void) {
    INT i;

    for (i = 0; i < noldmapblocks; ++i)
        diskfree(oldmapblocks[i]);
    noldmapblocks = 0;
}

/* For the tests: the geometry of the space map of the files made from now
   on (at most SPACEMAXLEAFSPAN blocks per leaf, SPACEMAXFANOUT children). */
void spacemapgeometry(INT newspan, INT newfan) {
    if (newspan < 1 || newspan > SPACEMAXLEAFSPAN || newfan < 2 || newfan > SPACEMAXFANOUT)
        gerror("spacemapgeometry: out of range\n");
    newleafspan = newspan;
    newfanout = newfan;
}

/* For the tests: map blocks written by the last checkpoint; the level of
   the root. */
INT spacemapwrites(void) {
    return mapwrites;
}
INT spacemaplevel(void) {
    return maplevel;
}

/* A new file: an empty space map, of the geometry chosen for new files. */
void spacemapnew(void) {
    spacemapclear();
    leafspan = newleafspan;
    fanout = newfanout;
}

/* Fill mb as node i of level k from the table (a leaf) or from the nodes
   below (an index block); FALSE if it would list nothing. */
static bool packnode(typespacemapblock *mb, int k, INT i) {
    int64_t first = i * spanof(k), b;
    unsigned char *r;
    spaceentry *e;
    INT j, child;
    int m;
    bool any = FALSE;

    memset(mb, 0, sizeof(*mb));
    mb->level = (uint32_t)k;
    mb->first = (int32_t)first;
    if (k == 0) {
        for (j = 0; j < leafspan && (b = first + j) <= INT32_MAX; ++j) {
            if (!(e = *spaceslot((INT)b)) || alldead(e))
                continue;
            r = mb->data + j * SPACERECORDBYTES;
            r[0] = (unsigned char)e->loaves;
            r[1] = (unsigned char)(e->livebytes & 0xFF);
            r[2] = (unsigned char)(e->livebytes >> 8);
            for (m = 0; m < (e->loaves + 7) / 8; ++m)
                r[3 + m] = (unsigned char)(e->dead[m / 8] >> (8 * (m % 8)));
            any = TRUE;
        }
    }
    else {
        for (j = 0; j < fanout; ++j) {
            int32_t c;

            child = nodeget(k - 1, (int64_t)i * fanout + j);
            c = (int32_t)child;
            memcpy(mb->data + 4 * j, &c, sizeof(c));
            any |= child != DISKPTRNULL;
        }
    }
    return any;
}

/* Rewrite node i of level k into a new block (or none, if it would list
   nothing); its old block is freed after the checkpoint. */
static void writenode(int fd, int k, INT i) {
    typespacemapblock mb;
    INT old = nodeget(k, i), block = DISKPTRNULL;

    if (packnode(&mb, k, i)) {
        block = diskalloc().diskblocknumber;
        mb.checksum =
            enfchecksum((char *)&mb + sizeof(mb.checksum), sizeof(mb) - sizeof(mb.checksum));
        diskwritehook(block);
        if (!writefully(fd, (off_t)block * NUMBYTESINLOAF, &mb, sizeof(mb))) {
            fprintf(stderr, "cannot write the space map (%s)\n", strerror(errno));
            gerror("enf.enf: write failed\n");
        }
        ++mapwrites;
    }
    if (old != DISKPTRNULL) {
        if (noldmapblocks == oldmapsize) {
            oldmapsize = oldmapsize ? 2 * oldmapsize : 64;
            if (!(oldmapblocks = realloc(oldmapblocks, (size_t)oldmapsize * sizeof(*oldmapblocks))))
                gerror("diskspace: out of memory\n");
        }
        oldmapblocks[noldmapblocks++] = old;
    }
    nodeset(k, i, block);
}

static int cmpblock(const void *a, const void *b) {
    INT x = *(const INT *)a, y = *(const INT *)b;

    return x < y ? -1 : x > y;
}

/*
 * spacemapwrite(fd, slot) -- the first step of a checkpoint: write the
 * leaves of the space map that hold a dirty block and every node above
 * them, bottom up, each into a new block, and record the root, its level
 * and the geometry in slot.  If a block to list is past the range of the
 * root, new levels are added above the old root.  Nothing of the last checkpoint's map is
 * written; the blocks replaced are freed by spacecheckpointed().
 */
void spacemapwrite(int fd, typecheckpointslot *slot) {
    INT *nodes, n = 0, m, i, highest = 0;
    int k, level = maplevel;
    spaceentry *e;

    mapwrites = 0;
    if (!(nodes = malloc((size_t)(ndirty + SPACEMAXLEVELS + 1) * sizeof(*nodes))))
        gerror("spacemapwrite: out of memory\n");
    for (i = 0; i < ndirty; ++i) {
        if ((e = *spaceslot(dirtyblocks[i])) && e->dirty) {
            nodes[n++] = e->block / leafspan;
            if (e->block > highest)
                highest = e->block;
        }
    }
    /* the tree must cover the highest block it lists (not the high-water
       mark, which counts the map's own blocks) */
    while (spanof(level) <= highest)
        ++level;
    if (level >= SPACEMAXLEVELS)
        gerror("spacemapwrite: the space map is too deep\n");
    qsort(nodes, (size_t)n, sizeof(*nodes), cmpblock);
    for (k = 0; k <= level; ++k) {
        /* the nodes of level k to rewrite: unique, ascending; on a new
           level, node 0 too, above the old root */
        for (i = 0, m = 0; i < n; ++i)
            if (m == 0 || nodes[m - 1] != nodes[i])
                nodes[m++] = nodes[i];
        n = m;
        if (k > maplevel && (n == 0 || nodes[0] != 0)) {
            memmove(nodes + 1, nodes, (size_t)n * sizeof(*nodes));
            nodes[0] = 0;
            ++n;
        }
        for (i = 0; i < n; ++i) {
            writenode(fd, k, nodes[i]);
            nodes[i] /= fanout; /* its father */
        }
    }
    free(nodes);
    maplevel = level;
    slot->maproot = (int32_t)nodeget(level, 0);
    slot->maplevel = (uint32_t)level;
    slot->mapleafspan = (uint16_t)leafspan;
    slot->mapfanout = (uint16_t)fanout;
}

static void mapdamaged(INT block, const char *what) {
    fprintf(stderr, "enf.enf: space-map block %" XU_PRId ": %s\n", block, what);
    gerror("enf.enf: the space map is damaged\n");
}

/* Read node i of level k of the space map from block, and the nodes below
   it: every block a leaf lists is in use and committed. */
static void readnode(int fd, int k, int64_t i, INT block) {
    typespacemapblock mb;
    int64_t first = i * spanof(k);
    const unsigned char *r;
    spaceentry **pp, *e;
    INT j, loaves, live;
    int32_t child;
    int m;

    if (first >= diskhighwater())
        mapdamaged(block, "covers no block of the file");
    if (!diskmarkinuse(block))
        mapdamaged(block, "not a block of the file, or used twice");
    if (!readfully(fd, (off_t)block * NUMBYTESINLOAF, &mb, sizeof(mb)) ||
        mb.checksum !=
            enfchecksum((char *)&mb + sizeof(mb.checksum), sizeof(mb) - sizeof(mb.checksum)))
        mapdamaged(block, "short, or bad checksum");
    if (mb.level != (uint32_t)k || mb.first != first)
        mapdamaged(block, "not the node expected here");
    nodeset(k, (INT)i, block);
    if (k > 0) {
        for (j = 0; j < fanout; ++j) {
            memcpy(&child, mb.data + 4 * j, sizeof(child));
            if (child != DISKPTRNULL)
                readnode(fd, k - 1, i * fanout + j, child);
        }
        return;
    }
    for (j = 0; j < leafspan; ++j) {
        r = mb.data + j * SPACERECORDBYTES;
        if (!(loaves = r[0]))
            continue;
        live = r[1] | (INT)r[2] << 8;
        if (loaves > MAXLOAVESPERBLOCK || live > NUMBYTESINLOAF)
            mapdamaged(block, "bad record");
        if (first + j > INT32_MAX || !diskmarkinuse((INT)(first + j)))
            mapdamaged(block, "lists a block not in the file, or used twice");
        pp = spaceslot((INT)(first + j));
        e = newentry(pp, (INT)(first + j), SPACECOMMITTED);
        e->loaves = (int)loaves;
        e->livebytes = live;
        for (m = 0; m < (loaves + 7) / 8; ++m)
            e->dead[m / 8] |= (uint64_t)r[3 + m] << (8 * (m % 8));
        if ((loaves < 128 && (e->dead[loaves / 64] >> (loaves % 64)) != 0) ||
            (loaves < 64 && e->dead[1] != 0) || alldead(e))
            mapdamaged(block, "bad dead-loaf mask");
    }
}

/*
 * spacemapread(fd, slot) -- at opening, after readcheckpoint(): read the
 * space map slot names, and with it which blocks are in use (diskalloc.c
 * must know the high-water mark).  A map that does not parse means enf.enf
 * is damaged: stop.
 */
void spacemapread(int fd, const typecheckpointslot *slot) {
    spacereset();
    spacemapclear();
    if (slot->mapleafspan < 1 || slot->mapleafspan > SPACEMAXLEAFSPAN || slot->mapfanout < 2 ||
        slot->mapfanout > SPACEMAXFANOUT || slot->maplevel >= SPACEMAXLEVELS)
        gerror("enf.enf: bad checkpoint slot (space map)\n");
    leafspan = slot->mapleafspan;
    fanout = slot->mapfanout;
    maplevel = (int)slot->maplevel;
    if (slot->maproot != DISKPTRNULL)
        readnode(fd, maplevel, 0, slot->maproot);
}

/* CHECK_DISK, after a checkpoint: read the space map back from fd and
   check it against the table: every block in use listed exactly as it is,
   nothing else listed, and the tree in memory the one on disk. */
static INT checknode(int fd, int k, int64_t i, INT block, INT *nodes) {
    typespacemapblock mb, want;
    spaceentry *e;
    INT j, listed = 0;
    int32_t child;

    ++*nodes;
    if (nodeget(k, i) != block)
        gerror("checkspacemap: the tree in memory is not the one on disk\n");
    if (!goodblock(block) || *spaceslot(block))
        gerror("checkspacemap: a map block not in use, or with loaves\n");
    if (!readfully(fd, (off_t)block * NUMBYTESINLOAF, &mb, sizeof(mb)) ||
        mb.checksum !=
            enfchecksum((char *)&mb + sizeof(mb.checksum), sizeof(mb) - sizeof(mb.checksum)))
        gerror("checkspacemap: a map block is unreadable\n");
    if (!packnode(&want, k, (INT)i) || memcmp(mb.data, want.data, sizeof(mb.data)) != 0 ||
        mb.level != want.level || mb.first != want.first)
        gerror("checkspacemap: a map block disagrees with the table\n");
    if (k == 0) {
        for (j = 0; j < leafspan; ++j)
            if (mb.data[j * SPACERECORDBYTES] != 0) {
                ++listed;
                if (!(e = *spaceslot((INT)(i * spanof(0) + j))) || e->state != SPACECOMMITTED ||
                    e->dirty)
                    gerror("checkspacemap: a listed block is not committed\n");
            }
        return listed;
    }
    for (j = 0; j < fanout; ++j) {
        memcpy(&child, mb.data + 4 * j, sizeof(child));
        if (child != DISKPTRNULL)
            listed += checknode(fd, k - 1, i * fanout + j, child, nodes);
    }
    return listed;
}

void checkspacemap(int fd) {
    INT b, n = 0, listed = 0, nodes = 0, known = 0, j;
    spaceentry *e;
    int k;

    for (b = 0; b < SPACEBUCKETS; ++b)
        for (e = spacetable[b]; e; e = e->next)
            ++n;
    if (nodeget(maplevel, 0) != DISKPTRNULL)
        listed = checknode(fd, maplevel, 0, nodeget(maplevel, 0), &nodes);
    for (k = 0; k <= maplevel; ++k)
        for (j = 0; j < nmapnodes[k]; ++j)
            known += mapnodes[k][j] != DISKPTRNULL;
    if (listed != n || known != nodes || ndirty != 0 || noldmapblocks != 0) {
        fprintf(stderr,
                "checkspacemap: %" XU_PRId " blocks in use, %" XU_PRId " listed; %" XU_PRId
                " map blocks in memory, %" XU_PRId " on disk\n",
                n, listed, known, nodes);
        gerror("checkspacemap: the space map disagrees with the table\n");
    }
}

/* For the tests: the number of different owners of the blocks in use. */
INT spacedistinctowners(void) {
    INT i, j, n = 0, count = 0;
    spaceentry *e;
    typeblockowner *seen = NULL;

    for (i = 0; i < SPACEBUCKETS; ++i)
        for (e = spacetable[i]; e; e = e->next, ++count) {
            for (j = 0; j < n && !ownerequal(&seen[j], entryowner(e)); ++j)
                ;
            if (j == n) {
                if (!(seen = realloc(seen, (size_t)(n + 1) * sizeof(*seen))))
                    gerror("spacedistinctowners: out of memory\n");
                seen[n++] = *entryowner(e);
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
   owner, sharing blocks.)
   Fixed: the widths were added from the bottom level up, but tumbler
   addition is not commutative -- adding a higher-level displacement after
   a lower-level one discards the lower digits -- so once the granfilade had
   height 3, a document whose orgl crum was not the first of its family got
   the first one's address (with a document and four versions, versions 4-6
   had version 3's owner and their POOM loaves went into its blocks; an
   owner sweep of version 3 would have freed them).  They are now added from
   the top down, as the sweep (disksweep.c) does. */
static void granfaddress(typecorecrum *crum, tumbler *t) {
    typecorecrum *b;

    if (isfullcrum(crum)) {
        tumblerclear(t);
        return;
    }
    granfaddress((typecorecrum *)weakfindfather(crum), t); /* where the father starts */
    for (b = weakfindleftmostbro(crum); b && b != crum; b = b->rightbro)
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
    *owner = *entryowner(e);
}
