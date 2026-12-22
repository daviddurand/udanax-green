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

INT enffiledes;          /* enfilade file descriptor where disk stuff is */
static bool enffileread; /* yeah another external */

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
    loafp = findinsideloaf((typeuberdiskloaf *)&loaf, diskptr.insidediskblocknumber);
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

    if (diskptr.diskblocknumber == DISKPTRNULL)
#ifndef DISTRIBUTION
        gerror("null diskptr in changerefcount\n");
#else
        gerror("bad diskptr");
#endif
    actuallyreadrawloaffromhash(&loaf, diskptr.diskblocknumber);
    loafp = findinsideloaf((typeuberdiskloaf *)&loaf, diskptr.insidediskblocknumber);
    refcount = changeunterrefcount((typediskloaf *)&loaf, loafp, delta);
    numberofunterloafs = numberofliveunterloafs((typeuberdiskloaf *)&loaf);
    /* REVIEW(c17): likely bug: when THIS loaf's refcount drops to 0 the whole
       disk block is freed, even if other unterloafs packed in the same block
       are still live (numberofunterloafs > 0); the tombstone written by
       changeunterrefcount() is also never written back.  Those other loaves
       are then lost once the block is reallocated.  Presumably this should be
       "if (numberofunterloafs > 0) write else free".  diskfree() also does not
       remove the block from the partial-alloc free tables in multiloaf.c, so
       partialdiskalloc() can later hand out space in a freed (or reallocated)
       block -> qerror("unallocated block") or two owners of one block. */
    if ((INT)refcount > 0 && numberofunterloafs > 0) {
        actuallywriteloaf(/*sizeof(typediskloaf),*/ &loaf, diskptr.diskblocknumber);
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
        /* REVIEW(c17): possible bug: the byte count uses foo (offset of the byte
           AFTER the refcount field) instead of the offset of originalloafp, so it
           is short by roughly the header-field length minus 3; the last few bytes
           of the block are not shifted down, truncating/corrupting the final
           unterloaf if the block was nearly full. */
        movmem(originalloafp + size, originalloafp + 1,
               sizeof(typeuberrawdiskloaf) - foo - size + 3);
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
    temp = (humber)findinsideloaf((typeuberdiskloaf *)&uberrawloaf, diskptr.insidediskblocknumber);
    if (!temp) {
        temp = (humber)(((char *)&uberrawloaf) + 6);
    }
    /* REVIEW(c17): findinsideloaf() never returns NULL (it returns a pointer
       past the last loaf), so the fallback above is dead and a bad
       insidediskblocknumber silently reads free space as a loaf.  The length
       intof(temp) comes from disk and is not checked against sizeof(*loafptr)
       or the end of uberrawloaf, so a corrupt length overflows the caller's
       buffer. */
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
    char *last, *end;
    INT s;
    short loaftemp;
    /*fprintf(stderr,"entering writeloaf newloaf flag = %d diskblocknumber = %d insdiediskblocknumber = %d\n",newloaf,diskptr.diskblocknumber,diskptr.insidediskblocknumber);*/
    if (diskptr.insidediskblocknumber > 100) {
#ifndef DISTRIBUTION
        gerror("in write laof large diskblocknumber\n");
#else
        gerror("bad");
#endif
    }
    /*dumphexstuff(loafptr);*/
    (void)intof((humber)loafptr); /* test it to see if it starts with length*/

    /* test diskalloc if alloced read in else do as old version */

    if (!newloaf) {
        /*fprintf(stderr,"writeloaf 1\n");*/
        actuallyreadrawloaffromhash(&loaf, diskptr.diskblocknumber);
        /*dumphexstuff(&loaf);*/
        /*fprintf(stderr,"writeloaf 2\n");*/
        temp = findinsideloaf((typeuberdiskloaf *)&loaf, diskptr.insidediskblocknumber);
        /*fprintf(stderr,"numberofunterloafs = %d\n",loaf.xuberdiskloaf.numberofunterloafs);*/
        if (diskptr.insidediskblocknumber == loaf.xuberdiskloaf.numberofunterloafs) {
            end = temp + intof((humber)temp);
        }
        else {
            last = findinsideloaf((typeuberdiskloaf *)&loaf,
                                  (INT)diskntohs(loaf.xuberdiskloaf.numberofunterloafs) - 1);
            /*dumphexstuff(last);*/
            /*fprintf(stderr,"last = %x\n",last);*/
            end = last + intof((humber)last);
        }
        /* REVIEW(c17): likely bug: "end - &loaf" already includes the 6-byte
           block header, so subtracting SIZEOFUBERDISKHEADER again makes s six
           bytes smaller than the space that partialdiskalloc() /
           findandallocateinsidediskblocknumber() promised; a loaf that fills the
           block to within 6 bytes of the end is silently truncated.  s is also not
           limited to the loaf's own length (intof(loafptr)).  In the else-branch
           (rewriting an existing, non-last unterloaf) copying s bytes at temp
           overwrites every unterloaf that follows it in the block. */
        s = (INT)sizeof(typeuberrawdiskloaf) - (INT)(end - (char *)&loaf) - SIZEOFUBERDISKHEADER;
        /*fprintf(stderr,"s = %d\n",s);*/
        movmem(loafptr, /*((char*)&loaf)+6*/ temp, s);
        loaf.xuberdiskloaf.versiondisknumber = 1;
        /* REVIEW(c17): likely bug: the unterloaf count is incremented even when
           an EXISTING unterloaf is being rewritten in place (the else-branch
           above, e.g. the granf/spanf tops rewritten at GRANFDISKLOCATION:0 on
           every diskflush via deletefullcrumandgarbageddescendents()).  The count
           grows by one per rewrite, findinsideloaf() walks ever further into free
           space, s shrinks, and the top loaf is eventually truncated. */
        loaftemp = diskntohs(loaf.xuberdiskloaf.numberofunterloafs) + 1;
        loaf.xuberdiskloaf.numberofunterloafs = diskhtons(loaftemp);
    }
    else {
        /*fprintf(stderr,"writeloaf A\n");*/
        movmem(loafptr, ((char *)&loaf) + 6, sizeof(typeuberrawdiskloaf) - SIZEOFUBERDISKHEADER);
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
    INT fd;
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
