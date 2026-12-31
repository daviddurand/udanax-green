/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* Xanadu lower-level disk routines */
/* flock() is hidden on Darwin by the Makefile's _XOPEN_SOURCE unless
   _DARWIN_C_SOURCE is set. */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#endif
#include <stdio.h>
#include <fcntl.h>
#include <sys/file.h> /* flock() */
#include <unistd.h>
#include "crum.h"
#include "coredisk.h"
#include "segment.h"
#include "stats.h"
#include "reqlog.h"
#include "engine.h"
void actuallyreadrawloaffromhash(typeuberrawdiskloaf *loafptr, typediskloafptrdigit blocknumber);

/* Was "extern INT errno;", which declared a separate variable instead of the
   C library's errno (and fails to link where errno is thread-local). */
#include <errno.h>

INT diskwritelimit = -1;
int diskcrashstatus = 1;

/* Called before every write to enf.enf, of block number block (crash
   injection, coredisk.h). */
void (*diskwriteobserver)(typediskloafptrdigit block) = NULL;

void diskwritehook(typediskloafptrdigit block) {
    if (block >= FIRSTDATABLOCK)
        statsblockwritten(block); /* not the checkpoint slots */
    if (diskwriteobserver)
        diskwriteobserver(block);
    if (xu.disk.diskwritesforbidden)
        gerror("enf.enf written in the middle of a request or by the reaper\n");
    xu_testcheckpointwrite();
    if (diskwritelimit < 0)
        return;
    if (diskwritelimit == 0)
        _exit(diskcrashstatus);
    --diskwritelimit;
}

/* Fixed: refcounts are gone (format 3; docs/storage.md), and with them
   changerefcount(), changeunterrefcount() (whose shrinking case never
   moved the following bytes and whose size update had its sign inverted)
   and findnumberofdamnsons(). */

/*
 * readnodeblock(block, diskptr) -- read the block diskptr names into *block
 * and return where its node starts (after the owner: docs/storage.md 2.4).
 * A block whose owner does not parse means enf.enf is damaged.
 * (Until TODO 36b, readloaf() found one of several loaves in the block by
 * its inside number; findliveloaf() refused a missing or dead one.)
 */
char *readnodeblock(typeuberrawdiskloaf *block, typediskloafptr diskptr) {
    INT offset;

    actuallyreadrawloaffromhash(block, diskptr.diskblocknumber);
    if (!(offset = blocknodeoffset(block))) {
#if DEBUG_DISK
        fprintf(stderr, "block %" XU_PRId " has a corrupt owner\n", diskptr.diskblocknumber);
#endif
        gerror("enf.enf: a node's block has a corrupt owner\n");
    }
    return block->rawdiskloaf + offset;
}

/*
 * writenewnode(block) -- a node packed into *block goes into a new block
 * (diskalloc(): the lowest free one), which is fresh until the next
 * checkpoint (spacenewblock()) and written by it (writedirtyblock(),
 * cashedisk.c).  Returns the new block's disk pointer.  A committed block
 * is never written: copy-on-write (docs/storage.md 2.5).
 */
typediskloafptr writenewnode(typeuberrawdiskloaf *block) {
    typediskloafptr p = diskalloc();

    spacenewblock(p.diskblocknumber);
    writedirtyblock(block, p.diskblocknumber);
    return p;
}

