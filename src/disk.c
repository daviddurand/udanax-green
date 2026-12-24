/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* Xanadu lower-level disk routines */
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include "crum.h"
#include "coredisk.h"
void actuallyreadrawloaffromhash(typeuberrawdiskloaf *loafptr, INT blocknumber);

/* Was "extern INT errno;", which declared a separate variable instead of the
   C library's errno (and fails to link where errno is thread-local). */
#include <errno.h>

INT nolread = 0 /* number of blocks read from disk in session */;

INT diskwritelimit = -1;
int diskcrashstatus = 1;

/* Called before every write to enf.enf (crash injection, coredisk.h). */
void diskwritehook(void) {
    if (diskwritelimit < 0)
        return;
    if (diskwritelimit == 0)
        _exit(diskcrashstatus);
    --diskwritelimit;
}
INT nolwrote = 0 /* same for writes */;

int enffiledes;          /* enfilade file descriptor where disk stuff is */
static bool enffileread; /* yeah another external */

/*
 * The live unterloaf that diskptr names inside the block read into loaf.
 * Fixed: callers used findinsideloaf()'s result unchecked (it used to return
 * a pointer into free space for a bad index instead of NULL), so a bad disk
 * pointer decoded free space or garbage as a loaf.  A missing or dead
 * (tombstoned) loaf is now an error.
 */
static char *findliveloaf(typeuberrawdiskloaf *loaf, typediskloafptr diskptr, const char *who) {
    char *lp = findinsideloaf((typeuberdiskloaf *)loaf, diskptr.insidediskblocknumber);

    if (!lp || unterloafsize(lp, (char *)loaf + sizeof(*loaf)) <= 1) {
#if DEBUG_DISK
        fprintf(stderr, "%s: no live loaf %" XU_PRId ".%" XU_PRId "\n", who,
                diskptr.diskblocknumber, diskptr.insidediskblocknumber);
#endif
        gerror("no such loaf\n");
    }
    return lp;
}

/* Fixed: refcounts are gone (docs/TODO.md item 1, format 3), and with them
   changerefcount(), changeunterrefcount() (whose shrinking case never
   moved the following bytes and whose size update had its sign inverted)
   and findnumberofdamnsons(). */

/* Reads whats on disk at place named by loafptr in
 *       place pointed to by loaf
 */
void readloaf(typediskloaf *loafptr, typediskloafptr diskptr) {
    typeuberrawdiskloaf uberrawloaf;
    humber temp;

    /*fprintf(stderr,"entering readloaf diskblocknumber = %d insdiediskblocknumber = %d\n",diskptr.diskblocknumber,diskptr.insidediskblocknumber);*/
    actuallyreadrawloaffromhash(&uberrawloaf, diskptr.diskblocknumber);
    /*fprintf(stderr,"in readloaf dumping loaf\n");*/
    /*dumphexstuff(&uberrawloaf);*/
    /* Fixed: findinsideloaf() never returned NULL (it returned a pointer past
       the last loaf), so the old fallback to the first loaf was dead and a bad
       insidediskblocknumber silently read free space as a loaf; and the
       length intof(temp), which comes from disk, was not checked against the
       end of the block, so a corrupt length overflowed the caller's buffer.
       findliveloaf() rejects both (unterloafsize() bounds the length by the
       block, which is smaller than *loafptr). */
    temp = (humber)findliveloaf(&uberrawloaf, diskptr, "readloaf");
    movmem(temp, loafptr, intof(temp));
    /* humber at temp is length of loaf */
}

