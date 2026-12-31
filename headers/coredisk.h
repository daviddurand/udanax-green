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
 * NOTE: the checkpoint slot and the space-map blocks below are the only
 * fixed-width binary fields in enf.enf: little-endian, whatever the host,
 * read and written byte by byte with diskget32() and friends, so the file
 * is the same on every host and word size (TODO 16).  Their fields are byte
 * arrays, so that one cannot be used without a conversion.  The nodes in
 * the other blocks are packed with the humber encoding, most significant
 * byte first (docs/storage.md 2.4).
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
 * covering its range in order (8-byte signed, diskgeti64(); DISKPTRNULL:
 * nothing in that range is listed).  The slot gives the root, its level and the geometry
 * (leafspan, fanout), at most SPACEMAXLEAFSPAN and SPACEMAXFANOUT; a new
 * file gets the maximum unless a test chose smaller (spacemapgeometry()).
 * The owner of a block is not in the map: it is in the block itself.
 * (Format 6 kept a 16-byte record per block: its loaves, live bytes and
 * dead-loaf mask.)
 */
#define SPACEMAPHEADERBYTES 16
#define SPACEMAXLEAFSPAN ((NUMBYTESINLOAF - SPACEMAPHEADERBYTES) * 8)
#define SPACEMAXFANOUT ((NUMBYTESINLOAF - SPACEMAPHEADERBYTES) / 8)
typedef struct {
    unsigned char checksum[4]; /* u32: FNV-1a of the bytes after it */
    unsigned char level[4];    /* u32: 0 for a leaf */
    unsigned char first[8];    /* i64: the first block number covered */
    unsigned char data[NUMBYTESINLOAF - SPACEMAPHEADERBYTES];
} typespacemapblock;
_Static_assert(sizeof(typespacemapblock) == NUMBYTESINLOAF, "a space-map block is one block");
_Static_assert(offsetof(typespacemapblock, data) == SPACEMAPHEADERBYTES, "space-map header");
_Static_assert(SPACEMAXLEAFSPAN <= 0xFFFF && SPACEMAXFANOUT <= 0xFFFF,
               "the space-map geometry is 16 bits in the slot");

/*
 * A checkpoint slot (one per block, blocks 0 and 1): what a checkpoint
 * commits.  Opening enf.enf uses the valid slot with the higher sequence
 * number; a checkpoint writes the other one, last.  Fixed-width
 * little-endian fields (u32: unsigned 32 bits, i64: signed 64), then
 * rootbytes bytes of records: the store's node (a packed tumbler, as
 * tumblerfixedtoptr() writes it; chosen when the store was made, store.node)
 * and the apex records of the granfilade and the spanfilade (each a byte, 0
 * for none yet, 1 followed by the record as hputapex() packs it).  The
 * checksum covers the fixed fields before it and the records.
 */
#define ENFMAGIC 0x31475558u /* "XUG1" */
#define ENFFORMAT 13         /* format version of enf.enf (13: the store's node, TODO 65) */
#define SLOTHEADERBYTES 112
#define SLOTBACKUPCOPY 1u /* slot flag: written by a backup into its copy (backup.c) */
#define STOREIDBYTES 16
typedef struct {
    unsigned char magic[4];              /* u32: ENFMAGIC */
    unsigned char format[4];             /* u32: ENFFORMAT */
    unsigned char sequence[8];           /* u64: of the checkpoint; the higher valid slot wins */
    unsigned char blocksize[4];          /* u32: NUMBYTESINLOAF */
    unsigned char places[4];             /* u32: NPLACES */
    unsigned char highwater[8];          /* i64: blocks below this are in the file */
    unsigned char maproot[8];            /* i64: root block of the space map, or DISKPTRNULL */
    unsigned char maplevel[4];           /* u32: the root's level (0: a leaf) */
    unsigned char mapleafspan[2];        /* u16: blocks per leaf of the space map */
    unsigned char mapfanout[2];          /* u16: children per index block */
    unsigned char rootbytes[2];          /* u16: of roots[] used */
    unsigned char digitbits[2];          /* u16: XU_WORD_BITS, the width of a digit */
    unsigned char activesegment[8];      /* i64: the active segment (segment.h) */
    unsigned char activelength[8];       /* i64: its committed length in bytes */
    unsigned char segshift[2];           /* u16: log2 of a segment's range of stream addresses */
    unsigned char tablelevel[2];         /* u16: the segment table root's level (0: a leaf) */
    unsigned char tableroot[8];          /* i64: the segment table's root block */
    unsigned char lastrequest[8];        /* u64: the last logged request it includes (reqlog.c) */
    unsigned char storeid[STOREIDBYTES]; /* random, chosen when the store was made (backup.c) */
    unsigned char flags[4];              /* u32: SLOTBACKUPCOPY; 0 in a store's own checkpoints */
    unsigned char checksum[4];           /* u32: of the bytes before it and roots[0 .. rootbytes) */
    unsigned char roots[NUMBYTESINLOAF - SLOTHEADERBYTES];
} typecheckpointslot;
/* Fixed: with the uint64_t sequence, the slot had 4 bytes of trailing
   padding on 64-bit ABIs and none on i386, so the file differed between
   them (found by make check32: a new file was 1084 bytes there).  Its
   fields are bytes now, so it has no padding on any ABI. */