void actuallyreadrawloaf(typeuberrawdiskloaf *loafptr, typediskloafptrdigit blocknumber) {
    /*fprintf(stderr,"entering actuallyreadloaf diskblocknumber = %d\n",blocknumber);*/
    if (!loafptr || blocknumber == DISKPTRNULL) {
#if DEBUG_DISK
        fprintf(stderr, "loafptr = %" XU_PRId "\n", blocknumber);
        if (loafptr)
            dumpsubtree((typecuc *)loafptr);
#endif
        gerror("bad readloaf call\n");
    }
    if (!xu.disk.enffileread) {
        if (close(xu.disk.enffiledes) != 0) {
#if DEBUG_DISK
            perror("close in readloaf");
#endif
            gerror("close failed\n");
        }
        if ((xu.disk.enffiledes = open("enf.enf", 2, 0)) == -1) {
            perror("open");
            gerror("open");
        }
        xu.disk.enffileread = TRUE;
    }
    if (!goodblock(blocknumber)) {
#if DEBUG_DISK
        fprintf(stderr, "loaf = %" XU_PRIx "\n", blocknumber);
        fprintf(stderr, "unallocated block in readloaf.\n");
#endif
        abort();
    }
    /* Fixed: a short read (e.g. a file truncated by a crash) was treated as
       success, leaving the tail of *loafptr uninitialized, to be cached and
       perhaps written back.  Now any read that does not fill the block is
       an error (enf.enf is damaged). */
    if (!readfully(xu.disk.enffiledes, (off_t)blocknumber * NUMBYTESINLOAF, loafptr,
                   sizeof(*loafptr))) {
        fprintf(stderr, "cannot read block %" XU_PRId " of enf.enf (%s)\n", (INT)blocknumber,
                errno ? strerror(errno) : "past the end of the file");
        gerror("enf.enf: short read\n");
    }
    /*dumphexstuff(loafptr);*/
    ++xu.disk.nolread;
}

void actuallywriteloaf(typeuberrawdiskloaf *loafptr, typediskloafptrdigit diskblocknumber) {
    /*fprintf(stderr,"entering actuallywriteloaf diskblocknumber = %d\n",diskblocknumber);*/
    /*dumphexstuff(loafptr);*/
    forgetdirtyblock(diskblocknumber); /* written now: no older copy waits */
    writethruhash(loafptr, diskblocknumber);
    if (!loafptr || diskblocknumber == DISKPTRNULL) {
        gerror("bad call\n");
    }
    if (!goodblock(diskblocknumber)) {
        qerror("unallocated block.\n");
    }
    /* Fixed: this was fseek(enffiledes, ...) on a file descriptor (a crash
       with implicit declarations); then a short write was treated as
       success, so the cache (updated above) and the file could silently
       diverge.  Now the whole block is written or the backend stops.
       (writecheckpoint() fsyncs before the slot.) */
    diskwritehook(diskblocknumber);
    if (!writefully(xu.disk.enffiledes, (off_t)diskblocknumber * NUMBYTESINLOAF, loafptr,
                    sizeof(*loafptr))) {
        fprintf(stderr, "cannot write block %" XU_PRId " of enf.enf (%s)\n", (INT)diskblocknumber,
                strerror(errno));
        gerror("enf.enf: write failed\n");
    }
    ++xu.disk.nolwrote;
}

/*
 * readfully(fd, off, buf, n) / writefully(fd, off, buf, n) -- transfer
 * all n bytes at offset off of fd, retrying partial transfers and
 * interruptions.  FALSE on an error (errno says which) or, for reading,
 * at the end of the file (errno 0).
 */
bool readfully(int fd, off_t off, void *buf, size_t n) {
    char *p = buf;
    ssize_t got;

    /* REVIEW(c17): pread() (and pwrite() in writefully()) is given all n
       bytes at once; macOS refuses a count above INT_MAX with EINVAL
       (Linux transfers part, which the loop handles).  segread() reads an
       extent's bytes in one call, so a retrieval of more than 2 GiB from
       one extent (a large import or upload) fails as "segment file: cannot
       use it", an internal error: code 7 and the engine restarted.  The
       writes are of at most a request's text or IMPORTCHUNK, so only the
       reads are hit.  Found by tools/large.py (scenario H); not in the unit
       tests (it needs a 2 GiB buffer). */
    while (n > 0) {
        errno = 0;
        got = pread(fd, p, n, off);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0)
            return FALSE;
        p += got;
        off += got;
        n -= (size_t)got;
    }
    return TRUE;
}

bool writefully(int fd, off_t off, const void *buf, size_t n) {
    const char *p = buf;
    ssize_t put;

    while (n > 0) {
        put = pwrite(fd, p, n, off);
        if (put < 0 && errno == EINTR)
            continue;
        if (put <= 0) {
            if (put == 0)
                errno = EIO;
            return FALSE;
        }
        p += put;
        off += put;
        n -= (size_t)put;
    }
    return TRUE;
}

