/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/*
 * diskalloc.c -- the blocks of enf.enf: which are in use, the checkpoint
 * slots, and the space map saved at each checkpoint (docs/storage.md).
 *
 * In memory, a bit per block below the high-water mark says whether it is
 * in use; diskalloc() takes the lowest free block, or grows the file.  There
 * is no size limit but the device's.  (This replaced a fixed 50-block
 * bitmap rewritten in place at each checkpoint, which capped enf.enf at
 * about 400 MB.)
 *
 * A checkpoint writes the leaves of the space map that changed and their
 * paths to its root (diskspace.c: the blocks holding nodes)
 * into newly allocated blocks, then the slot that names the root.  Opening
 * reads the slot and the map: every block below the high-water mark that
 * the map does not list is free.  The map blocks a checkpoint replaces,
 * like dead nodes' blocks, are freed only once its slot is durable.
 */
/* F_FULLFSYNC (syncfile()) is a Darwin extension, hidden by the
   Makefile's _XOPEN_SOURCE unless _DARWIN_C_SOURCE is set. */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#endif
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "crum.h"
#include "coredisk.h"
#include "segment.h"
#include "settings.h"
#include "stats.h"
#include "reqlog.h"
#include "backup.h"
#include "engine.h"

INT maximumsetupsize = 0;

static bool isinuse(INT n) {
    return n >= FIRSTDATABLOCK && n < xu.alloc.highwater && (xu.alloc.inuse[n / 8] >> (n % 8)) & 1;
}

static void setinuse(INT n, bool used) {
    assert(n >= 0);
    if (!xu.alloc.inuse || n / 8 >= xu.alloc.inusesize) { /* no array yet: inusesize is 0 */
        INT size = xu.alloc.inusesize ? xu.alloc.inusesize : 256;
        unsigned char *p;

        while (n / 8 >= size)
            size *= 2;
        if (!(p = realloc(xu.alloc.inuse, (size_t)size)))
            gerror("diskalloc: out of memory\n");
        memset(p + xu.alloc.inusesize, 0, (size_t)(size - xu.alloc.inusesize));
        xu.alloc.inuse = p;
        xu.alloc.inusesize = size;
    }
    if (used)
        xu.alloc.inuse[n / 8] |= (unsigned char)(1u << (n % 8));
    else
        xu.alloc.inuse[n / 8] &= (unsigned char)~(1u << (n % 8));
}

/*
 * sonptrbytes() -- the bytes the fan-out counts for a disk pointer not yet
 * assigned (diskformat.h): the humber length of sonptrbound(highwater),
 * fixed at opening and after each checkpoint, so that the fan-out's
 * estimates -- and the decision to keep a POOM inline, made before its sons
 * are written and again when they are packed -- do not change within a
 * request and its checkpoint.  Every block number assigned until the next
 * checkpoint is below the high-water mark then, which is below the bound
 * unless one request and its checkpoint allocate more blocks than the file
 * has plus 2^31 (4 TiB at 2 KB): packnode() refuses a node that does not
 * fit its block, and CHECK_DISK compares the estimates with what was
 * packed (checksonsbytes()).  It is xu.alloc.sonptrbytesnow.
 */

/* The largest block number counted for a file whose high-water mark is
   high: twice it, plus 2^31; at least 2^32 - 1 (a five-byte humber). */
uint64_t sonptrbound(typediskloafptrdigit high) {
    uint64_t b = 2 * (uint64_t)high + ((uint64_t)1 << 31); /* high <= XU_BLOCK_MAX < 2^62 */

    return b < UINT32_MAX ? UINT32_MAX : b;
}

INT sonptrbytes(void) {
    return xu.alloc.sonptrbytesnow;
}

static void setsonptrbytes(void) {
    xu.alloc.sonptrbytesnow =
        (INT)humber64length(sonptrbound(xu.alloc.highwater)); /* 5 .. MAXPACKEDHUMBER */
}

