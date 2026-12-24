/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/*
 * diskformat.h -- the sizes that shape enf.enf, in one place.
 *
 * Everything here derives from the block size; the static assertions tie
 * the numbers together, so that changing XU_BLOCKSIZE (docs/TODO.md item 29:
 * larger blocks for SSDs, once the copy-on-write format works) fails to
 * compile rather than silently writing a broken file.  enf.enf records the
 * block size in its checkpoint slots and refuses another.
 */
#ifndef XU_DISKFORMAT_H
#define XU_DISKFORMAT_H

/* Bytes in a disk block (the unit of I/O and of allocation in enf.enf). */
#ifndef XU_BLOCKSIZE
#define XU_BLOCKSIZE 1024
#endif
#define XUBUFSIZ XU_BLOCKSIZE /* the historical name */

/* A "loaf" (the packed sons of one crum) lives inside one block; several
   loaves may be packed into a block. */
#define NUMDISKBLOCKSINLOAF 1
#define NUMBYTESINLOAF (NUMDISKBLOCKSINLOAF * XU_BLOCKSIZE)

/* Bounds on packed values: a humber takes at most 5 bytes, a packed
   tumbler at most its length, exponent and XU_TUMBLER_PLACES digits. */
#define MAXPACKEDHUMBER 5
#define MAXPACKEDTUMBLER ((2 + XU_TUMBLER_PLACES) * MAXPACKEDHUMBER)

/* Every block starts with a 4-byte version and a 2-byte count of the
   loaves packed into it (typeuberdiskloaf in coredisk.h), then its owner
   (diskspace.c): a kind byte, and for a document its address as a packed
   tumbler.  The loaves follow. */
#define SIZEOFUBERDISKHEADER 6
#define MAXBLOCKOWNERBYTES (1 + MAXPACKEDTUMBLER)
/* The largest loaf: what any block can hold, whatever its owner.  (A block
   with a short owner address has room for a little more, which packing
   uses.) */
#define MAXUNTERLOAFSPACE (NUMBYTESINLOAF - SIZEOFUBERDISKHEADER - MAXBLOCKOWNERBYTES)
/* The most free space a block can have: empty, with a one-byte owner. */
#define MAXBLOCKFREESPACE (NUMBYTESINLOAF - SIZEOFUBERDISKHEADER - 1)

/* The most text in one granfilade bottom crum (and in one text element of
   a request): its loaf, with the other fields of a text crum and a short
   address (64 bytes), must fit the largest loaf.  So it grows with the
   block size.  (It was a fixed 950 before the block owner.) */
#define GRANTEXTLENGTH (MAXUNTERLOAFSPACE - 64)
/* Each loaf starts with its length as a humber that always takes this many
   bytes (humber3put()), so it can be patched in after packing. */
#define LOAFLENGTHBYTES 3
/* The most loaves in one block (a sanity bound on the inside index of a
   disk pointer; the loaf count in the block header is 16 bits). */
#define MAXLOAVESPERBLOCK 100

/* Fan-out of the enfilades: the most sons a crum may have, so that its loaf
   fits in a block -- upper crums, sequential (granfilade) bottom crums
   (one, so that a text crum of GRANTEXTLENGTH bytes fits), and 2D (POOM,
   spanfilade) bottom crums. */
#define MAXUCINLOAF 6
#define MAXBCINLOAF 1
#define MAX2DBCINLOAF 4

_Static_assert(MAXUNTERLOAFSPACE < 0x10000,
               "a loaf's length must fit humber3put() (LOAFLENGTHBYTES = 3): blocks of "
               "64 KB or more need a longer length field");
_Static_assert(MAXLOAVESPERBLOCK <= 0xFFFF, "the loaf count in a block header is 16 bits");
_Static_assert(XU_BLOCKSIZE >= 512 && (XU_BLOCKSIZE & (XU_BLOCKSIZE - 1)) == 0,
               "XU_BLOCKSIZE must be a power of two, at least 512");

#endif /* XU_DISKFORMAT_H */