/* Hold an exclusive lock on enf.enf (descriptor fd) for as long as it is
   open -- the lock goes with the open file, and with the process -- so that
   no other process opens the same store: one that tries exits (status 1)
   with a message. */
static void lockenffile(int fd) {
    while (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        if (errno == EINTR)
            continue;
        if (errno == EWOULDBLOCK) {
            /* not a request's failure, nor an internal error: the program
               cannot start, as with bad settings (settingsload()) */
            fprintf(stderr, "enf.enf is in use by another process\n");
            exit(1);
        }
        perror("enf.enf: lock");
        gerror("enf.enf: cannot lock it\n");
    }
}

/*
 * initenffile() -- open enf.enf: an existing file is read from its newer
 * valid checkpoint (readcheckpoint() refuses a file without one); a new
 * one is created and given a first, empty checkpoint (no roots yet).
 * Returns TRUE for an existing file.
 */
bool initenffile(void) {
    int fd;

    if (xu.disk.inits)
        qerror("too many inits\n");
    ++xu.disk.inits;
    initincorealloctables();
    /* Fixed: enf.enf was not locked, so two processes could open the same
       store (two backends, a backend and a backenddaemon, `backend -i'
       while the daemon runs).  Each kept its own idea of the free blocks,
       the checkpoint sequence and the active segment, so their checkpoints
       overwrote each other's blocks and slots, and each cut the other's
       uncommitted segment appends and removed its new segment files as
       orphans when it opened: the store was damaged.  The file is now
       locked while it is open (lockenffile()), and a second process is
       refused before it reads anything. */
    fd = open("enf.enf", O_RDWR, 0);
    if (fd != -1) {
        lockenffile(fd);
        xu.disk.enffiledes = fd;
        xu.disk.enffileopen = TRUE;
        xu.disk.enffileread = TRUE;
        readcheckpoint(fd);
        return (readallocinfo(fd));
    }
    errno = 0;
    if ((fd = open("enf.enf", O_RDWR | O_CREAT | O_EXCL, 0666)) == -1) {
        perror("initenffile");
        gerror("cant open enf.enf or creatit");
    }
    /* (another process may have opened it just now: refused, as is this one then) */
    lockenffile(fd);
    xu.disk.enffiledes = fd;
    xu.disk.enffileopen = TRUE;
    xu.disk.enffileread = TRUE;
    initheader();
    xu.alloc.granfroot.sonorigin.diskblocknumber = xu.alloc.spanfroot.sonorigin.diskblocknumber =
        DISKPTRNULL;
    xu.alloc.checkpointsequence = 0;
    writecheckpoint(fd);
    return (FALSE);
}

/* A restart (enginerestart(), entexit.c): read enf.enf again at its last
   checkpoint, through the descriptor that is open -- closing it would drop
   the lock, and another process could take the store meanwhile.  What was
   in memory is gone (the caller discarded it); what is on disk is as a
   crash would have left it, and is read as at opening. */
void reopenenffile(void) {
    if (!xu.disk.enffileopen)
        gerror("reopenenffile: enf.enf is not open\n");
    initincorealloctables();
    readcheckpoint(xu.disk.enffiledes);
    (void)readallocinfo(xu.disk.enffiledes);
}

/* Close enf.enf.  Nothing is written: the last checkpoint (at the end of
   the last request that changed something) is the state to reopen.  (It
   used to write a checkpoint here, the one at a clean exit.)  Nothing to
   do if it was never opened (the front end gone during the handshake). */
void closediskfile(void) {
    if (!xu.disk.enffileopen)
        return;
    if (dirtyblockcount() != 0)
        gerror("closediskfile: blocks that no checkpoint has written\n");
    xu.disk.enffileopen = FALSE;
    reqlogclose();
    segclose();
    if (close(xu.disk.enffiledes) != 0) {
        perror("close in closediskfile");
        gerror("close failed");
    }
}

void warning(char *message) {
    fprintf(stderr, "Warning: %s", message);
}
