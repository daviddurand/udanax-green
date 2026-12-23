/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* multiloaf routines */
#include "crum.h"
#include "coredisk.h"
/* #include <sys/types.h>
 #include <netinet/in.h> */

typedef struct freediskconscell {
    struct freediskconscell *next;
    freediskentry *stuff;
} freediskconscell;

#define SIZEOFFREEDISKBUCKET 50
#define NUMBEROFFREEDISKBUCKETS (NUMBYTESINLOAF / SIZEOFFREEDISKBUCKET + 1)
static freediskconscell *fdorderedtable[NUMBEROFFREEDISKBUCKETS];
#define FDHASHTABLESIZE 10000
/* a random prime */
#define FDHASHMULT 723754349

static freediskconscell *fdhashtable[FDHASHTABLESIZE];

/* The free space recorded in a table entry, as stored (an unsigned short;
   diskntohs() sign-extends). */
static INT freespaceof(const freediskentry *e) {
    return (INT)(unsigned short)diskntohs(e->freespaceinloaf);
}

void dumpincoretables(void) {
#ifndef DISTRIBUTION
    dumpfdorderedtable();
    dumpfdhashtable();
#endif
}

void dumpfdhashtable(void) {
#ifndef DISTRIBUTION
    INT i;
    freediskconscell *ptr;
    fprintf(stderr, "dumping fdhashtable\n");
    for (i = 0; i < FDHASHTABLESIZE; i++) {
        if (fdhashtable[i]) {
            fprintf(stderr, "hashtable[%" XU_PRId "]\n ", i);
            for (ptr = fdhashtable[i]; ptr; ptr = ptr->next) {
                dumpfreediskentry(ptr->stuff);
            }
        }
    }
    fprintf(stderr, "exiting dumping fdhashtable\n");
#endif
}

void dumpfdorderedtable(void) {
#ifndef DISTRIBUTION
    INT i;
    freediskconscell *ptr;
    fprintf(stderr, "dumping fdorderedtable\n");
    for (i = 0; i < NUMBEROFFREEDISKBUCKETS; i++) {
        if (fdorderedtable[i]) {
            fprintf(stderr, "fdorderedtable[%" XU_PRId "] s = %" XU_PRId "\n", i,
                    (i + 1) * SIZEOFFREEDISKBUCKET);
            for (ptr = fdorderedtable[i]; ptr; ptr = ptr->next) {
                dumpfreediskentry(ptr->stuff);
            }
        }
    }
    fprintf(stderr, "exiting dumping fdorderedtable\n");
#endif
}

void dumpfreediskentry(freediskentry *ptr) {
#ifndef DISTRIBUTION
    fprintf(stderr, "partialdiskblocknumber = %" XU_PRId " freespaceinloaf = %d\n",
            (INT)diskntohl(ptr->partialdiskblocknumber), diskntohs(ptr->freespaceinloaf));
#endif
}

void initincorealloctables(void) /* since these tables are extern i.e. initialized, this
 routine is just a start at restartability */
{
    INT i;
    for (i = 0; i < NUMBEROFFREEDISKBUCKETS; i++) {
        fdorderedtable[i] = NULL;
    }

    for (i = 0; i < FDHASHTABLESIZE; i++) {
        fdhashtable[i] = NULL;
    }
}

void savepartialdiskalloctabletodisk(void) {
    freediskarray loaf;
    INT blocknumber, i;
    INT bucket;
    freediskconscell *ptr;
    typediskloafptr dl;

    bucket = 0;
    ptr = fdorderedtable[bucket];
    blocknumber = PARTIALFREEDISKLOCATION;
    for (i = 0;; i++, ptr = ptr->next) {
        for (; ptr == 0;) {
            bucket++;
            if (bucket >= NUMBEROFFREEDISKBUCKETS) {
                /*goto endofbuckets;*/
                loaf.numberofentrysinthisblock = diskhtonl((int32_t)i);
                loaf.nextdiskblocknumber = 0;
                actuallywriteloaf((typeuberrawdiskloaf *)&loaf, blocknumber);
                return;
            }
            ptr = fdorderedtable[bucket];
        }
        loaf.freeentryarray[i] = *(ptr->stuff);
        if (i >= (INT)NFREEENTRYS - 1) {
            dl = diskalloc();
            loaf.nextdiskblocknumber = diskhtonl((int32_t)dl.diskblocknumber);
            loaf.numberofentrysinthisblock = diskhtonl(NFREEENTRYS);
            actuallywriteloaf((typeuberrawdiskloaf *)&loaf, blocknumber);
            /* Fixed: this was "i = 0", but the loop's "i++" runs after it, so
               the next block started filling at index 1 and its slot 0 still
               held the previous block's entry 0: a duplicate free-space entry
               (one block offered twice, overflowing it -> abort).  Only hit
               with NFREEENTRYS or more partially free blocks. */
            i = -1;
            blocknumber = dl.diskblocknumber;
        }
    }
}

