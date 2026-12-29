/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* orglwrite() writes an orgl out and frees it (writeenfilades()); the
   checkpoint (checkpointenfilades()) writes what changed and keeps it. */

#include <assert.h>
#include "crum.h"
#include "coredisk.h"
#include "settings.h"
static void uniqueoutloaf(typecuc *father);
static INT packnode(typecuc *father, typeuberrawdiskloaf *block);
static INT packsons(typecuc *father, char *scratch);
static void subtreewriterecurs(typetask *taskptr, typecuc *father);
static void orglwritepart2(typetask *taskptr, typecbc *orglcbcptr);
static void indiskexit(void);
static void writeapex(typecuc *apex, typeapexrecord *record);
static void keepwriteorgl(typecbc *orglcbcptr);

typegranf granf;
typespanf spanf;

void diskexit(void) {
    indiskexit();
}

/* At a clean exit (QUIT, or the front end gone): every change was
   checkpointed at the end of its request (requestcheckpoint()), so there is
   nothing to write; just close enf.enf.  (It used to write everything out
   here, the only checkpoint of a session besides the daemon's idle one.) */
static void indiskexit(void) {

    if (decrementusers()) {
        return;
    }
    if (enfiladesmodified())
        gerror("diskexit: changes that no checkpoint has written\n");
    closediskfile();
    exit(0);
}

/* Write everything out as a checkpoint, then free all crums and read the
   granf/spanf tops back from disk: everything is read back on demand.  No
   longer used by the server (every changing request ends with a checkpoint,
   requestcheckpoint()); the tests use it to read everything back. */
void diskflush(void) {

    writeenfilades();
#if CHECK_DISK
    checktreesondisk();
#endif
    writecheckpoint(enffiledes);
    initkluge((typecuc **)&granf, (typecuc **)&spanf);
}

/* Write entire granfilade and spanfilade to disk and flag as unmodified in core */
void writeenfilades(void) {
    /* Zero-initialized: this stack crum used to have most fields (notably
       age) uninitialized, and orglwritepart2() calls reserve() on it, which
       aborted whenever the garbage age happened to equal RESERVED (seen on
       i386 Linux). */
    typecbc temporgl = {0};

    /* Fixed: granf and spanf were left pointing at their apexes, which
       orglwrite() frees (orglfree(): the whole tree), and the apexes'
       leftbroorfather at this stack crum.  Both are NULL afterwards until
       initkluge() reads the tops again (diskflush()); every other caller
       exits. */
    /* The roots are written like any orgl: their sons to new blocks, their
       apexes into granfroot and spanfroot, which the next checkpoint's slot
       records (writecheckpoint()).
       Fixed: they used to be rewritten in place at fixed blocks
       (GRANFDISKLOCATION, SPANFDISKLOCATION), one after the other, so a
       crash between the two left a new granf with an old spanf; the
       checkpoint slot now commits both at once. */
    temporgl.leftbroorfather = NULL;
    temporgl.modified = TRUE;
    temporgl.cinfo.infotype = GRANORGL;
    temporgl.cinfo.granstuff.orglstuff.orglincore = TRUE;
    temporgl.cinfo.granstuff.orglstuff.apex = &granfroot;
    temporgl.cinfo.granstuff.orglstuff.orglptr = (typecuc *)granf;
    ((typecuc *)granf)->leftbroorfather = (typecorecrum *)&temporgl;
    orglwrite(&temporgl);

    temporgl.modified = TRUE;
    temporgl.cinfo.granstuff.orglstuff.orglincore = TRUE;
    temporgl.cinfo.granstuff.orglstuff.apex = &spanfroot;
    temporgl.cinfo.granstuff.orglstuff.orglptr = (typecuc *)spanf;
    ((typecuc *)spanf)->leftbroorfather = (typecorecrum *)&temporgl;
    orglwrite(&temporgl);
    granf = NULL;
    spanf = NULL;
}

