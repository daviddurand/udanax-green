/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/

#include "xanadu.h"
#include "alloc.h"
#include <errno.h>
static HEADER *weresurethatthisisourmorecore(void);

static HEADER base;
static HEADER *allocp = NULL;
static HEADER baseallocated;

static INT flag = 0;
static char *zzalloctop = 0, *zzallocbot = 0;
static INT alloccount = 0;

/* Every block of memory falloc() hands out from: the first arena and the
   chunks grabmorecore() (credel.c) adds. */
static struct {
    char *start, *end;
} *arenas;
static size_t narenas, arenacap;
static size_t arenatotal; /* bytes in all arenas */

size_t arenabytes(void) {
    return arenatotal;
}

void registerarena(char *start, size_t bytes) {
    if (narenas == arenacap) {
        arenacap = arenacap ? 2 * arenacap : 16;
        arenas = realloc(arenas, arenacap * sizeof(*arenas));
        if (arenas == NULL)
            gerror("registerarena: out of memory\n");
    }
    arenas[narenas].start = start;
    arenas[narenas].end = start + bytes;
    ++narenas;
    arenatotal += bytes;
}

void lookatalloc(void) {
    lookatalloc2(&baseallocated);
}

INT checkalloc(char *c) {
    HEADER *r;
    size_t i;

    if (!flag) {
        return 0;
    }
    if (debug && *c) {
        fprintf(stderr, "%s", c);
    }
    /* Fixed: this walked from the free list's first block by block sizes
       up to zzalloctop, i.e. only through the first arena (and from wherever
       the free list happened to start); every arena is now walked from its
       start: its blocks, allocated or free, must tile it exactly. */
    for (i = 0; i < narenas; ++i) {
        for (r = (HEADER *)arenas[i].start; (char *)r < arenas[i].end; r = r + r->s.size) {
            if (r->s.size == 0 || (char *)(r + r->s.size) > arenas[i].end) {
                fprintf(stderr, "checkalloc glorphed with ptr = %p arena = %p .. %p\n", (void *)r,
                        (void *)arenas[i].start, (void *)arenas[i].end);
                statusofalloc("");
                gerror("found a bad block size in alloced stuff");
                return (1);
            }
        }
    }
    return (TRUE);
}

void checkallocedptr(char *ptr, char *string) {
    if (((HEADER *)(ptr - sizeof(HEADER) - TAGSLOTSIZE))->s.size == 0) {
        fprintf(stderr, "checkallocedptr %s \n", string);
        gerror("found null size\n");
    }
}
/*
 * validallocthinge(ptr) -- whether ptr is the header of a block falloc()
 * could have handed out: inside an arena, on a HEADER boundary from its
 * start, with a size that fits.  With CHECK_ALLOC also that the block is not
 * already free (a double free), which walks the free list.
 */
/* Fixed: this was a stub that always returned 1, so ffree() spliced a
   double free or a foreign pointer into the free list unchecked. */
INT validallocthinge(char *ptr) {
    HEADER *p = (HEADER *)ptr, *r;
    size_t i;

    for (i = 0; i < narenas; ++i) {
        if (ptr >= arenas[i].start && ptr < arenas[i].end)
            break;
    }
    if (i == narenas || (size_t)(ptr - arenas[i].start) % sizeof(HEADER) != 0 || p->s.size == 0 ||
        p->s.size > (size_t)(arenas[i].end - ptr) / sizeof(HEADER))
        return (0);
#if CHECK_ALLOC
    for (r = base.s.ptr; r && r != &base; r = r->s.ptr) {
        if (p >= r && p < r + r->s.size)
            return (0);
    }
#else
    (void)r;
#endif
    return (1);
}
INT *falloc(unsigned nbytes) {
    register HEADER *p, *q;
    register unsigned nunits;

    if (ingrimreaper) {
#if DEBUG_ALLOC
        fprintf(stderr, "really error in falloc called from under grimreaper\n");
#endif
        gerror("falloc called from under grimreaper\n");
    }
    if (!nbytes) {
        gerror("falloc called with nbytes = 0\n");
    }
    /*fprintf(stderr,"falloc called with %d\n",nbytes);*/
    alloccount++;
    nunits = 1 + (nbytes + sizeof(HEADER) - 1) / sizeof(HEADER);
    if ((q = allocp) == NULL) {
        base.s.ptr = allocp = q = &base;
        base.s.size = 0;
    }
#if CHECK_ALLOC
    else {
        checkalloc("");
    }
#endif
    for (p = q->s.ptr;; q = p, p = p->s.ptr) {
        if (p->s.size >= nunits) {
            if (p->s.size == nunits)
                q->s.ptr = p->s.ptr;
            else {
                p->s.size -= nunits;
                p += p->s.size;
                p->s.size = nunits;
            }
            p->s.ptr = NULL;
            allocp = q;
            return ((INT *)(p + 1));
        }
        if (p == allocp)
            if ((p = weresurethatthisisourmorecore()) == NULL)
                return (NULL);
    }
    // is this actually correct?
    return (NULL);
}