/* Forget which blocks are in use; the file has blocks below highwater. */
static void resetinuse(typediskloafptrdigit newhighwater) {
    free(xu.alloc.inuse);
    xu.alloc.inuse = NULL;
    xu.alloc.inusesize = 0;
    xu.alloc.highwater = newhighwater;
    xu.alloc.lowestfree = FIRSTDATABLOCK;
    if (xu.alloc.highwater > FIRSTDATABLOCK)
        setinuse(xu.alloc.highwater - 1, FALSE); /* size the bit array */
    setsonptrbytes();
}

/* Mark block n in use (reading the space map); FALSE if it is not a
   block of the file or is already in use. */
bool diskmarkinuse(INT n) {
    if (n < FIRSTDATABLOCK || n >= xu.alloc.highwater || isinuse(n))
        return FALSE;
    setinuse(n, TRUE);
    return TRUE;
}

/* The high-water mark: the blocks of the file are below it. */
typediskloafptrdigit diskhighwater(void) {
    return xu.alloc.highwater;
}

/* The number of blocks in use (for the tests). */
INT diskblocksinuse(void) {
    INT n, count = 0;

    for (n = FIRSTDATABLOCK; n < xu.alloc.highwater; ++n)
        count += isinuse(n);
    return count;
}

/* Call fn(length, arg) for each maximal stretch of free blocks below the
   high-water mark, lowest first (stats.c: the layout of the file). */
void diskfreeextents(void (*fn)(INT length, void *arg), void *arg) {
    INT n = FIRSTDATABLOCK, start;

    while (n < xu.alloc.highwater) {
        if (isinuse(n)) {
            ++n;
            continue;
        }
        for (start = n; n < xu.alloc.highwater && !isinuse(n); ++n)
            ;
        fn(n - start, arg);
    }
}

/*
 * diskalloc() -- a free block: the lowest one, or a new one at the end of
 * the file.
 */
/* Fixed: a full bitmap (about 400 MB of file) aborted with gerror(); the
   bitmap is gone, and the file grows as far as the device allows. */
typediskloafptr diskalloc(void) {
    typediskloafptr ret;
    INT n;

    for (n = xu.alloc.lowestfree; n < xu.alloc.highwater && isinuse(n); ++n)
        ;
    if (n == xu.alloc.highwater) {
        if (xu.alloc.highwater == XU_BLOCK_MAX)
            /* failure: any request */
            xu_fail(XU_ELIMIT, "limit exceeded: enf.enf has %" XU_PRId " blocks",
                    (INT)XU_BLOCK_MAX);
        ++xu.alloc.highwater;
    }
    setinuse(n, TRUE);
    xu.alloc.lowestfree = n + 1;
    ret.diskblocknumber = n;
    if (maximumsetupsize && ret.diskblocknumber >= maximumsetupsize) {
        xu.alloc.maximumsetupsizehasbeenhit = TRUE;
    }
    return (ret);
}

/* Return block n to free space. */
void diskfree(typediskloafptrdigit n) {
    if (n == DISKPTRNULL)
        return;
    if (!isinuse(n)) {
        gerror("Unallocated block in diskfree.\n");
    }
    if (backupdefer(n)) /* a block of the checkpoint a backup is copying: freed after it */
        return;
    setinuse(n, FALSE);
    if (n < xu.alloc.lowestfree)
        xu.alloc.lowestfree = n;
    /* Fixed: a freed block stayed in the block cache (so it could still be
       read, see cashedisk.c) and in the partial-allocation free tables (so
       partialdiskalloc() handed out space in it, and writing there aborted
       or gave the block two owners once it was reallocated; the tables went
       with TODO 36b). */
    removefromhash(n);
    forgetdirtyblock(n); /* a fresh block that died before the checkpoint */
}

/* For a backup (backup.c), right after a checkpoint: a copy of the bits of
   the blocks in use -- the checkpoint's nodes, space map and segment table
   -- below the high-water mark (malloc()ed, *size bytes; NULL if there are
   none), and the high-water mark. */
