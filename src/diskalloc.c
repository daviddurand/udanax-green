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
 * A checkpoint writes the space map (diskspace.c: the blocks in use with
 * their loaves) into newly allocated blocks, then the slot that names it.
 * Opening reads the slot and the map: every block below the high-water mark
 * that the map does not list is free.  The previous map's blocks, like
 * dead loaves, are freed only once the new slot is durable.
 */
/* F_FULLFSYNC (syncenffile()) is a Darwin extension, hidden by the
   Makefile's _XOPEN_SOURCE unless _DARWIN_C_SOURCE is set. */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#endif
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "crum.h"
#include "coredisk.h"

typediskloafptr granfroot = {DISKPTRNULL, 0};
typediskloafptr spanfroot = {DISKPTRNULL, 0};
uint64_t checkpointsequence = 0;

bool maximumsetupsizehasbeenhit = FALSE;
INT maximumsetupsize = 0;

/* Blocks in use: a bit per block below highwater. */
static unsigned char *inuse;
static INT inusesize; /* bytes of inuse */
static INT highwater = FIRSTDATABLOCK;
static INT lowestfree = FIRSTDATABLOCK; /* no free block below this */

/* The blocks of the space map of the last checkpoint (freed at the next). */
static INT *mapblocks;
static INT nmapblocks;

/* What the last valid slot says about the space map (readcheckpoint()). */
static INT slotmapblock = DISKPTRNULL;
static uint32_t slotmaplength, slotmapchecksum;
static INT slothighwater = FIRSTDATABLOCK;

static bool isinuse(INT n) {
    return n >= FIRSTDATABLOCK && n < highwater && (inuse[n / 8] >> (n % 8)) & 1;
}

static void setinuse(INT n, bool used) {
    if (n / 8 >= inusesize) {
        INT size = inusesize ? inusesize : 256;
        unsigned char *p;

        while (n / 8 >= size)
            size *= 2;
        if (!(p = realloc(inuse, (size_t)size)))
            gerror("diskalloc: out of memory\n");
        memset(p + inusesize, 0, (size_t)(size - inusesize));
        inuse = p;
        inusesize = size;
    }
    if (used)
        inuse[n / 8] |= (unsigned char)(1u << (n % 8));
    else
        inuse[n / 8] &= (unsigned char)~(1u << (n % 8));
}

/* Forget which blocks are in use; the file has blocks below highwater. */
static void resetinuse(INT newhighwater) {
    free(inuse);
    inuse = NULL;
    inusesize = 0;
    free(mapblocks);
    mapblocks = NULL;
    nmapblocks = 0;
    highwater = newhighwater;
    lowestfree = FIRSTDATABLOCK;
    if (highwater > FIRSTDATABLOCK)
        setinuse(highwater - 1, FALSE); /* size the bit array */
}

/* Mark block n in use (reading the space map); FALSE if it is not a
   block of the file or is already in use. */
bool diskmarkinuse(INT n) {
    if (n < FIRSTDATABLOCK || n >= highwater || isinuse(n))
        return FALSE;
    setinuse(n, TRUE);
    return TRUE;
}