void actuallyreadrawloaf(typeuberrawdiskloaf *loafptr, INT blocknumber) {
    /*fprintf(stderr,"entering actuallyreadloaf diskblocknumber = %d\n",blocknumber);*/
    if (!loafptr || blocknumber == DISKPTRNULL) {
#if DEBUG_DISK
        fprintf(stderr, "loafptr = %" XU_PRId "\n", blocknumber);
        if (loafptr)
            dumpsubtree((typecuc *)loafptr);
#endif
        gerror("bad readloaf call\n");
    }
    if (!enffileread) {
        if (close(enffiledes) != 0) {
#if DEBUG_DISK
            perror("close in readloaf");
#endif
            gerror("close failed\n");
        }
        if ((enffiledes = open("enf.enf", 2, 0)) == -1) {
            perror("open");
            gerror("open");
        }
        enffileread = TRUE;
    }
    if (!goodblock(blocknumber)) {
#if DEBUG_DISK
        fprintf(stderr, "loaf = %" XU_PRIx "\n", blocknumber);
        fprintf(stderr, "unallocated block in readloaf.\n");
#endif
        abort();
    }
    if (lseek(enffiledes, (long)blocknumber * NUMBYTESINLOAF, 0) < 0) {
#if DEBUG_DISK
        perror("lseek in readloaf");
#endif
        gerror("lseek failed\n");
    }
    /* REVIEW(c17): a short read (e.g. file truncated by a crash) is treated
       as success, leaving the tail of *loafptr uninitialized; it is then
       cached in the hash and may be written back to disk. */
    if (read(enffiledes, (char *)loafptr, sizeof(*loafptr)) <= 0) {
        perror("read");
        qerror("read");
    }
    /*dumphexstuff(loafptr);*/
    ++nolread;
}

/* Writes stuff at loaf onto piece of disk named by loafptr
 */
void writeloaf(typediskloaf *loafptr, typediskloafptr diskptr, INT newloaf) {
    typeuberrawdiskloaf loaf;
    char *temp;
    char *end, *blockend = (char *)&loaf + sizeof(loaf);
    INT size, oldsize, number;
    /*fprintf(stderr,"entering writeloaf newloaf flag = %d diskblocknumber = %d insdiediskblocknumber = %d\n",newloaf,diskptr.diskblocknumber,diskptr.insidediskblocknumber);*/
    if (diskptr.insidediskblocknumber > MAXLOAVESPERBLOCK || diskptr.insidediskblocknumber < 0) {
        gerror("in write laof large diskblocknumber\n");
    }
    /*dumphexstuff(loafptr);*/
    /* Fixed: the loaf's own length was not used, so a loaf over 1018 bytes
       (see corediskout.c) was silently truncated to fit the block.  It is
       now refused. */
    size = (INT)intof((humber)loafptr);
    if (size <= 1 || size > MAXUNTERLOAFSPACE) {
#if DEBUG_DISK
        fprintf(stderr, "writeloaf: loaf of %" XU_PRId " bytes\n", size);
#endif
        gerror("writeloaf: bad loaf size\n");
    }

    /* test diskalloc if alloced read in else do as old version */

    /*
     * Fixed: an existing block used to be handled by copying s bytes to the
     * loaf's place, where s was the free space after the last loaf minus
     * another 6 bytes, and then always incrementing the loaf count.  So a loaf
     * ending within 6 bytes of the end of its block lost its tail; rewriting
     * an existing loaf in place (as the granf/spanf tops are on every flush)
     * counted it again, so the count grew with each rewrite, and anything
     * copied over a loaf that was not the last overwrote the loaves after
     * it.  Now a new loaf (insidediskblocknumber == the count, the place
     * partialdiskalloc() reserved) is appended after the last one, and an
     * existing one is replaced in place, moving the loaves after it if its
     * size changed; either way it must fit in the block.
     */
    /* Never write a block the last checkpoint may use (diskspace.c). */
    if (!spaceisfresh(diskptr.diskblocknumber)) {
#if DEBUG_DISK
        fprintf(stderr, "writeloaf: block %" XU_PRId " is not fresh\n",
                (INT)diskptr.diskblocknumber);
#endif
        gerror("writeloaf: writing a committed block\n");
    }
    if (!newloaf) {
        /*fprintf(stderr,"writeloaf 1\n");*/
        actuallyreadrawloaffromhash(&loaf, diskptr.diskblocknumber);
        number = (INT)(unsigned short)diskntohs(loaf.xuberdiskloaf.numberofunterloafs);
        if (!(end = findendofunterloafs((typeuberdiskloaf *)&loaf)))
            gerror("writeloaf: corrupt block\n");
        if (diskptr.insidediskblocknumber == number) {
            if (size > blockend - end)
                gerror("writeloaf: loaf does not fit in its block\n");
            movmem(loafptr, end, size);
            loaf.xuberdiskloaf.numberofunterloafs = diskhtons(number + 1);
        }
        else {
            if (!(temp = findinsideloaf((typeuberdiskloaf *)&loaf, diskptr.insidediskblocknumber)))
                gerror("writeloaf: no such loaf\n");
            oldsize = (INT)unterloafsize(temp, blockend);
            if (size - oldsize > blockend - end)
                gerror("writeloaf: rewritten loaf does not fit in its block\n");
            movmem(temp + oldsize, temp + size, end - (temp + oldsize));
            if (size < oldsize)
                clear(end - (oldsize - size), oldsize - size);
            movmem(loafptr, temp, size);
            adjustfreespaceinblock(diskptr.diskblocknumber, oldsize - size);
        }
        loaf.xuberdiskloaf.versiondisknumber = diskhtonl(1);
    }
    else {
        /*fprintf(stderr,"writeloaf A\n");*/
        typeblockowner owner;
        INT start;

        clear(&loaf, sizeof(loaf));
        spaceowner(diskptr.diskblocknumber, &owner);
        start = blockstart((typeuberdiskloaf *)&loaf, &owner);
        if (size > (INT)sizeof(loaf) - start)
            gerror("writeloaf: loaf does not fit after its block's header\n");
        movmem(loafptr, ((char *)&loaf) + start, size);
        /*fprintf(stderr,"writeloaf B\n");*/
        loaf.xuberdiskloaf.numberofunterloafs = diskhtons(1);
    }
    /*dumphexstuff(&loaf);*/
    actuallywriteloaf(/*size,*/ &loaf, diskptr.diskblocknumber);
    /*fprintf(stderr,"leaving wrietloaf\n");*/
}

