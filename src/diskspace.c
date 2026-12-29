/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/*
 * diskspace.c -- space accounting for enf.enf (docs/storage.md 2.7).
 *
 * One node per block (TODO 36b): a block below the high-water mark is free
 * (diskalloc.c may hand it out), or holds a node, or is a block of the space
 * map.  A node's block is fresh (written since the last checkpoint: nothing
 * the last checkpoint names is in it) or committed (the last checkpoint may
 * use it).  The rule that makes a crash harmless: a committed block is
 * never written.  A node always goes into a new block (writenewnode(),
 * disk.c), which is fresh until the next checkpoint.
 *
 * When a node is rewritten (uniqueoutloaf(), writeapex()) or deleted
 * (releaseorphans()), its old block is dead: no block is shared, so nothing
 * else points at it.  spacekillblock() frees a fresh one at once (the last
 * checkpoint does not know it) and a committed one once the next checkpoint
 * is durable (spacecheckpointed()), since until then the last checkpoint
 * may still use it.  So dead space goes with its block: there is nothing to
 * compact.
 *
 * In memory: a bit per block for whether it holds a node of the next
 * checkpoint (listed) and whether it is fresh; the blocks whose bit changed
 * since the last checkpoint (the dirty list), which a checkpoint visits --
 * spacemapwrite() rewrites the leaves of the space map that hold them (a
 * radix tree of map blocks, copied on write: coredisk.h); and the dead
 * committed blocks to free once it is durable.  So a checkpoint costs what
 * changed, not the size of the file (TODO 32).  The owner of a block is in
 * the block itself (blockowner()).
 * (Until TODO 36b blocks held several loaves, and a table entry per block
 * kept its loaves, dead-loaf mask, live bytes and owner; a block was freed
 * only when all its loaves were dead, so one live loaf kept a block of
 * dead ones: NEW-diskspace.c:space-leaks, fixed by one node per block.)
 */
#include <errno.h>
#include "crum.h"
#include "coredisk.h"

/* ------------------------------------------------------------ bitmaps */

typedef struct {
    unsigned char *bits;
    INT size; /* bytes */
} typebitmap;

static bool bitget(const typebitmap *m, INT n) {
    return n >= 0 && n / 8 < m->size && (m->bits[n / 8] >> (n % 8)) & 1;
}

static void bitset(typebitmap *m, INT n, bool on) {
    if (n / 8 >= m->size) {
        INT size = m->size ? m->size : 256;
        unsigned char *p;

        if (!on)
            return;
        while (n / 8 >= size)
            size *= 2;
        if (!(p = realloc(m->bits, (size_t)size)))
            gerror("diskspace: out of memory\n");
        memset(p + m->size, 0, (size_t)(size - m->size));
        m->bits = p;
        m->size = size;
    }
    if (on)
        m->bits[n / 8] |= (unsigned char)(1u << (n % 8));
    else
        m->bits[n / 8] &= (unsigned char)~(1u << (n % 8));
}

static void bitclear(typebitmap *m) {
    if (m->bits)
        memset(m->bits, 0, (size_t)m->size);
}

/* A growable list of block numbers. */
typedef struct {
    INT *blocks;
    INT n, size;
} typeblocklist;

static void listadd(typeblocklist *l, typediskloafptrdigit block) {
    if (l->n == l->size) {
        l->size = l->size ? 2 * l->size : 256;
        if (!(l->blocks = realloc(l->blocks, (size_t)l->size * sizeof(*l->blocks))))
            gerror("diskspace: out of memory\n");
    }
    l->blocks[l->n++] = block;
}

static typebitmap listed;       /* holds a node the next checkpoint uses */
static typebitmap fresh;        /* written since the last checkpoint */
static typebitmap dirty;        /* on the dirty list */
static typebitmap reached;      /* the last sweep reached it */
static typeblocklist dirtylist; /* blocks whose listed bit changed since the last checkpoint */
static typeblocklist deadlist;  /* dead committed blocks, freed after the next checkpoint */

static void markdirty(typediskloafptrdigit block) {
    if (bitget(&dirty, block))
        return;
    bitset(&dirty, block, TRUE);
    listadd(&dirtylist, block);
}

/* Forget everything (a new run: every block is committed or free). */
void spacereset(void) {
    INT i;

    for (i = 0; i < dirtylist.n; ++i)
        bitset(&dirty, dirtylist.blocks[i], FALSE);
    bitclear(&listed);
    bitclear(&fresh);
    bitclear(&dirty);
    dirtylist.n = 0;
    deadlist.n = 0;
}

