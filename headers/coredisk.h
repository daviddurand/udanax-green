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
 * NOTE: some of the structures below (the file header, the block header and
 * the partial-free-space table) are written to the disk file (enf.enf) as
 * raw bytes.  Their fields have fixed widths, so the format does not depend
 * on XU_WORD_BITS, but it does depend on byte order and struct layout.
 * Everything else is packed into blocks using the humber encoding.
 */

/* typediskloafhedr */
typedef struct structdiskloafhedr {
    INT sizeofthisloaf;
    SINT /*bool*/ isapex; /* TRUE if this is top of orgl */
    SINT height;          /* if == 0, then dbcloaf */
    SINT denftype;        /* GRAN, SPAN, POOM */
    SINT numberofcrums;
    SINT allignmentdummy;
} typediskloafhedr;

/* typeduc */ /* disk upper crum */
typedef struct structduc {
    typewid dwid;
    typedsp ddsp;
    typediskloafptr sonloafptr;
} typeduc;

/* typedbc */ /* disk bottom crum = loaf */
typedef struct structdbc {
    /**/ typediskloafhedr xdbchedr; /**/
    typewid dbcwid;
    typedsp dbcdsp;
    typebottomcruminfo dinfo;
} typedbc;
#define typedbcloaf struct structdbc

/* type2ddbc */ /* disk bottom crum = loaf */
typedef struct struct2ddbc {
    /* */ typediskloafhedr xdbchedr; /**/
    typewid dbcwid;
    typedsp dbcdsp;
    type2dbottomcruminfo d2dinfo;
} type2ddbc;

/* type2ddbcloaf */ /* disk upper loaf */
typedef struct struct2ddbcloaf {
    typediskloafhedr x2ddbcloafhedr;
    type2ddbc d2dbcarray[MAX2DBCINLOAF];
} type2ddbcloaf;

/* typeducloaf */ /* disk upper loaf */
typedef struct structducloaf {
    typediskloafhedr xducloafhedr;
    typeduc ducarray[MAXUCINLOAF];
} typeducloaf;

/* typediskloaf */
typedef union uniondiskloaf {
    typeducloaf xducloaf;
    typedbcloaf xdbcloaf;
    type2ddbcloaf x2ddbcloaf;
} typediskloaf;

/*
 * The first SIZEOFUBERDISKHEADER (6) bytes of every disk block are a 4-byte
 * version number followed by a 2-byte count of the loaves packed into the
 * block; the packed loaves start at byte 6 (the code uses "+ 6" directly).
 * versiondisknumber was INT, which made the header 8+2 bytes when
 * XU_WORD_BITS == 64 and overlapped the packed data; it is now always 32
 * bits so the layout is the same for every configuration.
 */
typedef struct structuberdiskloaf {
    int32_t versiondisknumber;
    unsigned short numberofunterloafs;
    SINT anoherallignmentdummy;
    typediskloaf fakepartialuberloaf;
} typeuberdiskloaf;

typedef struct structuberdiskloaffake {
    int32_t versiondisknumber;
    unsigned short numberofunterloafs;
    SINT yetanotherallignmentdummy;
    INT fakepartialuberloaf;
} typeuberdiskloaffake;

/* typediskcrum */
typedef union uniondiskcrum {
    typeduc xduc;
    typedbc xdbc;
    type2ddbc x2ddbc;
    typeducloaf xducloaf;
    typedbcloaf xdbcloaf;
    type2ddbcloaf x2ddbcloaf;
} typediskcrum;

/* typefreediskloaf inverse crum for disk freeing */
typedef struct structfreediskloaf {
    struct structfreediskloaf *nextloaftofree;
    struct structfreediskloaf *sonloaftofree;
    typediskloafptr freeloafptr;
} typefreediskloaf;

/* NUMDISKBLOCKSINLOAF, NUMBYTESINLOAF and the other sizes: diskformat.h */
typedef union unionuberrawdiskloaf {
    typeuberdiskloaffake xuberdiskloaf;
    char rawdiskloaf[NUMBYTESINLOAF];
} typeuberrawdiskloaf;

/*
 * Layout of enf.enf: blocks 0 and 1 are the two checkpoint slots;
 * everything else -- loaves and the blocks of the space map -- is
 * allocated from block FIRSTDATABLOCK up.  The slot names the granfilade
 * and spanfilade roots (ordinary loaves) and the root of the space map:
 * the blocks in use, each with its loaves, dead loaves and live bytes
 * (diskspace.c).  A block below the high-water mark that the map does not
 * list is free.
 */
#define FIRSTDATABLOCK 2

