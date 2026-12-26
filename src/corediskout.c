/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* orglwrite() writes an orgl out and frees it (writeenfilades()); the
   checkpoint (checkpointenfilades()) writes what changed and keeps it. */

#include "crum.h"
#include "coredisk.h"
static void uniqueoutloaf(typecuc *father);
static void subtreewriterecurs(typetask *taskptr, typecuc *father);
static void orglwritepart2(typetask *taskptr, typecbc *orglcbcptr);
static void indiskexit(void);
static int varpackloafinto(typecuc *father, typediskloaf *xloafptr, int flag);
static void writeapex(typecuc *apex, typediskloafptr *diskptr);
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
    /* The roots are written like any orgl, to new loaves; granfroot and
       spanfroot name them for the next checkpoint (writecheckpoint()).
       Fixed: they used to be rewritten in place at fixed blocks
       (GRANFDISKLOCATION, SPANFDISKLOCATION), one after the other, so a
       crash between the two left a new granf with an old spanf; the
       checkpoint slot now commits both at once. */
    temporgl.leftbroorfather = NULL;
    temporgl.modified = TRUE;
    temporgl.cinfo.granstuff.orglstuff.orglincore = TRUE;
    temporgl.cinfo.granstuff.orglstuff.diskorglptr = granfroot;
    temporgl.cinfo.granstuff.orglstuff.orglptr = (typecuc *)granf;
    ((typecuc *)granf)->leftbroorfather = (typecorecrum *)&temporgl;
    orglwrite(&temporgl);
    granfroot = temporgl.cinfo.granstuff.orglstuff.diskorglptr;

    temporgl.modified = TRUE;
    temporgl.cinfo.granstuff.orglstuff.orglincore = TRUE;
    temporgl.cinfo.granstuff.orglstuff.diskorglptr = spanfroot;
    temporgl.cinfo.granstuff.orglstuff.orglptr = (typecuc *)spanf;
    ((typecuc *)spanf)->leftbroorfather = (typecorecrum *)&temporgl;
    orglwrite(&temporgl);
    spanfroot = temporgl.cinfo.granstuff.orglstuff.diskorglptr;
    granf = NULL;
    spanf = NULL;
}

#define hputinloaf(hp, lp, tp)                                                                     \
    ((void)humberput((INT)(hp), (humber)(lp), (UINT *)(tp)), (lp) = ((char *)lp) + *(tp))