/* The number of blocks in use (for the tests). */
INT diskblocksinuse(void) {
    INT n, count = 0;

    for (n = FIRSTDATABLOCK; n < highwater; ++n)
        count += isinuse(n);
    return count;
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

    for (n = lowestfree; n < highwater && isinuse(n); ++n)
        ;
    if (n == highwater) {
        if (highwater == INT32_MAX)
            xu_fail(XU_ELIMIT, "enf.enf has 2^31 blocks");
        ++highwater;
    }
    setinuse(n, TRUE);
    lowestfree = n + 1;
    ret.diskblocknumber = n;
    ret.insidediskblocknumber = 0;
    if (maximumsetupsize && ret.diskblocknumber >= maximumsetupsize) {
        maximumsetupsizehasbeenhit = TRUE;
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
    setinuse(n, FALSE);
    if (n < lowestfree)
        lowestfree = n;
    /* Fixed: a freed block stayed in the block cache (so it could still be
       read, see cashedisk.c) and in the partial-allocation free tables (so
       partialdiskalloc() handed out space in it, and writing there aborted
       or gave the block two owners once it was reallocated). */
    removefromhash(n);
    removefromfreediskstructures(n);
}

/* Fixed: there was no range check, so a negative block number (e.g.
   DISKPTRNULL) or one past the bitmap from a corrupt disk pointer read
   outside the bitmap.  Such numbers are never good blocks. */
bool goodblock(typediskloafptrdigit diskptr) {
    return isinuse(diskptr);
}

/* A new enf.enf: no block in use. */
void initheader(void) {
    resetinuse(FIRSTDATABLOCK);
    slotmapblock = DISKPTRNULL;
    initincorealloctables();
}

/* FNV-1a, for the checkpoint slots and the space map. */
static uint32_t checksumof(const void *p, size_t n) {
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
    unsigned char *buf;
    size_t have = 0;
    INT block;
    typespacemapblock mb;

    resetinuse(slothighwater);
    initincorealloctables();
    enffiledes = fd;
    if (!(buf = malloc(slotmaplength ? slotmaplength : 1)))
        gerror("readallocinfo: out of memory\n");
    for (block = slotmapblock; block != DISKPTRNULL; block = mb.next) {
        if (!diskmarkinuse(block) ||
            !readfully(fd, (off_t)block * NUMBYTESINLOAF, &mb, sizeof(mb)) ||
            mb.used > sizeof(mb.data) || have + mb.used > slotmaplength) {
            fprintf(stderr, "enf.enf: bad space-map block %" XU_PRId "\n", block);
            gerror("enf.enf: the space map is damaged\n");
        }
        memcpy(buf + have, mb.data, mb.used);
        have += mb.used;
        mapblocks = realloc(mapblocks, (size_t)(nmapblocks + 1) * sizeof(*mapblocks));
        if (!mapblocks)
            gerror("readallocinfo: out of memory\n");
        mapblocks[nmapblocks++] = block;
    }
    if (have != slotmaplength || checksumof(buf, have) != slotmapchecksum)
        gerror("enf.enf: the space map is damaged (length or checksum)\n");
    spacemapload(buf, have);
    free(buf);
    return (TRUE);
}

/* Read checkpoint slot 0 or 1; TRUE if it is valid for this build. */
static bool readslot(int fd, int which, typecheckpointslot *slot) {
    if (!readfully(fd, (off_t)which * NUMBYTESINLOAF, slot, sizeof(*slot)))
        return (FALSE);
    return (slot->magic == ENFMAGIC && slot->format == ENFFORMAT &&
            slot->checksum == checksumof(slot, offsetof(typecheckpointslot, checksum)));
}

/*
 * readcheckpoint(fd) -- read the newer valid checkpoint slot of an existing
 * enf.enf: the roots, the space map's place and the sequence number.  A
 * file without a valid slot (damaged, or not this format) is refused: the
 * backend stops rather than discard its contents.  So is one made with
 * another block size or number of tumbler places.
 */
/* Fixed: an existing file whose header said !hasenftops (e.g. after a
   crash before the header was written, or a short read) was silently
   re-initialized, discarding everything in it. */
bool readcheckpoint(int fd) {
    typecheckpointslot slot[2], *use;
    bool ok0 = readslot(fd, 0, &slot[0]), ok1 = readslot(fd, 1, &slot[1]);

    if (!ok0 && !ok1) {
        fprintf(stderr,
                "enf.enf has no valid checkpoint (damaged, or not an enf.enf of "
                "format %d): refusing to use it\n",
                ENFFORMAT);
        gerror("enf.enf has no valid checkpoint\n");
    }
    use = !ok1 || (ok0 && slot[0].sequence > slot[1].sequence) ? &slot[0] : &slot[1];
    if (use->blocksize != NUMBYTESINLOAF || use->places != NPLACES) {
        fprintf(stderr,
                "enf.enf was made with %u-byte blocks and %u-place tumblers; this "
                "backend uses %d and %d\n",
                (unsigned)use->blocksize, (unsigned)use->places, (int)NUMBYTESINLOAF, NPLACES);
        gerror("enf.enf was made by another configuration\n");
    }
    if (use->highwater < FIRSTDATABLOCK ||
        (use->mapblock != DISKPTRNULL &&
         (use->mapblock < FIRSTDATABLOCK || use->mapblock >= use->highwater)))
        gerror("enf.enf: bad checkpoint slot\n");
    checkpointsequence = use->sequence;
    granfroot.diskblocknumber = use->granfblock;
    granfroot.insidediskblocknumber = use->granfinside;
    spanfroot.diskblocknumber = use->spanfblock;
    spanfroot.insidediskblocknumber = use->spanfinside;
    slothighwater = use->highwater;
    slotmapblock = use->mapblock;
    slotmaplength = use->maplength;
    slotmapchecksum = use->mapchecksum;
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
 * Make what has been written to fd durable.  On macOS fsync() only hands
 * the data to the drive, whose cache may still lose it in a power failure;
 * F_FULLFSYNC asks the drive to flush too.  Some file systems refuse it,
 * and then fsync() is the best there is.
 */
static void syncenffile(int fd) {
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
 * writecheckpoint(fd) -- commit what has been written (under CHECK_DISK,
 * first check it with sweepdisk()): the space map, into
 * newly allocated blocks; an fsync; the next checkpoint slot, which names
 * the roots granfroot and spanfroot (writeenfilades() has written them)
 * and the map; an fsync.  Then the blocks the new checkpoint no longer
 * uses -- dead loaves' blocks and the old map's -- are freed and the fresh
 * ones are committed (spacecheckpointed()).
 */
void writecheckpoint(int fd) {
    typecheckpointslot slot;
    typespacemapblock mb;
    unsigned char *map;
    size_t length, done;
    INT nblocks, i, *blocks;

    sweepdirtyowners(); /* release the orphans of trees edited since */
#if CHECK_DISK
    {
        /* Every loaf the trees on disk reach must be live, in use, of
           the right owner and reached once (disksweep.c). */
        INT orphans, orphanblocks;

        (void)sweepdisk(&orphans, &orphanblocks);
    }
#endif
    length = spacemapsave(&map);
    nblocks = (INT)((length + sizeof(mb.data) - 1) / sizeof(mb.data));
    if (!(blocks = malloc((size_t)(nblocks ? nblocks : 1) * sizeof(*blocks))))
        gerror("writecheckpoint: out of memory\n");
    for (i = 0; i < nblocks; ++i)
        blocks[i] = diskalloc().diskblocknumber;
    for (i = 0, done = 0; i < nblocks; ++i) {
        memset(&mb, 0, sizeof(mb));
        mb.next = i + 1 < nblocks ? (int32_t)blocks[i + 1] : DISKPTRNULL;
        mb.used = (uint32_t)(length - done < sizeof(mb.data) ? length - done : sizeof(mb.data));
        memcpy(mb.data, map + done, mb.used);
        done += mb.used;
        diskwritehook();
        if (!writefully(fd, (off_t)blocks[i] * NUMBYTESINLOAF, &mb, sizeof(mb))) {
            fprintf(stderr, "cannot write the space map (%s)\n", strerror(errno));
            gerror("enf.enf: write failed\n");
        }
    }
    syncenffile(fd);
    memset(&slot, 0, sizeof(slot));
    slot.magic = ENFMAGIC;
    slot.format = ENFFORMAT;
    slot.sequence = checkpointsequence + 1;
    slot.blocksize = NUMBYTESINLOAF;
    slot.places = NPLACES;
    slot.granfblock = (int32_t)granfroot.diskblocknumber;
    slot.granfinside = (int32_t)granfroot.insidediskblocknumber;
    slot.spanfblock = (int32_t)spanfroot.diskblocknumber;
    slot.spanfinside = (int32_t)spanfroot.insidediskblocknumber;
    slot.highwater = (int32_t)highwater;
    slot.mapblock = nblocks ? (int32_t)blocks[0] : DISKPTRNULL;
    slot.maplength = (uint32_t)length;
    slot.mapchecksum = checksumof(map, length);
    slot.checksum = checksumof(&slot, offsetof(typecheckpointslot, checksum));
    diskwritehook();
    if (!writefully(fd, (off_t)(slot.sequence & 1) * NUMBYTESINLOAF, &slot, sizeof(slot))) {
        fprintf(stderr, "cannot write the checkpoint slot (%s)\n", strerror(errno));
        gerror("enf.enf: write failed\n");
    }
    syncenffile(fd);
    checkpointsequence = slot.sequence;
    free(map);
    /* The new checkpoint is durable: the old map's blocks are free. */
    for (i = 0; i < nmapblocks; ++i)
        diskfree(mapblocks[i]);
    free(mapblocks);
    mapblocks = blocks;
    nmapblocks = nblocks;
    spacecheckpointed();
}