#define hputinloaf(hp, lp, tp)                                                                     \
    ((void)humberput((INT)(hp), (humber)(lp), (UINT *)(tp)), (lp) = ((char *)lp) + *(tp))

static void hputwiddsp(typecuc *ptr, char **loafptrptr) {
    int i, nstreams;
    INT temp;
    typewid *wptr;

    nstreams = widsize(ptr->cenftype);

    wptr = &ptr->cdsp;
    for (i = 0; i < nstreams; ++i) {
        temp = tumblerfixedtoptr(&wptr->dsas[i], (humber)*loafptrptr);
        *loafptrptr += temp;
    }
    wptr = &ptr->cwid;
    for (i = 0; i < nstreams; ++i) {
        temp = tumblerfixedtoptr(&wptr->dsas[i], (humber)*loafptrptr);
        *loafptrptr += temp;
    }
}

/* The apex record of apex as it is in memory now. */
static void apexrecordof(typecuc *apex, typeapexrecord *record) {
    record->height = apex->height;
    record->enftype = apex->cenftype;
    movewisp(&apex->cwid, &record->cwid);
    movewisp(&apex->cdsp, &record->cdsp);
    record->sonorigin = apex->sonorigin;
}

/* Pack an apex record at *pp (advancing it): the height, the dsp and wid
   tumblers (one each for the granfilade, two otherwise) and the block of
   the apex's sons -- or, for a POOM apex whose node is inline (TODO 41), a
   0 (no block is 0), the node's length and the node. */
void hputapex(const typeapexrecord *apex, char **pp) {
    INT i, nstreams = widsize(apex->enftype);
    UINT temp;
    tumbler t;

    hputinloaf(apex->height, *pp, &temp);
    for (i = 0; i < nstreams; ++i) {
        t = apex->cdsp.dsas[i];
        *pp += tumblerfixedtoptr(&t, (humber)*pp);
    }
    for (i = 0; i < nstreams; ++i) {
        t = apex->cwid.dsas[i];
        *pp += tumblerfixedtoptr(&t, (humber)*pp);
    }
    if (apex->sonorigin.diskblocknumber == DISKPTRINLINE) {
        if (apex->enftype != POOM || !apex->inlinenode || apex->inlinebytes == 0)
            gerror("hputapex: an inline apex node that is not a POOM's, or empty\n");
        hputinloaf(0, *pp, &temp);
        hputinloaf(apex->inlinebytes, *pp, &temp);
        movmem(apex->inlinenode, *pp, apex->inlinebytes);
        *pp += apex->inlinebytes;
        return;
    }
    if (apex->sonorigin.diskblocknumber <= 0)
        gerror("hputapex: an apex whose sons were never written\n");
    hputinloaf(apex->sonorigin.diskblocknumber, *pp, &temp);
}

/* The bytes of an apex record before its son block or inline node: the
   height and the tumblers. */
static INT apexheadsize(const typeapexrecord *apex) {
    INT i, size, nstreams = widsize(apex->enftype);
    tumbler t;

    size = (INT)intlengthoflength((UINT)apex->height);
    for (i = 0; i < nstreams; ++i) {
        t = apex->cdsp.dsas[i];
        size += (INT)tumblerpackedsize(&t);
        t = apex->cwid.dsas[i];
        size += (INT)tumblerpackedsize(&t);
    }
    return size;
}

/* The bytes of an inline node of nodebytes in an apex record: the 0 in
   place of a block, its length and the node. */
static INT inlinepackedsize(INT nodebytes) {
    return (1 + (INT)intlengthoflength((UINT)nodebytes) + nodebytes);
}

/* The bytes hputapex() packs apex into; the son block counted at its
   longest (sonptrbytes()) unless exact; an inline node as it is. */
