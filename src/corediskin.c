/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,

 which contains precisely the terms of the X11 License.  The full text of

 The Udanax Open-Source License can be found in the distribution in the file

 license.html.  If this file is absent, a copy can be found at

 http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html

 */
#include "crum.h"
#include "coredisk.h"
#include "segment.h"
#include "alloc.h"
#include "engine.h"
static void varunpackloaf(char *node, const char *end, typecuc *father);
static void hgetwiddsp(typecuc *ptr, typepackreader *r);

/* Initialize thing from old enf.enf: the granfilade and spanfilade apexes
   from their records in the checkpoint slot (granfroot, spanfroot). */
void initkluge(typecuc **granfptr, typecuc **spanfptr) {
    typecbc *tempcbc;

    /*kluge up a bottum crum, use it to read in granf, similarly for spanf*/
    tempcbc = (typecbc *)createcrum(0, GRAN);
    tempcbc->cinfo.infotype = GRANORGL;
    tempcbc->cinfo.granstuff.orglstuff.apex = &xu.alloc.granfroot;
    inorgl(tempcbc);
    tempcbc->cinfo.granstuff.orglstuff.orglptr->leftbroorfather = NULL;
    *granfptr = tempcbc->cinfo.granstuff.orglstuff.orglptr;
    (*granfptr)->numberofsons = 0; /* hack to make number of sons in granf be correct*/

    /* this is a hack to read in the spanf like an orgl! */
    tempcbc->cinfo.granstuff.orglstuff.apex = &xu.alloc.spanfroot;
    inorgl(tempcbc);
    tempcbc->cinfo.granstuff.orglstuff.orglptr->leftbroorfather = NULL;
    *spanfptr = tempcbc->cinfo.granstuff.orglstuff.orglptr;
    (*spanfptr)->numberofsons = 0;

    tempcbc->cinfo.granstuff.orglstuff.apex = NULL; /* the records are not its own */
    tempcbc->cinfo.infotype = GRANNULL;
    freecrum((typecorecrum *)tempcbc);
}

/* The room in its slab a granfilade leaf needs besides its crums: the
   apex records of its orgl crums and their inline POOM nodes (TODO 41);
   text crums own nothing (TODO 43: an extent into the segments).  A pass
   over the nsons sons packed at r (r itself is not advanced), reading only
   their lengths; what it reads is checked as varunpackloaf() checks it, so
   a corrupt node fails here, before anything is allocated. */
/* Fixed: the room was nsons apex records (about 620 bytes each with
   WORD_BITS=64), and at least a block, whatever the sons were: a leaf of
   20 text extents took about 12 KB of crum memory it never used, as much
   again as its crums, counted against memory.crum_budget, so fewer nodes
   stayed cached; and in a leaf of orgl crums the records took the room, so
   each inline POOM node got its own allocation. */
static size_t leafextra(typepackreader r, INT nsons) {
    size_t extra = 0;
    typeapexrecord apex;
    tumbler t;
    INT i, infotype;

    while (nsons--) {
        for (i = 0; i < 2 * widsize(GRAN); ++i) /* its dsp and wid (hgetwiddsp()) */
            packedtumbler(&r, &t, i < widsize(GRAN) ? "node (dsp)" : "node (wid)");
        infotype = packedhumber(&r, "node (infotype)");
        if (infotype == GRANTEXT) {
            (void)packedhumber64(&r, "node (stream address)");
            (void)packedhumber(&r, "node (text length)");
        }
        else if (infotype == GRANORGL) {
            apex.enftype = POOM;
            hgetapex(&r, &apex);
            extra += slabextraunit(sizeof(typeapexrecord));
            if (apex.inlinebytes)
                extra += slabextraunit(apex.inlinebytes);
        }
        else if (infotype != GRANNULL) {
            packedcorrupt("node (infotype)", "out of range");
        }
    }
    return extra;
}

/* Read father's sons from the node at node, which ends before end: in its
   block (readnodeblock()), or inline in an apex record.  Every field is
   checked against end and its range; a corrupt one is a gerror()
   (packedcorrupt()). */