static void hputwiddsp(typecuc *ptr, char **loafptrptr) {
    int i, nstreams;
    UINT temp;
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

/*
 * Bounds for packing (see varpackloaf()): a humber takes at most 5 bytes, a
 * packed tumbler at most its length, exponent and NPLACES digits, and one
 * son at most 2 * MAXLOXIZE tumblers (wid and dsp), two humbers (its son's
 * disk pointer, or infotype and text length), a home-document tumbler and
 * GRANTEXTLENGTH bytes of text.
 */
/* MAXPACKEDHUMBER, MAXPACKEDTUMBLER: diskformat.h */
#define MAXPACKEDSON ((2 * MAXLOXIZE + 1) * MAXPACKEDTUMBLER + 2 * MAXPACKEDHUMBER + GRANTEXTLENGTH)

/*
 * packedsonsize(son, exact) -- the bytes son takes in its father's loaf, as
 * varpackloafinto() packs it: its dsp and wid (hputwiddsp()), then for an
 * upper crum its sonorigin, for a bottom crum its info (hputinfo()).  The
 * fan-out is by these sizes (sonsbytes(), genf.c).  A disk pointer is
 * assigned only when its crum is written, so it counts SONPTRBYTES, its
 * longest -- unless exact, which counts the pointer as it is now (for
 * checksonsbytes(), after the sons are written).
 */
static INT packedptrsize(typediskloafptr p, bool exact) {
    if (!exact || p.diskblocknumber < 0 || p.insidediskblocknumber < 0)
        return (SONPTRBYTES);
    return ((INT)(intlengthoflength((UINT)p.diskblocknumber) +
                  intlengthoflength((UINT)p.insidediskblocknumber)));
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
        case GRANTEXT:
            return (size + 1 + (INT)intlengthoflength(b->cinfo.granstuff.textstuff.textlength) +
                    (INT)b->cinfo.granstuff.textstuff.textlength);
        case GRANORGL:
            return (size + 1 + packedptrsize(b->cinfo.granstuff.orglstuff.diskorglptr, exact));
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
 * Fixed: nothing ensured that the packed loaf fits in the caller's buffer
 * (typediskloaf, 1408 bytes) or in one disk block (MAXUNTERLOAFSPACE, 1018
 * bytes); a bigger loaf packed "successfully" and was then truncated on
 * disk.  The loaf is now packed into a scratch buffer with room for one more
 * son beyond a full block, packing stops as soon as a block is exceeded,
 * and such a loaf is refused (gerror) instead of being written truncated.
 * Fixed (TODO 17, TODO 36a): a crum whose sons did not fit in one block
 * (very long tumblers, or text crums near GRANTEXTLENGTH with long
 * addresses) could not be written at all, and the refusal was all there
 * was.  The fan-out is now by bytes and fitsubtree() splits every crum
 * that is too big before it is written, so a loaf that does not fit here
 * is an internal error; a single son too big for a loaf is refused as a
 * limit when it is split (splitcrumtofit(), split.c).
 */
static int varpackloaf(typecuc *father, typediskloaf *xloafptr, int flag) {
    int size = varpackloafinto(father, xloafptr, flag);

    if (size > MAXUNTERLOAFSPACE) {
#if DEBUG_DISK
        fprintf(stderr, "packloaf: %s loaf of height %d needs more than %d bytes\n",
                enftypestring(father->cenftype), father->height, size);
#endif
        gerror("packloaf: loaf does not fit in a disk block\n");
    }
    return size;
}

static int varpackloafinto(typecuc *father, typediskloaf *xloafptr, int flag) {
    _Alignas(max_align_t) char scratch[MAXUNTERLOAFSPACE + MAXPACKEDSON];
    typecorecrum *ptr;
    INT ret;
    char *loafptr; /*,*tempptr;*/
#if CHECK_DISK
    char *sonsstart; /* where the sons start, for checksonsbytes() */
#endif
    UINT temp;

    loafptr = scratch;
    if (!flag) {
        if (!father || father->height == 0 || !loafptr) {
#if DEBUG_DISK
            dump((typecorecrum *)father);
#endif
            gerror("bad packloaf call\n");
        }
#if CHECK_DISK
        if (father->leftson && toomanysons(father)) {
#if DEBUG_DISK
            fprintf(stderr, "PANIC:  %s(%d), %" XU_PRId " sons of %" XU_PRId " bytes\n",
                    enftypestring(father->cenftype), father->height, father->numberofsons,
                    sonsbytes(father));
#endif
            gerror("packloaf: a crum too big for its loaf was not split (fitsubtree())\n");
        }
#endif
        loafptr += LOAFLENGTHBYTES; /* room for the loaf's length, patched in below */
        hputinloaf(FALSE, loafptr, &temp);
        hputinloaf(father->height - 1, loafptr, &temp);
        hputinloaf(father->cenftype, loafptr, &temp);
        hputinloaf(father->numberofsons, loafptr, &temp);
    }
    else {
        loafptr += LOAFLENGTHBYTES; /* room for the loaf's length, patched in below */
        hputinloaf(TRUE, loafptr, &temp);
        hputinloaf(father->height, loafptr, &temp);
        hputinloaf(father->cenftype, loafptr, &temp);
        hputinloaf(1, loafptr, &temp);

        hputwiddsp(father, &loafptr);
        hputinloaf(father->sonorigin.diskblocknumber, loafptr, &temp);
        hputinloaf(father->sonorigin.insidediskblocknumber, loafptr, &temp);
        ret = (INT)(loafptr - scratch);
        movmem(scratch, xloafptr, ret);

        if (father->sonorigin.diskblocknumber == 0) {
            gerror("trying to write 0 block\n");
        }
        if (father->sonorigin.diskblocknumber == DISKPTRNULL) {
            gerror("trying to write DSKPTRNULL block\n");
        }

        return ((int)ret); /* < one loaf */
    }
#if CHECK_DISK
    sonsstart = loafptr;
#endif
    for (ptr = (typecorecrum *)findleftson(father); ptr; ptr = ptr->rightbro) {
        if (loafptr - scratch > MAXUNTERLOAFSPACE)
            return ((int)(loafptr - scratch)); /* too big already */
        hputwiddsp((typecuc *)ptr, (char **)&loafptr);
        if (ptr->height != 0) {
            hputinloaf(((typecuc *)ptr)->sonorigin.diskblocknumber, loafptr, &temp);
            hputinloaf(((typecuc *)ptr)->sonorigin.insidediskblocknumber, loafptr, &temp);

            if (((typecuc *)ptr)->sonorigin.diskblocknumber == 0) {
#if DEBUG_DISK
                dump(ptr);
#endif
                gerror("trying to write 0 block\n");
            }
            if (((typecuc *)ptr)->sonorigin.diskblocknumber == DISKPTRNULL) {
#if DEBUG_DISK
                dump(ptr);
#endif
                gerror("trying to write DISKPTRNULL block\n");
            }
        }
        else {
            hputinfo((typecbc *)ptr, &loafptr);
        }
    }

    ret = (INT)(loafptr - scratch);
    if (ret > MAXUNTERLOAFSPACE)
        return ((int)ret); /* the caller refuses it */
#if CHECK_DISK
    checksonsbytes(father, (INT)(loafptr - sonsstart));
#endif
    (void)humber3put(ret, (humber)scratch, &temp);
    movmem(scratch, xloafptr, ret);
    return ((int)ret); /* < one loaf */
}

void hputinfo(typecbc *ptr, char **loafptrptr) {
    UINT temp;

    if (!is2dcrum((typecorecrum *)ptr)) {
        (void)humberput(ptr->cinfo.infotype, (humber)*loafptrptr, &temp);
        *loafptrptr += temp;
        if (ptr->cinfo.infotype == GRANTEXT) {
            /* Fixed: the length was trusted; varpackloaf()'s bound assumes at
               most GRANTEXTLENGTH bytes. */
            if ((UINT)ptr->cinfo.granstuff.textstuff.textlength > GRANTEXTLENGTH)
                gerror("hputinfo: text crum too long\n");
            (void)humberput((INT)ptr->cinfo.granstuff.textstuff.textlength, (humber)*loafptrptr,
                            &temp);
            *loafptrptr += temp;
            movmem(ptr->cinfo.granstuff.textstuff.textstring, (*loafptrptr),
                   ptr->cinfo.granstuff.textstuff.textlength);
            *loafptrptr += ptr->cinfo.granstuff.textstuff.textlength;
            return;
        }
        else if (ptr->cinfo.infotype == GRANORGL) {
            (void)humberput(ptr->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber,
                            (humber)*loafptrptr, &temp);
            *loafptrptr += temp;
            (void)humberput(ptr->cinfo.granstuff.orglstuff.diskorglptr.insidediskblocknumber,
                            (humber)*loafptrptr, &temp);
            *loafptrptr += temp;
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
            temp = tumblerfixedtoptr(&((type2dcbc *)ptr)->c2dinfo.homedoc, (humber)*loafptrptr);
            (*loafptrptr) += temp;
        }
    }
}

static int packloaf(typecuc *father, typediskloaf *loafptr, int flag) {
    return (varpackloaf(father, loafptr, flag));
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

static typediskloaf zzzeroloaf;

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
        reserve((typecorecrum *)orglcbcptr);
        fitsubtree(orglptr); /* every loaf fits */
        subtreewriterecurs(taskptr, orglptr);
        writeapex(orglptr, &infoptr->granstuff.orglstuff.diskorglptr);
        /* NULL EFFECT HERE */
        unreserve((typecorecrum *)orglcbcptr);
        orglfree(orglptr);
    }
    else {
        return; /*zzz*/
    }
}

/* Write apex itself (its sons are written) to a new loaf; *diskptr, its
   old loaf, is dead and names the new one afterwards. */
static void writeapex(typecuc *apex, typediskloafptr *diskptr) {
    typediskloaf loaf = zzzeroloaf;
    typediskloafptr temploaf;
    typeblockowner owner;
    INT size, newloaf;
    UINT dummy;

    size = packloaf(apex, &loaf, 1);
    (void)humber3put(size, (humber)&loaf, &dummy);
    crumowner((typecorecrum *)apex, &owner); /* the document (or granf/spanf) */
    temploaf = partialdiskalloc(size, &owner, &newloaf);
    writeloaf(&loaf, temploaf, newloaf);
    spacekillloaf(*diskptr);
    /* Fixed: refcounts are gone (docs/storage.md).  The new orgl's refcount
       was set to 2 here (a leak that kept old orgls -- and so the committed
       state -- on disk), and the old orgl was released through
       deletefullcrumandgarbageddescendents(), which never visited its
       subtree.  The old loaf is now dead (spacekillloaf(): freed once no
       checkpoint can use it). */
    *diskptr = temploaf;
}

/*
 * The checkpoint at the end of a request (docs/storage.md, TODO 2): write
 * every modified crum to a new loaf, sons before fathers, as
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
   (otherwise its diskorglptr is already the one to record). */
static void keepwriteorgl(typecbc *orglcbcptr) {
    typecuc *apex = orglcbcptr->cinfo.granstuff.orglstuff.orglptr;

    if (!orglcbcptr->modified || !orglcbcptr->cinfo.granstuff.orglstuff.orglincore)
        return;
    keepwritesubtree(apex);
    writeapex(apex, &orglcbcptr->cinfo.granstuff.orglstuff.diskorglptr);
}

/* The granfilade or spanfilade apex, whose loaf the checkpoint slot names
   (root). */
static void keepwriteroot(typecuc *apex, typediskloafptr *root) {
    if (!apex->modified && root->diskblocknumber != DISKPTRNULL)
        return;
    fitsubtree(apex); /* every loaf fits (the POOMs too, through their orgl crums) */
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

/* The trees on disk, complete after everything is written: every loaf
   they reach must be live, in use, of the right owner and reached once
   (sweepdisk()), and every live loaf must be reached -- the loaves an edit
   orphans are released when it happens (releaseorphans(), disksweep.c). */
void checktreesondisk(void) {
    INT orphans, orphanblocks;

    (void)sweepdisk(&orphans, &orphanblocks);
    if (orphans != 0) {
        fprintf(stderr,
                "checktreesondisk: %" XU_PRId " live loaves in %" XU_PRId
                " blocks are reached by no tree\n",
                orphans, orphanblocks);
        gerror("checktreesondisk: orphaned loaves\n");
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
static typeuberdiskloaf zzzerouberloaf;

static void uniqueoutloaf(typecuc *father) {
    typeuberdiskloaf loaf;
    typediskloafptr oldloaf;
    typeblockowner owner;
    INT size;
    UINT temp;
    INT newloaf;
    /*fprintf(stderr,"entering uniqueoutloaf\n");*/
    if (!father->modified) {
        gerror("uniqueoutloaf called with not modified\n");
    }
    loaf = zzzerouberloaf;
    if ((!father->leftson) && father->sonorigin.diskblocknumber != DISKPTRNULL) {
        /*fprintf(stderr,"in uniqueoutloaf calling findleftson\n");
         dump(father);
         */
        (void)findleftson(
            father); /* get it in so we know numberof sons zzz KLUGE is this right aug 15 86*/
    }
    size = packloaf(father, (typediskloaf *)&loaf, 0);
    oldloaf = father->sonorigin;
    crumowner((typecorecrum *)father, &owner);
    father->sonorigin = partialdiskalloc(size, &owner, &newloaf);
    /*dumphexstuff(&loaf);*/
    (void)humber3put(size, (humber)&loaf, &temp);
    /*dumphexstuff(&loaf);*/
    /*dumphexstuff(&loaf);*/
    /*fprintf(stderr,"height in uniqueoutloaf = %d\n",father->height);*/
    writeloaf((typediskloaf *)&loaf, father->sonorigin, newloaf);
    spacekillloaf(oldloaf); /* the old copy of the sons is dead */
    father->modified = FALSE;
    /*fprintf(stderr,"leaving uniqueoutloaf\n");*/
}