void readpartialdiskalloctablefromdisk(void) {
    freediskarray loaf;
    INT blocknumber, i;
    INT first;
    /*return;*/
    first = TRUE;
    for (blocknumber = PARTIALFREEDISKLOCATION; blocknumber;
         blocknumber = diskntohl(loaf.nextdiskblocknumber)) {
        /*fprintf(stderr,"readpartialdiskalloctablefromdisk reading block# %d\n",blocknumber);*/
        actuallyreadrawloaffromhash((typeuberrawdiskloaf *)&loaf, blocknumber);
        if (!first) {
            diskfree(blocknumber);
        }
        first = FALSE;
        if (diskntohl(loaf.numberofentrysinthisblock) > (INT)NFREEENTRYS)
#ifndef DISTRIBUTION
            gerror("numberofentrysinthisblock too big!\n");
#else
            gerror("FOO");
#endif
        for (i = 0; i < diskntohl(loaf.numberofentrysinthisblock); i++) {
            addtofreediskstructures(&(loaf.freeentryarray[i]));
        }
    }
}

void addtofreediskstructures(freediskentry *diskentry) {
    freediskconscell *newcons;
    freediskentry *newde;
    INT i;

    /*fprintf(stderr,"entering addtofreediskstructures\n");*/
    /*dumpincoretables();*/
    /* Fixed: the malloc() results were not checked. */
    newde = (freediskentry *)malloc(sizeof(freediskentry));
    newcons = (freediskconscell *)malloc(sizeof(freediskconscell));
    if (newde == NULL || newcons == NULL)
        gerror("addtofreediskstructures: out of memory\n");
    newcons->stuff = newde;
    *newde = *diskentry;
    /* Fixed: there was no range check on i.  diskntohs() sign-extends, so a
       free space that had underflowed (a loaf over 1018 bytes, see
       partialdiskalloc()) gave a negative i, and a value over 1049 gave i >=
       NUMBEROFFREEDISKBUCKETS: fdorderedtable[] was written out of bounds.
       The free space is now read unsigned, and an entry that cannot be right
       (more than a block can hold, e.g. a corrupt table on disk) is dropped:
       its block is just not offered for partial allocation. */
    if (freespaceof(diskentry) > MAXUNTERLOAFSPACE) {
        fprintf(stderr, "dropping bad free-space entry: block %" XU_PRId ", %" XU_PRId " bytes\n",
                (INT)diskntohl(diskentry->partialdiskblocknumber), freespaceof(diskentry));
        free(newde);
        free(newcons);
        return;
    }
    i = freespaceof(diskentry) / SIZEOFFREEDISKBUCKET;
    /*fprintf(stderr,"orderedtable i = %d\n",i);*/
    newcons->next = fdorderedtable[i];
    fdorderedtable[i] = newcons;

    newcons = (freediskconscell *)malloc(sizeof(freediskconscell));
    if (newcons == NULL)
        gerror("addtofreediskstructures: out of memory\n");
    newcons->stuff = newde;
    i = fdhash(diskntohl(diskentry->partialdiskblocknumber));
    /*fprintf(stderr,"hashtable i = %d\n",i);*/
    newcons->next = fdhashtable[i];
    fdhashtable[i] = newcons;

    /*dumpincoretables();*/
    /*fprintf(stderr,"exiting addtofreediskstructures\n");*/
}

void addallocatedloaftopartialallocedtables(typediskloafptr dp, INT size) {
    freediskentry stuff;
    /*fprintf(stderr,"addallocatedloaftopartialallocedtables entering\n");*/
    stuff.partialdiskblocknumber = diskhtonl((int32_t)dp.diskblocknumber);
    stuff.freespaceinloaf = diskhtons(sizeof(typeuberrawdiskloaf) - size - SIZEOFUBERDISKHEADER);
    addtofreediskstructures(&stuff);
    /*fprintf(stderr,"addallocatedloaftopartialallocedtables exiting\n");*/
}

