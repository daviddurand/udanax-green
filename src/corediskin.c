/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,

 which contains precisely the terms of the X11 License.  The full text of

 The Udanax Open-Source License can be found in the distribution in the file

 license.html.  If this file is absent, a copy can be found at

 http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html

 */
#include "crum.h"
#include "coredisk.h"
static void varunpackloaf(INT insidediskblocknumber, typediskloaf *uloafptr, typecuc *father);
static void hgetwiddsp(typecuc *ptr, char **loafptrptr);

/* Initialize thing from old enf.enf */
void initkluge(typecuc **granfptr, typecuc **spanfptr) {
    typecbc *tempcbc;

    /*kluge up a bottum crum, use it to read in granf, similarly for spanf*/
    tempcbc = (typecbc *)createcrum(0, GRAN);
    tempcbc->cinfo.infotype = GRANORGL;
    tempcbc->cinfo.granstuff.orglstuff.diskorglptr = granfroot;
    inorgl(tempcbc);
    tempcbc->cinfo.granstuff.orglstuff.orglptr->leftbroorfather = NULL;
    *granfptr = tempcbc->cinfo.granstuff.orglstuff.orglptr;
    (*granfptr)->numberofsons = 0; /* hack to make number of sons in granf be correct*/

    /* this is a hack to read in the spanf like an orgl! */
    tempcbc->cinfo.granstuff.orglstuff.diskorglptr = spanfroot;
    inorgl(tempcbc);
    tempcbc->cinfo.granstuff.orglstuff.orglptr->leftbroorfather = NULL;
    *spanfptr = tempcbc->cinfo.granstuff.orglstuff.orglptr;
    (*spanfptr)->numberofsons = 0;

    freecrum((typecorecrum *)tempcbc);
}

typediskloaf *lookinsideloaffor(INT insidenumber, typediskloaf *uloafptr) {
    return (uloafptr);
}

static void unpackloaf(INT insidediskblocknumber, typediskloaf *uloafptr, typecuc *father) {
    varunpackloaf(insidediskblocknumber, uloafptr, father);
    return;
}