INT apexpackedsize(const typeapexrecord *apex, bool exact) {
    INT size = apexheadsize(apex);

    if (apex->sonorigin.diskblocknumber == DISKPTRINLINE)
        return (size + inlinepackedsize((INT)apex->inlinebytes));
    if (!exact || apex->sonorigin.diskblocknumber < 0)
        return (size + sonptrbytes());
    return (size + (INT)intlengthoflength((UINT)apex->sonorigin.diskblocknumber));
}

/*
 * inlinenodesize(apex) -- if the POOM apex apex is to keep its node inline
 * in its orgl crum's apex record when the node is next written (TODO 41,
 * INLINEAPEXBYTES in diskformat.h, or the setting test.inline_bytes), the
 * bytes of the node; else -1.  The node is counted as the fan-out counts
 * its sons (sonsbytes(): each disk pointer at its longest) plus its
 * header, so the decision is the same before the sons are written
 * (packedsonsize(), for the granfilade leaf's size) and after
 * (uniqueoutloaf(), which packs it); what is packed is no larger.  The
 * sons are read in if they are not in memory.
 */
static INT inlinenodesize(typecuc *apex) {
    typeapexrecord now;
    INT sons, node, limit = testinlinebytes ? testinlinebytes : INLINEAPEXBYTES;

    if (!apex->isapex || apex->cenftype != POOM)
        return (-1);
    sons = sonsbytes(apex); /* reads the sons in if need be */
    if (sons > limit)
        return (-1);
    node = (INT)(intlengthoflength((UINT)(apex->height - 1)) +
                 intlengthoflength((UINT)apex->cenftype) +
                 intlengthoflength((UINT)apex->numberofsons)) +
           sons;
    apexrecordof(apex, &now);
    if (apexheadsize(&now) + inlinepackedsize(node) > limit)
        return (-1);
    return (node);
}

/*
 * Bounds for packing (see packnode()): a humber takes at most
 * MAXPACKEDHUMBER bytes, a packed tumbler at most its length, exponent and
 * NPLACES digits, and one son at most 2 * MAXLOXIZE tumblers (wid and dsp)
 * and its info: a son block, an extent (infotype, stream address, length),
 * a home-document tumbler, or an orgl crum's apex record (infotype,
 * height, 2 * MAXLOXIZE tumblers, a son block or a 0, a length and an
 * inline node of at most INLINEAPEXBYTES).  (Until TODO 43 a text crum's
 * GRANTEXTLENGTH bytes were the largest.)
 */
/* MAXPACKEDHUMBER, MAXPACKEDTUMBLER: diskformat.h */
#define MAXPACKEDSON (4 * MAXLOXIZE * MAXPACKEDTUMBLER + 4 * MAXPACKEDHUMBER + INLINEAPEXBYTES)

/*
 * packedsonsize(son, exact) -- the bytes son takes in its father's node, as
 * packnode() packs it: its dsp and wid (hputwiddsp()), then for an
 * upper crum its sonorigin, for a bottom crum its info (hputinfo()).  The
 * fan-out is by these sizes (sonsbytes(), genf.c).  A disk pointer is
 * assigned only when its crum is written, so it counts sonptrbytes(), its
 * longest -- unless exact, which counts the pointer as it is now (for
 * checksonsbytes(), after the sons are written).
 */
static INT packedptrsize(typediskloafptr p, bool exact) {
    if (!exact || p.diskblocknumber < 0)
        return (sonptrbytes());
    return ((INT)intlengthoflength((UINT)p.diskblocknumber));
}