void changefreediskstructures(freediskentry *diskentry, INT newsize) {
    INT temp;
    freediskconscell *ptr, *newptr, *oldptr;
    /* first change hash table*/
    /*fprintf(stderr,"entering changefreediskstructures-----------------\n");*/
    /*dumpfdhashtable();*/
    temp = fdhash(diskntohl(diskentry->partialdiskblocknumber));
    /* Fixed: newptr was uninitialized when no entry matched, and the
       not-found test (oldptr == newptr) could never fire. */
    oldptr = 0;
    newptr = NULL;
    for (ptr = fdhashtable[temp]; ptr; ptr = ptr->next) {
        if (ptr->stuff->partialdiskblocknumber == diskentry->partialdiskblocknumber) {
            newptr = ptr;
            break;
        }
        oldptr = ptr;
    }
    if (newptr == NULL) {
#ifndef DISTRIBUTION
        gerror("in hashfromdiskblock not found\n");
#else
        gerror("FOO");
#endif
    }
    if (oldptr == 0) {
        /* REVIEW(c17): the hash-table cell unlinked here is never freed (only the
           ordered-table cell is freed below): one cell leaks per partial
           allocation in a long-running backend.  Also, if the entry is missing
           from the ordered table, newptr still points at this hash cell and the
           ordered list is spliced with a hash-chain pointer. */
        fdhashtable[temp] = newptr->next;
    }
    else {
        oldptr->next = newptr->next;
    }
    /* next change ordered table */
    /*dumpfdhashtable();*/
    /*fprintf(stderr," I changefreediskstructures---------------\n");*/
    /*dumpfdorderedtable();*/
    temp = freespaceof(diskentry) / SIZEOFFREEDISKBUCKET;
    oldptr = 0;
    for (ptr = fdorderedtable[temp]; ptr; ptr = ptr->next) {
        if (ptr->stuff->partialdiskblocknumber == diskentry->partialdiskblocknumber) {
            newptr = ptr;
            break;
        }
        oldptr = ptr;
    }
    if (oldptr == 0) {
        fdorderedtable[temp] = newptr->next;
    }
    else {
        oldptr->next = newptr->next;
    }
    /* last change size in entry */
    newptr->stuff->freespaceinloaf = diskhtons(newsize);
    addtofreediskstructures(newptr->stuff); /* just call standard routine*/
    /*then delete stuff left lying around  do this more efficiently later */
    free((char *)newptr->stuff);
    free((char *)newptr);
    /*dumpfdorderedtable();*/
    /*fprintf(stderr," X changefreediskstructures++++++++++++++++++++\n");*/
}

/* The free-table entry for a block, or NULL if the block has none. */
static freediskentry *findfreediskentry(INT diskblocknumber) {
    freediskconscell *ptr;

    for (ptr = fdhashtable[fdhash(diskblocknumber)]; ptr; ptr = ptr->next) {
        if (diskntohl(ptr->stuff->partialdiskblocknumber) == diskblocknumber) {
            return (ptr->stuff);
        }
    }
    return NULL;
}

/* A block has been freed: forget its free-space entry, if any, so that
   partialdiskalloc() no longer offers it. */
void removefromfreediskstructures(INT diskblocknumber) {
    freediskentry *e = findfreediskentry(diskblocknumber);

    if (e)
        deletefromfreediskstructures(e);
}

/* The free space in a block changed by delta bytes (outside
   partialdiskalloc()): update its entry, if it has one. */
void adjustfreespaceinblock(INT diskblocknumber, INT delta) {
    freediskentry *e = findfreediskentry(diskblocknumber);
    INT newsize;

    if (!e || delta == 0)
        return;
    newsize = freespaceof(e) + delta;
    if (newsize < 0)
        newsize = 0;
    if (newsize > MAXUNTERLOAFSPACE)
        newsize = MAXUNTERLOAFSPACE;
    changefreediskstructures(e, newsize);
}

static freediskconscell *hashfromdiskblock(INT diskblocknumber) {
    INT temp;
    freediskconscell *ptr;
    temp = fdhash(diskblocknumber);
    for (ptr = fdhashtable[temp]; ptr; ptr = ptr->next) {
        if (diskntohl(ptr->stuff->partialdiskblocknumber) == diskblocknumber) {
            return (ptr);
        }
    }
#ifndef DISTRIBUTION
    gerror("in hashfromdiskblock not found\n");
#else
    gerror("");
#endif
    return NULL; /* keep lint quiet */
}

