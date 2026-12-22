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

extern INT enffiledes; /* defined in disk.c */
bool maximumsetupsizehasbeenhit = FALSE;
INT maximumsetupsize = 0;

char mask[8] = {1, 2, 4, 8, 16, 32, 64, 128};

/*  typediskloafptr partialdiskalloc(size)
  long size;
{
    return(diskalloc());
}
*/
INT isalloced(INT n) {
    /* REVIEW(c17): bug: "|" should be "&" (and the sense inverted, since a set
       bit means FREE); as written this always returns nonzero.  Currently
       unused, but any future caller would see every block as allocated. */
    return (diskheader.bitmap[n / 8] | mask[n % 8]);
}
typediskloafptr diskalloc(void)
/*  Find an unallocated loaf on the the disk,
*       allocate it (take it off the free list), and
*       return something thru which I can deal with it.
*/
{
    INT i, j;
    typediskloafptr ret;

    for (i = 0; i < BITMAPSIZE && !diskheader.bitmap[i]; ++i)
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
}

void diskset(typediskloafptrdigit loafptr) {

    if (loafptr == DISKPTRNULL)
        return;
    if (!goodblock(loafptr)) {
        gerror("Unallocated block in diskfree.\n");
    }
    /* REVIEW(c17): possible bug: the goodblock() check above aborts unless the
       block is ALREADY allocated, so this function can only ever clear a bit
       that is already clear (a no-op) -- it cannot mark a free block as used.
       The error message also says "diskfree". */
    diskheader.bitmap[loafptr / 8] = diskheader.bitmap[loafptr / 8] & ~mask[loafptr % 8];
}

bool readallocinfo(INT fd) {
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

void diskallocexit(INT fd) {
    diskheader.hasenftops = TRUE;
    savepartialdiskalloctabletodisk();
    writeallocinfo(fd);
}

void writeallocinfo(INT fd) {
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
    if (diskptr == 0)
        return (FALSE);
    /* REVIEW(c17): no range check: a negative block number (e.g. DISKPTRNULL,
       -1 -> mask[-1]) or one >= BITMAPSIZE*8 from a corrupt disk pointer reads
       outside bitmap[]/mask[] and may report a bogus block as allocated. */
    return (!(diskheader.bitmap[diskptr / 8] & mask[diskptr % 8]));
}
