/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/* core-disk header file */
#ifndef XU_COREDISK_H
#define XU_COREDISK_H

#include "xanadu.h"

/*
 * NOTE: the checkpoint slot and the space-map blocks below are written to
 * enf.enf as raw structures with fixed-width fields, so the format does not
 * depend on XU_WORD_BITS, but it does depend on byte order and struct
 * layout.  The nodes in the other blocks are packed with the humber
 * encoding (docs/storage.md 2.4).
 */

/*
 * typediskloaf, typeuberrawdiskloaf: a block's bytes (a node's block, as
 * varpackloafinto() packs it and varunpackloaf() reads it, or any block in
 * the block cache).  (Until TODO 36b a block held several loaves after a
 * 6-byte header -- typeuberdiskloaf -- and a disk pointer named one of
 * them.)
 */
typedef union uniondiskloaf {
    char bytes[NUMBYTESINLOAF];
    max_align_t align;
} typediskloaf;

typedef union unionuberrawdiskloaf {
    char rawdiskloaf[NUMBYTESINLOAF];
    max_align_t align;
} typeuberrawdiskloaf;

/*
 * Layout of enf.enf: blocks 0 and 1 are the two checkpoint slots;
 * everything else -- one node per block, and the blocks of the space map --
 * is allocated from block FIRSTDATABLOCK up.  The slot names the granfilade
 * and spanfilade roots and the root of the space map: the blocks in use
 * (diskspace.c).  A block below the high-water mark that the map does not
 * list is free.
 */
#define FIRSTDATABLOCK 2

/*
 * The space map (format 7) is a radix tree of map blocks, copied on write
 * like nodes: a checkpoint writes only the leaves that changed and their
 * paths to the root, into new blocks (docs/storage.md 2.7, TODO 32).
 *
 * A leaf (level 0) covers `leafspan` consecutive block numbers from
 * `first`, a multiple of leafspan, with a bit per block (bit j % 8 of byte
 * j / 8: block first + j holds a node of the checkpoint).  An index block
 * at level n has up to `fanout` children, the blocks of the level n-1 nodes
 * covering its range in order (int32_t, DISKPTRNULL: nothing in that range
 * is listed).  The slot gives the root, its level and the geometry
 * (leafspan, fanout), at most SPACEMAXLEAFSPAN and SPACEMAXFANOUT; a new
 * file gets the maximum unless a test chose smaller (spacemapgeometry()).
 * The owner of a block is not in the map: it is in the block itself.
 * (Format 6 kept a 16-byte record per block: its loaves, live bytes and
 * dead-loaf mask.)
 */
#define SPACEMAPHEADERBYTES 12
#define SPACEMAXLEAFSPAN ((NUMBYTESINLOAF - SPACEMAPHEADERBYTES) * 8)
#define SPACEMAXFANOUT ((NUMBYTESINLOAF - SPACEMAPHEADERBYTES) / 4)
typedef struct {
    uint32_t checksum; /* FNV-1a of the bytes after it */
    uint32_t level;    /* 0: a leaf */
    int32_t first;     /* the first block number covered */
    unsigned char data[NUMBYTESINLOAF - SPACEMAPHEADERBYTES];
} typespacemapblock;
_Static_assert(sizeof(typespacemapblock) == NUMBYTESINLOAF, "a space-map block is one block");
_Static_assert(offsetof(typespacemapblock, data) == SPACEMAPHEADERBYTES, "space-map header");
_Static_assert(SPACEMAXLEAFSPAN <= 0xFFFF && SPACEMAXFANOUT <= 0xFFFF,
               "the space-map geometry is 16 bits in the slot");

/*
 * A checkpoint slot (one per block, blocks 0 and 1): what a checkpoint
 * commits.  Opening enf.enf uses the valid slot with the higher sequence
 * number; a checkpoint writes the other one, last.  Raw fixed-width fields
 * (host byte order, like the rest of the file), then the apex records of
 * the granfilade and the spanfilade (rootbytes bytes; each a byte, 0 for
 * none yet, 1 followed by the record as hputapex() packs it).  The
 * checksum covers the fixed fields before it and the records.
 */
#define ENFMAGIC 0x31475558u /* "XUG1" */
#define ENFFORMAT 8          /* format version of enf.enf (8: small POOMs inline, TODO 41) */
#define SLOTHEADERBYTES 48
typedef struct {
    uint32_t magic;       /* ENFMAGIC */
    uint32_t format;      /* ENFFORMAT */
    uint64_t sequence;    /* of the checkpoint; the higher valid slot wins */
    uint32_t blocksize;   /* NUMBYTESINLOAF */
    uint32_t places;      /* NPLACES */
    int32_t highwater;    /* blocks below this are in the file */
    int32_t maproot;      /* root block of the space map, or DISKPTRNULL */
    uint32_t maplevel;    /* the root's level (0: a leaf) */
    uint16_t mapleafspan; /* blocks per leaf of the space map */
    uint16_t mapfanout;   /* children per index block */
    uint16_t rootbytes;   /* of roots[] used */
    uint16_t unused;      /* zero */
    uint32_t checksum;    /* of the bytes before it and roots[0 .. rootbytes) */
    unsigned char roots[NUMBYTESINLOAF - SLOTHEADERBYTES];
} typecheckpointslot;
/* Fixed: with the uint64_t sequence, the slot had 4 bytes of trailing
   padding on 64-bit ABIs and none on i386, so the file differed between
   them (found by make check32: a new file was 1084 bytes there). */
