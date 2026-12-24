/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/*orglwrite and subtree write are called from  reap in credel.d */

#include "crum.h"
#include "coredisk.h"
static void uniqueoutloaf(typecuc *father);
static void subtreewriterecurs(typetask *taskptr, typecuc *father);
static void orglwritepart2(typetask *taskptr, typecbc *orglcbcptr);
static void indiskexit(void);
static int varpackloafinto(typecuc *father, typediskloaf *xloafptr, int flag);

typegranf granf;
typespanf spanf;

void diskexit(void) {
    indiskexit();
}

/* make sure file is up to date when exitting program */
static void indiskexit(void) {

    if (decrementusers()) {
        return;
    }
    writeenfilades();

    closediskfile();
    /*record = fopen ("diskiocount", "a");
     fprintf (record, "%s:  ", (isxumain?"xumain":"backend"));
     fprintf (record, "%5ld reads, %5ld writes, ", nolread, nolwrote);
     fprintf (record, "%5ld isb, %5ld ebnd, %5ld tnnd\n",noishouldbother,
     noeatbrosnd, notakenephewnd);
     fclose (record);*/
    exit(0);
}

/* Update disk copy of all enfilades, and reset core versions for multiuser */
/* The daemon calls this whenever no client is connected: a checkpoint.
   Fixed: it rewrote the granf/spanf roots in place but not the bitmap or
   the partial-free table (only a clean exit wrote those), so the on-disk
   roots referenced blocks the on-disk bitmap listed as free.  (The old
   in-core trees are not leaked: writeenfilades() frees them.) */
void diskflush(void) {

    writeenfilades();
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
 * Fixed: nothing ensured that the packed loaf fits in the caller's buffer
 * (typediskloaf, 1408 bytes) or in one disk block (MAXUNTERLOAFSPACE, 1018
 * bytes); a bigger loaf packed "successfully" and was then truncated on
 * disk.  The loaf is now packed into a scratch buffer with room for one more
 * son beyond a full block, packing stops as soon as a block is exceeded,
 * and such a loaf is refused (gerror) instead of being written truncated.
 * REVIEW(c17): refusing is only the safe minimum: a crum whose sons do not
 * fit in one block (possible only with very long tumblers, or text crums
 * near GRANTEXTLENGTH with long addresses) cannot be written at all; that
 * would need splitting such crums before they are written.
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
    UINT temp;

    loafptr = scratch;
    if (!flag) {
        if (!father || father->height == 0 || !loafptr) {
#if DEBUG_DISK
            dump((typecorecrum *)father);
#endif
            gerror("bad packloaf call\n");
        }
        if (father->leftson && toomanysons(father)) {
#if DEBUG_DISK
            fprintf(stderr, "PANIC:  %s(%d), %" XU_PRId " sons\n", enftypestring(father->cenftype),
                    father->height, father->numberofsons);
#endif
            qerror("Too many sons in packloaf\n");
        }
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
    typediskloaf loaf;
    typediskloafptr temploaf;
    INT size;
    UINT dummy;
    INT newloaf;
    typecuc *orglptr;

    loaf = zzzeroloaf;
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
        subtreewriterecurs(taskptr, orglptr);
        size = packloaf(orglptr, &loaf, 1);
        (void)humber3put(size, (humber)&loaf, &dummy);

        {
            typeblockowner owner;

            crumowner((typecorecrum *)orglptr, &owner); /* the document (or granf/spanf) */
            temploaf = partialdiskalloc(size, &owner, &newloaf);
            writeloaf(&loaf, temploaf, newloaf);
            spacekillloaf(infoptr->granstuff.orglstuff.diskorglptr);
            /* Fixed: refcounts are gone (docs/TODO.md item 1).  The new orgl's
               refcount was set to 2 here (a leak that kept old orgls -- and so
               the committed state -- on disk), and the old orgl was released
               through deletefullcrumandgarbageddescendents(), which never
               visited its subtree.  The old loaf is now dead
               (spacekillloaf(): freed once no checkpoint can use it). */
            infoptr->granstuff.orglstuff.diskorglptr = temploaf;
        }
        /* NULL EFFECT HERE */
        rejuvinate((typecorecrum *)orglcbcptr);
        orglfree(orglptr);
    }
    else {
        return; /*zzz*/
    }
}

void subtreewrite(typecuc *father) {
    typetask task;
    inittask(&task);
    subtreewriterecurs(&task, father);
    tfree(&task);
}

/* REVIEW(c17): data loss under memory pressure: with a small crum budget
   (memory.crum_budget = 16 KB) and a document edited by many requests
   (the grim reaper writes its POOM out and reads it back between them),
   after writing everything out and reading it back the POOM's crums for
   the original text have lost their I-addresses: the text in those V
   positions retrieves as nothing and SHOWRELATIONOF2VERSIONS finds no
   shared content, although the V-span set is right.  No loaf is freed
   (refcounts are not involved).  Seen with 64-bit words and addresses
   (the reaping pattern depends on crum sizes); and, since text crums
   shrank to 863 bytes (block owners), in every configuration within one
   request of 30 inserts (engine-disk.txt, large-document-small-pool:
   text is missing) -- probably the same bug.  Cause not found yet.  Found
   by tests/unit (xfail NEW-corediskout.c:small-budget-loss). */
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