unsigned char *diskinusecopy(INT *size, typediskloafptrdigit *highwater) {
    INT n = (xu.alloc.highwater + 7) / 8;
    unsigned char *p;

    *highwater = xu.alloc.highwater;
    *size = 0;
    if (n == 0 || !xu.alloc.inuse)
        return NULL;
    if (n > xu.alloc.inusesize)
        n = xu.alloc.inusesize;
    if (!(p = malloc((size_t)n)))
        gerror("diskalloc: out of memory\n");
    memcpy(p, xu.alloc.inuse, (size_t)n);
    *size = n;
    return p;
}

/*
 * diskreadonly(fd) -- after readcheckpoint(fd): read the space map and the
 * segment table the slot names, writing nothing and opening no segment
 * file, so that a copy of a store can be checked where it lies (backup.c:
 * backend -V).  Not for a store that is to be used: no request may run.
 */
void diskreadonly(int fd) {
    resetinuse((INT)xu.alloc.slotread.highwater); /* at most XU_BLOCK_MAX: readcheckpoint() */
    initincorealloctables();
    xu.disk.enffiledes = fd;
    spacemapread(fd, &xu.alloc.slotread);
    segreadtable(fd, &xu.alloc.slotread);
}

/* Fixed: there was no range check, so a negative block number (e.g.
   DISKPTRNULL) or one past the bitmap from a corrupt disk pointer read
   outside the bitmap.  Such numbers are never good blocks. */
bool goodblock(typediskloafptrdigit diskptr) {
    return isinuse(diskptr);
}

/*
 * A new store's id: 16 random bytes from /dev/urandom, recorded in every
 * slot.  It tells one store's backups from another's (backup.c: a sealed
 * segment file is shared with an earlier backup only of the same store).
 */
static void newstoreid(unsigned char *id) {
    int fd = open("/dev/urandom", O_RDONLY);

    if (fd < 0 || read(fd, id, STOREIDBYTES) != STOREIDBYTES) { /* (all at once from urandom) */
        perror("/dev/urandom");
        gerror("cannot choose an id for the new store\n");
    }
    close(fd);
}

/*
 * After opening: if the checkpoint is a backup's copy (SLOTBACKUPCOPY,
 * backup.c) -- a store restored from a backup -- give the store a new id
 * and checkpoint at once.  From here on its history differs from the
 * original's, whose later backups have the same segment file numbers with
 * other bytes in them; with the old id, a backup of the restored store
 * would hard-link such a file (backup.c links a sealed file an earlier
 * backup of the same store has, by number and length).
 */
void diskrestored(int fd) {
    char id[2 * STOREIDBYTES + 1];

    if (!(xu.alloc.slotread.flags & SLOTBACKUPCOPY))
        return;
    newstoreid(xu.alloc.storeid);
    storeidstring(xu.alloc.storeid, id);
    fprintf(stderr, "enf.enf is a copy of a backup (checkpoint %llu): the store's new id is %s\n",
            (unsigned long long)xu.alloc.checkpointsequence, id);
    writecheckpoint(fd);
}

/* The store's id, as 32 hex digits and a NUL in buf. */
void storeidstring(const unsigned char *id, char *buf) {
    int i;

    for (i = 0; i < STOREIDBYTES; ++i)
        snprintf(buf + 2 * i, 3, "%02x", id[i]);
}

const unsigned char *diskstoreid(void) {
    return xu.alloc.storeid;
}

/*
 * At opening an existing store: refuse a store.node given that is not the
 * store's node -- the node is chosen when the store is made, and every
 * address in it is under that node.  Like bad settings, not a failure of a
 * request: the program cannot start (exit status 1).
 */
void checkstorenode(void) {
    tumbler given;

    if (!storenode[0])
        return;
    if (!parsenode(storenode, &given))
        gerror("store.node is not a node address\n"); /* (settingscheck()) */
    if (!tumblereq(&given, &xu.alloc.storenode)) {
        fprintf(stderr, "store.node is %s, but this store's node is %s: refusing to open it\n",
                storenode, tumblerstring(&xu.alloc.storenode));
        exit(1);
    }
}

/* The store's node (chosen when the store was made). */
const tumbler *diskstorenode(void) {
    return &xu.alloc.storenode;
}