_Static_assert(offsetof(typecheckpointslot, roots) == SLOTHEADERBYTES &&
                   sizeof(typecheckpointslot) == NUMBYTESINLOAF,
               "the checkpoint slot is one block, with the same layout on every ABI");

/* The apexes of the committed (or being committed) granfilade and
   spanfilade, and the sequence number of the last checkpoint
   (diskalloc.c). */
extern typeapexrecord granfroot, spanfroot;
extern uint64_t checkpointsequence;

extern int varcrums; /* defined in entexit.c (was a tentative definition here) */

#define hgetfromloaf(ip, lp) (*(ip) = intof((humber)lp), (lp) = ((char *)lp) + lengthof((humber)lp))

/*
 * Byte-order conversion for values stored on disk.  These were originally
 * named htonl/htons/ntohl/ntohs (and shadowed the socket functions of the
 * same name); they are identity operations, i.e. the disk file is in host
 * byte order.  Renamed so they no longer collide with <arpa/inet.h>.  (The
 * 16-bit versions, which sign-extended, went with the block header's loaf
 * count: TODO 36b.)
 */
#define diskhtonl(x) (x)
#define diskntohl(x) (x)

/* Crash injection for tests (disk.c): when diskwritelimit is >= 0, that
   many more writes to enf.enf are done and the next one ends the process
   at once with _exit(diskcrashstatus), as a crash would.  -1 (the default):
   no limit.  diskwriteobserver, if set, is told the number of every block
   written (tests). */
extern INT diskwritelimit;
extern int diskcrashstatus;
extern void (*diskwriteobserver)(INT block);
void diskwritehook(INT block);

/* cashedisk.c */
void actuallyreadrawloaffromhash(typeuberrawdiskloaf *loafptr, INT blocknumber);
void writethruhash(typeuberrawdiskloaf *loafptr, INT blocknumber);
void removefromhash(INT blocknumber);
void addtohash(typeuberrawdiskloaf *loafptr, INT blocknumber);
void writedirtyblock(typeuberrawdiskloaf *loafptr, INT blocknumber);
void forgetdirtyblock(INT blocknumber);
INT dirtyblockcount(void);
void flushdirtyblocks(void);

/* corediskin.c, corediskout.c: apex records (typeapexrecord, enf.h) */
void inorglinternal(typecbc *granorglptr, typeuberrawdiskloaf *crumptr);
void hgetapex(char **pp, typeapexrecord *apex);
void hputapex(const typeapexrecord *apex, char **pp);
INT apexpackedsize(const typeapexrecord *apex, bool exact);

/* disk.c */
char *readnodeblock(typeuberrawdiskloaf *block, typediskloafptr diskptr);
typediskloafptr writenewnode(typeuberrawdiskloaf *block);
void actuallyreadrawloaf(typeuberrawdiskloaf *loafptr, INT blocknumber);
void actuallywriteloaf(typeuberrawdiskloaf *loafptr, INT diskblocknumber);

/* The owner of a block (diskspace.c): the granfilade, the spanfilade, or
   the document whose POOM the node belongs to.  Recorded at the start of
   the block, so the file says which tree each block is part of. */
enum { OWNERGRANF = 1, OWNERSPANF = 2, OWNERDOCUMENT = 3 };
typedef struct {
    INT kind;    /* OWNERGRANF, OWNERSPANF or OWNERDOCUMENT */
    tumbler doc; /* OWNERDOCUMENT: the document's address */
} typeblockowner;

/* diskspace.c: which blocks hold nodes, and which of them are fresh */
bool diskmarkinuse(INT n);
INT diskblocksinuse(void);
void spacesweepstart(void);
void spacereach(typediskloafptr p, const typeblockowner *owner);
INT spacesweepunreached(void);
INT spacedistinctowners(void);
INT sweepdisk(INT *unreached);
void sweeppooms(INT *inlinepooms, INT *blockpooms);
void spacemapnew(void);
void spacemapread(int fd, const typecheckpointslot *slot);
void spacemapwrite(int fd, typecheckpointslot *slot);
void spacemapgeometry(INT leafspan, INT fanout);
INT spacemapwrites(void);
INT spacemaplevel(void);
void checkspacemap(int fd);
INT diskhighwater(void);
void diskfreeextents(void (*fn)(INT length, void *arg), void *arg);
uint32_t enfchecksum(const void *p, size_t n);
bool readfully(int fd, off_t off, void *buf, size_t n);
bool writefully(int fd, off_t off, const void *buf, size_t n);

void spacereset(void);
void spacenewblock(INT block);
void crumowner(typecorecrum *crum, typeblockowner *owner);
bool ownerequal(const typeblockowner *a, const typeblockowner *b);
INT ownerpack(const typeblockowner *owner, char *p);
INT ownersize(const typeblockowner *owner);
INT blocknodeoffset(typeuberrawdiskloaf *block);
bool blockowner(typeuberrawdiskloaf *block, typeblockowner *owner);
void checkblockowner(typediskloafptr p, typecorecrum *crum);
bool spaceisfresh(INT block);
void spacekillblock(typediskloafptr p);
void spacecheckpointed(void);
const char *spacestate(INT block);

#endif /* XU_COREDISK_H */