/* Forget which blocks are fresh: a new run (initenffile(), or a simulated
   restart in the tests). */
void initincorealloctables(void) {
    spacereset();
}

/* A new node has been written into block, which diskalloc() has just
   handed out (writenewnode()). */
void spacenewblock(typediskloafptrdigit block) {
    if (bitget(&listed, block))
        gerror("spacenewblock: a new block that is already in use\n");
    bitset(&listed, block, TRUE);
    bitset(&fresh, block, TRUE);
    markdirty(block);
}

/* TRUE if block was written since the last checkpoint. */
bool spaceisfresh(typediskloafptrdigit block) {
    return bitget(&fresh, block);
}

/* The node at p is dead (rewritten elsewhere, or deleted).  A fresh block
   is freed now; a committed one at the next checkpoint. */
void spacekillblock(typediskloafptr p) {
    typediskloafptrdigit block = p.diskblocknumber;

    if (block == DISKPTRNULL)
        return;
    if (!bitget(&listed, block)) {
        fprintf(stderr, "spacekillblock: block %" XU_PRId "\n", block);
        gerror("spacekillblock: a block that holds no node, or killed twice\n");
    }
    bitset(&listed, block, FALSE);
    if (bitget(&fresh, block)) {
        /* no checkpoint knows it: nothing to change in the space map (its
           number stays on the dirty list, and is skipped) */
        bitset(&fresh, block, FALSE);
        bitset(&dirty, block, FALSE);
        diskfree(block);
    }
    else {
        markdirty(block);
        listadd(&deadlist, block);
    }
}

static void freeoldmapblocks(void);

/* A checkpoint is durable: the map blocks it replaced are free, so are the
   dead committed blocks, and the fresh blocks are committed.  Only the dirty
   blocks are visited.
   Fixed: this walked the whole space table at every checkpoint, a cost
   that grew with the file (TODO 32). */
void spacecheckpointed(void) {
    INT i;

    freeoldmapblocks();
    for (i = 0; i < deadlist.n; ++i)
        diskfree(deadlist.blocks[i]);
    deadlist.n = 0;
    for (i = 0; i < dirtylist.n; ++i) {
        bitset(&dirty, dirtylist.blocks[i], FALSE);
        bitset(&fresh, dirtylist.blocks[i], FALSE);
    }
    dirtylist.n = 0;
}

/* ------------------------------------------------------------ sweeping */

/* Start a sweep (disksweep.c): no block reached yet. */
void spacesweepstart(void) {
    bitclear(&reached);
}

/* The owner of block (from the block itself). */
static void ownerofblock(typediskloafptrdigit block, typeblockowner *owner) {
    typeuberrawdiskloaf raw;

    actuallyreadrawloaffromhash(&raw, block);
    if (!blockowner(&raw, owner)) {
        fprintf(stderr, "enf.enf: block %" XU_PRId " has a corrupt owner\n", block);
        gerror("enf.enf: a block in use has a corrupt owner\n");
    }
}

/* The node at p is part of owner's tree on disk: its block must hold a node
   of the next checkpoint, of that owner, and be reached only once (no block
   is shared).  Any of these failing means the space accounting is wrong. */
void spacereach(typediskloafptr p, const typeblockowner *owner) {
    typeblockowner have;
    typediskloafptrdigit block = p.diskblocknumber;

    if (!bitget(&listed, block)) {
        fprintf(stderr, "sweep: block %" XU_PRId " holds no node\n", block);
        gerror("sweep: a reachable node in a block not in use\n");
    }
    if (bitget(&reached, block))
        gerror("sweep: a block reached twice (shared)\n");
    ownerofblock(block, &have);
    if (!ownerequal(&have, owner))
        gerror("sweep: a reachable node in another owner's block\n");
    bitset(&reached, block, TRUE);
}

