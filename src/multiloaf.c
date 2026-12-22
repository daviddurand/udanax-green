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
            diskntohl(ptr->partialdiskblocknumber), diskntohs(ptr->freespaceinloaf));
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
    typediskloafptr diskalloc(), dl;

    bucket = 0;
    ptr = fdorderedtable[bucket];
    blocknumber = PARTIALFREEDISKLOCATION;
    for (i = 0;; i++, ptr = ptr->next) {
        for (; ptr == 0;) {
            bucket++;
            if (bucket >= NUMBEROFFREEDISKBUCKETS) {
                /*goto endofbuckets;*/
                loaf.numberofentrysinthisblock = diskhtonl(i);
                loaf.nextdiskblocknumber = 0;
                actuallywriteloaf((typeuberrawdiskloaf *)&loaf, blocknumber);
                return;
            }
            ptr = fdorderedtable[bucket];
        }
        loaf.freeentryarray[i] = *(ptr->stuff);
        if (i >= NFREEENTRYS - 1) {
            dl = diskalloc();
            loaf.nextdiskblocknumber = diskhtonl(dl.diskblocknumber);
            loaf.numberofentrysinthisblock = diskhtonl(NFREEENTRYS);
            actuallywriteloaf((typeuberrawdiskloaf *)&loaf, blocknumber);
            /* REVIEW(c17): off-by-one: the loop's "i++" runs after this, so the
               next block starts filling at index 1; slot 0 still holds the previous
               block's entry 0 and is written (and later read back) as a duplicate
               free-space entry.  Should be i = -1.  Only hit with > NFREEENTRYS
               partially-free blocks. */
            i = 0;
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
        if (diskntohl(loaf.numberofentrysinthisblock) > NFREEENTRYS)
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
    /* REVIEW(c17): the three malloc() results in this function are not
       checked; out of memory -> NULL dereference. */
    newde = (freediskentry *)malloc(sizeof(freediskentry));
    newcons = (freediskconscell *)malloc(sizeof(freediskconscell));
    newcons->stuff = newde;
    *newde = *diskentry;
    /* REVIEW(c17): no range check on i.  diskntohs() sign-extends, so a free
       space that underflowed (loaf size > 1018, see partialdiskalloc()) gives
       a negative i, and any value > 1049 gives i >= NUMBEROFFREEDISKBUCKETS;
       either way fdorderedtable[] is written out of bounds. */
    i = diskntohs(diskentry->freespaceinloaf) / SIZEOFFREEDISKBUCKET;
    /*fprintf(stderr,"orderedtable i = %d\n",i);*/
    newcons->next = fdorderedtable[i];
    fdorderedtable[i] = newcons;

    newcons = (freediskconscell *)malloc(sizeof(freediskconscell));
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
    stuff.partialdiskblocknumber = diskhtonl(dp.diskblocknumber);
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
    temp = diskntohs(diskentry->freespaceinloaf) / SIZEOFFREEDISKBUCKET;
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
    /* REVIEW(c17): signed-overflow wraparound assumed, as in hash(). */
    return (XU_ABS(diskblocknumber * FDHASHMULT) % FDHASHTABLESIZE);
}
#define BESTFIT
#ifdef BESTFIT
freediskentry *findfreeenoughloafinbucket(INT size) {
    INT i;
    freediskconscell *ptr;

    for (i = size / SIZEOFFREEDISKBUCKET + 1; i < NUMBEROFFREEDISKBUCKETS; i++) {
        /* REVIEW(c17): the loop increment is "ptr->next", not "ptr = ptr->next",
           so if the first entry in a bucket is too small this loops forever. */
        for (ptr = fdorderedtable[i]; ptr; ptr->next) {
            if (diskntohs(ptr->stuff->freespaceinloaf) >= size) {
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
    freeentry = findfreeenoughloafinbucket(size);
    /*fprintf(stderr,"partialdiskalloc freeentry = %x\n",freeentry);*/
    if (!freeentry) {
        dlp = diskalloc();
        dlp.insidediskblocknumber = 0 /*1*/;
        diskentry.partialdiskblocknumber = diskhtonl(dlp.diskblocknumber);
        /* REVIEW(c17): size is not checked against NUMBYTESINLOAF -
           SIZEOFUBERDISKHEADER (1018); the diagnostic above only prints.  A larger
           loaf makes this negative, which wraps in the unsigned short and then
           indexes fdorderedtable[] out of bounds in addtofreediskstructures(), and
           writeloaf() silently truncates the loaf to fit the block. */
        diskentry.freespaceinloaf = diskhtons(NUMBYTESINLOAF - size - SIZEOFUBERDISKHEADER);
        addtofreediskstructures(&diskentry);
        /*fprintf(stderr,"partialdiskblock returning TRUE with diskblocknumber = %d\n",dlp.diskblocknumber);*/
        *newloafp = TRUE;
        return (dlp);
    }
    else {
        if (size >= diskntohs(freeentry->freespaceinloaf)) {
            dumpincoretables();
#ifndef DISTRIBUTION
            fprintf(stderr, "size = %" XU_PRId " number = %" XU_PRId "\n ", size,
                    diskntohl(freeentry->partialdiskblocknumber));
            gerror("partialdiskalloc  found loaf too small\n");
#else
            gerror("");
#endif
        }
        dlp.diskblocknumber = diskntohl(freeentry->partialdiskblocknumber);
        actuallyreadrawloaffromhash((typeuberrawdiskloaf *)&loaf,
                                    diskntohl(freeentry->partialdiskblocknumber));
        dlp.insidediskblocknumber =
            findandallocateinsidediskblocknumber(dlp.diskblocknumber, size, &loaf);
        if (dlp.insidediskblocknumber > 100) {
#ifndef DISTRIBUTION
            gerror("partialdiskalloc insidediskblocknumber >100\n");
#else
            gerror("");
#endif
        }
        changefreediskstructures(freeentry, (INT)(diskntohs(freeentry->freespaceinloaf) - size));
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
    temp = diskntohs(diskentry->freespaceinloaf) / SIZEOFFREEDISKBUCKET;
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

    /*lp = (char *)&loafp->fakepartialuberloaf;*/ lp = (char *)loafp + 6;

    number = diskntohs(loafp->numberofunterloafs);
    for (i = 0; i < number; i++) {
        n = lengthof((humber)lp);
        temp = intof((humber)lp);
        if (i == insidediskblocknumber) {
            /* REVIEW(c17): wrong length: copying from lp + temp needs
               sizeof - (lp - loafp) - temp bytes; this reads temp - 1 bytes past the
               end of the 1024-byte block and shifts that garbage into it.  (Only
               reachable from the #ifdef'd-out newpartialdiskfree().) */
            movmem(lp + temp, lp + 1, sizeof(typeuberrawdiskloaf) - (lp - (char *)loafp) - 1);
            *lp = 1;
            return (temp - 1);
        }
        if (n >= temp) {
            lp += n;
        }
        else {
            lp += temp;
        }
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
    lp = /*(char *)&loafp->fakepartialuberloaf;*/ (char *)loafp + 6;
    number = diskntohs(loafp->numberofunterloafs);
    for (i = 0; i < number; i++) {
        temp = intof((humber)lp);
        lp += temp;
    }
    /*fprintf(stderr,"2temp = %d lp = %x loafp = %x i = %d n = %d size = %d \n",temp,lp,loafp,i,n,size);
     fprintf(stderr,"lp - loafp = %d ",lp-(char*)loafp);
     */
    loaftemp = diskntohs(loafp->numberofunterloafs) + 1;
    loafp->numberofunterloafs = diskhtons(loaftemp);
    temp = sizeof(typeuberrawdiskloaf) - (lp - (char *)loafp) - size;
#ifndef DISTRIBUTION
    if (temp < 0) {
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
        gerror("expression negative in findandallocateinsidediskblocknumber");
        fprintf(stderr, "expression negative in findandallocateinsidediskblocknumber");
        return (i);
    }
#endif
    movmem(lp, lp + size, sizeof(typeuberrawdiskloaf) - (lp - (char *)loafp) - size);
    /*fprintf(stderr," B findandallocateinsidediskblocknumber\n");*/
    /*dumphexstuff(loafp);*/
    return (i);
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
    temp = sizeof(typeuberrawdiskloaf) - (lp - (char *)loafp) - size;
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
        fprintf(stderr, "expression negative in findandallocateinsidediskblocknumber");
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
INT numberofliveunterloafs(typeuberdiskloaf *loafp) {
    char *lp;
    UINT number, n;
    INT i;
    INT ret;
    UINT temp;

    ret = 0;
    lp = /*(char *)&loafp->fakepartialuberloaf;*/ (char *)loafp + 6;
    number = diskntohs(loafp->numberofunterloafs);
    for (i = 0; i < number; i++) {
        n = lengthof((humber) /*loafp*/ lp); /* ECH 8-29-88 */
        temp = intof((humber)lp);
        if (n >= temp) {
            lp += n;
        }
        else {
            lp += temp;
        }
        if (n != temp) {
            ret++;
        }
    }
    return (ret);
}

char *findinsideloaf(typeuberdiskloaf *loafp, INT ninsideloaf) {
    char *lp;
    UINT number, n;
    INT i;
    UINT temp;

    /*fprintf(stderr,"findinsideloaf ninsideloaf = %x \n",ninsideloaf);*/
    /*fprintf(stderr,"findinsideloaf loafp = %x \n",loafp);*/
    /*fprintf(stderr,"findinsideloaf lp = %x \n",lp);*/
    lp = /*(char *)&loafp->fakepartialuberloaf;*/ (char *)loafp + 6;

    number = diskntohs(loafp->numberofunterloafs);
    /*fprintf(stderr,"findinsideloaf number = %x \n",number);*/
    for (i = 0; i < number; i++) {
        /* REVIEW(c17): wrong variable: should be lengthof((humber)lp), as fixed
           in numberofliveunterloafs() ("ECH 8-29-88").  This reads the first byte
           of the block's version number, which happens to give n == 1 for version
           1 on either byte order, so it is latent. */
        n = lengthof((humber)loafp);
        /*fprintf(stderr,"findinsideloaf n = %x \n",n);*/
        if (i == ninsideloaf) {
            /*fprintf(stderr,"findinsideloaf returning lp = %x \n",lp);*/
            return (lp);
        }
        temp = intof((humber)lp);
        if (n >= temp) {
            lp += n;
        }
        else {
            lp += temp;
        }
    }
    /* REVIEW(c17): when ninsideloaf >= number this returns a pointer into the
       free space after the last loaf rather than NULL, so callers'
       NULL checks (readloaf) never fire and garbage is decoded as a loaf.  No
       walker here bounds lp against the 1024-byte block either, so a corrupt
       count/length reads past the buffer. */
    /*fprintf(stderr,"findinsideloaf returningNULL substitute\n");*/
    return lp;
}