/* Fixed: nothing on this read path knew where the node ended: no field read
   here, in hgetwiddsp(), hgetapex() or hgetinfo() was checked against the
   end of the block (a text length only against GRANTEXTLENGTH), so a
   corrupt node or a corrupt length made the reads run past the block
   buffer instead of failing with gerror().  Only the CHECK_DISK sweep
   bounded them. */
static void varunpackloaf(char *node, const char *end, typecuc *father) {
    typecuc *ptr;
    typepackreader r;
    INT numberofsonstoread;
    INT height, enftype;

    if (!node || !father || father->height <= 0) {
        gerror("bad varunpackloaf call\n");
    }
    r.p = node;
    r.end = end;
    height = packedhumber(&r, "node (height)");

    /* Fixed: reached with WORD_BITS=64 and a small crum budget when a
       second CREATELINK was made in another document: father was a crum
       the grim reaper had freed while insertcbcnd() (insertnd.c) held it
       unreserved across createcrum(). */
    if (height != father->height - 1) {
#if DEBUG_DISK
        dump((typecorecrum *)father);
        dumphexstuff(node);
        fprintf(stderr, "father height = %d %" XU_PRId "\n", father->height, height);
#endif
        packedcorrupt("node (height)", "not one less than its father's");
    }
    enftype = packedhumber(&r, "node (enftype)");
    if (enftype != father->cenftype) {
        packedcorrupt("node (enftype)", "not its father's");
    }
    numberofsonstoread = packedhumber(&r, "node (son count)");
    /* Fixed: a negative son count from a corrupt enf.enf passed this
       check: functionintof() decoded five-byte humbers up to 2^32 - 2, which
       humberput() never writes (it stops at 2^31 - 1), and with 32-bit INT
       a value of 2^31 or more became negative here, so the loop below ran
       about 2^31 times, reading far past the block.  functionintof()
       gerror()s on such a humber. */
    /* No node that fits a block has more sons (diskformat.h). */
    if (numberofsonstoread > MAXSONSINLOAF)
        packedcorrupt("node (son count)", "more sons than a block can hold");
    /* The sons in one slab (credel.c), with room for what they own.
       slabopen() is where memory.crum_max can stop the read (xu_fail()),
       before father has changed. */
    slabopen(numberofsonstoread, crumsize(height, enftype),
             height == 0 && enftype == GRAN ? leafextra(r, numberofsonstoread) : 0);
    father->numberofsons = 0;
    while (numberofsonstoread--) {
        ptr = (typecuc *)createcrum(height, enftype);
        adopt((typecorecrum *)ptr, RIGHTMOSTSON, (typecorecrum *)father);
        hgetwiddsp(ptr, &r);
        ptr->isapex = FALSE;
        if (height != 0) {
            ptr->sonorigin.diskblocknumber = packedhumber(&r, "node (son block)");
            if (ptr->sonorigin.diskblocknumber < FIRSTDATABLOCK) {
#if DEBUG_DISK
                dump((typecorecrum *)ptr);
                dumphexstuff(node);
#endif
                packedcorrupt("node (son block)", "a checkpoint slot");
            }
        }
        else {
            hgetinfo((typecbc *)ptr, &r);
        }
        ptr->modified = FALSE;
        ptr->changedin = 0; /* read, not changed (crumchanged()) */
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
        varunpackloaf(record->inlinenode, record->inlinenode + record->inlinebytes, father);
        return;
    }
    node = readnodeblock(&block, father->sonorigin);
#if CHECK_DISK
    checkblockowner(father->sonorigin, (typecorecrum *)father);
#endif
    varunpackloaf(node, block.rawdiskloaf + sizeof(block.rawdiskloaf), father);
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
    ptr->cenftype = (unsigned char)apex->enftype; /* GRAN, SPAN or POOM */
    ptr->isapex = TRUE;
    ptr->isleftmost = TRUE;
    ptr->numberofsons = 1; /* as the apex loaf recorded it (sons not in memory) */
    movewisp(&apex->cwid, &ptr->cwid);
    movewisp(&apex->cdsp, &ptr->cdsp);
    ptr->sonorigin = apex->sonorigin;
    ptr->modified = FALSE;
    ptr->changedin = 0; /* read, not changed (crumchanged()) */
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

/* Read an apex record packed at r (hputapex(), corediskout.c); apex->enftype
   must be set (it says how many tumblers there are).  A POOM's inline node
   (TODO 41) is left where it is: apex->inlinenode points into r's buffer,
   and the caller copies it (hgetinfo()). */
void hgetapex(typepackreader *r, typeapexrecord *apex) {
    INT i, nstreams = widsize(apex->enftype), length;

    apex->height = packedhumber(r, "apex record (height)");
    clear(&apex->cdsp, sizeof(apex->cdsp));
    clear(&apex->cwid, sizeof(apex->cwid));
    for (i = 0; i < nstreams; ++i)
        packedtumbler(r, &apex->cdsp.dsas[i], "apex record (dsp)");
    for (i = 0; i < nstreams; ++i)
        packedtumbler(r, &apex->cwid.dsas[i], "apex record (wid)");
    tagwisp(&apex->cdsp, apex->enftype); /* the roles are not stored (TODO 7) */
    tagwisp(&apex->cwid, apex->enftype);
    apex->sonorigin.diskblocknumber = packedhumber(r, "apex record (son block)");
    apex->inlinenode = NULL;
    apex->inlinebytes = 0;
    if (apex->height < 1)
        packedcorrupt("apex record (height)", "out of range");
    if (apex->sonorigin.diskblocknumber == 0 && apex->enftype == POOM) {
        length = packedhumber(r, "apex record (inline node length)");
        if (length < 1 || length > INLINEAPEXBYTES)
            packedcorrupt("apex record (inline node length)", "out of range");
        if (length > r->end - r->p)
            packedcorrupt("apex record (inline node)", "past the end");
        apex->sonorigin.diskblocknumber = DISKPTRINLINE;
        apex->inlinenode = r->p;
        apex->inlinebytes = (unsigned)length;
        r->p += length;
        return;
    }
    if (apex->sonorigin.diskblocknumber < FIRSTDATABLOCK)
        packedcorrupt("apex record (son block)", "a checkpoint slot");
}

static void hgetwiddsp(typecuc *ptr, typepackreader *r) {
    int i, nstreams;

    nstreams = widsize(ptr->cenftype);
    for (i = 0; i < nstreams; ++i)
        packedtumbler(r, &ptr->cdsp.dsas[i], "node (dsp)");
    for (i = 0; i < nstreams; ++i)
        packedtumbler(r, &ptr->cwid.dsas[i], "node (wid)");
    tagwisp(&ptr->cdsp, ptr->cenftype); /* the roles are not stored (TODO 7) */
    tagwisp(&ptr->cwid, ptr->cenftype);
}

/* Read the info of bottom crum ptr (all but its info is read) at r: a
   granfilade crum's infotype and its text or its POOM's apex record, a 2-D
   crum's home document. */
void hgetinfo(typecbc *ptr, typepackreader *r) {
    if (!is2dcrum((typecorecrum *)ptr)) {
        ptr->cinfo.infotype = packedhumber(r, "node (infotype)");
        if (ptr->cinfo.infotype == GRANTEXT) {
            /* its extent (TODO 43): the bytes must be in the segments */
            typegrantext *t = &ptr->cinfo.granstuff.textstuff;

            t->streamaddr = packedhumber64(r, "node (stream address)");
            t->textlength = packedhumber(r, "node (text length)");
            /* Fixed (when the text was in the node): the length came from
               disk and was not checked, so a corrupt value overflowed
               textstring. */
            if (!segextentvalid(t->streamaddr, t->textlength))
                packedcorrupt("node (text extent)", "beyond what the segments hold");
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
            hgetapex(r, apex);
            /* an inline node is copied out of the block (TODO 41) */
            node = apex->inlinenode;
            n = apex->inlinebytes;
            apex->inlinenode = NULL;
            apex->inlinebytes = 0;
            if (n)
                crumapexsetinline(ptr, node, n);
        }
        else if (ptr->cinfo.infotype != GRANNULL) {
            /* Fixed: an unknown infotype was accepted, and the crum read as
               one with no info. */
            packedcorrupt("node (infotype)", "out of range");
        }
    }
    else if (ptr->height == 0) {
        packedtumbler(r, &((type2dcbc *)ptr)->c2dinfo.homedoc, "node (home document)");
        tumblertag(&((type2dcbc *)ptr)->c2dinfo.homedoc, ROLE_IA); /* not stored (TODO 7) */
    }
}