INT fdhash(INT diskblocknumber) {
    /* Fixed: unsigned arithmetic instead of signed-overflow wraparound, as in
       hash(); in-memory only. */
    return ((INT)(((UINT)diskblocknumber * (UINT)FDHASHMULT) % FDHASHTABLESIZE));
}
#define BESTFIT
#ifdef BESTFIT
freediskentry *findfreeenoughloafinbucket(INT size) {
    INT i;
    freediskconscell *ptr;

    for (i = size / SIZEOFFREEDISKBUCKET + 1; i < NUMBEROFFREEDISKBUCKETS; i++) {
        /* Fixed: the increment was "ptr->next" (no assignment), so this looped
           forever if the first entry in a bucket was too small. */
        for (ptr = fdorderedtable[i]; ptr; ptr = ptr->next) {
            if (freespaceof(ptr->stuff) >= size) {
                return (ptr->stuff);
            }
        }
    }
    return NULL;
}
#else /*worst fit*/
freediskentry *findfreeenoughloafinbucket(INT size) {
    INT i;
    freediskconscell *ptr;
    for (i = NUMBEROFFREEDISKBUCKETS - 1; i >= size / SIZEOFFREEDISKBUCKET; i--) {
        for (ptr = fdorderedtable[i]; ptr; ptr = ptr->next) {
            if (diskntohs(ptr->stuff->freespaceinloaf) >= size) {
                return (ptr->stuff);
            }
        }
    }
    return NULL;
}
#endif
typediskloafptr partialdiskalloc(INT size, INT *newloafp) {
    freediskentry diskentry, *freeentry;
    typediskloafptr dlp;
    typeuberdiskloaf loaf;

#ifndef DISTRIBUTION
    if (size != 1010 && size > 990) {
        fprintf(stderr, "partialdiskalloc size = %" XU_PRId "\n", size);
    }
#endif
    /* Fixed: size was not checked against the space in a block
       (MAXUNTERLOAFSPACE, 1018 bytes); a larger loaf made the new block's free
       space negative, which wrapped in the unsigned short and indexed
       fdorderedtable[] out of bounds, and writeloaf() then truncated the loaf
       to fit.  Such a loaf cannot be stored: refuse it. */
    if (size <= 0 || size > MAXUNTERLOAFSPACE) {
#ifndef DISTRIBUTION
        fprintf(stderr, "partialdiskalloc: loaf of %" XU_PRId " bytes\n", size);
#endif
        gerror("partialdiskalloc: loaf does not fit in a block\n");
    }
    freeentry = findfreeenoughloafinbucket(size);
    /*fprintf(stderr,"partialdiskalloc freeentry = %x\n",freeentry);*/
    if (!freeentry) {
        dlp = diskalloc();
        dlp.insidediskblocknumber = 0 /*1*/;
        diskentry.partialdiskblocknumber = diskhtonl((int32_t)dlp.diskblocknumber);
        diskentry.freespaceinloaf = diskhtons(NUMBYTESINLOAF - size - SIZEOFUBERDISKHEADER);
        addtofreediskstructures(&diskentry);
        /*fprintf(stderr,"partialdiskblock returning TRUE with diskblocknumber = %d\n",dlp.diskblocknumber);*/
        *newloafp = TRUE;
        return (dlp);
    }
    else {
        if (size >= freespaceof(freeentry)) {
            dumpincoretables();
#ifndef DISTRIBUTION
            fprintf(stderr, "size = %" XU_PRId " number = %" XU_PRId "\n ", size,
                    (INT)diskntohl(freeentry->partialdiskblocknumber));
            gerror("partialdiskalloc  found loaf too small\n");
#else
            gerror("");
#endif
        }
        dlp.diskblocknumber = diskntohl(freeentry->partialdiskblocknumber);
        actuallyreadrawloaffromhash((typeuberrawdiskloaf *)&loaf,
                                    (INT)diskntohl(freeentry->partialdiskblocknumber));
        dlp.insidediskblocknumber =
            findandallocateinsidediskblocknumber(dlp.diskblocknumber, size, &loaf);
        if (dlp.insidediskblocknumber > 100) {
#ifndef DISTRIBUTION
            gerror("partialdiskalloc insidediskblocknumber >100\n");
#else
            gerror("");
#endif
        }
        changefreediskstructures(freeentry, freespaceof(freeentry) - size);
        *newloafp = FALSE;
        /*fprintf(stderr,"leaving partialdiskalloc o\n");*/
        return (dlp);
    }
}

