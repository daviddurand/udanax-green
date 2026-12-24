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

/*
 * ALIGN forces the alignment of HEADER (and therefore of every crum block
 * ealloc() hands out): the strictest fundamental alignment.  A HEADER
 * precedes each crum and records its size class (credel.c).
 */
typedef max_align_t ALIGN;
union header {
    struct {
        union header *ptr;
        size_t size; /* of the block, in HEADER units (the header included) */
    } s;
    ALIGN x;
};

typedef union header HEADER;

/* credel.c: crum memory in use (bytes, the blocks not on a free queue) */
size_t crummemoryinuse(void);

#endif /* XU_ALLOC_H */
