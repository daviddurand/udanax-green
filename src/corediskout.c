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
static void uniqueoutloaf(typecuc *father, int refcount);
static void subtreewriterecurs(typetask *taskptr, typecuc *father);
static void orglwritepart2(typetask *taskptr, typecbc *orglcbcptr);
static void indiskexit(void);
static int varpackloafinto(typecuc *father, typediskloaf *xloafptr, int refcount, int flag);

typegranf granf;
typespanf spanf;

void diskexit(void) {
    indiskexit();
}

/* make sure file is up to date when exitting program */
static void indiskexit(void) {
    /*  FILE *record;*/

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
/* REVIEW(c17): crash-consistency: the daemon calls this whenever no client
   is connected.  It rewrites the granf/spanf roots in place but not the
   header bitmap or the partial-free table (only diskallocexit() at a clean
   exit writes those), so from then until a clean exit the on-disk roots
   reference blocks that the on-disk bitmap lists as free.  After a crash
   the next start trusts that bitmap and reallocates them: writeloaf() of a
   new block clears and overwrites it -> committed data silently destroyed.
   Also, initkluge() re-reads granf/spanf without freeing the old in-core
   trees (a leak per idle period); they stay on the reaper ring, and their
   apexes' leftbroorfather still points at writeenfilades()'s dead stack
   crum, which reap() would pass to orglwrite(). */
void diskflush(void) {

    writeenfilades();
    initkluge((typecuc **)&granf, (typecuc **)&spanf);
}

/* Write entire granfilade and spanfilade to disk and flag as unmodified in core */
void writeenfilades(void) {
    /* Zero-initialized: this stack crum used to have most fields (notably
       age) uninitialized, and orglwritepart2() calls reserve() on it, which
       aborted whenever the garbage age happened to equal RESERVED (seen on
       i386 Linux). */
    typecbc temporgl = {0};

    /* REVIEW(c17): granf/spanf->leftbroorfather are left pointing at this
       stack object after return (dangling if they outlive the call). */
    /* REVIEW(c17): crash-consistency: the two roots are rewritten in place
       one after the other (granf, then spanf, each at a fixed block), with no
       fsync and nothing marking the pair as complete; a crash between the two
       leaves a new granf with an old spanf (and a torn root block if the OS
       crashes mid-write).  The roots and the header are not one atomic
       commit. */
    temporgl.leftbroorfather = NULL;
    temporgl.modified = TRUE;
    temporgl.cinfo.granstuff.orglstuff.orglincore = TRUE;
    temporgl.cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber = GRANFDISKLOCATION;
    temporgl.cinfo.granstuff.orglstuff.diskorglptr.insidediskblocknumber = 0;
    temporgl.cinfo.granstuff.orglstuff.orglptr = (typecuc *)granf;
    ((typecuc *)granf)->leftbroorfather = (typecorecrum *)&temporgl;
    orglwrite(&temporgl);

    temporgl.modified = TRUE;
    temporgl.cinfo.granstuff.orglstuff.orglincore = TRUE;
    temporgl.cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber = SPANFDISKLOCATION;
    temporgl.cinfo.granstuff.orglstuff.diskorglptr.insidediskblocknumber = 0;
    temporgl.cinfo.granstuff.orglstuff.orglptr = (typecuc *)spanf;
    ((typecuc *)spanf)->leftbroorfather = (typecorecrum *)&temporgl;
    orglwrite(&temporgl);
}

#define hputinloaf(hp, lp, tp)                                                                     \
    ((void)humberput((INT)(hp), (humber)(lp), (UINT *)(tp)), (lp) = ((char *)lp) + *(tp))
/*#define hputwisp(wp,lp,tp) ((tp)=tumblerfixedtoptr((lp),&(wp.dsas[0])),((char*)lp)+=(tp),(tp)=tumblerfixedtoptr((lp),&(wp.dsas[1])),((char *)lp)+=(tp))*/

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

/*hdump(n,ptr)
 int n;
 char *ptr;
 {
 #if DEBUG_DISK
 int i;

 for (i = 0; i < n; i++) {
 fprintf(stderr,"%x ", *(ptr+i));
 }
 #endif
 }
 */

/*
 * Bounds for packing (see varpackloaf()): a humber takes at most 5 bytes, a
 * packed tumbler at most its length, exponent and NPLACES digits, and one
 * son at most 2 * MAXLOXIZE tumblers (wid and dsp), two humbers (its son's
 * disk pointer, or infotype and text length), a home-document tumbler and
 * GRANTEXTLENGTH bytes of text.
 */
#define MAXPACKEDHUMBER 5
#define MAXPACKEDTUMBLER ((2 + NPLACES) * MAXPACKEDHUMBER)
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
static int varpackloaf(typecuc *father, typediskloaf *xloafptr, int refcount, int flag) {
    int size = varpackloafinto(father, xloafptr, refcount, flag);

    if (size > MAXUNTERLOAFSPACE) {
#if DEBUG_DISK
        fprintf(stderr, "packloaf: %s loaf of height %d needs more than %d bytes\n",
                enftypestring(father->cenftype), father->height, size);
#endif
        gerror("packloaf: loaf does not fit in a disk block\n");
    }
    return size;
}

static int varpackloafinto(typecuc *father, typediskloaf *xloafptr, int refcount, int flag) {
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
        /*      tempptr = loafptr;*/
        loafptr += 3; /*make room for loaflength*/
        hputinloaf(FALSE, loafptr, &temp);
        hputinloaf(father->height - 1, loafptr, &temp);
        hputinloaf(father->cenftype, loafptr, &temp);
        hputinloaf(father->numberofsons, loafptr, &temp);
        hputinloaf(refcount, loafptr, &temp);
    }
    else {
        /*      tempptr = loafptr;*/
        loafptr += 3; /*make room for loaflength*/
        hputinloaf(TRUE, loafptr, &temp);
        hputinloaf(father->height, loafptr, &temp);
        hputinloaf(father->cenftype, loafptr, &temp);
        hputinloaf(1, loafptr, &temp);
        hputinloaf(refcount, loafptr, &temp);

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

/*
 #define hputinloaf(hp,lp,tp) (humberput((hp),(lp),(tp)),(lp)=((char*)lp)+*(tp))
 */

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
            /*hputinloaf(ptr->cinfo.granstuff.textstuff.textlength,(*loafptrptr),&temp);
             */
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
            /*hputinloaf(ptr->cinfo.granstuff.orglstuff.diskorglptr,(*loafptrptr),&temp);*/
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

static int packloaf(typecuc *father, typediskloaf *loafptr, int refcount, int flag) {
    return (varpackloaf(father, loafptr, refcount, flag));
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
    typediskloafptr olddiskptr;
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
        olddiskptr = infoptr->granstuff.orglstuff.diskorglptr;
        subtreewriterecurs(taskptr, orglptr);
        /*  writefullcrum (orgl);  */
        size = packloaf(orglptr, &loaf, 1, 1);
        (void)humber3put(size, (humber)&loaf, &dummy);

        if (orglptr->cenftype == POOM) {
            temploaf = partialdiskalloc(size, &newloaf);
            writeloaf(&loaf, temploaf, newloaf);
            /* REVIEW(c17): possible bug: packloaf() above already stored refcount 1,
               so this makes the new POOM orgl's refcount 2; the single
               deletefullcrumandgarbageddescendents() on replacement only drops it to
               1, so old orgl loaves are never freed (disk space leak).  Fix only
               together with copy-on-write checkpoints (docs/TODO.md item 1):
               this leak is what keeps the committed state intact today -- once
               old orgls reach refcount 0, changerefcount() tombstones or frees
               them in place while the granf on disk still points at them, and a
               crash before the next writeenfilades() loses those documents. */
            changerefcount(temploaf, 1);
            infoptr->granstuff.orglstuff.diskorglptr = temploaf;
            deletefullcrumandgarbageddescendents(olddiskptr, TRUE, (typediskloaf *)NULL,
                                                 olddiskptr /*olddiskptr is just a place holder*/);
            /*writeloaf(&loaf,infoptr->granstuff.orglstuff.diskorglptr,TRUE);*/
        }
        else {
            if (diskheader.hasenftops) {
                deletefullcrumandgarbageddescendents(olddiskptr, FALSE, &loaf,
                                                     infoptr->granstuff.orglstuff.diskorglptr);
                /*writeloaf(&loaf,infoptr->granstuff.orglstuff.diskorglptr,TRUE);*/
            }
            else {
                writeloaf(&loaf, infoptr->granstuff.orglstuff.diskorglptr, TRUE);
            }
        }
        /* NULL EFFECT HERE */
        /*ptr->modified = FALSE;*/
        rejuvinate((typecorecrum *)orglcbcptr);
        orglfree(orglptr);
    }
    else {
        return; /*zzz*/
    }
}

void deletefullcrumandgarbageddescendents(typediskloafptr diskptr, bool deletefullcrumflag,
                                          typediskloaf *loafp, typediskloafptr newdiskptr) {
    typecbc *tempcbc;
    typecbc crum;
    /* Storage that inorglinternal() uses as the orgl's apex crum: zeroed (its
       unset fields, notably age, used to be stack garbage) and aligned for
       the crum's pointers. */
    _Alignas(max_align_t) typeuberrawdiskloaf crum2 = {0};

    if (diskptr.diskblocknumber == DISKPTRNULL) {
        return;
    }
    /*kluge up a bottum crum, use it to read in granf, similarly for spanf*/
    /*tempcbc = (typecbc *)createcrum(0,GRAN);*/
    tempcbc = &crum;
    initcrum(0, GRAN, (typecorecrum *)&crum);

    tempcbc->cinfo.infotype = GRANORGL;
    tempcbc->cinfo.granstuff.orglstuff.diskorglptr = diskptr;
    if (deletefullcrumflag) {
        inorglinternal(tempcbc, &crum2);
        /*reserve(tempcbc);*/
    }
    else {
        inorglinternal(tempcbc, &crum2);
        /*reserve(tempcbc);*/
        diskset(newdiskptr.diskblocknumber);
        writeloaf(loafp, newdiskptr, FALSE);
    }
    tempcbc->cinfo.granstuff.orglstuff.orglptr->leftbroorfather = NULL;
    /* REVIEW(c17): possible bug: this passes the height-0 placeholder
       tempcbc, not the orgl apex just read into crum2, so the orgl's subtree
       is never visited and its descendants' refcounts are never decremented
       (disk leak).  Worse, if changerefcount() drops diskptr to 0,
       deletewithgarbageddescendents() sees tempcbc as an in-core GRANORGL and
       recurses into this function with the SAME diskptr, which was just
       freed: it re-reads stale data from the hash cache and calls diskfree()
       again -> gerror("Unallocated block in diskfree"). */
    deletewithgarbageddescendents(diskptr, (typecuc *)tempcbc, deletefullcrumflag);
    /*kluge SKIMP reserve and rejuvinate added 11-23-86*/
}

void deletewithgarbageddescendents(typediskloafptr diskptr, typecuc *father,
                                   bool deletefullcrumflag) {
    typecbc *ptr = NULL;
    /* Fixed: was passed on uninitialized; it is ignored by the callee when
       deletefullcrumflag is TRUE, as it is here. */
    typediskloafptr ignoreddiskptr = {DISKPTRNULL, 0};

    if (father->height > 0) {
        ptr = (typecbc *)findleftson(father);
    }
    /* if !flag changerefcount and then possibly recurse*/
    if (!deletefullcrumflag || !changerefcount(diskptr, -1)) {
        if (father->height > 0) {
            for (; ptr; ptr = (typecbc *)findrightbro((typecorecrum *)ptr)) {
                if (ptr->height > 0)
                    deletewithgarbageddescendents(((typecuc *)ptr)->sonorigin, (typecuc *)ptr,
                                                  TRUE);
            }
        }
        else if (father->cenftype == GRAN && ((typecbc *)father)->cinfo.infotype == GRANORGL &&
                 ((typecbc *)father)->cinfo.granstuff.orglstuff.orglincore &&
                 ((typecbc *)father)->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber !=
                     GRANFDISKLOCATION &&
                 ((typecbc *)father)->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber !=
                     SPANFDISKLOCATION) {
            deletefullcrumandgarbageddescendents(
                ((typecbc *)father)->cinfo.granstuff.orglstuff.diskorglptr, TRUE,
                /*ECH 8-28-88ignoreddiskptr,*/ (typediskloaf *)NULL, ignoreddiskptr);
        }
    }
    /*subtreefree(ptr);*/ /*12/04/86*/
}

void subtreewrite(typecuc *father) {
    typetask task;
    inittask(&task);
    subtreewriterecurs(&task, father);
    /*decrementandfreedisk (top);*/
    tfree(&task);
}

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
    /*  if (//father->sonorigin.diskblocknumber == DISKPTRNULL&&//!father->leftson) {
     fprintf(stderr," case b insubtreewriterecurs sonorigin == -1\n");
     dumpsubtree(father);
     gerror("in subtreewriterecurs");
     }
     */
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

        for (ptr = (typecbc *)father->leftson; ptr; ptr = (typecbc *)ptr->rightbro) {
            if (ptr->height > 0 && ((typecuc *)ptr)->sonorigin.diskblocknumber != DISKPTRNULL) {
                changerefcount(((typecuc *)ptr)->sonorigin, 1);
            }
        }
#if CHECK_DISK
        checkmodifiednotthere(father, "C");
#endif
        uniqueoutloaf(father, 0);
    }
    /*rejuvinate(father);*/
    loaffree(father);
}