static HEADER *weresurethatthisisourmorecore(void) {
    char *cp;
    HEADER *up;
    INT temp;

    if (flag)
        return (NULL);
    cp = malloc((long)allocsize);
    zzalloctop = (char *)cp + allocsize;
    zzallocbot = (char *)cp;
    /* Fixed: tested only for (char *)-1, sbrk()'s failure value; malloc()
       returns NULL. */
    if (cp == NULL || cp == (char *)-1) {
        flag = 1;
        return (NULL);
    }
    up = (HEADER *)cp;
    registerarena(cp, (size_t)allocsize / sizeof(HEADER) * sizeof(HEADER));

    temp = up->s.size = ((unsigned)allocsize) / sizeof(HEADER);

    if (temp == 0) {
        gerror("this dumb fucker doesnt do arithmetic right");
    }
    baseallocated.s.ptr = (HEADER *)cp;
    baseallocated.s.size = (unsigned)temp;
    ffree((char *)(cp + sizeof(HEADER) /*up +1*/));
    flag = 1;
    return (allocp);
}

/* The arena holding p, or -1. */
static long arenaof(const void *p) {
    size_t i;

    for (i = 0; i < narenas; ++i) {
        if ((const char *)p >= arenas[i].start && (const char *)p < arenas[i].end)
            return (long)i;
    }
    return -1;
}

void ffree(char *ap) {
    register HEADER *p, *q;

    p = (HEADER *)ap - 1;
    if (flag) {

        if (!validallocthinge((char *)p))
            gerror("wierd free in alloc\n");
    }

    for (q = allocp; !(p > q && p < q->s.ptr); q = q->s.ptr) {
        if (q >= q->s.ptr && (p > q || p < q->s.ptr)) {
            break;
        }
    }

    /* Fixed: neighbouring free blocks were merged even when they lay in two
       arenas (separate malloc()s that happen to be adjacent): undefined
       behaviour, and a block spanning two arenas then failed checkalloc() and
       ffree()'s own check.  Only blocks of one arena are merged. */
    if (p + p->s.size == q->s.ptr && arenaof(p) == arenaof(q->s.ptr)) {
        p->s.size += q->s.ptr->s.size;
        p->s.ptr = q->s.ptr->s.ptr;
    }
    else {
        p->s.ptr = q->s.ptr;
    }
    if (q + q->s.size == p && arenaof(q) == arenaof(p)) {
        q->s.size += p->s.size;
        q->s.ptr = p->s.ptr;
    }
    else {
        q->s.ptr = p;
    }
    allocp = q;
#if CHECK_ALLOC
    checkalloc("");
#endif
}

INT statusofalloc(char *c) {
    HEADER *r;
    unsigned number, maxsize, cumsize;

    /*      checkalloc (c);*/
    number = maxsize = cumsize = 0;
    for (r = base.s.ptr; flag && (r != &base); r = r->s.ptr) {
        maxsize = (maxsize > r->s.size ? maxsize : r->s.size);
        cumsize += r->s.size;
        number++;
    }
    fprintf(stderr, "%d free hunks %d maxsize %d total free\n", number, maxsize, cumsize);
    return (TRUE);
}