void deletefromfreediskstructures(freediskentry *diskentry) {
    INT temp;
    freediskconscell *ptr, *newptr, *oldptr;
    /* first change hash table*/
    temp = fdhash(diskntohl(diskentry->partialdiskblocknumber));
    /* Fixed: newptr was uninitialized when no entry matched, and the
       not-found test (oldptr == newptr) could never fire. */
    oldptr = 0;
    newptr = NULL;
    for (ptr = fdhashtable[temp]; ptr; ptr = ptr->next) {
        if (ptr->stuff->partialdiskblocknumber == diskentry->partialdiskblocknumber) {
            newptr = ptr;
            break;
        }
        oldptr = ptr;
    }
    if (newptr == NULL) {
#ifndef DISTRIBUTION
        gerror("in hashfromdiskblock not found\n");
#else
        gerror("");
#endif
    }
    if (oldptr == 0) {
        fdhashtable[temp] = newptr->next;
    }
    else {
        oldptr->next = newptr->next;
    }
    /* next change ordered table */
    temp = freespaceof(diskentry) / SIZEOFFREEDISKBUCKET;
    oldptr = 0;
    for (ptr = fdorderedtable[temp]; ptr; ptr = ptr->next) {
        if (ptr->stuff->partialdiskblocknumber == diskentry->partialdiskblocknumber) {
            newptr = ptr;
            break;
        }
        oldptr = ptr;
    }
    if (oldptr == 0) {
        fdorderedtable[temp] = newptr->next;
    }
    else {
        oldptr->next = newptr->next;
    }
    /*then delete stuff left lying around  do this more efficiently later */
    free((char *)newptr->stuff);
    free((char *)newptr);
}

#ifdef UnDEfiNed
int newpartialdiskfree(typediskloafptr diskloaf) {
    typeuberdiskloaf loaf;
    freediskconscell *ptr;
    INT number;
    INT temp;

    actuallyreadrawloaffromhash((typeuberrawdiskloaf *)&loaf, diskloaf.diskblocknumber);
    number = numberofliveunterloafs(&loaf);
    if (number == 1) {
        ptr = hashfromdiskblock(diskloaf.diskblocknumber);
        diskfree(diskloaf.diskblocknumber); /* was just diskloaf ECH */
        deletefromfreediskstructures(ptr->stuff);
    }
    else {
        ptr = hashfromdiskblock(diskloaf.diskblocknumber);
        temp = deallocateinloaf(&loaf, diskloaf.insidediskblocknumber);
        changefreediskstructures(ptr->stuff /*ECH 8-26-88 BAD BUG (no->stuff)*/,
                                 (INT)diskntohs(ptr->stuff->freespaceinloaf) + temp);
        actuallywriteloaf(/*3377,*/ (typeuberrawdiskloaf *)&loaf, diskloaf.diskblocknumber);
    }
}
#endif
INT deallocateinloaf(typeuberdiskloaf *loafp, INT insidediskblocknumber) {
    char *lp;
    UINT number, n;
    INT i;
    UINT temp;

    lp = findinsideloaf(loafp, insidediskblocknumber);
    if (lp && (temp = unterloafsize(lp, (char *)loafp + sizeof(typeuberrawdiskloaf))) > 1) {
        /* Fixed: the length was sizeof - (lp - loafp) - 1, but copying from
           lp + temp leaves only sizeof - (lp - loafp) - temp bytes in the
           block, so this read temp - 1 bytes past the end of the 1024-byte
           block and shifted that garbage into it.  (Only reachable from the
           #ifdef'd-out newpartialdiskfree().)  A dead loaf (1-byte
           tombstone) or a bad index is now an error. */
        movmem(lp + temp, lp + 1,
               sizeof(typeuberrawdiskloaf) - (size_t)(lp - (char *)loafp) - temp);
        *lp = 1;
        return (temp - 1);
    }
#ifndef DISTRIBUTION
    gerror("in deallocateinloaf couldnt deallocate\n");
#else
    gerror("");
#endif
    return 0;
}

