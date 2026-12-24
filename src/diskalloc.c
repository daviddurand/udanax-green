/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/

/*
#include <sys/types.h>
#include <sys/stat.h>
*/
#include <fcntl.h>
#include <unistd.h>
#include "crum.h"
#include "coredisk.h"

/* Was a tentative definition in coredisk.h. */
struct structdiskheader diskheader;

typediskloafptr granfroot = {DISKPTRNULL, 0};
typediskloafptr spanfroot = {DISKPTRNULL, 0};
uint64_t checkpointsequence = 0;

bool maximumsetupsizehasbeenhit = FALSE;
INT maximumsetupsize = 0;

static char mask[8] = {1, 2, 4, 8, 16, 32, 64, 128};

INT isalloced(INT n) {
    /* Fixed: used "|" (always nonzero) and the wrong sense; a set bit in the
       bitmap means the block is FREE.  (Currently unused.) */
    return (!(diskheader.bitmap[n / 8] & mask[n % 8]));
}
typediskloafptr diskalloc(void)
/*  Find an unallocated loaf on the the disk,
*       allocate it (take it off the free list), and
*       return something thru which I can deal with it.
*/
{
    INT i, j;
    typediskloafptr ret;

    for (i = 0; i < (INT)BITMAPSIZE && !diskheader.bitmap[i]; ++i)
        ;
    if (i == BITMAPSIZE)
        gerror("Out of diskalloc bitmap space.\n");

    for (j = 0; j < 8; ++j) {
        if (diskheader.bitmap[i] & mask[j]) {
            diskheader.bitmap[i] = diskheader.bitmap[i] & ~mask[j];
            break;
        }
    }
    ret.diskblocknumber = i * 8 + j;
    ret.insidediskblocknumber = 0 /*1*/;
    if (maximumsetupsize && ret.diskblocknumber >= maximumsetupsize) {
        maximumsetupsizehasbeenhit = TRUE;
    }
    /*fprintf(stderr,"diskalloc returns %d:%d\n",ret.diskblocknumber, ret.insidediskblocknumber);*/
    return (ret);
}

/* Return the named piece of disk to free space,
*       i.e. de-allocate it
*/
void diskfree(typediskloafptrdigit loafptr) {

    if (loafptr == DISKPTRNULL)
        return;
    if (!goodblock(loafptr)) {
        gerror("Unallocated block in diskfree.\n");
    }
    diskheader.bitmap[loafptr / 8] = diskheader.bitmap[loafptr / 8] | mask[loafptr % 8];
    /* Fixed: a freed block stayed in the block cache (so it could still be
       read, see cashedisk.c) and in the partial-allocation free tables (so
       partialdiskalloc() handed out space in it, and writing there aborted
       or gave the block two owners once it was reallocated). */
    removefromhash(loafptr);
    removefromfreediskstructures(loafptr);
}

void diskset(typediskloafptrdigit loafptr) {

    if (loafptr == DISKPTRNULL)
        return;
    /* Fixed: this aborted unless the block was ALREADY allocated
       (goodblock()), so it could only clear a bit that was already clear --
       it could not mark a free block as used, which is its job.  Now only a
       block number outside the bitmap is an error. */
    if (loafptr <= 0 || loafptr >= (typediskloafptrdigit)(BITMAPSIZE * 8)) {
        gerror("Bad block number in diskset.\n");
    }
    diskheader.bitmap[loafptr / 8] = diskheader.bitmap[loafptr / 8] & ~mask[loafptr % 8];
}

/* Read the bitmap and the partial-free table of an existing enf.enf. */
bool readallocinfo(int fd) {
    if (lseek(fd, (off_t)BITMAPDISKLOCATION * NUMBYTESINLOAF, SEEK_SET) < 0) {
        perror("lseek in readallocinfo");
        gerror("lseek failed\n");
    }
    /* REVIEW(c17): a short read of the ~50 KB bitmap is accepted; the rest of
       diskheader keeps whatever was there before.  The bitmap is also raw
       struct bytes (host endianness and padding), so it is not portable
       between ABIs. */
    if (read(fd, (char *)&diskheader, sizeof(diskheader)) <= 0) {
        perror("read");
        gerror("read\n");
    }
    enffiledes = fd;
    readpartialdiskalloctablefromdisk();
    return (TRUE);
}

/* A new enf.enf: every block free except the slots, the bitmap and the
   partial-free table (rounded up to a byte, so up to block 55). */
void initheader(void) {
    setmem(diskheader.bitmap, sizeof(diskheader.bitmap), 0xff); /* free all */
    clear(diskheader.bitmap, (PARTIALFREEDISKLOCATION + 1) / 8 + 1);
    initincorealloctables();
}

/* At a clean exit: a checkpoint. */
void diskallocexit(int fd) {
    writecheckpoint(fd);
}