void checkmodifiednotthere(typecuc *father, char *string) {
    return;
#ifdef UnDeFineD
    if (father->modified && (!father->leftson) /*&&father->sonor.diskblocknumber== DISKPTRNULL*/) {
        dump(father);
        fprintf(stderr, "in %s subtreewrite", string);
        gerror("in   subtreewriterecurs bad crum\n");
    }
#endif
}
static typeuberdiskloaf zzzerouberloaf;

static void uniqueoutloaf(typecuc *father, int refcount) {
    typeuberdiskloaf loaf;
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
                     /*father->numberofsons = findnumberofdamnsons(father);*/
    }
    size = packloaf(father, (typediskloaf *)&loaf, refcount, 0);
    father->sonorigin = partialdiskalloc(size, &newloaf);
    /*dumphexstuff(&loaf);*/
    (void)humber3put(size, (humber)&loaf, &temp);
    /*dumphexstuff(&loaf);*/
    /*  loaf.numberofunterloafs = 1;*/
    if (FALSE && newloaf) {
        addallocatedloaftopartialallocedtables(father->sonorigin, size);
    }
    /*dumphexstuff(&loaf);*/
    /*fprintf(stderr,"height in uniqueoutloaf = %d\n",father->height);*/
    writeloaf((typediskloaf *)&loaf, father->sonorigin, newloaf);
    father->modified = FALSE;
    /*fprintf(stderr,"leaving uniqueoutloaf\n");*/
}
