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
 * ALIGN forces the alignment of HEADER (and therefore of every crum
 * ealloc() hands out): the strictest fundamental alignment.  A HEADER
 * precedes each crum and names the slab it is in, or for a crum on its
 * own its size (credel.c).
 */
typedef max_align_t ALIGN;
union header {
    struct {
        union slab *slab; /* NULL: a crum on its own */
        size_t size;      /* of a crum on its own (its malloc() block) */
    } s;
    ALIGN x;
};

typedef union header HEADER;

/* credel.c: crum memory in use (bytes: the slabs, and texts outside them) */
size_t crummemoryinuse(void);
/* credel.c: the next crums (up to crums of crumbytes each, and extra bytes
   of text) are read together, into one slab, until slabclose(). */
void slabopen(INT crums, size_t crumbytes, size_t extra);
void slabclose(void);
size_t crumsize(INT height, INT enftype);

#endif /* XU_ALLOC_H */
