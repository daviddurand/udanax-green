/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,

 which contains precisely the terms of the X11 License.  The full text of

 The Udanax Open-Source License can be found in the distribution in the file

 license.html.  If this file is absent, a copy can be found at

 http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html

 */
#include "crum.h"
#include "coredisk.h"
#include "alloc.h"
static void varunpackloaf(char *node, typecuc *father);
static void hgetwiddsp(typecuc *ptr, char **loafptrptr);

/* Initialize thing from old enf.enf: the granfilade and spanfilade apexes
   from their records in the checkpoint slot (granfroot, spanfroot). */
void initkluge(typecuc **granfptr, typecuc **spanfptr) {
    typecbc *tempcbc;

    /*kluge up a bottum crum, use it to read in granf, similarly for spanf*/
    tempcbc = (typecbc *)createcrum(0, GRAN);
    tempcbc->cinfo.infotype = GRANORGL;
    tempcbc->cinfo.granstuff.orglstuff.apex = &granfroot;
    inorgl(tempcbc);
    tempcbc->cinfo.granstuff.orglstuff.orglptr->leftbroorfather = NULL;
    *granfptr = tempcbc->cinfo.granstuff.orglstuff.orglptr;
    (*granfptr)->numberofsons = 0; /* hack to make number of sons in granf be correct*/

    /* this is a hack to read in the spanf like an orgl! */
    tempcbc->cinfo.granstuff.orglstuff.apex = &spanfroot;
    inorgl(tempcbc);
    tempcbc->cinfo.granstuff.orglstuff.orglptr->leftbroorfather = NULL;
    *spanfptr = tempcbc->cinfo.granstuff.orglstuff.orglptr;
    (*spanfptr)->numberofsons = 0;

    tempcbc->cinfo.granstuff.orglstuff.apex = NULL; /* the records are not its own */
    tempcbc->cinfo.infotype = GRANNULL;
    freecrum((typecorecrum *)tempcbc);
}

/* The room a granfilade leaf of nsons sons may need besides the crums:
   their text, which is shorter than the block, or their apex records.  (An
   inline POOM node, TODO 41, that finds no room left gets its own
   allocation, crumapexsetinline().) */
static size_t slabextra(INT nsons) {
    size_t records = (size_t)nsons * (sizeof(typeapexrecord) + sizeof(max_align_t));

    return records > NUMBYTESINLOAF ? records : NUMBYTESINLOAF;
}

/* Read father's sons from node, the node in its block (readnodeblock()). */
/* REVIEW(c17): nothing on this read path knows where the node ends: no
   field read here, in hgetwiddsp(), hgetapex() or hgetinfo() is checked
   against the end of the block (a text length only against
   GRANTEXTLENGTH), so a corrupt node or a corrupt length makes the reads
   run past the block buffer instead of failing with gerror().  Only the
   CHECK_DISK sweep (sweephumber(), sweeptumbler() in disksweep.c) bounds
   them, and a CHECK_ switch must not be what validates enf.enf. */