INT packedsonsize(typecorecrum *son, bool exact) {
    INT i, nstreams, size = 0;
    typecbc *b;

    nstreams = widsize(son->cenftype);
    for (i = 0; i < nstreams; ++i)
        size +=
            (INT)(tumblerpackedsize(&son->cdsp.dsas[i]) + tumblerpackedsize(&son->cwid.dsas[i]));
    if (son->height != 0)
        return (size + packedptrsize(((typecuc *)son)->sonorigin, exact));
    b = (typecbc *)son;
    if (is2dcrum(son))
        return (size + (INT)tumblerpackedsize(&((type2dcbc *)son)->c2dinfo.homedoc));
    switch (b->cinfo.infotype) {
        case GRANTEXT: /* its infotype and extent */
            return (size + 1 +
                    (INT)humber64length((uint64_t)b->cinfo.granstuff.textstuff.streamaddr) +
                    (INT)intlengthoflength((UINT)b->cinfo.granstuff.textstuff.textlength));
        case GRANORGL: {
            /* its POOM's apex record: if the apex has changed since the
               record was written, as the next write will make it -- its
               node inline or in a block (inlinenodesize()); otherwise as
               it is */
            typeapexrecord now;
            typegranorgl *o = &b->cinfo.granstuff.orglstuff;
            INT node;

            if (o->orglincore && o->orglptr && (o->orglptr->modified || !o->apex)) {
                apexrecordof(o->orglptr, &now);
                if ((node = inlinenodesize(o->orglptr)) >= 0)
                    return (size + 1 + apexheadsize(&now) + inlinepackedsize(node));
                now.sonorigin.diskblocknumber = DISKPTRNULL; /* a new block */
                return (size + 1 + apexpackedsize(&now, exact));
            }
            if (!o->apex)
                gerror("packedsonsize: an orgl crum without its POOM\n");
            return (size + 1 + apexpackedsize(o->apex, exact));
        }
        case GRANNULL:
            return (size + 1);
        default: /* hputinfo() refuses it */
            return (size + MAXPACKEDHUMBER);
    }
}

#if CHECK_DISK
/* The sons of father just took packed bytes: packedsonsize() must agree
   exactly when it counts the disk pointers as they are, and the fan-out's
   estimate must not be smaller. */
static void checksonsbytes(typecuc *father, INT packed) {
    typecorecrum *son;
    INT exact = 0, estimate = 0;

    for (son = father->leftson; son; son = son->rightbro) {
        exact += packedsonsize(son, TRUE);
        estimate += packedsonsize(son, FALSE);
    }
    if (exact != packed || estimate < packed) {
        fprintf(stderr,
                "checksonsbytes: %s crum of height %d: %" XU_PRId " sons packed in %" XU_PRId
                " bytes, packedsonsize() says %" XU_PRId " (estimate %" XU_PRId ")\n",
                enftypestring(father->cenftype), father->height, father->numberofsons, packed,
                exact, estimate);
        gerror("checksonsbytes: packedsonsize() disagrees with packing\n");
    }
}
#endif

/*
 * packnode(father, block) -- pack into *block (docs/storage.md 2.4) the
 * owner of father's tree, then father's node: its height, enftype and son
 * count, then its sons; the rest of the block is zero.  Returns the bytes
 * used.
 * Fixed: nothing ensured that the packed loaf fit in the caller's buffer or
 * in one disk block; a bigger loaf packed "successfully" and was then
 * truncated on disk.  Packing stops as soon as the block is exceeded, and
 * such a node is refused (gerror).
 * Fixed (TODO 17, TODO 36a): a crum whose sons did not fit in one block
 * (very long tumblers, or text crums near GRANTEXTLENGTH with long
 * addresses, when text was in the nodes) could not be written at all, and the refusal was all there
 * was.  The fan-out is now by bytes and fitsubtree() splits every crum
 * that is too big before it is written, so a node that does not fit here
 * is an internal error; a single son too big for a node is refused as a
 * limit when it is split (splitcrumtofit(), split.c).
 */