/* A new enf.enf: no block in use, its node store.node (default 1.1). */
void initheader(void) {
    newstoreid(xu.alloc.storeid);
    tumblerclear(&xu.alloc.storenode);
    if (!storenode[0]) {
        if (!tumblersetdigit(&xu.alloc.storenode, 0, 1) ||
            !tumblersetdigit(&xu.alloc.storenode, 1, 1)) /* 1.1 */
            assert(FALSE);
    }
    else if (!parsenode(storenode, &xu.alloc.storenode)) {
        gerror("store.node is not a node address\n"); /* (settingscheck()) */
    }
    resetinuse(FIRSTDATABLOCK);
    initincorealloctables();
    spacemapnew();
    segnewstore();
}

/* FNV-1a, for the checkpoint slots and the space map. */
uint32_t enfchecksum(const void *p, size_t n) {
    const unsigned char *b = p;
    uint32_t h = 2166136261u;

    while (n--) {
        h ^= *b++;
        h *= 16777619u;
    }
    return h;
}

/*
 * readallocinfo(fd) -- after readcheckpoint(): read the space map the slot
 * names, and with it which blocks are in use.  A map that is short,
 * corrupt or names impossible blocks means enf.enf is damaged: stop.
 */
bool readallocinfo(int fd) {
    resetinuse((INT)xu.alloc.slotread.highwater); /* at most XU_BLOCK_MAX: readcheckpoint() */
    initincorealloctables();
    xu.disk.enffiledes = fd;
    spacemapread(fd, &xu.alloc.slotread);
    segopen(fd, &xu.alloc.slotread);
    return (TRUE);
}

/* The checksum of slot: its fixed fields and the apex records (as on
   disk: little-endian; also for the tests, which alter a slot). */
uint32_t slotchecksum(const typecheckpointslot *slot) {
    uint32_t h = enfchecksum(slot, offsetof(typecheckpointslot, checksum));
    const unsigned char *b = slot->roots;
    size_t n = diskget16(slot->rootbytes);

    while (n--) { /* FNV-1a, continued over the records */
        h ^= *b++;
        h *= 16777619u;
    }
    return h;
}

/* Pack the fixed fields cp, the apex records already in slot->roots
   (rootbytes of them), the magic number, the format and the checksum into
   slot, little-endian (TODO 16). */
static void slotpack(const typecheckpoint *cp, size_t rootbytes, typecheckpointslot *slot) {
    diskput32(slot->magic, ENFMAGIC);
    diskput32(slot->format, ENFFORMAT);
    diskput64(slot->sequence, cp->sequence);
    diskput32(slot->blocksize, cp->blocksize);
    diskput32(slot->places, cp->places);
    diskputi64(slot->highwater, cp->highwater);
    diskputi64(slot->maproot, cp->maproot);
    diskput32(slot->maplevel, cp->maplevel);
    diskput16(slot->mapleafspan, cp->mapleafspan);
    diskput16(slot->mapfanout, cp->mapfanout);
    diskput16(slot->rootbytes, (uint16_t)rootbytes);
    diskput16(slot->digitbits, cp->digitbits);
    diskputi64(slot->activesegment, cp->activesegment);
    diskputi64(slot->activelength, cp->activelength);
    diskput16(slot->segshift, cp->segshift);
    diskput16(slot->tablelevel, cp->tablelevel);
    diskputi64(slot->tableroot, cp->tableroot);
    diskput64(slot->lastrequest, cp->lastrequest);
    memcpy(slot->storeid, cp->storeid, STOREIDBYTES);
    diskput32(slot->flags, cp->flags);
    diskput32(slot->checksum, slotchecksum(slot));
}

/* Read checkpoint slot 0 or 1 into slot, its fixed fields decoded into cp;
   TRUE if it is valid for this build. */