_Static_assert(offsetof(typecheckpointslot, roots) == SLOTHEADERBYTES &&
                   sizeof(typecheckpointslot) == NUMBYTESINLOAF,
               "the checkpoint slot is one block, with the same layout on every ABI");

/* The fixed fields of a checkpoint slot, decoded (diskalloc.c packs and
   unpacks them; the apex records stay in the slot's roots[]). */
typedef struct {
    uint64_t sequence;
    uint32_t blocksize;
    uint32_t places;
    uint16_t digitbits;
    uint16_t segshift;
    uint16_t tablelevel;
    int64_t tableroot;
    int64_t activesegment;
    int64_t activelength;
    int64_t highwater;
    int64_t maproot;
    uint32_t maplevel;
    uint16_t mapleafspan;
    uint16_t mapfanout;
    uint64_t lastrequest;
    unsigned char storeid[STOREIDBYTES];
    uint32_t flags;
} typecheckpoint;

/*
 * XU_BLOCK_MAX: the largest block number: what INT holds in the small build
 * (2^31 - 1), and in the ordinary one the largest whose offset in enf.enf
 * fits a 64-bit off_t.  diskalloc() refuses to go past it (XU_ELIMIT); a
 * slot or map block naming a larger one is corrupt.
 */
/* Fixed: this assumed a 64-bit off_t, but the build did not define
   _FILE_OFFSET_BITS=64, so on i386 (make check32) off_t was 32 bits: the
   (off_t)block * NUMBYTESINLOAF of disk.c, diskspace.c and diskalloc.c
   overflowed (undefined behaviour) once enf.enf passed 2 GiB -- block 2^20
   at 2 KB, in the small build as in the ordinary one -- so blocks were
   read and written at wrong offsets (or the calls failed).  The Makefile
   defines _FILE_OFFSET_BITS=64, and a platform whose off_t is still
   narrower does not compile. */
_Static_assert(sizeof(off_t) >= 8, "off_t must be 64 bits (_FILE_OFFSET_BITS=64)");
#define XU_BLOCK_MAX                                                                               \
    ((INT)((uint64_t)XU_INT_MAX < (uint64_t)INT64_MAX / NUMBYTESINLOAF                             \
               ? (uint64_t)XU_INT_MAX                                                              \
               : (uint64_t)INT64_MAX / NUMBYTESINLOAF))

extern int varcrums; /* defined in entexit.c (was a tentative definition here) */

/*
 * The fixed-width fields of enf.enf (the checkpoint slots and the space-map
 * blocks) are little-endian on every host (TODO 16): diskput16/32/64() store
 * a value at p, low byte first, and diskget16/32/64() read one back;
 * diskputi64() and diskgeti64() are the same for a signed 64-bit value (two's
 * complement, converted without implementation-defined casts).  Compilers
 * turn these into plain loads and stores on little-endian hosts.  (Until
 * TODO 16 the file was in host byte order, and diskhtonl()/diskntohl(),
 * originally htonl()/ntohl() shadowing the socket functions, were
 * identities.)
 */
static inline void diskput16(unsigned char *p, uint16_t v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}
static inline void diskput32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}
static inline void diskput64(unsigned char *p, uint64_t v) {
    diskput32(p, (uint32_t)v);
    diskput32(p + 4, (uint32_t)(v >> 32));
}
static inline uint16_t diskget16(const unsigned char *p) {
    return (uint16_t)(p[0] | (unsigned)p[1] << 8);
}
static inline uint32_t diskget32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static inline uint64_t diskget64(const unsigned char *p) {
    return (uint64_t)diskget32(p) | (uint64_t)diskget32(p + 4) << 32;
}
static inline void diskputi64(unsigned char *p, int64_t v) {
    diskput64(p, (uint64_t)v); /* well defined: modulo 2^64 */
}
static inline int64_t diskgeti64(const unsigned char *p) {
    uint64_t u = diskget64(p);

    return u <= INT64_MAX ? (int64_t)u : -(int64_t)(UINT64_MAX - u) - 1;
}