static INT packnode(typecuc *father, typeuberrawdiskloaf *block) {
    _Alignas(max_align_t) char scratch[NUMBYTESINLOAF + MAXPACKEDSON];
    typeblockowner owner;
    INT size;

    if (!father || father->height == 0)
        gerror("bad packnode call\n");
    crumowner((typecorecrum *)father, &owner); /* the document (or granf/spanf) */
    size = (INT)ownerpack(&owner, scratch);
    size += packsons(father, scratch + size);
    if (size > NUMBYTESINLOAF) {
#if DEBUG_DISK
        fprintf(stderr, "packnode: %s node of height %d needs more than %" XU_PRId " bytes\n",
                enftypestring(father->cenftype), father->height, size);
#endif
        gerror("packnode: node does not fit in a disk block\n");
    }
    memset(block, 0, sizeof(*block));
    movmem(scratch, block->rawdiskloaf, size);
    return size;
}

/* Pack father's node -- its height, enftype and son count, then its sons
   -- at scratch, which has room for NUMBYTESINLOAF + MAXPACKEDSON bytes;
   returns the bytes used, more than NUMBYTESINLOAF if it does not fit a
   block (packing stops then).  packnode() puts it in a block after the
   owner; an inline apex node is just this (uniqueoutloaf()). */
static INT packsons(typecuc *father, char *scratch) {
    typecorecrum *ptr;
    char *loafptr = scratch;
#if CHECK_DISK
    char *sonsstart = NULL; /* where the sons start, for checksonsbytes() */
#endif
    UINT temp;

#if CHECK_DISK
    if (father->leftson && toomanysons(father)) {
#if DEBUG_DISK
        fprintf(stderr, "PANIC:  %s(%d), %" XU_PRId " sons of %" XU_PRId " bytes\n",
                enftypestring(father->cenftype), father->height, father->numberofsons,
                sonsbytes(father));
#endif
        gerror("packnode: a crum too big for its block was not split (fitsubtree())\n");
    }
#endif
    hputinloaf(father->height - 1, loafptr, &temp);
    hputinloaf(father->cenftype, loafptr, &temp);
    hputinloaf(father->numberofsons, loafptr, &temp);
#if CHECK_DISK
    sonsstart = loafptr;
#endif
    for (ptr = (typecorecrum *)findleftson(father); ptr; ptr = ptr->rightbro) {
        if (loafptr - scratch > NUMBYTESINLOAF)
            return ((INT)(loafptr - scratch)); /* too big already */
        hputwiddsp((typecuc *)ptr, (char **)&loafptr);
        if (ptr->height != 0) {
            if (((typecuc *)ptr)->sonorigin.diskblocknumber == 0) {
#if DEBUG_DISK
                dump(ptr);
#endif
                gerror("trying to write 0 block\n");
            }
            if (((typecuc *)ptr)->sonorigin.diskblocknumber < 0) {
#if DEBUG_DISK
                dump(ptr);
#endif
                gerror("trying to write DISKPTRNULL block\n");
            }
            hputinloaf(((typecuc *)ptr)->sonorigin.diskblocknumber, loafptr, &temp);
        }
        else {
            hputinfo((typecbc *)ptr, &loafptr);
        }
    }
#if CHECK_DISK
    if (loafptr - scratch <= NUMBYTESINLOAF)
        checksonsbytes(father, (INT)(loafptr - sonsstart));
#endif
    return ((INT)(loafptr - scratch));
}

