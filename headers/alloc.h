/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
#ifndef XU_ALLOC_H
#define XU_ALLOC_H

#include "xanadu.h"

#define ALLOCSIZE                    /* 0x30000*/                                                  \
    3000000 /* 0x20000*/ /*0x62080*/ /* 0x44080 */                                                 \
        /* or0x24080*/               /* 0x10000 almost works 12/24/86 */
#define INCREMENTALALLOCSIZE 250000
/*
 * ALIGN forces the alignment of HEADER (and therefore of every block falloc
 * hands out).  It was INT, which is too weak on 64-bit targets; use the
 * strictest fundamental alignment instead.
 */
typedef max_align_t ALIGN;
union header {
    struct {
        union header *ptr;
        size_t size; /* in HEADER units; size_t, so pools can exceed 4 GB with 64-bit addresses */
    } s;
    ALIGN x;
};

typedef union header HEADER;
extern size_t allocsize;
extern size_t incrementalallocsize;

/* alloc.c */
void lookatalloc(void);
INT checkalloc(char *c);
void checkallocedptr(char *ptr, char *string);
INT validallocthinge(char *ptr);
void registerarena(char *start, size_t bytes);
size_t arenabytes(void);
INT *falloc(unsigned nbytes);
void ffree(char *ap);
INT statusofalloc(char *c);

/* allocdebug.c */
void lookatalloc2(HEADER *abaseallocated);

#endif /* XU_ALLOC_H */