static void varunpackloaf(char *node, typecuc *father) {
    typecuc *ptr;
    char *loafp = node;
    INT numberofsonstoread;
    INT height, enftype;

    if (!node || !father || father->height <= 0) {
        gerror("bad varunpackloaf call\n");
    }
    hgetfromloaf(&height, loafp);

    /* Fixed: reached with WORD_BITS=64 and a small crum budget when a
       second CREATELINK was made in another document: father was a crum
       the grim reaper had freed while insertcbcnd() (insertnd.c) held it
       unreserved across createcrum(). */
    if (height != father->height - 1) {
#if DEBUG_DISK
        dump((typecorecrum *)father);
        dumphexstuff(node);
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
    /* REVIEW(c17): a negative son count from a corrupt enf.enf passes this
       check: functionintof() decodes five-byte humbers up to 2^32 - 2, which
       humberput() never writes (it stops at 2^31 - 1), and with 32-bit INT
       a value of 2^31 or more becomes negative here.  slabopen() then makes
       no slab and the loop below runs about 2^31 times, reading sons far
       past the end of the block (out-of-bounds reads, then a crash) instead
       of reporting the corruption with gerror(). */
    /* No node that fits a block has more sons (diskformat.h). */
    if (numberofsonstoread > MAXSONSINLOAF)
        gerror("varunpackloaf: more sons than a loaf can hold\n");
    /* The sons in one slab (credel.c), with room for their text, which is
       shorter than the block.  slabopen() is where memory.crum_max can stop
       the read (xu_fail()), before father has changed. */
    slabopen(numberofsonstoread, crumsize(height, enftype),
             height == 0 && enftype == GRAN ? slabextra(numberofsonstoread) : 0);
    father->numberofsons = 0;
    while (numberofsonstoread--) {
        ptr = (typecuc *)createcrum(height, enftype);
        adopt((typecorecrum *)ptr, RIGHTMOSTSON, (typecorecrum *)father);
        hgetwiddsp(ptr, &loafp);
        if (height != 0) {
            ptr->isapex = FALSE;
            hgetfromloaf(&ptr->sonorigin.diskblocknumber, loafp);

            if (ptr->sonorigin.diskblocknumber == 0) {
#if DEBUG_DISK
                dumphexstuff(loafp);
                dump((typecorecrum *)ptr);
                dumphexstuff(node);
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
    slabclose();
}

/* Read father's sons: from their block, or for a POOM apex whose node is
   inline (TODO 41), from the apex record in its orgl crum. */
void inloaf(typecuc *father) {
    typeuberrawdiskloaf block;
    typeapexrecord *record;
    char *node;

    if (father->height == 0)
        gerror("inloaf on bottom crum\n");
    if (father->leftson)
        gerror("Its already got sons, and we aren't going to use pseudo-crums!\n");
    if (father->sonorigin.diskblocknumber == DISKPTRINLINE) {
        if (!father->isapex || father->cenftype != POOM || !father->leftbroorfather)
            gerror("inloaf: an inline node that is not a POOM apex's\n");
        record = ((typecbc *)father->leftbroorfather)->cinfo.granstuff.orglstuff.apex;
        if (!record || record->sonorigin.diskblocknumber != DISKPTRINLINE || !record->inlinenode)
            gerror("inloaf: an inline apex node that its record does not hold\n");
        varunpackloaf(record->inlinenode, father);
        return;
    }
    node = readnodeblock(&block, father->sonorigin);
#if CHECK_DISK
    checkblockowner(father->sonorigin, (typecorecrum *)father);
#endif
    varunpackloaf(node, father);
}
void inorgl(typecbc *granorglptr) {
    inorglinternal(granorglptr, (typeuberrawdiskloaf *)NULL);
}
/* Make the apex of the orgl of granorglptr from its apex record (no block
   is read: an apex has none, TODO 36b); its sons are read on demand
   (findleftson()). */
void inorglinternal(typecbc *granorglptr, typeuberrawdiskloaf *crumptr) {
    typeapexrecord *apex = granorglptr->cinfo.granstuff.orglstuff.apex;
    typecuc *ptr, *father;

    if (!apex)
        gerror("inorgl: an orgl crum without an apex record\n");
    if (apex->sonorigin.diskblocknumber == 0 || apex->sonorigin.diskblocknumber == DISKPTRNULL ||
        (apex->sonorigin.diskblocknumber == DISKPTRINLINE && !apex->inlinenode))
        gerror("inorgl: an apex record without its son block or inline node\n");
    if (/*FALSE&&*/ crumptr) {
        /* crumptr is caller-supplied, zero-initialized storage, not a crum
           from createcrum().  (Its only caller, the refcount code, is gone;
           inorgl() passes NULL.) */
        ptr = (typecuc *)crumptr; /* ECH I DON'T LIKE THIS!!! */
    }
    else {
        ptr = (typecuc *)createcrum(apex->height, apex->enftype);
    }
    ptr->cenftype = apex->enftype;
    ptr->isapex = TRUE;
    ptr->isleftmost = TRUE;
    ptr->numberofsons = 1; /* as the apex loaf recorded it (sons not in memory) */
    movewisp(&apex->cwid, &ptr->cwid);
    movewisp(&apex->cdsp, &ptr->cdsp);
    ptr->sonorigin = apex->sonorigin;
    ptr->modified = FALSE;
    ptr->leftbroorfather = (typecorecrum *)granorglptr;
    granorglptr->cinfo.granstuff.orglstuff.orglptr = (typecuc *)ptr;
    granorglptr->cinfo.granstuff.orglstuff.orglincore = TRUE;
    /* The reaper's counts (credel.c): the orgl crum now has its orgl in
       memory below it, and the orgl is a candidate until its sons are read. */
    if ((father = weakfindfather(granorglptr))) /* initkluge()'s crum has none */
        nodebusysons(father, 1);
    nodeupdate(ptr);
    unreserve((typecorecrum *)ptr);
}

/* Read an apex record packed at *pp (hputapex(), corediskout.c), advancing
   *pp; apex->enftype must be set (it says how many tumblers there are).  A
   POOM's inline node (TODO 41) is left where it is: apex->inlinenode points
   into *pp's buffer, and the caller copies it (hgetinfo()). */
void hgetapex(char **pp, typeapexrecord *apex) {
    INT i, nstreams = widsize(apex->enftype), length;
    UINT n;

    hgetfromloaf(&apex->height, *pp);
    clear(&apex->cdsp, sizeof(apex->cdsp));
    clear(&apex->cwid, sizeof(apex->cwid));
    for (i = 0; i < nstreams; ++i) {
        n = tumblerptrtofixed((humber)*pp, &apex->cdsp.dsas[i]);
        *pp += n;
    }
    for (i = 0; i < nstreams; ++i) {
        n = tumblerptrtofixed((humber)*pp, &apex->cwid.dsas[i]);
        *pp += n;
    }
    hgetfromloaf(&apex->sonorigin.diskblocknumber, *pp);
    apex->inlinenode = NULL;
    apex->inlinebytes = 0;
    if (apex->height >= 1 && apex->sonorigin.diskblocknumber == 0 && apex->enftype == POOM) {
        hgetfromloaf(&length, *pp);
        if (length < 1 || length > INLINEAPEXBYTES)
            gerror("enf.enf: a corrupt inline apex node\n");
        apex->sonorigin.diskblocknumber = DISKPTRINLINE;
        apex->inlinenode = *pp;
        apex->inlinebytes = (unsigned)length;
        *pp += length;
        return;
    }
    if (apex->height < 1 || apex->sonorigin.diskblocknumber < FIRSTDATABLOCK)
        gerror("enf.enf: a corrupt apex record\n");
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
            unsigned length = (unsigned)intof((humber)*loafptrptr);

            (*loafptrptr) += lengthof((humber)*loafptrptr);
            /* Fixed: the length comes from disk and was not checked, so a corrupt
               value overflowed textstring. */
            if (length > GRANTEXTLENGTH)
                gerror("hgetinfo: corrupt text length in enf.enf\n");
            crumtextset(ptr, *loafptrptr, length);
            (*loafptrptr) += length;
            return;
        }
        else if (ptr->cinfo.infotype == GRANORGL) {
            /* Restored: a lost comment terminator in the original sources had
               commented out the code from here to the 2-D branch, so the loaf
               pointer was never advanced past diskblocknumber,
               insidediskblocknumber was never read, and 2-D bottom crums lost
               their homedoc.  This now mirrors hputinfo() in corediskout.c. */
            typeapexrecord *apex = crumapexrecord(ptr); /* in the node's slab */
            const char *node;
            unsigned n;

            apex->enftype = POOM;
            hgetapex(loafptrptr, apex);
            /* an inline node is copied out of the block (TODO 41) */
            node = apex->inlinenode;
            n = apex->inlinebytes;
            apex->inlinenode = NULL;
            apex->inlinebytes = 0;
            if (n)
                crumapexsetinline(ptr, node, n);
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
