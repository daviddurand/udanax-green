/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,

 which contains precisely the terms of the X11 License.  The full text of

 The Udanax Open-Source License can be found in the distribution in the file

 license.html.  If this file is absent, a copy can be found at

 http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html

*/

#include "crum.h"
#include "coredisk.h"
/* crude random replacement hash cashe */
#define HASHSIZE 301
#define HASHMULT 754343 /* random prime */
typedef struct hashfoo {
    INT blocknumber;
    typeuberrawdiskloaf urdloaf;
} hashtable;
static hashtable xhashtable[HASHSIZE];
void inithash(void) {
    INT i;
    for (i = 0; i < HASHSIZE; i++) {
        xhashtable[i].blocknumber = -1;
    }
}

void actuallyreadrawloaffromhash(typeuberrawdiskloaf *loafptr, INT blocknumber) {
    INT temp;
    /*fprintf(stderr,"actuallyreadrawloaffromhash %d \n",blocknumber);*/
    if (temp = blockisinhash(blocknumber)) {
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

void writethruhash(typeuberrawdiskloaf *loafptr, INT blocknumber) {
    INT temp;

    if (temp = blockisinhash(blocknumber)) {
        xhashtable[temp].urdloaf = *loafptr;
    }
    else {
        addtohash(loafptr, blocknumber);
    }
}
void hashcasheclash(void) {
}

/* Forget a cached block (it has been freed). */
void removefromhash(INT blocknumber) {
    INT temp = hash(blocknumber);

    if (xhashtable[temp].blocknumber == blocknumber)
        xhashtable[temp].blocknumber = -1;
}
/* REVIEW(c17): returns the slot index, and 0 also means "not cached", so a
   block that hashes to slot 0 is never found in the cache.  Only costs
   performance (writes go through to disk).  Found by tests/unit (xfail
   NEW-cashedisk.c:blockisinhash). */
INT blockisinhash(INT blocknumber) {
    INT temp;
    temp = hash(blocknumber);
    if (xhashtable[temp].blocknumber == blocknumber) {
        return temp;
    }
    else {
        return 0;
    }
}
void addtohash(typeuberrawdiskloaf *loafptr, INT blocknumber) {
    INT temp;
    temp = hash(blocknumber);
    if (xhashtable[temp].blocknumber != -1) {
        hashcasheclash();
    }
    xhashtable[temp].blocknumber = blocknumber;
    xhashtable[temp].urdloaf = *loafptr;
}

INT hash(INT blocknumber) {
    /* Fixed: the multiply relied on signed-overflow wraparound (undefined
       behaviour); it is now done in UINT.  The table is in memory only, so
       the different bucket choice has no on-disk effect. */
    return ((INT)(((UINT)blocknumber * (UINT)HASHMULT) % HASHSIZE));
}