/* After a sweep: the number of node blocks it did not reach (orphans). */
INT spacesweepunreached(void) {
    INT b, n = 0, high = diskhighwater();

    for (b = FIRSTDATABLOCK; b < high; ++b)
        n += bitget(&listed, b) && !bitget(&reached, b);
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
#define SPACEMAXLEVELS 64 /* enough for XU_BLOCK_MAX blocks with leaves of 1 and a fan-out of 2 */

static INT leafspan = SPACEMAXLEAFSPAN, fanout = SPACEMAXFANOUT;       /* this file's geometry */
static INT newleafspan = SPACEMAXLEAFSPAN, newfanout = SPACEMAXFANOUT; /* a new file's */
static int maplevel;                                                   /* the root's level */
static typediskloafptrdigit *mapnodes[SPACEMAXLEVELS];
static INT nmapnodes[SPACEMAXLEVELS];      /* entries of mapnodes[k] */
static typediskloafptrdigit *oldmapblocks; /* replaced at the last checkpoint written */
static INT noldmapblocks, oldmapsize;
static INT mapwrites; /* map blocks written by the last checkpoint */

/* The number of block numbers a node of level k covers (more than
   XU_BLOCK_MAX is all the same; no overflow: XU_BLOCK_MAX * fanout <
   2^63). */
static int64_t spanof(int k) {
    int64_t s = leafspan;

    while (k-- > 0 && s <= XU_BLOCK_MAX)
        s *= fanout;
    return s;
}

static typediskloafptrdigit nodeget(int k, int64_t i) {
    return i < nmapnodes[k] ? mapnodes[k][i] : DISKPTRNULL;
}

static void nodeset(int k, INT i, typediskloafptrdigit block) {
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

/* Fill mb as node i of level k from the listed bits (a leaf) or from the
   nodes below (an index block); FALSE if it would list nothing. */
static bool packnode(typespacemapblock *mb, int k, INT i) {
    int64_t first = i * spanof(k), b;
    INT j, child;
    bool any = FALSE;

    memset(mb, 0, sizeof(*mb));
    diskput32(mb->level, (uint32_t)k);
    diskputi64(mb->first, first);
    if (k == 0) {
        for (j = 0; j < leafspan && (b = first + j) <= XU_BLOCK_MAX; ++j) {
            if (!bitget(&listed, (INT)b))
                continue;
            mb->data[j / 8] |= (unsigned char)(1u << (j % 8));
            any = TRUE;
        }
    }
    else {
        for (j = 0; j < fanout; ++j) {
            child = nodeget(k - 1, (int64_t)i * fanout + j);
            diskputi64(mb->data + 8 * j, child);
            any |= child != DISKPTRNULL;
        }
    }
    return any;
}

/* The checksum of a map block: of the bytes after its checksum field. */
static uint32_t mapchecksum(const typespacemapblock *mb) {
    return enfchecksum((const unsigned char *)mb + sizeof(mb->checksum),
                       sizeof(*mb) - sizeof(mb->checksum));
}

/* Rewrite node i of level k into a new block (or none, if it would list
   nothing); its old block is freed after the checkpoint. */
static void writenode(int fd, int k, INT i) {
    typespacemapblock mb;
    typediskloafptrdigit old = nodeget(k, i), block = DISKPTRNULL;

    if (packnode(&mb, k, i)) {
        block = diskalloc().diskblocknumber;
        diskput32(mb.checksum, mapchecksum(&mb));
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
void spacemapwrite(int fd, typecheckpoint *slot) {
    INT *nodes, n = 0, m, i, b, highest = 0;
    int k, level = maplevel;

    mapwrites = 0;
    if (!(nodes = malloc((size_t)(dirtylist.n + SPACEMAXLEVELS + 1) * sizeof(*nodes))))
        gerror("spacemapwrite: out of memory\n");
    for (i = 0; i < dirtylist.n; ++i) {
        b = dirtylist.blocks[i];
        if (bitget(&dirty, b))
            nodes[n++] = b / leafspan;
        if (bitget(&listed, b) && b > highest)
            highest = b;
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
    slot->maproot = nodeget(level, 0);
    slot->maplevel = (uint32_t)level;
    slot->mapleafspan = (uint16_t)leafspan;
    slot->mapfanout = (uint16_t)fanout;
}

static void mapdamaged(typediskloafptrdigit block, const char *what) {
    fprintf(stderr, "enf.enf: space-map block %" XU_PRId ": %s\n", block, what);
    gerror("enf.enf: the space map is damaged\n");
}

/* Read node i of level k of the space map from block, and the nodes below
   it: every block a leaf lists holds a node and is committed. */
static void readnode(int fd, int k, int64_t i, typediskloafptrdigit block) {
    typespacemapblock mb;
    int64_t first = i * spanof(k), c;
    INT j;

    if (first >= diskhighwater())
        mapdamaged(block, "covers no block of the file");
    if (!diskmarkinuse(block))
        mapdamaged(block, "not a block of the file, or used twice");
    if (!readfully(fd, (off_t)block * NUMBYTESINLOAF, &mb, sizeof(mb)) ||
        diskget32(mb.checksum) != mapchecksum(&mb))
        mapdamaged(block, "short, or bad checksum");
    if (diskget32(mb.level) != (uint32_t)k || diskgeti64(mb.first) != first)
        mapdamaged(block, "not the node expected here");
    nodeset(k, (INT)i, block);
    if (k > 0) {
        for (j = 0; j < fanout; ++j) {
            c = diskgeti64(mb.data + 8 * j);
            if (c == DISKPTRNULL)
                continue;
            if (c < FIRSTDATABLOCK || c > XU_BLOCK_MAX)
                mapdamaged(block, "names a block not in the file");
            readnode(fd, k - 1, i * fanout + j, (INT)c); /* at most XU_BLOCK_MAX */
        }
        return;
    }
    for (j = 0; j < leafspan; ++j) {
        if (!((mb.data[j / 8] >> (j % 8)) & 1))
            continue;
        if (first + j > XU_BLOCK_MAX || !diskmarkinuse((INT)(first + j)))
            mapdamaged(block, "lists a block not in the file, or used twice");
        bitset(&listed, (INT)(first + j), TRUE);
    }
    for (j = leafspan; j < (INT)sizeof(mb.data) * 8; ++j)
        if ((mb.data[j / 8] >> (j % 8)) & 1)
            mapdamaged(block, "lists a block beyond its range");
}

/*
 * spacemapread(fd, slot) -- at opening, after readcheckpoint(): read the
 * space map slot names, and with it which blocks are in use (diskalloc.c
 * must know the high-water mark).  A map that does not parse means enf.enf
 * is damaged: stop.
 */
void spacemapread(int fd, const typecheckpoint *slot) {
    spacereset();
    spacemapclear();
    if (slot->mapleafspan < 1 || slot->mapleafspan > SPACEMAXLEAFSPAN || slot->mapfanout < 2 ||
        slot->mapfanout > SPACEMAXFANOUT || slot->maplevel >= SPACEMAXLEVELS)
        gerror("enf.enf: bad checkpoint slot (space map)\n");
    leafspan = slot->mapleafspan;
    fanout = slot->mapfanout;
    maplevel = (int)slot->maplevel;
    if (slot->maproot != DISKPTRNULL)
        readnode(fd, maplevel, 0, (INT)slot->maproot); /* < highwater: readcheckpoint() */
}

/* CHECK_DISK, after a checkpoint: read the space map back from fd and
   check it against the bits: every node block listed, nothing else listed,
   and the tree in memory the one on disk. */
static INT checknode(int fd, int k, int64_t i, typediskloafptrdigit block, INT *nodes) {
    typespacemapblock mb, want;
    INT j, b, child, listedhere = 0;

    ++*nodes;
    if (nodeget(k, i) != block)
        gerror("checkspacemap: the tree in memory is not the one on disk\n");
    if (!goodblock(block) || bitget(&listed, block))
        gerror("checkspacemap: a map block not in use, or holding a node\n");
    if (!readfully(fd, (off_t)block * NUMBYTESINLOAF, &mb, sizeof(mb)) ||
        diskget32(mb.checksum) != mapchecksum(&mb))
        gerror("checkspacemap: a map block is unreadable\n");
    /* level, first and data: everything after the checksum */
    if (!packnode(&want, k, (INT)i) || memcmp((unsigned char *)&mb + sizeof(mb.checksum),
                                              (unsigned char *)&want + sizeof(want.checksum),
                                              sizeof(mb) - sizeof(mb.checksum)) != 0)
        gerror("checkspacemap: a map block disagrees with the bits\n");
    if (k == 0) {
        for (j = 0; j < leafspan; ++j) {
            if (!((mb.data[j / 8] >> (j % 8)) & 1))
                continue;
            ++listedhere;
            b = (INT)(i * spanof(0) + j);
            if (!goodblock(b) || bitget(&fresh, b) || bitget(&dirty, b))
                gerror("checkspacemap: a listed block is not committed\n");
        }
        return listedhere;
    }
    for (j = 0; j < fanout; ++j) {
        child = (INT)diskgeti64(mb.data + 8 * j); /* packnode() wrote it from an INT */
        if (child != DISKPTRNULL)
            listedhere += checknode(fd, k - 1, i * fanout + j, child, nodes);
    }
    return listedhere;
}

void checkspacemap(int fd) {
    INT b, n = 0, inmap = 0, nodes = 0, known = 0, j, high = diskhighwater();
    int k;

    for (b = FIRSTDATABLOCK; b < high; ++b)
        n += bitget(&listed, b);
    if (nodeget(maplevel, 0) != DISKPTRNULL)
        inmap = checknode(fd, maplevel, 0, nodeget(maplevel, 0), &nodes);
    for (k = 0; k <= maplevel; ++k)
        for (j = 0; j < nmapnodes[k]; ++j)
            known += mapnodes[k][j] != DISKPTRNULL;
    if (inmap != n || known != nodes || dirtylist.n != 0 || deadlist.n != 0 || noldmapblocks != 0) {
        fprintf(stderr,
                "checkspacemap: %" XU_PRId " node blocks, %" XU_PRId " listed; %" XU_PRId
                " map blocks in memory, %" XU_PRId " on disk\n",
                n, inmap, known, nodes);
        gerror("checkspacemap: the space map disagrees with the bits\n");
    }
}

/* For the tests: the number of different owners of the node blocks. */
INT spacedistinctowners(void) {
    INT b, j, n = 0, high = diskhighwater();
    typeblockowner *seen = NULL, owner;

    for (b = FIRSTDATABLOCK; b < high; ++b) {
        if (!bitget(&listed, b))
            continue;
        ownerofblock(b, &owner);
        for (j = 0; j < n && !ownerequal(&seen[j], &owner); ++j)
            ;
        if (j == n) {
            if (!(seen = realloc(seen, (size_t)(n + 1) * sizeof(*seen))))
                gerror("spacedistinctowners: out of memory\n");
            seen[n++] = owner;
        }
    }
    free(seen);
    return n;
}

/* For the tests: the state of block: "fresh" or "committed" if it holds a
   node, else "unknown" (free, dead, or a map block). */
const char *spacestate(typediskloafptrdigit block) {
    if (!bitget(&listed, block))
        return "unknown";
    return bitget(&fresh, block) ? "fresh" : "committed";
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
   number of bytes.  It starts every node's block (packnode(),
   corediskout.c). */
INT ownerpack(const typeblockowner *owner, char *p) {
    tumbler t = owner->doc;

    *p = (char)owner->kind;
    return owner->kind == OWNERDOCUMENT ? 1 + tumblerfixedtoptr(&t, (humber)(p + 1)) : 1;
}

/* The bytes owner takes in a block. */
INT ownersize(const typeblockowner *owner) {
    char buf[MAXBLOCKOWNERBYTES + 8];

    return ownerpack(owner, buf);
}

/* The offset of the node in block (after its owner), or 0 if the owner is
   corrupt. */
INT blocknodeoffset(typeuberrawdiskloaf *block) {
    unsigned char *p = (unsigned char *)block->rawdiskloaf;
    INT n;

    switch (*p) {
        case OWNERGRANF:
        case OWNERSPANF:
            return 1;
        case OWNERDOCUMENT:
            if (lengthof((humber)(p + 1)) > MAXPACKEDHUMBER)
                return 0;
            n = intof((humber)(p + 1)); /* the packed tumbler's length */
            if (n < 1 || n > MAXPACKEDTUMBLER)
                return 0;
            return 1 + n;
        default:
            return 0;
    }
}

/* The owner recorded in block; FALSE if it is corrupt. */
bool blockowner(typeuberrawdiskloaf *block, typeblockowner *owner) {
    typepackreader r;

    memset(owner, 0, sizeof(*owner));
    if (!blocknodeoffset(block))
        return FALSE;
    owner->kind = (unsigned char)block->rawdiskloaf[0];
    if (owner->kind == OWNERDOCUMENT) {
        r.p = block->rawdiskloaf + 1;
        r.end = block->rawdiskloaf + sizeof(block->rawdiskloaf);
        packedtumbler(&r, &owner->doc, "block owner (document)");
    }
    return TRUE;
}

/* The owner of block p must be crum's (CHECK_DISK, when reading the node at
   p into crum or its sons). */
void checkblockowner(typediskloafptr p, typecorecrum *crum) {
    typeblockowner have, want;

    ownerofblock(p.diskblocknumber, &have);
    crumowner(crum, &want);
    if (!ownerequal(&have, &want)) {
#if DEBUG_DISK
        fprintf(stderr, "block %" XU_PRId ": owner kind %" XU_PRId ", expected %" XU_PRId "\n",
                (INT)p.diskblocknumber, have.kind, want.kind);
        dumptumbler(&have.doc);
        dumptumbler(&want.doc);
#endif
        gerror("checkblockowner: the block belongs to another owner\n");
    }
}