/*
 * The space map (format 6) is a radix tree of map blocks, copied on write
 * like loaves: a checkpoint writes only the leaves that changed and their
 * paths to the root, into new blocks (docs/storage.md, TODO 32).
 *
 * A leaf (level 0) covers `leafspan` consecutive block numbers from
 * `first`, a multiple of leafspan, with a record of SPACERECORDBYTES per
 * block: the number of loaves (0: the map does not list the block), the
 * live bytes (2 bytes, low byte first) and the dead-loaf mask (bit i % 8
 * of byte i / 8: loaf i is dead).  An index block at level n has up to
 * `fanout` children, the blocks of the level n-1 nodes covering its range
 * in order (int32_t, DISKPTRNULL: nothing in that range is listed).  The
 * slot gives the root, its level and the geometry (leafspan, fanout), at
 * most SPACEMAXLEAFSPAN and SPACEMAXFANOUT; a new file gets the maximum
 * unless a test chose smaller (spacemapgeometry()).  The owner of a block
 * is not in the map: it is in the block's header.
 */
#define SPACEMAPHEADERBYTES 12
#define SPACERECORDBYTES (3 + (MAXLOAVESPERBLOCK + 7) / 8)
#define SPACEMAXLEAFSPAN ((NUMBYTESINLOAF - SPACEMAPHEADERBYTES) / SPACERECORDBYTES)
#define SPACEMAXFANOUT ((NUMBYTESINLOAF - SPACEMAPHEADERBYTES) / 4)
typedef struct {
    uint32_t checksum; /* FNV-1a of the bytes after it */
    uint32_t level;    /* 0: a leaf */
    int32_t first;     /* the first block number covered */
    unsigned char data[NUMBYTESINLOAF - SPACEMAPHEADERBYTES];
} typespacemapblock;
_Static_assert(sizeof(typespacemapblock) == NUMBYTESINLOAF, "a space-map block is one block");
_Static_assert(offsetof(typespacemapblock, data) == SPACEMAPHEADERBYTES, "space-map header");
_Static_assert(NUMBYTESINLOAF <= 0xFFFF, "live bytes are 2 bytes in a space-map record");
_Static_assert(MAXLOAVESPERBLOCK <= 0xFF, "the loaf count is 1 byte in a space-map record");
_Static_assert(SPACEMAXLEAFSPAN <= 0xFFFF && SPACEMAXFANOUT <= 0xFFFF,
               "the space-map geometry is 16 bits in the slot");

/*
 * A checkpoint slot (one per block, blocks 0 and 1): what a checkpoint
 * commits.  Opening enf.enf uses the valid slot with the higher sequence
 * number; a checkpoint writes the other one, last.  Raw fixed-width
 * fields (host byte order, like the rest of the file).
 */
#define ENFMAGIC 0x31475558u /* "XUG1" */
#define ENFFORMAT 6          /* format version of enf.enf (6: the paged space map) */
typedef struct {
    uint32_t magic;     /* ENFMAGIC */
    uint32_t format;    /* ENFFORMAT */
    uint64_t sequence;  /* of the checkpoint; the higher valid slot wins */
    uint32_t blocksize; /* NUMBYTESINLOAF */
    uint32_t places;    /* NPLACES */
    int32_t granfblock; /* granfilade root loaf, or DISKPTRNULL: none yet */
    int32_t granfinside;
    int32_t spanfblock; /* spanfilade root loaf, or DISKPTRNULL */
    int32_t spanfinside;
    int32_t highwater;    /* blocks below this are in the file */
    int32_t maproot;      /* root block of the space map, or DISKPTRNULL */
    uint32_t maplevel;    /* the root's level (0: a leaf) */
    uint16_t mapleafspan; /* blocks per leaf of the space map */
    uint16_t mapfanout;   /* children per index block */
    uint32_t unused;      /* zero; makes the size 64 on every ABI */
    uint32_t checksum;    /* of all the bytes before it */
} typecheckpointslot;
/* Fixed: with the uint64_t sequence, the slot had 4 bytes of trailing
   padding on 64-bit ABIs and none on i386, so the file differed between
   them (found by make check32: a new file was 1084 bytes there). */
_Static_assert(sizeof(typecheckpointslot) == 64,
               "the checkpoint slot has the same layout on every ABI");
_Static_assert(sizeof(typecheckpointslot) <= NUMBYTESINLOAF, "a checkpoint slot must fit a block");

/* The roots of the committed (or being committed) enfilades, and the
   sequence number of the last checkpoint (diskalloc.c). */
extern typediskloafptr granfroot, spanfroot;
extern uint64_t checkpointsequence;

/* An entry of the in-memory partial-free tables (multiloaf.c): a fresh
   block with room for more loaves.  (Its fields are still in disk byte
   order, from when the table was saved in enf.enf.) */
typedef struct {
    int32_t partialdiskblocknumber;
    unsigned short freespaceinloaf;
    SINT moreallignmentdummy;
} freediskentry;

extern int varcrums; /* defined in entexit.c (was a tentative definition here) */

#define hgetfromloaf(ip, lp) (*(ip) = intof((humber)lp), (lp) = ((char *)lp) + lengthof((humber)lp))

/* SIZEOFUBERDISKHEADER, MAXUNTERLOAFSPACE: diskformat.h */
_Static_assert(GRANTEXTLENGTH + 64 <= MAXUNTERLOAFSPACE,
               "a text crum of GRANTEXTLENGTH bytes, with a short address, must fit a block");