void hputinfo(typecbc *ptr, char **loafptrptr) {
    UINT temp;

    if (!is2dcrum((typecorecrum *)ptr)) {
        (void)humberput(ptr->cinfo.infotype, (humber)*loafptrptr, &temp);
        *loafptrptr += temp;
        if (ptr->cinfo.infotype == GRANTEXT) {
            /* its extent: the stream address and the length (TODO 43; the
               bytes themselves until then) */
            typegrantext *t = &ptr->cinfo.granstuff.textstuff;

            if (t->streamaddr < 0 || t->textlength < 0)
                gerror("hputinfo: a text crum with a negative extent\n");
            (void)humber64put((uint64_t)t->streamaddr, (humber)*loafptrptr, &temp);
            *loafptrptr += temp;
            (void)humberput(t->textlength, (humber)*loafptrptr, &temp);
            *loafptrptr += temp;
            return;
        }
        else if (ptr->cinfo.infotype == GRANORGL) {
            /* its POOM's apex (written already: keepwriteorgl()) */
            if (!ptr->cinfo.granstuff.orglstuff.apex)
                gerror("hputinfo: an orgl crum whose POOM was never written\n");
            hputapex(ptr->cinfo.granstuff.orglstuff.apex, loafptrptr);
            return;
        }
        else if (ptr->cinfo.infotype == GRANNULL) {
            return;
        }
        else {
#if DEBUG_DISK
            fprintf(stderr, "weird infotype in hputinfo %" XU_PRId " \n", ptr->cinfo.infotype);
#endif
            gerror("weird infotype in hputinfo\n");
            return;
        }
    }
    else {
        if (ptr->height) {
            /* looks like we got this all*/
        }
        else {
            temp =
                (UINT)tumblerfixedtoptr(&((type2dcbc *)ptr)->c2dinfo.homedoc, (humber)*loafptrptr);
            (*loafptrptr) += temp;
        }
    }
}

void orglwrite(typecbc *orglcbcptr) {
    typetask task;

    if (!orglcbcptr) {
        gerror("in orglwrite passed NULL\n");
    }
    inittask(&task);
    orglwritepart2(&task, orglcbcptr);
    tfree(&task);
}

static void orglwritepart2(typetask *taskptr, typecbc *orglcbcptr) {
    typegranbottomcruminfo *infoptr;
    typecuc *orglptr;

    if (!orglcbcptr)
        gerror("orglwrite argh!");
    infoptr = &orglcbcptr->cinfo;
    orglptr = infoptr->granstuff.orglstuff.orglptr;
    if (!orglcbcptr->modified && orglptr) {
        orglfree(orglptr);
        return;
    }
    if (infoptr->granstuff.orglstuff.orglincore) {
        assert(orglptr); /* an orgl in core has its apex */
        reserve((typecorecrum *)orglcbcptr);
        fitsubtree(orglptr); /* every node fits */
        subtreewriterecurs(taskptr, orglptr);
        writeapex(orglptr, crumapexrecord(orglcbcptr));
        /* NULL EFFECT HERE */
        unreserve((typecorecrum *)orglcbcptr);
        orglfree(orglptr);
    }
    else {
        return; /*zzz*/
    }
}

/* Record apex (its sons are written) in its father's record: an orgl
   crum's apex record (whose node the checkpoint rewrites next), or granfroot
   or spanfroot (for the slot).  An apex has no block of its own (TODO 36b);
   its old son block was killed when the new one was written.
   Fixed: refcounts are gone (docs/storage.md).  The new orgl's refcount was
   set to 2 here (a leak that kept old orgls -- and so the committed state --
   on disk), and the old orgl was released through
   deletefullcrumandgarbageddescendents(), which never visited its
   subtree. */
static void writeapex(typecuc *apex, typeapexrecord *record) {
    if (apex->sonorigin.diskblocknumber == DISKPTRNULL)
        gerror("writeapex: an apex whose sons were never written\n");
    apexrecordof(apex, record);
}

/*
 * The checkpoint at the end of a request (docs/storage.md, TODO 2): write
 * every modified crum to a new block, sons before fathers, as
 * subtreewriterecurs() and orglwritepart2() do, but keep the crums in
 * memory (unmodified now) instead of freeing them, so that the next request
 * finds them cached.  A crum is modified only if its father is (ivemodified()
 * marks the way up, through a POOM apex to its orgl crum in the granfilade),
 * so an unmodified subtree is skipped whole.
 */
static void keepwritesubtree(typecuc *father) {
    typecorecrum *ptr;

    if (!father->modified)
        return;
    for (ptr = father->leftson; ptr; ptr = ptr->rightbro) {
        if (ptr->height != 0)
            keepwritesubtree((typecuc *)ptr);
        else if (ptr->cenftype == GRAN && ((typecbc *)ptr)->cinfo.infotype == GRANORGL)
            keepwriteorgl((typecbc *)ptr);
        ptr->modified = FALSE;
    }
    uniqueoutloaf(father);
}

