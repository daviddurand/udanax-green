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
#ifndef DISTRIBUTION
        fprintf(stderr, "%s: no live loaf %" XU_PRId ".%" XU_PRId "\n", who,
                diskptr.diskblocknumber, diskptr.insidediskblocknumber);
#endif
        gerror("no such loaf\n");
    }
    return lp;
}

INT findnumberofdamnsons(typediskloafptr diskptr) {
    typeuberrawdiskloaf loaf;
    char *loafp;
    /*  INT refcount; */
    /*  INT numberofunterloafs; */
    INT numberofsons;
    INT height, enftype;
    INT isapex;
    INT size;

    if (diskptr.diskblocknumber == DISKPTRNULL)
#ifndef DISTRIBUTION
        gerror("null diskptr in changerefcount\n");
#else
        gerror("bad diskptr");
#endif
    actuallyreadrawloaffromhash(&loaf, diskptr.diskblocknumber);
    loafp = findliveloaf(&loaf, diskptr, "findnumberofdamnsons");
    hgetfromloaf(&size, loafp);
    hgetfromloaf(&isapex, loafp);
    hgetfromloaf(&height, loafp);
    hgetfromloaf(&enftype, loafp);
    hgetfromloaf(&numberofsons, loafp);
    return (numberofsons);
}

INT changerefcount(typediskloafptr diskptr, INT delta) {
    typeuberrawdiskloaf loaf;
    char *loafp;
    INT refcount;
    INT numberofunterloafs;
    INT size;

    if (diskptr.diskblocknumber == DISKPTRNULL)
#ifndef DISTRIBUTION
        gerror("null diskptr in changerefcount\n");
#else
        gerror("bad diskptr");
#endif
    actuallyreadrawloaffromhash(&loaf, diskptr.diskblocknumber);
    loafp = findliveloaf(&loaf, diskptr, "changerefcount");
    size = (INT)intof((humber)loafp);
    refcount = changeunterrefcount((typediskloaf *)&loaf, loafp, delta);
    numberofunterloafs = numberofliveunterloafs((typeuberdiskloaf *)&loaf);
    /* Fixed: when THIS loaf's refcount dropped to 0 the whole disk block was
       freed, even if other unterloafs packed in the same block were still
       live, and the tombstone written by changeunterrefcount() was never
       written back; the other loaves were lost once the block was
       reallocated.  Now the block is freed only when no live loaf is left
       in it (diskfree() also drops it from the cache and the partial-alloc
       free tables); otherwise the block is written back with the tombstone,
       and the space the dead loaf gave up (size - 1 bytes) is returned to
       the block's free-table entry. */
    if (numberofunterloafs > 0) {
        actuallywriteloaf(/*sizeof(typediskloaf),*/ &loaf, diskptr.diskblocknumber);
        if ((INT)refcount <= 0)
            adjustfreespaceinblock(diskptr.diskblocknumber, size - 1);
    }
    else {
        diskfree(diskptr.diskblocknumber);
    }
    return (refcount);
}

