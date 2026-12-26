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

/*
 * Fan-out of the enfilades, by bytes (docs/storage.md 2.4, TODO 36a): a
 * crum has too many sons when their packed size (sonsbytes(), genf.c)
 * exceeds SONSPAYLOAD, the largest loaf less its header -- the length
 * (LOAFLENGTHBYTES), then isapex, height, enftype and the son count, each a
 * humber: one byte for isapex and enftype, at most three for the height and
 * the son count (both below 65536).  A son whose disk pointer is not known until it is written (an
 * upper crum's sonorigin, an orgl crum's diskorglptr) is counted at
 * SONPTRBYTES, the most its block number and inside number can take.
 */
#define LOAFHEADERBYTES (LOAFLENGTHBYTES + 1 + 3 + 1 + 3)
#define SONSPAYLOAD (MAXUNTERLOAFSPACE - LOAFHEADERBYTES)
#define SONPTRBYTES (MAXPACKEDHUMBER + 1) /* the inside number is < 128 */
/* Two brothers are merged (recombine.c) only if their sons together take at
   most this share of SONSPAYLOAD, so that a merged crum has room to grow
   before it splits again, and the halves of a split (about 50% each) are
   not merged back at once. */
#define MERGEFILLPERCENT 75
#define MERGEPAYLOAD (SONSPAYLOAD * MERGEFILLPERCENT / 100)
/* The smallest packed son: a granfilade bottom crum with no info (a zero
   wid and dsp, three bytes each, and its infotype); every other son is
   larger.  So no loaf has more sons than MAXSONSINLOAF, a bound for
   checking what is read from enf.enf. */
#define MINPACKEDSON 7
#define MAXSONSINLOAF (SONSPAYLOAD / MINPACKEDSON)

_Static_assert(MAXUNTERLOAFSPACE < 0x10000,
               "a loaf's length must fit humber3put() (LOAFLENGTHBYTES = 3): blocks of "
               "64 KB or more need a longer length field");
_Static_assert(MAXLOAVESPERBLOCK <= 0xFFFF, "the loaf count in a block header is 16 bits");
_Static_assert(MAXLOAVESPERBLOCK < 128, "SONPTRBYTES counts one byte for an inside number");
_Static_assert(MAXSONSINLOAF < 0x10000, "LOAFHEADERBYTES counts three bytes for the son count");
_Static_assert(XU_BLOCKSIZE >= 512 && (XU_BLOCKSIZE & (XU_BLOCKSIZE - 1)) == 0,
               "XU_BLOCKSIZE must be a power of two, at least 512");

#endif /* XU_DISKFORMAT_H */