static bool readslot(int fd, int which, typecheckpointslot *slot, typecheckpoint *cp) {
    if (!readfully(fd, (off_t)which * NUMBYTESINLOAF, slot, sizeof(*slot)))
        return (FALSE);
    if (diskget32(slot->magic) != ENFMAGIC || diskget32(slot->format) != ENFFORMAT ||
        diskget16(slot->rootbytes) > sizeof(slot->roots) ||
        diskget32(slot->checksum) != slotchecksum(slot))
        return (FALSE);
    cp->sequence = diskget64(slot->sequence);
    cp->blocksize = diskget32(slot->blocksize);
    cp->places = diskget32(slot->places);
    cp->digitbits = diskget16(slot->digitbits);
    cp->activesegment = diskgeti64(slot->activesegment);
    cp->activelength = diskgeti64(slot->activelength);
    cp->segshift = diskget16(slot->segshift);
    cp->tablelevel = diskget16(slot->tablelevel);
    cp->tableroot = diskgeti64(slot->tableroot);
    cp->lastrequest = diskget64(slot->lastrequest);
    memcpy(cp->storeid, slot->storeid, STOREIDBYTES);
    cp->flags = diskget32(slot->flags);
    cp->highwater = diskgeti64(slot->highwater);
    cp->maproot = diskgeti64(slot->maproot);
    cp->maplevel = diskget32(slot->maplevel);
    cp->mapleafspan = diskget16(slot->mapleafspan);
    cp->mapfanout = diskget16(slot->mapfanout);
    return (TRUE);
}

/* Pack root, the apex record of the granfilade or the spanfilade, at *pp
   (before end): a byte, 0 if it has none yet, else 1 and the record.  FALSE
   if it does not fit. */
static bool packroot(const typeapexrecord *root, char **pp, const char *end) {
    char buf[2 * sizeof(typeapexrecord) + 16], *p = buf;

    if (root->sonorigin.diskblocknumber == DISKPTRNULL) {
        *p++ = 0;
    }
    else {
        *p++ = 1;
        hputapex(root, &p);
    }
    if (p - buf > end - *pp)
        return FALSE;
    memcpy(*pp, buf, (size_t)(p - buf));
    *pp += p - buf;
    return TRUE;
}

/* Pack the store's node at *pp (before end), as tumblerfixedtoptr() does.
   FALSE if it does not fit. */
static bool packnode(const tumbler *node, char **pp, const char *end) {
    char buf[MAXPACKEDTUMBLER + 16];
    tumbler t = *node;
    INT n = tumblerfixedtoptr(&t, (humber)buf);

    if (n > end - *pp)
        return FALSE;
    memcpy(*pp, buf, (size_t)n); /* (a few bytes: tumblerfixedtoptr()) */
    *pp += n;
    return TRUE;
}

/* Read the node packed by packnode() at *pp; a corrupt slot if it is not
   a node address. */
static void unpacknode(tumbler *node, char **pp, const char *end) {
    typepackreader r;

    r.p = *pp;
    r.end = end;
    packedtumbler(&r, node, "checkpoint slot (node)");
    if (!isvalidnode(node))
        gerror("enf.enf: bad checkpoint slot (node)\n");
    *pp = r.p;
}

/* Read a root packed by packroot() at *pp (its enftype is set). */
static void unpackroot(typeapexrecord *root, char **pp, const char *end) {
    typepackreader r;

    if (*pp >= end || (**pp != 0 && **pp != 1))
        gerror("enf.enf: bad checkpoint slot (roots)\n");
    clear(&root->cwid, sizeof(root->cwid));
    clear(&root->cdsp, sizeof(root->cdsp));
    root->height = 0;
    root->sonorigin.diskblocknumber = DISKPTRNULL;
    if (*(*pp)++ == 1) {
        r.p = *pp;
        r.end = end;
        hgetapex(&r, root);
        *pp = r.p;
    }
}

/*
 * readcheckpoint(fd) -- read the newer valid checkpoint slot of an existing
 * enf.enf: the roots, the space map's place and the sequence number.  A
 * file without a valid slot (damaged, or not this format) is refused: the
 * backend stops rather than discard its contents.  So is one made with
 * another block size, number of tumbler places or digit width (the small
 * build cannot read what the ordinary one may have written, nor the other
 * way round, docs/storage.md 2.1).
 */