_Static_assert(offsetof(typeuberdiskloaffake, numberofunterloafs) == 4 &&
                   offsetof(typeuberdiskloaffake, numberofunterloafs) +
                           sizeof(((typeuberdiskloaffake *)0)->numberofunterloafs) ==
                       SIZEOFUBERDISKHEADER,
               "on-disk block header layout must be 4-byte version + 2-byte count");

/*
 * Byte-order conversion for values stored on disk.  These were originally
 * named htonl/htons/ntohl/ntohs (and shadowed the socket functions of the
 * same name); they are identity operations, i.e. the disk file is in host
 * byte order.  Renamed so they no longer collide with <arpa/inet.h>.
 * REVIEW(c17): the 16-bit versions cast to (short), i.e. sign-extend, while
 * the fields they are used on are unsigned short.
 */
#define diskhtonl(x) (x)
#define diskhtons(x) ((short)x)
#define diskntohl(x) (x)
#define diskntohs(x) ((short)x)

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

/* corediskin.c */
typediskloaf *lookinsideloaffor(INT insidenumber, typediskloaf *uloafptr);
void inorglinternal(typecbc *granorglptr, typeuberrawdiskloaf *crumptr);

/* corediskout.c */

/* disk.c */
void readloaf(typediskloaf *loafptr, typediskloafptr diskptr);
void actuallyreadrawloaf(typeuberrawdiskloaf *loafptr, INT blocknumber);
void writeloaf(typediskloaf *loafptr, typediskloafptr diskptr, INT newloaf);
void actuallywriteloaf(typeuberrawdiskloaf *loafptr, INT diskblocknumber);

/* multiloaf.c */
void dumpfreediskentry(freediskentry *ptr);
void addtofreediskstructures(freediskentry *diskentry);
void changefreediskstructures(freediskentry *diskentry, INT newsize);
/* The owner of a block (diskspace.c): the granfilade, the spanfilade, or
   the document whose POOM the loaves belong to.  Recorded in the block's
   header (after the version and the loaf count), so the file says which
   tree each block is part of. */
enum { OWNERGRANF = 1, OWNERSPANF = 2, OWNERDOCUMENT = 3 };
typedef struct {
    INT kind;    /* OWNERGRANF, OWNERSPANF or OWNERDOCUMENT */
    tumbler doc; /* OWNERDOCUMENT: the document's address */
} typeblockowner;

freediskentry *findfreeenoughloafinbucket(INT size, const typeblockowner *owner);
typediskloafptr partialdiskalloc(INT size, const typeblockowner *owner, INT *newloafp);
void deletefromfreediskstructures(freediskentry *diskentry);
INT deallocateinloaf(typeuberdiskloaf *loafp, INT insidediskblocknumber);
int findandallocateinsidediskblocknumber(INT diskblocknumber, INT size, typeuberdiskloaf *loafp);
INT numberofliveunterloafs(typeuberdiskloaf *loafp);
char *findinsideloaf(typeuberdiskloaf *loafp, INT ninsideloaf);
char *findendofunterloafs(typeuberdiskloaf *loafp);
UINT unterloafsize(char *lp, char *end);
void removefromfreediskstructures(INT diskblocknumber);
void adjustfreespaceinblock(INT diskblocknumber, INT delta);
void emptyfreediskstructures(void);

/* diskspace.c: which blocks are fresh, and which loaves are dead */
bool diskmarkinuse(INT n);
INT diskblocksinuse(void);
void spacesweepstart(void);
void spacereach(typediskloafptr p, const typeblockowner *owner);
INT spacesweepunreached(INT *blocks);
INT spacedistinctowners(void);
INT sweepdisk(INT *unreached, INT *unreachedblocks);
void spacemapnew(void);
void spacemapread(int fd, const typecheckpointslot *slot);
void spacemapwrite(int fd, typecheckpointslot *slot);
void spacemapgeometry(INT leafspan, INT fanout);
INT spacemapwrites(void);
INT spacemaplevel(void);
void checkspacemap(int fd);
INT diskhighwater(void);
uint32_t enfchecksum(const void *p, size_t n);
bool readfully(int fd, off_t off, void *buf, size_t n);
bool writefully(int fd, off_t off, const void *buf, size_t n);

void spacereset(void);
void spacenewloaf(typediskloafptr p, INT size, bool newblock, const typeblockowner *owner);
bool spaceownedby(INT block, const typeblockowner *owner);
void crumowner(typecorecrum *crum, typeblockowner *owner);
bool ownerequal(const typeblockowner *a, const typeblockowner *b);
INT ownersize(const typeblockowner *owner);
INT blockstart(typeuberdiskloaf *block, const typeblockowner *owner);
void spaceowner(INT block, typeblockowner *owner);
INT blockloavesoffset(typeuberdiskloaf *block);
bool blockowner(typeuberdiskloaf *block, typeblockowner *owner);
void checkloafowner(typediskloafptr p, typecorecrum *crum);
bool spaceisfresh(INT block);
void spacekillloaf(typediskloafptr p);
void spacecheckpointed(void);
const char *spacestate(INT block, INT *liveloaves, INT *livebytes);

#endif /* XU_COREDISK_H */