/* A modified orgl crum of the granfilade: write its POOM if it is in memory
   (otherwise its apex record is already the one to pack). */
static void keepwriteorgl(typecbc *orglcbcptr) {
    typecuc *apex = orglcbcptr->cinfo.granstuff.orglstuff.orglptr;

    if (!orglcbcptr->modified || !orglcbcptr->cinfo.granstuff.orglstuff.orglincore)
        return;
    keepwritesubtree(apex);
    writeapex(apex, crumapexrecord(orglcbcptr));
}

/* The granfilade or spanfilade apex, which the checkpoint slot records
   (root). */
static void keepwriteroot(typecuc *apex, typeapexrecord *root) {
    if (!apex->modified && root->sonorigin.diskblocknumber != DISKPTRNULL)
        return;
    fitsubtree(apex); /* every node fits (the POOMs too, through their orgl crums) */
    keepwritesubtree(apex);
    writeapex(apex, root);
    apex->modified = FALSE;
}

/* Something in the granfilade or the spanfilade (a POOM included) has
   changed since the last checkpoint. */
bool enfiladesmodified(void) {
    return (granf && ((typecuc *)granf)->modified) || (spanf && ((typecuc *)spanf)->modified);
}

/* Every crum in memory is unmodified (after a checkpoint). */
void checknothingmodified(void) {
    typecorecrum *ptr;

    if (!allcrums)
        return;
    ptr = allcrums;
    do {
        if (ptr->modified) {
#if DEBUG_DISK
            dump(ptr);
#endif
            gerror("checkpointenfilades: a crum is still modified\n");
        }
        ptr = ptr->nextcrum;
    }
    while (ptr != allcrums);
}

/* The trees on disk, complete after everything is written: every block
   they reach must hold a node of the checkpoint, of the right owner, and be
   reached once (sweepdisk()), and every such block must be reached -- the
   blocks an edit orphans are released when it happens (releaseorphans(),
   disksweep.c). */
void checktreesondisk(void) {
    INT orphans;

    (void)sweepdisk(&orphans);
    if (orphans != 0) {
        fprintf(stderr, "checktreesondisk: %" XU_PRId " blocks are reached by no tree\n", orphans);
        gerror("checktreesondisk: orphaned blocks\n");
    }
}

/* A checkpoint that keeps the crums in memory: write what has changed,
   then commit it (writecheckpoint()). */
void checkpointenfilades(void) {
    keepwriteroot((typecuc *)granf, &granfroot);
    keepwriteroot((typecuc *)spanf, &spanfroot);
#if CHECK_DISK
    checknothingmodified();
    checktreesondisk();
#endif
    writecheckpoint(enffiledes);
}

/* The end of a request: if it changed anything, checkpoint (docs/storage.md,
   TODO 2).  A request that changed nothing writes nothing. */
void requestcheckpoint(void) {
    if (enfiladesmodified())
        checkpointenfilades();
}

/* Fixed: data loss under memory pressure (memory.crum_budget = 16 KB):
   granfilade text crums, and with 64-bit words the POOM crums of the
   original text, were lost after being written out and read back.  The
   fault was not here: the grim reaper freed the sons inloaf() had read so
   far while it was still reading the rest, so the father kept only the
   later sons (the reaper now spares the node of a reserved father:
   isreapable() in credel.c). */