INT changeunterrefcount(typediskloaf *wholeloafp, char *originalloafp, INT delta) {
    /*typediskloaf loaf;*/
    INT ret;
    INT numberofsons;
    char *loafp;
    INT height, enftype;
    INT isapex;
    UINT refcount;
    INT foo;
    UINT oldlength, newlength, dummylength, dummy;
    INT lengthdif;
    INT size;
    char *refcountloafp;

    loafp = (char *)originalloafp;
    /*loafp += 3;*/
    hgetfromloaf(&size, loafp);
    hgetfromloaf(&isapex, loafp);
    /*if (isapex //ISAPEX//){
     gerror("attempt to read apex in chengerefcount\n");
     }*/
    hgetfromloaf(&height, loafp);
    hgetfromloaf(&enftype, loafp);
    hgetfromloaf(&numberofsons, loafp);
    refcountloafp = loafp;
    hgetfromloaf(&refcount, loafp);
    foo = (INT)(loafp - (char *)wholeloafp);

    oldlength = intlengthoflength(refcount);
    refcount += delta;
    ret = refcount;
    newlength = intlengthoflength(refcount);
    /*fprintf(stderr,"changeunterrefcount A \n");*/
    if ((INT)refcount > 0) {
        /*fprintf(stderr,"changeunterrefcount B \n");*/
        if (oldlength == newlength) {
            /*(void)humberput(refcount, loafp-oldlength, &dummylength);*/
        }
        else {
            /*fprintf(stderr,"changeunterrefcount C \n");*/
            /*fprintf(stderr,"changeunterrefcoun bt oldlength = %d newlength = %d\n",oldlength,newlength);*/
            lengthdif = newlength - oldlength;
            if (newlength > oldlength) {
                /*fprintf(stderr,"changeunterrefcount D \n");*/
                movmem(loafp, loafp - oldlength + newlength,
                       sizeof(typeuberrawdiskloaf) - foo - newlength);
            }
            /* REVIEW(c17): likely bug: this repeats the test above, so it is dead
               code; the shrinking case (newlength < oldlength) never moves the
               following bytes, and humberput() below then writes a shorter refcount,
               leaving a stale byte that misaligns every later field in the loaf. */
            else if (newlength > oldlength) {
                /*fprintf(stderr,"changeunterrefcount E \n");*/
                movmem(loafp, loafp - oldlength + newlength,
                       sizeof(typeuberrawdiskloaf) - foo - oldlength);
            }
            /*fprintf(stderr,"changeunterrefcount F \n");*/
            /* REVIEW(c17): likely bug: sign inverted.  When the refcount humber grows
               by (newlength - oldlength) bytes the loaf gets that much LARGER, so this
               should be size + newlength - oldlength.  The stored length is then wrong
               and later unterloafs in the block are located at the wrong offset.  The
               growth is also not charged to the block's free-space entry, so a full
               block silently loses its last byte(s). */
            size = size + oldlength - newlength;
            (void)humber3put(size, (humber)originalloafp, &dummy);
            /*fprintf(stderr,"changeunterrefcount G \n");*/
        }
        /*fprintf(stderr,"changeunterrefcount H \n");*/
        (void)humberput((INT)refcount, (humber)refcountloafp /*-oldlength*/, &dummylength);
        /*fprintf(stderr,"changeunterrefcount I \n");*/
        /*dumphexstuff(originalloafp);*/
        /*fprintf(stderr,"changeunterrefcount J \n");*/
    }
    else {
        /*fprintf(stderr,"changeunterrefcount K \n");*/
        /* Fixed: the byte count used foo (offset of the byte AFTER the
           refcount field) instead of the offset of originalloafp, so it was
           short by the header-field length minus 3: the last few bytes of the
           block were not shifted down, truncating the final unterloaf of a
           nearly full block.  (This only mattered once changerefcount() began
           writing the tombstoned block back.) */
        movmem(originalloafp + size, originalloafp + 1,
               sizeof(typeuberrawdiskloaf) - (size_t)(originalloafp - (char *)wholeloafp) - size);
        /*fprintf(stderr,"changeunterrefcount L \n");*/
        *originalloafp = 1;
        /*  diskfree (diskptr.diskblocknumber);*/
    }
    /*fprintf(stderr,"leaving changeunterrefoount \n");*/
    return (ret);
}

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
#ifndef DISTRIBUTION
        fprintf(stderr, "loafptr = %" XU_PRId "\n", blocknumber);
        if (loafptr)
            dumpsubtree((typecuc *)loafptr);
        gerror("bad readloaf call\n");
#else
        gerror("bad call\n");