int findandallocateinsidediskblocknumber(INT diskblocknumber, INT size, typeuberdiskloaf *loafp) {
    char *lp;
    INT number, n;
    INT i;
    INT temp;
    short loaftemp;

    /*fprintf(stderr,"entering findandallocateinsidediskblocknumber\n");*/
    /* Fixed: the loaves were skipped with "lp += intof(lp)", which is not
       bounded by the block (and is 0 for a zero byte); a corrupt count or
       length walked off the buffer. */
    number = (INT)(unsigned short)diskntohs(loafp->numberofunterloafs);
    i = number;
    if (!(lp = findendofunterloafs(loafp)))
        gerror("findandallocateinsidediskblocknumber: corrupt block\n");
    /*fprintf(stderr,"2temp = %d lp = %x loafp = %x i = %d n = %d size = %d \n",temp,lp,loafp,i,n,size);
     fprintf(stderr,"lp - loafp = %d ",lp-(char*)loafp);
     */
    loaftemp = diskntohs(loafp->numberofunterloafs) + 1;
    loafp->numberofunterloafs = diskhtons(loaftemp);
    temp = (INT)sizeof(typeuberrawdiskloaf) - (INT)(lp - (char *)loafp) - size;
    /* Fixed: this test was only compiled without DISTRIBUTION; with it, a
       negative temp went on to the movmem() below as a huge size. */
    if (temp < 0) {
#ifndef DISTRIBUTION
        dumphexstuff(lp);
        dumphexstuff((char *)loafp);
        /* Fixed: printed the uninitialized 'n' (and never printed size). */
        fprintf(stderr,
                "2temp = %" XU_PRId " lp = %p loafp = %p i = %" XU_PRId "  size = %" XU_PRId " \n",
                temp, lp, loafp, i, size);
        fprintf(stderr, "lp - loafp = %td ", lp - (char *)loafp);
        fprintf(stderr,
                "expression = %" XU_PRId " diskblocknumber = %" XU_PRId " number = %" XU_PRId "\n",
                temp, diskblocknumber, number);
        dumpincoretables();
#endif
        gerror("expression negative in findandallocateinsidediskblocknumber");
        return (i);
    }
    movmem(lp, lp + size, sizeof(typeuberrawdiskloaf) - (lp - (char *)loafp) - size);
    /*fprintf(stderr," B findandallocateinsidediskblocknumber\n");*/
    /*dumphexstuff(loafp);*/
    return ((int)i);
}
#ifdef UNdEfInED
INT findandallocateinsidediskblocknumber(INT diskblocknumber, INT size, typeuberdiskloaf *loafp) {
    char *lp;
    UINT number, n = 999999;
    INT insideblocknumber;
    UINT temp;
    short loaftemp;

    fprintf(stderr,
            "findandallocateinsidediskblocknumber(diskblocknumber = %d, size = %d, loafp = %x)\n",
            diskblocknumber, size, loafp);

    lp = /*(char*) &loafp->fakepartialuberloaf;*/ (char *)loafp + 6;
    number = diskntohs(loafp->numberofunterloafs);
    fprintf(stderr, "number = %d\n", number);
    for (insideblocknumber = 0; insideblocknumber < number; insideblocknumber++) {
        fprintf(stderr, "insideblocknumber = %d ", insideblocknumber);
        /*  n = lengthof((humber)//loafp//lp);*/
        temp = intof((humber)lp);
        lp += temp + n;
    }
    fprintf(stderr, "2temp = %d lp = %x insideblocknumber = %d n = %d ", temp, lp,
            insideblocknumber, n);
    fprintf(stderr, "(lp - loafp) = %d ", lp - (char *)loafp);
    loaftemp = diskntohs(loafp->numberofunterloafs) + 1;
    loafp->numberofunterloafs = diskhtons(loaftemp);
    temp = (INT)sizeof(typeuberrawdiskloaf) - (INT)(lp - (char *)loafp) - size;
    fprintf(stderr, "3temp = %d\n", temp);
#ifndef DISTRIBUTION
    if (temp < 0) {
        dumphexstuff(lp);
        dumphexstuff(loafp);
        fprintf(stderr, "3temp = %d lp = %x ", temp, lp);
        fprintf(stderr, "(lp - loafp) = %d ", lp - (char *)loafp);
        fprintf(stderr, "expression = %d diskblocknumber = %d number = %d\n", temp, diskblocknumber,
                number);
        dumpincoretables();
        gerror("expression negative in findandallocateinsidediskblocknumber");
        return (insideblocknumber);
    }
#endif
    fprintf(
        stderr,
        "movmem lp = %x, lp+size = %x, sizeof(typeuberrawdiskloaf)-(lp -(char *)loafp)-size = %d\n",
        lp, lp + size, sizeof(typeuberrawdiskloaf) - (lp - (char *)loafp) - size);
    movmem(lp, lp + size, sizeof(typeuberrawdiskloaf) - (lp - (char *)loafp) - size);
    fprintf(stderr, "findandallocateinsidediskblocknumber = %d\n", insideblocknumber);
    /*dumphexstuff(loafp);*/
    return insideblocknumber;
}
#endif
/*
 * The number of bytes the unterloaf at lp occupies: a live loaf starts with
 * its size (a 3-byte humber), a dead one is the 1-byte tombstone humber 1
 * (lengthof == intof).  Returns 0 if the loaf would extend past end (a
 * corrupt block).
 */