/* Fixed: an existing file whose header said !hasenftops (e.g. after a
   crash before the header was written, or a short read) was silently
   re-initialized, discarding everything in it. */
bool readcheckpoint(int fd) {
    typecheckpointslot slot[2];
    typecheckpoint cp[2], *use;
    bool ok0 = readslot(fd, 0, &slot[0], &cp[0]), ok1 = readslot(fd, 1, &slot[1], &cp[1]);
    int which;

    if (!ok0 && !ok1) {
        fprintf(stderr,
                "enf.enf has no valid checkpoint (damaged, or not an enf.enf of "
                "format %d): refusing to use it\n",
                ENFFORMAT);
        gerror("enf.enf has no valid checkpoint\n");
    }
    which = !ok1 || (ok0 && cp[0].sequence > cp[1].sequence) ? 0 : 1;
    use = &cp[which];
    if (use->blocksize != NUMBYTESINLOAF || use->places != NPLACES ||
        use->digitbits != XU_WORD_BITS) {
        fprintf(stderr,
                "enf.enf was made with %u-byte blocks, %u-place tumblers and %u-bit digits; "
                "this backend uses %d, %d and %d\n",
                (unsigned)use->blocksize, (unsigned)use->places, (unsigned)use->digitbits,
                (int)NUMBYTESINLOAF, NPLACES, XU_WORD_BITS);
        gerror("enf.enf was made by another configuration\n");
    }
    if (use->highwater < FIRSTDATABLOCK || use->highwater > XU_BLOCK_MAX ||
        (use->maproot != DISKPTRNULL &&
         (use->maproot < FIRSTDATABLOCK || use->maproot >= use->highwater)))
        gerror("enf.enf: bad checkpoint slot\n");
    xu.alloc.checkpointsequence = use->sequence;
    memcpy(xu.alloc.storeid, use->storeid, STOREIDBYTES);
    reqlogsetlast(use->lastrequest);
    {
        char *p = (char *)slot[which].roots, *end = p + diskget16(slot[which].rootbytes);

        xu.alloc.granfroot.enftype = GRAN;
        xu.alloc.spanfroot.enftype = SPAN;
        unpacknode(&xu.alloc.storenode, &p, end);
        unpackroot(&xu.alloc.granfroot, &p, end);
        unpackroot(&xu.alloc.spanfroot, &p, end);
    }
    xu.alloc.slotread = *use;
    return (TRUE);
}

/* Fixed: crash consistency: blocks the last checkpoint used were written
   in place before the new slot -- new loaves packed into partly filled
   committed blocks, refcounts, the partial-free table, the bitmap -- so a
   crash part way through a checkpoint left the old slot pointing at
   modified blocks, and a bitmap that could list blocks in use as free (or,
   later, leak the blocks allocated since the last checkpoint).  Now a
   committed block is never written, a dead one is freed only after the
   next checkpoint (diskspace.c), and the space map is written to new
   blocks.  Shown by tests/unit/data/engine-crash.txt. */
/*
 * After a durable checkpoint: cut the free blocks at the end of the file
 * (TODO 36b), so that enf.enf stays proportional to what is in use.  Safe:
 * nothing the durable checkpoint uses is there, and if a crash comes before
 * the next slot records the lower high-water mark, the blocks between are
 * simply free (diskalloc() grows the file again when it reaches them).
 */
static void trimfile(int fd) {
    INT n = xu.alloc.highwater;

    while (n > FIRSTDATABLOCK && !isinuse(n - 1))
        --n;
    if (n == xu.alloc.highwater)
        return;
    if (ftruncate(fd, (off_t)n * NUMBYTESINLOAF) != 0) {
        perror("ftruncate enf.enf");
        gerror("enf.enf: cannot cut its free tail\n");
    }
    xu.alloc.highwater = n;
    if (xu.alloc.lowestfree > n)
        xu.alloc.lowestfree = n;
}