void actuallywriteloaf(typeuberrawdiskloaf *loafptr, INT diskblocknumber) {
    /*fprintf(stderr,"entering actuallywriteloaf diskblocknumber = %d\n",diskblocknumber);*/
    /*dumphexstuff(loafptr);*/
    writethruhash(loafptr, diskblocknumber);
    if (!loafptr || diskblocknumber == DISKPTRNULL) {
        gerror("bad call\n");
    }
    if (!goodblock(diskblocknumber)) {
        qerror("unallocated block.\n");
    }
    /* REVIEW(c17): this was fseek(enffiledes, ...), but enffiledes is a Unix
       file descriptor, not a FILE * -- with implicit declarations that passed
       an int as a FILE * (a crash).  Changed to lseek() so it compiles; this
       matches the "lseek" error messages and the write() call below. */
    if (lseek(enffiledes, (off_t)diskblocknumber * NUMBYTESINLOAF, SEEK_SET) < 0) {
        perror("lseek");
        gerror("lseek failed\n");
    }
    /* REVIEW(c17): a short write is treated as success, and the hash cache
       was already updated above, so the in-memory and on-disk copies can
       silently diverge.  No fsync() either. */
    diskwritehook();
    if (write(enffiledes, (char *)loafptr, sizeof(*loafptr)) <= 0) {
        perror("write");
        qerror("write\n");
    }
    ++nolwrote;
}

/*
 * initenffile() -- open enf.enf: an existing file is read from its newer
 * valid checkpoint (readcheckpoint() refuses a file without one); a new
 * one is created and given a first, empty checkpoint (no roots yet).
 * Returns TRUE for an existing file.
 */
bool initenffile(void) {
    int fd;
    static int times = 0;

    if (times)
        qerror("too many inits\n");
    ++times;
    initincorealloctables();
    fd = open("enf.enf", O_RDWR, 0);
    if (fd != -1) {
        enffiledes = fd;
        enffileread = TRUE;
        readcheckpoint(fd);
        return (readallocinfo(fd));
    }
    errno = 0;
    if ((fd = open("enf.enf", O_RDWR | O_CREAT | O_EXCL, 0666)) == -1) {
        perror("initenffile");
        gerror("cant open enf.enf or creatit");
    }
    enffiledes = fd;
    enffileread = TRUE;
    initheader();
    granfroot.diskblocknumber = spanfroot.diskblocknumber = DISKPTRNULL;
    checkpointsequence = 0;
    writecheckpoint(fd);
    return (FALSE);
}

void closediskfile(void) {
    diskallocexit(enffiledes);
    if (close(enffiledes) != 0) {
        perror("close in closediskfile");
        gerror("close failed");
    }
}

void warning(char *message) {
    fprintf(stderr, "Warning: %s", message);
}