UINT unterloafsize(char *lp, char *end) {
    UINT n, temp;

    if (lp >= end)
        return 0;
    n = lengthof((humber)lp);
    if (n > (UINT)(end - lp))
        return 0;
    temp = intof((humber)lp);
    if (temp < n)
        temp = n;
    return temp > (UINT)(end - lp) ? 0 : temp;
}

/* Fixed: the walkers below did not bound lp by the end of the block, so a
   corrupt count or length read past the buffer.  A corrupt block now counts
   no further loaves (findinsideloaf()/findendofunterloafs() give NULL). */
INT numberofliveunterloafs(typeuberdiskloaf *loafp) {
    char *lp, *end = (char *)loafp + sizeof(typeuberrawdiskloaf);
    UINT number, n;
    INT i;
    INT ret;
    UINT temp;

    ret = 0;
    lp = /*(char *)&loafp->fakepartialuberloaf;*/ (char *)loafp + SIZEOFUBERDISKHEADER;
    number = (unsigned short)diskntohs(loafp->numberofunterloafs);
    for (i = 0; i < (INT)number; i++) {
        if (!(temp = unterloafsize(lp, end)))
            break;
        n = lengthof((humber) /*loafp*/ lp); /* ECH 8-29-88 */
        if (n != intof((humber)lp)) {
            ret++;
        }
        lp += temp;
    }
    return (ret);
}

/* The byte after the last unterloaf of the block (where the next one is
   appended), or NULL if the block is corrupt. */
char *findendofunterloafs(typeuberdiskloaf *loafp) {
    char *lp, *end = (char *)loafp + sizeof(typeuberrawdiskloaf);
    UINT number, temp;
    INT i;

    lp = (char *)loafp + SIZEOFUBERDISKHEADER;
    number = (unsigned short)diskntohs(loafp->numberofunterloafs);
    for (i = 0; i < (INT)number; i++) {
        if (!(temp = unterloafsize(lp, end)))
            return NULL;
        lp += temp;
    }
    return lp;
}

char *findinsideloaf(typeuberdiskloaf *loafp, INT ninsideloaf) {
    char *lp, *end = (char *)loafp + sizeof(typeuberrawdiskloaf);
    UINT number;
    INT i;
    UINT temp;

    /*fprintf(stderr,"findinsideloaf ninsideloaf = %x \n",ninsideloaf);*/
    /*fprintf(stderr,"findinsideloaf loafp = %x \n",loafp);*/
    /*fprintf(stderr,"findinsideloaf lp = %x \n",lp);*/
    lp = /*(char *)&loafp->fakepartialuberloaf;*/ (char *)loafp + SIZEOFUBERDISKHEADER;

    number = (unsigned short)diskntohs(loafp->numberofunterloafs);
    /*fprintf(stderr,"findinsideloaf number = %x \n",number);*/
    for (i = 0; i < (INT)number; i++) {
        /* Fixed: was lengthof((humber)loafp) (the block's version byte), the
           bug fixed in numberofliveunterloafs() by "ECH 8-29-88". */
        if (!(temp = unterloafsize(lp, end)))
            return NULL; /* corrupt block */
        if (i == ninsideloaf) {
            /*fprintf(stderr,"findinsideloaf returning lp = %x \n",lp);*/
            return (lp);
        }
        lp += temp;
    }
    /* Fixed: when ninsideloaf >= number this returned a pointer into the free
       space after the last loaf rather than NULL, so the callers' NULL checks
       never fired and garbage was decoded as a loaf.  Callers that want the
       place after the last loaf use findendofunterloafs(). */
    return NULL;
}