/*
 * Make what has been written to fd durable.  On macOS fsync() only hands
 * the data to the drive, whose cache may still lose it in a power failure;
 * F_FULLFSYNC asks the drive to flush too.  Some file systems refuse it,
 * and then fsync() is the best there is.
 */
void syncfile(int fd) {
    ++xustats.syncs;
    if (unsafenosync) /* benchmarks only (settings.c) */
        return;
#if defined(F_FULLFSYNC)
    if (fcntl(fd, F_FULLFSYNC) == 0)
        return;
#endif
    if (fsync(fd) != 0) {
        perror("fsync");
        gerror("fsync failed\n");
    }
}

/*
 * writecheckpoint(fd) -- commit what has been written (the engine's callers
 * first check it under CHECK_DISK: checktreesondisk()): the fresh blocks
 * the new nodes went into, each once (flushdirtyblocks(): until now they were
 * only in memory); the space map's changed blocks, into newly allocated
 * blocks (spacemapwrite()); an fsync;
 * the next checkpoint slot, which records the apexes granfroot and spanfroot
 * (writeenfilades() has written them) and the map; an fsync.  Then the
 * blocks the new checkpoint no longer uses -- dead nodes' blocks and the
 * map blocks replaced -- are freed and the fresh ones are committed
 * (spacecheckpointed()), and free blocks at the end of the file are cut
 * off (trimfile()).
 */
/* Fixed: the whole space map was rewritten at each checkpoint, about 10
   bytes per block in use, so a checkpoint's cost grew with the file
   (TODO 32): 158 KB per checkpoint by the end of a session of 8,000
   inserts, 1.27 GB over the session. */
void writecheckpoint(int fd) {
    typecheckpointslot slot;
    typecheckpoint cp;
    size_t rootbytes;

    memset(&slot, 0, sizeof(slot));
    memset(&cp, 0, sizeof(cp));
    {
        char *p = (char *)slot.roots, *end = p + sizeof(slot.roots);

        /* A limit: with very long tumblers (or small blocks and many tumbler
           places) the two apex records might not fit the slot.  Checked
           before anything is written, so the request is refused (an abort,
           since it has changed something) and the last checkpoint stays the
           one that opens. */
        if (!packnode(&xu.alloc.storenode, &p, end) || !packroot(&xu.alloc.granfroot, &p, end) ||
            !packroot(&xu.alloc.spanfroot, &p, end))
            /* failure: any request */
            xu_fail(XU_ELIMIT,
                    "limit exceeded: the apexes of the granfilade and the spanfilade do not fit a "
                    "checkpoint slot");
        rootbytes = (size_t)(p - (char *)slot.roots);
    }
    segsync();          /* the content they refer to, first (segment.c) */
    flushdirtyblocks(); /* the nodes written since the last checkpoint */
    spacemapwrite(fd, &cp);
    segtablewrite(fd, &cp); /* the segment table's changed blocks (segment.c) */
    syncfile(fd);
    cp.sequence = xu.alloc.checkpointsequence + 1;
    cp.blocksize = NUMBYTESINLOAF;
    cp.places = NPLACES;
    cp.digitbits = XU_WORD_BITS;
    cp.lastrequest = reqloglast();
    memcpy(cp.storeid, xu.alloc.storeid, STOREIDBYTES);
    segcheckpoint(&cp);
    cp.highwater = xu.alloc.highwater;
    slotpack(&cp, rootbytes, &slot);
    diskwritehook((INT)(cp.sequence & 1));
    if (!writefully(fd, (off_t)(cp.sequence & 1) * NUMBYTESINLOAF, &slot, sizeof(slot))) {
        fprintf(stderr, "cannot write the checkpoint slot (%s)\n", strerror(errno));
        gerror("enf.enf: write failed\n");
    }
    syncfile(fd);
    ++xustats.checkpoints;
    xu.alloc.checkpointsequence = cp.sequence;
    spacecheckpointed();
    segtablecheckpointed();
    trimfile(fd);
    setsonptrbytes();
    reqlogcheckpointed();
#if CHECK_DISK
    checkspacemap(fd);
    checksegtable(fd);
#endif
}