/* Write the bitmap (and, before it, the partial-free table). */
void writeallocinfo(int fd) {
    if (lseek(fd, (off_t)BITMAPDISKLOCATION * NUMBYTESINLOAF, SEEK_SET) < 0) {
        perror("lseek in writeallocinfo");
        gerror("lseek failed");
    }
    /* REVIEW(c17): only -1 is treated as failure; a short write of this
       ~50 KB bitmap is accepted.  The bitmap is rewritten in place, not
       copy-on-write, so a crash during a checkpoint can leave it torn or
       out of step with the slot that is still valid (docs/TODO.md item 1,
       step 4 replaces it). */
    diskwritehook();
    if (write(fd, (char *)&diskheader, sizeof(diskheader)) == -1) {
        perror("write in writeallocinfo");
        gerror("write failed");
    }
}

/* FNV-1a, for the checkpoint slots. */
static uint32_t checksumof(const void *p, size_t n) {
    const unsigned char *b = p;
    uint32_t h = 2166136261u;

    while (n--) {
        h ^= *b++;
        h *= 16777619u;
    }
    return h;
}

/* Read checkpoint slot 0 or 1; TRUE if it is valid for this build. */
static bool readslot(int fd, int which, typecheckpointslot *slot) {
    if (lseek(fd, (off_t)which * NUMBYTESINLOAF, SEEK_SET) < 0 ||
        read(fd, (char *)slot, sizeof(*slot)) != (ssize_t)sizeof(*slot))
        return (FALSE);
    return (slot->magic == ENFMAGIC && slot->format == ENFFORMAT &&
            slot->checksum == checksumof(slot, offsetof(typecheckpointslot, checksum)));
}

/*
 * readcheckpoint(fd) -- read the newer valid checkpoint slot of an existing
 * enf.enf: the roots and the sequence number.  A file without a valid slot
 * (damaged, or not this format) is refused: the backend stops rather than
 * discard its contents.  So is one made with another block size or number
 * of tumbler places.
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
    checkpointsequence = use->sequence;
    granfroot.diskblocknumber = use->granfblock;
    granfroot.insidediskblocknumber = use->granfinside;
    spanfroot.diskblocknumber = use->spanfblock;
    spanfroot.insidediskblocknumber = use->spanfinside;
    return (TRUE);
}

/* REVIEW(c17): crash-consistency: the checkpoint slot is written last, but
   blocks the last checkpoint uses are still written in place before it:
   new loaves are packed into partly filled committed blocks
   (partialdiskalloc()), refcount changes and tombstones rewrite committed
   blocks (changerefcount()), and the bitmap and partial-free table are
   rewritten in place (writeallocinfo(), savepartialdiskalloctabletodisk()).
   A crash part way through a checkpoint therefore leaves the old slot
   pointing at modified blocks and a bitmap that may list blocks in use as
   free: inconsistent, and blocks in use are handed out again later.
   docs/TODO.md item 1, steps 3-4.  Shown by tests/unit/data/
   engine-crash.txt (xfail NEW-diskalloc.c:crash). */
/*
 * writecheckpoint(fd) -- commit what has been written: the partial-free
 * table and the bitmap, then (after an fsync) the next checkpoint slot,
 * which names the roots granfroot and spanfroot (writeenfilades() has
 * written them), then an fsync.
 */
void writecheckpoint(int fd) {
    typecheckpointslot slot;

    savepartialdiskalloctabletodisk();
    writeallocinfo(fd);
    if (fsync(fd) != 0) {
        perror("fsync");
        gerror("fsync failed\n");
    }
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
    slot.checksum = checksumof(&slot, offsetof(typecheckpointslot, checksum));
    if (lseek(fd, (off_t)(slot.sequence & 1) * NUMBYTESINLOAF, SEEK_SET) < 0) {
        perror("lseek in writecheckpoint");
        gerror("lseek failed\n");
    }
    diskwritehook();
    if (write(fd, (char *)&slot, sizeof(slot)) != (ssize_t)sizeof(slot)) {
        perror("write in writecheckpoint");
        gerror("write failed\n");
    }
    if (fsync(fd) != 0) {
        perror("fsync");
        gerror("fsync failed\n");
    }
    checkpointsequence = slot.sequence;
}

bool goodblock(typediskloafptrdigit diskptr) {
    /* Fixed: there was no range check, so a negative block number (e.g.
       DISKPTRNULL, -1 -> mask[-1]) or one >= BITMAPSIZE*8 from a corrupt disk
       pointer read outside bitmap[]/mask[] and could report a bogus block as
       allocated.  Such numbers are never good blocks. */
    if (diskptr <= 0 || diskptr >= (typediskloafptrdigit)(BITMAPSIZE * 8))
        return (FALSE);
    return (!(diskheader.bitmap[diskptr / 8] & mask[diskptr % 8]));
}