static void varunpackloaf(INT insidediskblocknumber, typediskloaf *uloafptr, typecuc *father) {
    typediskloaf *xloafptr;
    typecuc *ptr;
    char *loafp;
    INT numberofsonstoread;
    INT height, enftype;
    INT isapex;
    INT size;

    if (!uloafptr || !father || father->height <= 0) {
        gerror("bad varunpackloaf call\n");
    }
    xloafptr = lookinsideloaffor(insidediskblocknumber, uloafptr);
    loafp = (char *)xloafptr;
    hgetfromloaf(&size, loafp);
    hgetfromloaf(&isapex, loafp);
    /*fprintf(stderr,"isapex = %d\n",isapex);*/
    if (isapex /*ISAPEX*/) {
#if DEBUG_DISK
        dumphexstuff((char *)uloafptr);
        dumphexstuff((char *)xloafptr);
#endif
        gerror("attempt to read apex in varumpackloaf\n");
    }
    hgetfromloaf(&height, loafp);

    /* REVIEW(c17): reached with WORD_BITS=64 and a small crum budget (16 KB)
       when a second CREATELINK is made, in another document, after one in the
       first (scenario small-budget-second-link): the dump shows `father` as a
       garbage crum (height 79 or 121, "bad enftype", no sons), so it looks like
       a crum that the grim reaper freed (or reused) while a caller still held
       it.  The backend aborts.  Not seen with 32-bit words.
       Cause (found with ASan after making efree() free() every crum instead
       of queueing it for reuse, which hides such reuse from ASan): in
       insertcbcnd() (insertnd.c), CREATELINK's insertspanf() -> insertnd()
       holds the height-1 spanfilade crum `father`, unreserved, and calls
       createcrum(); its ealloc() runs grimlyreap() until under budget, which
       writes out and frees father's sons and then, in a later round, father
       itself with its brothers (loaffree() of the grandfather, reached via
       subtreewrite()).  adopt(new, SON, father) then reads the freed father
       (heap-use-after-free; with crum reuse it is a garbage crum, and a
       later findleftson() lands here).  The callers up the insertmorend()
       recursion hold their crums the same way.  A fix would reserve father
       (and its ancestors on the path) across the allocations, or keep the
       reaper out of the insertion; the reaper already spares the family of
       a reserved crum and the sons of a reserved father. */
    if (height != father->height - 1) {
#if DEBUG_DISK
        dump((typecorecrum *)father);
        dumphexstuff((char *)uloafptr);
        fprintf(stderr, "next thing = %" XU_PRId "\n", intof((humber)loafp));
        fprintf(stderr, "father height = %d %" XU_PRId "\n", father->height, height);
#endif
        gerror("height mismatch in varunpackloaf\n");
    }
    hgetfromloaf(&enftype, loafp);

    if (enftype != father->cenftype) {
        gerror("enftype mismatch in varunpackloaf\n");
    }
    hgetfromloaf(&numberofsonstoread, loafp);
    father->numberofsons = 0;
    while (numberofsonstoread--) {
        ptr = (typecuc *)createcrum(height, enftype);
        adopt((typecorecrum *)ptr, RIGHTMOSTSON, (typecorecrum *)father);
        hgetwiddsp(ptr, &loafp);
        if (height != 0) {
            ptr->isapex = (bool)isapex;
            hgetfromloaf(&ptr->sonorigin.diskblocknumber, loafp);
            hgetfromloaf(&ptr->sonorigin.insidediskblocknumber, loafp);

            if (ptr->sonorigin.diskblocknumber == 0) {
#if DEBUG_DISK
                dumphexstuff(loafp);
                dump((typecorecrum *)ptr);
                dumphexstuff((char *)uloafptr);
#endif
                gerror("trying to read 0 block\n");
            }
            if (ptr->sonorigin.diskblocknumber == DISKPTRNULL) {
#if DEBUG_DISK
                dump((typecorecrum *)ptr);
#endif
                gerror("trying to read DISKPTRNULL block\n");
            }
        }
        else {
            ptr->isapex = FALSE;
            hgetinfo((typecbc *)ptr, &loafp);
        }
        ptr->modified = FALSE;
    }
}

void inloaf(typecuc *father) {
    typediskloaf loaf;
    if (father->height == 0)
        gerror("inloaf on bottom crum\n");
    if (father->leftson)
        gerror("Its already got sons, and we aren't going to use pseudo-crums!\n");
    readloaf(&loaf, father->sonorigin);
#if CHECK_DISK
    checkloafowner(father->sonorigin, (typecorecrum *)father);
#endif
    unpackloaf(father->sonorigin.insidediskblocknumber, &loaf, father);
}
void inorgl(typecbc *granorglptr) {
    inorglinternal(granorglptr, (typeuberrawdiskloaf *)NULL);
}
void inorglinternal(typecbc *granorglptr, typeuberrawdiskloaf *crumptr) {
    typediskloaf loaf;
    typecuc *ptr;
    UINT temp, temp2;
    char *loafp;
    INT size;

    readloaf(&loaf, granorglptr->cinfo.granstuff.orglstuff.diskorglptr);
    loafp = (char *)&loaf;
    hgetfromloaf(&size, loafp);
    hgetfromloaf(&temp, loafp);
    /*isapex*/
    hgetfromloaf(&temp, loafp);
    hgetfromloaf(&temp2, loafp);
    if (/*FALSE&&*/ crumptr) {
        /* crumptr is caller-supplied, zero-initialized storage, not a crum
           from createcrum().  (Its only caller, the refcount code, is gone;
           inorgl() passes NULL.) */
        ptr = (typecuc *)crumptr; /* ECH I DON'T LIKE THIS!!! */
    }
    else {
        ptr = (typecuc *)createcrum((INT)temp, (INT)temp2);
    }
    ptr->cenftype = temp2;
    ptr->isapex = TRUE;
    ptr->isleftmost = TRUE;
    hgetfromloaf(&temp, loafp);
    ptr->numberofsons = temp;

    hgetwiddsp(ptr, &loafp);
    hgetfromloaf(&temp, loafp);
    ptr->sonorigin.diskblocknumber = temp;
    if (ptr->sonorigin.diskblocknumber == 0) {
#if DEBUG_DISK
        dump((typecorecrum *)ptr);
#endif
        gerror("trying to write 0 block\n");
    }
    if (ptr->sonorigin.diskblocknumber == DISKPTRNULL) {
#if DEBUG_DISK
        dump((typecorecrum *)ptr);
#endif
        gerror("trying to write DSKPTRNULL block\n");
    }
    hgetfromloaf(&temp, loafp);
    ptr->sonorigin.insidediskblocknumber = temp;
    ptr->modified = FALSE;
    ptr->leftbroorfather = (typecorecrum *)granorglptr;
    granorglptr->cinfo.granstuff.orglstuff.orglptr = (typecuc *)ptr;
    granorglptr->cinfo.granstuff.orglstuff.orglincore = TRUE;
#if CHECK_DISK
    checkloafowner(granorglptr->cinfo.granstuff.orglstuff.diskorglptr, (typecorecrum *)ptr);
#endif
    rejuvinate((typecorecrum *)ptr);

    /*checknumofsons(ptr);*/
    /*dump(ptr);*/
}

