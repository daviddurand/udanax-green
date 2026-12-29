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
#define XU_BLOCKSIZE 2048
#endif
#define XUBUFSIZ XU_BLOCKSIZE /* the historical name */

/* NUMBYTESINLOAF: the bytes of one node's block (the historical name). */
#define NUMDISKBLOCKSINLOAF 1
#define NUMBYTESINLOAF (NUMDISKBLOCKSINLOAF * XU_BLOCKSIZE)

/* Bounds on packed values: a humber takes at most 9 bytes (a tag and a
   64-bit value, src/tumbleari.c), a packed tumbler at most its length,
   exponent and XU_TUMBLER_PLACES digits. */
#define MAXPACKEDHUMBER 9
#define MAXPACKEDTUMBLER ((2 + XU_TUMBLER_PLACES) * MAXPACKEDHUMBER)

/*
 * One node per block (docs/storage.md 2.4, TODO 36b): every block of a tree
 * holds the sons of one upper crum.  It starts with the block's owner (a
 * kind byte, and for a document its address as a packed tumbler:
 * diskspace.c), then the node header -- height, enftype and the number of
 * sons, each a humber: one byte for the enftype, at most three for the
 * height and the son count (both below 65536) -- then the sons (packnode(),
 * corediskout.c).  The rest of the block is zero.  An apex has no block:
 * its father records it (typeapexrecord, enf.h).
 */
#define MAXBLOCKOWNERBYTES (1 + MAXPACKEDTUMBLER)
#define NODEHEADERBYTES (3 + 1 + 3)
/* The largest node: what any block holds after the longest owner.  (A
   block with a short owner address has room for a little more.) */
#define MAXNODEBYTES (NUMBYTESINLOAF - MAXBLOCKOWNERBYTES)

/* The most text in one granfilade bottom crum (and in one text element of
   a request): its node, with the other fields of a text crum and a short
   address (64 bytes), must fit the largest node.  So it grows with the
   block size.  (863 with 1 KB blocks until TODO 36b, 869 since; a fixed 950
   before the block owner.) */
#define GRANTEXTLENGTH (MAXNODEBYTES - 64)

/*
 * Fan-out of the enfilades, by bytes (docs/storage.md 2.4, TODO 36a): a
 * crum has too many sons when their packed size (sonsbytes(), genf.c)
 * exceeds SONSPAYLOAD, the largest node less its header.  A son whose disk
 * pointer is not known until it is written (an upper crum's sonorigin, the
 * son block in an orgl crum's apex record) is counted at sonptrbytes()
 * (diskalloc.c): the most a block number assigned before the next
 * checkpoint can take, which follows the file's size, not the format --
 * 5 bytes until the file has 2^30 blocks, at most MAXPACKEDHUMBER (TODO
 * 42; a fixed 9 made checkpoints write about 15% more blocks).
 */
#define SONSPAYLOAD (MAXNODEBYTES - NODEHEADERBYTES)
/* Two brothers are merged (recombine.c) only if their sons together take at
   most this share of SONSPAYLOAD, so that a merged crum has room to grow
   before it splits again, and the halves of a split (about 50% each) are
   not merged back at once. */
#define MERGEFILLPERCENT 75
#define MERGEPAYLOAD (SONSPAYLOAD * MERGEFILLPERCENT / 100)
/*
 * A POOM's apex node is kept inline in its orgl crum's apex record, in the
 * granfilade leaf, instead of in a block of its own, when the record with
 * the node in it takes at most INLINEAPEXBYTES (TODO 41, docs/storage.md
 * 2.4): so a small document or link costs no block, and a granfilade leaf
 * still holds a few orgl crums.  The node is rewritten whenever it changes
 * (copy on write), and each time it goes inline or into a new block by this
 * rule; it is counted like the fan-out (sonsbytes()), so the granfilade
 * leaf's size is known before it is written.  An orgl crum with its POOM
 * inline must fit a node whatever its address.
 */
#ifndef XU_INLINEAPEXDIVISOR
#define XU_INLINEAPEXDIVISOR 4
#endif
#define INLINEAPEXBYTES (SONSPAYLOAD / XU_INLINEAPEXDIVISOR)
/* The smallest packed son: a granfilade bottom crum with no info (a zero
   wid and dsp, three bytes each, and its infotype); every other son is
   larger.  So no node has more sons than MAXSONSINLOAF, a bound for
   checking what is read from enf.enf. */
#define MINPACKEDSON 7
#define MAXSONSINLOAF (SONSPAYLOAD / MINPACKEDSON)

_Static_assert(MAXSONSINLOAF < 0x10000, "NODEHEADERBYTES counts three bytes for the son count");
_Static_assert(XU_BLOCKSIZE >= 512 && (XU_BLOCKSIZE & (XU_BLOCKSIZE - 1)) == 0,
               "XU_BLOCKSIZE must be a power of two, at least 512");
_Static_assert(GRANTEXTLENGTH > 0, "a block must hold a text crum");
_Static_assert(2 * MAXPACKEDTUMBLER + 1 + INLINEAPEXBYTES <= SONSPAYLOAD,
               "an orgl crum with its POOM inline must fit a node");

#endif /* XU_DISKFORMAT_H */