/* Crash injection for tests (disk.c): when diskwritelimit is >= 0, that
   many more writes to enf.enf are done and the next one ends the process
   at once with _exit(diskcrashstatus), as a crash would.  -1 (the default):
   no limit.  diskwriteobserver, if set, is told the number of every block
   written (tests). */
extern INT diskwritelimit;
extern int diskcrashstatus;
extern void (*diskwriteobserver)(typediskloafptrdigit block);
void diskwritehook(typediskloafptrdigit block);

/* cashedisk.c */
void actuallyreadrawloaffromhash(typeuberrawdiskloaf *loafptr, typediskloafptrdigit blocknumber);
void writethruhash(typeuberrawdiskloaf *loafptr, typediskloafptrdigit blocknumber);
void removefromhash(typediskloafptrdigit blocknumber);
void addtohash(typeuberrawdiskloaf *loafptr, typediskloafptrdigit blocknumber);
void writedirtyblock(typeuberrawdiskloaf *loafptr, typediskloafptrdigit blocknumber);
void forgetdirtyblock(typediskloafptrdigit blocknumber);
INT dirtyblockcount(void);
void flushdirtyblocks(void);

/* corediskin.c, corediskout.c: apex records (typeapexrecord, enf.h) */
void inorglinternal(typecbc *granorglptr, typeuberrawdiskloaf *crumptr);
void hgetapex(typepackreader *r, typeapexrecord *apex);
void hputapex(const typeapexrecord *apex, char **pp);
INT apexpackedsize(const typeapexrecord *apex, bool exact);

/* disk.c */
char *readnodeblock(typeuberrawdiskloaf *block, typediskloafptr diskptr);
typediskloafptr writenewnode(typeuberrawdiskloaf *block);
void actuallyreadrawloaf(typeuberrawdiskloaf *loafptr, typediskloafptrdigit blocknumber);
void actuallywriteloaf(typeuberrawdiskloaf *loafptr, typediskloafptrdigit diskblocknumber);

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
void spacemapread(int fd, const typecheckpoint *slot);
void spacemapwrite(int fd, typecheckpoint *slot);
void spacemapgeometry(INT leafspan, INT fanout);
INT spacemapwrites(void);
INT spacemaplevel(void);
void checkspacemap(int fd);
typediskloafptrdigit diskhighwater(void);
uint64_t sonptrbound(typediskloafptrdigit high);
INT sonptrbytes(void);
void diskfreeextents(void (*fn)(INT length, void *arg), void *arg);
uint32_t enfchecksum(const void *p, size_t n);
void storeidstring(const unsigned char *id, char *buf);
const unsigned char *diskstoreid(void);
void checkstorenode(void);
const tumbler *diskstorenode(void);
unsigned char *diskinusecopy(INT *size, typediskloafptrdigit *highwater);
void diskreadonly(int fd);
void diskrestored(int fd);
uint32_t slotchecksum(const typecheckpointslot *slot);
bool readfully(int fd, off_t off, void *buf, size_t n);
bool writefully(int fd, off_t off, const void *buf, size_t n);
/* Make what has been written to fd durable (F_FULLFSYNC where there is one;
   none with disk.unsafe_nosync): enf.enf, the request log. */
void syncfile(int fd);

void spacereset(void);
void spacenewblock(typediskloafptrdigit block);
void crumowner(typecorecrum *crum, typeblockowner *owner);
bool ownerequal(const typeblockowner *a, const typeblockowner *b);
INT ownerpack(const typeblockowner *owner, char *p);
INT ownersize(const typeblockowner *owner);
INT blocknodeoffset(typeuberrawdiskloaf *block);
bool blockowner(typeuberrawdiskloaf *block, typeblockowner *owner);
void checkblockowner(typediskloafptr p, typecorecrum *crum);
bool spaceisfresh(typediskloafptrdigit block);
void spacekillblock(typediskloafptr p);
void spacecheckpointed(void);
const char *spacestate(typediskloafptrdigit block);

#endif /* XU_COREDISK_H */