static void hgetwiddsp(typecuc *ptr, char **loafptrptr) {
    int i, nstreams;
    UINT temp;
    typewid *wptr;
    nstreams = widsize(ptr->cenftype);
    wptr = &ptr->cdsp;
    for (i = 0; i < nstreams; ++i) {
        temp = tumblerptrtofixed((humber)*loafptrptr, &wptr->dsas[i]);
        *loafptrptr += temp;
    }
    wptr = &ptr->cwid;
    for (i = 0; i < nstreams; ++i) {
        temp = tumblerptrtofixed((humber)*loafptrptr, &wptr->dsas[i]);
        *loafptrptr += temp;
    }
}

void hgetinfo(/*this assumes ptr crum is ok except for info*/
              typecbc *ptr, char **loafptrptr) {
    UINT temp;
    if (!is2dcrum((typecorecrum *)ptr)) {
        hgetfromloaf(&ptr->cinfo.infotype, *loafptrptr);
        /*  dump(ptr);*/
        if (ptr->cinfo.infotype == GRANTEXT) {
            ptr->cinfo.granstuff.textstuff.textlength = (unsigned)intof((humber)*loafptrptr);
            (*loafptrptr) += lengthof((humber)*loafptrptr);
            /* Fixed: the length comes from disk and was not checked, so a corrupt
               value overflowed textstring. */
            if (ptr->cinfo.granstuff.textstuff.textlength > GRANTEXTLENGTH)
                gerror("hgetinfo: corrupt text length in enf.enf\n");
            movmem((*loafptrptr), ptr->cinfo.granstuff.textstuff.textstring,
                   ptr->cinfo.granstuff.textstuff.textlength);
            (*loafptrptr) += ptr->cinfo.granstuff.textstuff.textlength;
            return;
        }
        else if (ptr->cinfo.infotype == GRANORGL) {
            /* Restored: a lost comment terminator in the original sources had
               commented out the code from here to the 2-D branch, so the loaf
               pointer was never advanced past diskblocknumber,
               insidediskblocknumber was never read, and 2-D bottom crums lost
               their homedoc.  This now mirrors hputinfo() in corediskout.c. */
            ptr->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber = intof((humber)*loafptrptr);
            (*loafptrptr) += lengthof((humber)*loafptrptr);
            ptr->cinfo.granstuff.orglstuff.diskorglptr.insidediskblocknumber =
                intof((humber)*loafptrptr);
            (*loafptrptr) += lengthof((humber)*loafptrptr);
            return;
        }
        else {
            return;
        }
    }
    else {
        if (ptr->height) {
            /* looks like we got this all */
        }
        else {
            temp = tumblerptrtofixed((humber)*loafptrptr, &((type2dcbc *)ptr)->c2dinfo.homedoc);
            (*loafptrptr) += temp;
        }
    }
}
