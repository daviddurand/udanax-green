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

bool maximumsetupsizehasbeenhit = FALSE;
INT maximumsetupsize = 0;

static char mask[8] = {1, 2, 4, 8, 16, 32, 64, 128};

/*  typediskloafptr partialdiskalloc(size)
  long size;
{
    return(diskalloc());
}
*/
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

bool readallocinfo(int fd) {
    bool ret;

    if (lseek(fd, 0L, 0) < 0) {
        perror("lseek in readallocinfo");
        gerror("lseek failed\n");
    }
    /* REVIEW(c17): a short read of the ~50 KB header is accepted; the rest of
       diskheader keeps whatever was there before.  The header is also raw
       struct bytes (unsigned + char[] + int bool, host endianness and padding),
       so it is not portable between ABIs. */
    if (read(fd, (char *)&diskheader, sizeof(diskheader)) <= 0) {
        perror("read");
        gerror("read\n");
    }
    ret = TRUE;
    if (!(ret = diskheader.hasenftops)) {
        /* REVIEW(c17): reliability: an existing file whose header says
           !hasenftops (e.g. after a crash before diskallocexit(), or a short read)
           is silently re-initialized; initenffile() then overwrites its header,
           discarding all data in enf.enf without asking. */
        fprintf(stderr, "Old enffile invalid... re-initializing\n");
        initheader();
        ret = FALSE;
    }
    else {
        enffiledes = fd;
        readpartialdiskalloctablefromdisk();
    }
    return (ret);
}

void initheader(void) {
    setmem(diskheader.bitmap, sizeof(diskheader.bitmap), 0xff); /* free all */
    clear(diskheader.bitmap, (NUMDISKLOAFSINHEADER + 3) / 8 + 1);
    /* unfree bitmap and granf and spanf*/
    /* zzzz this rounds up a byte thus may reserve
                   unused blocks  fix by clearing bits ! */

    diskheader.hasenftops = FALSE;
    initincorealloctables();
}

void diskallocexit(int fd) {
    diskheader.hasenftops = TRUE;
    savepartialdiskalloctabletodisk();
    writeallocinfo(fd);
}

void writeallocinfo(int fd) {
    if (lseek(fd, 0L, 0) < 0) {
        perror("lseek in writeallocinfo");
        gerror("lseek failed");
    }
    /* REVIEW(c17): only -1 is treated as failure; a short write of this
       ~50 KB header is accepted.  The header (bitmap + hasenftops) is rewritten
       in place with no fsync() and no atomic swap, so a crash or full disk
       during this write leaves a torn bitmap that the next run trusts. */
    if (write(fd, (char *)&diskheader, sizeof(diskheader)) == -1) {
        perror("write in writeallocinfo");
        gerror("write failed");
    }
}
/*
  bool
isalloced (loafptr)
  typediskloafptr loafptr;
{
    return (!(diskheader.bitmap[loafptr/8] & mask[loafptr%8]));
}
*/
bool goodblock(typediskloafptrdigit diskptr) {
    /* Fixed: there was no range check, so a negative block number (e.g.
       DISKPTRNULL, -1 -> mask[-1]) or one >= BITMAPSIZE*8 from a corrupt disk
       pointer read outside bitmap[]/mask[] and could report a bogus block as
       allocated.  Such numbers are never good blocks. */
    if (diskptr <= 0 || diskptr >= (typediskloafptrdigit)(BITMAPSIZE * 8))
        return (FALSE);
    return (!(diskheader.bitmap[diskptr / 8] & mask[diskptr % 8]));
}
