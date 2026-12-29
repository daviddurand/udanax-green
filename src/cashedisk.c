/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,

 which contains precisely the terms of the X11 License.  The full text of

 The Udanax Open-Source License can be found in the distribution in the file

 license.html.  If this file is absent, a copy can be found at

 http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html

*/

#include <assert.h>
#include "crum.h"
#include "coredisk.h"
/* crude random replacement hash cashe */
#define HASHSIZE 301
#define HASHMULT 754343 /* random prime */
typedef struct hashfoo {
    typediskloafptrdigit blocknumber;
    typeuberrawdiskloaf urdloaf;
} hashtable;
static hashtable xhashtable[HASHSIZE];

/*
 * Unwritten blocks (docs/storage.md, TODO 34): the fresh blocks written
 * since the last checkpoint, kept here and written to enf.enf once each,
 * when the next checkpoint begins (flushdirtyblocks(), called by
 * writecheckpoint() before its first fsync).  writeloaf() used to write the
 * whole block again for every loaf packed into it.  Reads look here before
 * the cache.  Nothing but a checkpoint writes loaves, so this holds what one
 * checkpoint writes; if the process dies first, the blocks are lost, which
 * is harmless: they are fresh, so the last checkpoint's map has them free.
 * A block freed before the flush (all its loaves dead) is dropped unwritten
 * (forgetdirtyblock(), from diskfree()).
 */
typedef struct dirtyblock {
    struct dirtyblock *next;
    typediskloafptrdigit blocknumber;
    typeuberrawdiskloaf urdloaf;
} dirtyblock;

#define DIRTYBUCKETS 1024
static dirtyblock *dirtytable[DIRTYBUCKETS];
static INT ndirtyblocks;

static dirtyblock **dirtyslot(typediskloafptrdigit blocknumber) {
    dirtyblock **pp = &dirtytable[(UINT)blocknumber % DIRTYBUCKETS];

    while (*pp && (*pp)->blocknumber != blocknumber)
        pp = &(*pp)->next;
    return pp;
}

/* Keep *loafptr as the new contents of fresh block blocknumber, to be
   written at the next checkpoint. */
void writedirtyblock(typeuberrawdiskloaf *loafptr, typediskloafptrdigit blocknumber) {
    dirtyblock **pp = dirtyslot(blocknumber);

    if (!*pp) {
        if (!(*pp = malloc(sizeof(**pp))))
            gerror("writedirtyblock: out of memory\n");
        (*pp)->next = NULL;
        (*pp)->blocknumber = blocknumber;
        ++ndirtyblocks;
        removefromhash(blocknumber); /* the cached copy is stale */
    }
    (*pp)->urdloaf = *loafptr;
}

/* Drop the unwritten copy of blocknumber, if any (it has been freed). */
void forgetdirtyblock(typediskloafptrdigit blocknumber) {
    dirtyblock **pp = dirtyslot(blocknumber), *d = *pp;

    if (!d)
        return;
    *pp = d->next;
    free(d);
    --ndirtyblocks;
}

/* The number of unwritten blocks. */
INT dirtyblockcount(void) {
    return ndirtyblocks;
}

static int cmpdirty(const void *a, const void *b) {
    INT x = (*(dirtyblock *const *)a)->blocknumber, y = (*(dirtyblock *const *)b)->blocknumber;

    return (x > y) - (x < y);
}

/* Write every unwritten block, once, in the order of the block numbers;
   they stay in the cache. */
void flushdirtyblocks(void) {
    dirtyblock **all, *d;
    INT i, n = 0;

    if (ndirtyblocks == 0)
        return;
    if (!(all = malloc((size_t)ndirtyblocks * sizeof(*all))))
        gerror("flushdirtyblocks: out of memory\n");
    for (i = 0; i < DIRTYBUCKETS; ++i) {
        for (d = dirtytable[i]; d; d = d->next)
            all[n++] = d;
        dirtytable[i] = NULL;
    }
    assert(n == ndirtyblocks);
    ndirtyblocks = 0;
    qsort(all, (size_t)n, sizeof(*all), cmpdirty);
    for (i = 0; i < n; ++i) {
        actuallywriteloaf(&all[i]->urdloaf, all[i]->blocknumber);
        free(all[i]);
    }
    free(all);
}

/* Forget every cached and every unwritten block (at startup, and when a
   test reopens the file as after a crash). */
void inithash(void) {
    INT i;
    dirtyblock *d;

    for (i = 0; i < HASHSIZE; i++) {
        xhashtable[i].blocknumber = -1;
    }
    for (i = 0; i < DIRTYBUCKETS; ++i) {
        while ((d = dirtytable[i])) {
            dirtytable[i] = d->next;
            free(d);
        }
    }
    ndirtyblocks = 0;
}

void actuallyreadrawloaffromhash(typeuberrawdiskloaf *loafptr, typediskloafptrdigit blocknumber) {
    INT temp;
    dirtyblock *d;
    /*fprintf(stderr,"actuallyreadrawloaffromhash %d \n",blocknumber);*/
    if ((d = *dirtyslot(blocknumber))) {
        *loafptr = d->urdloaf;
        return;
    }
    if ((temp = blockisinhash(blocknumber)) >= 0) {
        /* Fixed: a cache hit bypasses the goodblock() check done in
           actuallyreadrawloaf(), and diskfree() never invalidated the cache, so
           a freed block's stale contents were returned instead of an error.
           diskfree() now calls removefromhash(). */
        *loafptr = xhashtable[temp].urdloaf;
        return;
    }
    actuallyreadrawloaf(loafptr, blocknumber);
    addtohash(loafptr, blocknumber);
}

void writethruhash(typeuberrawdiskloaf *loafptr, typediskloafptrdigit blocknumber) {
    INT temp;

    if ((temp = blockisinhash(blocknumber)) >= 0) {
        xhashtable[temp].urdloaf = *loafptr;
    }
    else {
        addtohash(loafptr, blocknumber);
    }
}
void hashcasheclash(void) {
}

/* Forget a cached block (it has been freed). */
void removefromhash(typediskloafptrdigit blocknumber) {
    INT temp = hash(blocknumber);

    if (xhashtable[temp].blocknumber == blocknumber)
        xhashtable[temp].blocknumber = -1;
}
/* The cache slot holding blocknumber, or -1 if it is not cached.
   Fixed: "not cached" was 0, which is also a slot index, so a block that
   hashes to slot 0 was never found in the cache. */
INT blockisinhash(typediskloafptrdigit blocknumber) {
    INT temp;
    temp = hash(blocknumber);
    if (xhashtable[temp].blocknumber == blocknumber) {
        return temp;
    }
    else {
        return -1;
    }
}
void addtohash(typeuberrawdiskloaf *loafptr, typediskloafptrdigit blocknumber) {
    INT temp;
    temp = hash(blocknumber);
    if (xhashtable[temp].blocknumber != -1) {
        hashcasheclash();
    }
    xhashtable[temp].blocknumber = blocknumber;
    xhashtable[temp].urdloaf = *loafptr;
}

INT hash(typediskloafptrdigit blocknumber) {
    /* Fixed: the multiply relied on signed-overflow wraparound (undefined
       behaviour); it is now done in UINT.  The table is in memory only, so
       the different bucket choice has no on-disk effect. */
    return ((INT)(((UINT)blocknumber * (UINT)HASHMULT) % HASHSIZE));
}