#endif
    }
    if (!enffileread) {
        if (close(enffiledes) != 0) {
#ifndef DISTRIBUTION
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
#ifndef DISTRIBUTION
        fprintf(stderr, "loaf = %" XU_PRIx "\n", blocknumber);
        fprintf(stderr, "unallocated block in readloaf.\n");
#endif
        abort();
    }
    if (lseek(enffiledes, (long)blocknumber * NUMBYTESINLOAF, 0) < 0) {
#ifndef DISTRIBUTION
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
    /*   if ((INT)loafptr->xdbcloaf.xdbchedr.refcount < 0) {
     qerror ("readloaf read a loaf with refcount < 0\n");
     }*/
    ++nolread;
    /*return (TRUE);*/
}

/* Writes stuff at loaf onto piece of disk named by loafptr
 */
void writeloaf(typediskloaf *loafptr, typediskloafptr diskptr, INT newloaf) {
    /*typeuberdiskloaf loaf;*/
    typeuberrawdiskloaf loaf;
    char *temp;
    char *end, *blockend = (char *)&loaf + sizeof(loaf);
    INT size, oldsize, number;
    /*fprintf(stderr,"entering writeloaf newloaf flag = %d diskblocknumber = %d insdiediskblocknumber = %d\n",newloaf,diskptr.diskblocknumber,diskptr.insidediskblocknumber);*/
    if (diskptr.insidediskblocknumber > 100 || diskptr.insidediskblocknumber < 0) {
#ifndef DISTRIBUTION
        gerror("in write laof large diskblocknumber\n");
#else
        gerror("bad");
#endif
    }
    /*dumphexstuff(loafptr);*/
    /* Fixed: the loaf's own length was not used, so a loaf over 1018 bytes
       (see corediskout.c) was silently truncated to fit the block.  It is
       now refused. */
    size = (INT)intof((humber)loafptr);
    if (size <= 1 || size > MAXUNTERLOAFSPACE) {
#ifndef DISTRIBUTION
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
        clear(&loaf, sizeof(loaf));
        movmem(loafptr, ((char *)&loaf) + 6, size);
        /*fprintf(stderr,"writeloaf B\n");*/
        loaf.xuberdiskloaf.versiondisknumber = diskhtonl(1);
        loaf.xuberdiskloaf.numberofunterloafs = diskhtons(1);
    }
    /*dumphexstuff(&loaf);*/
    actuallywriteloaf(/*size,*/ &loaf, diskptr.diskblocknumber);
    /*fprintf(stderr,"leaving wrietloaf\n");*/
}

void actuallywriteloaf(
    /*INT size;*/
    typeuberrawdiskloaf *loafptr, INT diskblocknumber) {
    /*fprintf(stderr,"entering actuallywriteloaf diskblocknumber = %d\n",diskblocknumber);*/
    /*dumphexstuff(loafptr);*/
    writethruhash(loafptr, diskblocknumber);
    if (!loafptr ||
        diskblocknumber == DISKPTRNULL /*|| (INT)loafptr->xdbcloaf.xdbchedr.refcount < 0*/) {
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
    if (write(enffiledes, (char *)loafptr, sizeof(*loafptr)) <= 0) {
        perror("write");
        qerror("write\n");
    }
    ++nolwrote;
    /*   return (TRUE);*/
}

bool initenffile(void) {
    int fd;
    bool ret;
    static int times = 0;

    if (times)
        qerror("too many inits\n");
    ++times;
    initincorealloctables();
    ret = TRUE;
    fd = open("enf.enf", 2 /*rw*/, 0);
    if (fd == -1) {
        errno = 0;
        if ((fd = creat("enf.enf", 0666)) == -1) {
            perror("initenffile");
            gerror("cant open enf.enf or creatit");
        }
        initheader();
        enffileread = FALSE;
        ret = FALSE;
    }
    else {
        /* REVIEW(c17): crash-consistency: when an existing file is opened the
           header is not rewritten, so hasenftops stays TRUE on disk for the whole
           session while blocks (granf/spanf tops, refcounts, partial blocks) are
           modified in place.  The bitmap and partial-free table are only written
           by diskallocexit() at clean shutdown.  After a crash the next start
           trusts a stale bitmap/free table and can hand out blocks that are in
           use -> silent corruption.  Clearing hasenftops on disk here (and
           setting it again after a full flush) would at least detect it. */
        ret = readallocinfo(fd);
        enffileread = TRUE;
    }
    if (!ret) {
        writeallocinfo(fd);
    }
    enffiledes = fd;
    return (ret);
}

void closediskfile(void) {
    diskallocexit(enffiledes);
    if (close(enffiledes) != 0) {
        perror("close in closediskfile");
        gerror("close failed");
    }
}

void dieandclosefiles(void) {
    abort();
}

void warning(char *message) {
    fprintf(stderr, "Warning: %s", message);
}