static void subtreewriterecurs(typetask *taskptr, typecuc *father) {
    typecbc *ptr;
    /*fprintf(stderr,"entering subtreewriterecurs \n");*/

    if (!father || !father->height)
        gerror("Bad subtreewrite call\n");
    /* this, of course, assumes modified is set right */
    if (!father->modified) {
        if (father->sonorigin.diskblocknumber == DISKPTRNULL) {
#if DEBUG_DISK
            fprintf(stderr, "insubtreewriterecurs sonorigin == -1\n");
            dumpsubtree(father);
#endif
            gerror("in subtreewriterecurs");
        }
        loaffree(father);
        return;
    }
    /* in order to guarantee integrity of disk, it's     */
    /*   important to write out or increment sons before */
    /*   father */
#if CHECK_DISK

    checkmodifiednotthere(father, "A");
#endif
    for (ptr = (typecbc *)father->leftson; ptr; ptr = (typecbc *)ptr->rightbro) {
        if (ptr->height == 0 && ptr->cenftype == GRAN && ptr->cinfo.infotype != GRANTEXT &&
            ptr->cinfo.infotype != GRANORGL && ptr->cinfo.infotype != GRANORGL &&
            ptr->cinfo.infotype != GRANNULL) {
#if DEBUG_DISK
            fprintf(stderr, "bad infotypein subtreewriterecursive  = %" XU_PRId "\n",
                    ptr->cinfo.infotype);
            dump((typecorecrum *)ptr);
#endif
            gerror("subtreewriterecurs\n");
        }
        if (ptr->height != 0) {
            subtreewriterecurs(taskptr, (typecuc *)ptr);
        }
        else if (ptr->cenftype == GRAN && ptr->height == 0 &&
                 ((typecbc *)ptr)->cinfo.infotype == GRANORGL) {
            orglwritepart2(taskptr, ptr);
        }
        ptr->modified = FALSE;
    }
    if (father->modified) {
#if CHECK_DISK
        checkmodifiednotthere(father, "B");
#endif

#if CHECK_DISK
        checkmodifiednotthere(father, "C");
#endif
        uniqueoutloaf(father);
    }
    loaffree(father);
}

/* Fixed: this started with "return;". */
void checkmodifiednotthere(typecuc *father, char *string) {
    if (father->modified && !father->leftson && father->sonorigin.diskblocknumber == DISKPTRNULL) {
        dump((typecorecrum *)father);
        fprintf(stderr, "in %s subtreewrite", string);
        gerror("in   subtreewriterecurs bad crum\n");
    }
}
/* Write father's sons, all written already, to a new block (copy on
   write); its old block is dead.  A small POOM's apex node goes inline in
   its orgl crum's apex record instead (TODO 41: inlinenodesize()), and its
   sonorigin is DISKPTRINLINE; writeapex() records the rest, and the
   granfilade leaf holding the orgl crum is rewritten by the same
   checkpoint.  Each write decides afresh, so a POOM moves into a block of
   its own when it grows and back when it shrinks, at no extra cost. */
static void uniqueoutloaf(typecuc *father) {
    typeuberrawdiskloaf block;
    typediskloafptr old;
    INT estimate;

    if (!father->modified)
        gerror("uniqueoutloaf called with not modified\n");
    if (!father->leftson && father->sonorigin.diskblocknumber != DISKPTRNULL)
        (void)findleftson(father); /* the sons are packed from memory */
    old = father->sonorigin;
    if ((estimate = inlinenodesize(father)) >= 0) {
        _Alignas(max_align_t) char scratch[NUMBYTESINLOAF + MAXPACKEDSON];
        INT size = packsons(father, scratch);

        if (size > estimate)
            gerror("uniqueoutloaf: an inline node larger than counted\n");
        crumapexsetinline((typecbc *)father->leftbroorfather, scratch, (unsigned)size);
        father->sonorigin.diskblocknumber = DISKPTRINLINE;
    }
    else {
        (void)packnode(father, &block);
        father->sonorigin = writenewnode(&block);
        if (father->isapex && father->cenftype == POOM) /* no longer inline */
            crumapexsetinline((typecbc *)father->leftbroorfather, NULL, 0);
    }
    if (old.diskblocknumber != DISKPTRINLINE)
        spacekillblock(old); /* the old copy of the sons is dead */
    father->modified = FALSE;
}
