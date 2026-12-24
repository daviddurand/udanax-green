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
    SINT refcount; /* for subtree sharing, */
                   /* disk garbage collecting */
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

#define NUMDISKBLOCKSINLOAF 1 /*((sizeof(typeuberdiskloaf) +XUBUFSIZ -1)/XUBUFSIZ) */

#define NUMBYTESINLOAF ((NUMDISKBLOCKSINLOAF) * XUBUFSIZ)
typedef union unionuberrawdiskloaf {
    typeuberdiskloaffake xuberdiskloaf;
    char rawdiskloaf[NUMBYTESINLOAF];
} typeuberrawdiskloaf;

#define MAXTHINGIESINLOAF                                                                          \
    9 /*((1024-sizeof(struct structdiskloafhedr))/sizeof(struct structduc)) // change these numbers //*/

#define NUMLOAFSOFBITMAP 50
#define BITMAPSIZE (NUMBYTESINLOAF * NUMLOAFSOFBITMAP - (sizeof(unsigned) + sizeof(bool)))

struct structdiskheader {
    unsigned filesize;       /* number of last allocated block */
    char bitmap[BITMAPSIZE]; /* bit set for each free block */
};
/* the free-space bitmap; was a tentative definition in this header, now
   defined in diskalloc.c */
extern struct structdiskheader diskheader;

/*
 * Layout of enf.enf: blocks 0 and 1 are the two checkpoint slots; the
 * bitmap (diskheader) starts at block BITMAPDISKLOCATION and fills
 * NUMDISKLOAFSINHEADER blocks; the partial-free table starts at
 * PARTIALFREEDISKLOCATION.  The granfilade and spanfilade roots are
 * ordinary loaves, found through the checkpoint slot.
 */
#define BITMAPDISKLOCATION 2
#define NUMDISKLOAFSINHEADER (sizeof(diskheader) / NUMBYTESINLOAF + 1)
#define PARTIALFREEDISKLOCATION (BITMAPDISKLOCATION + NUMDISKLOAFSINHEADER)

/*
 * A checkpoint slot (one per block, blocks 0 and 1): what a checkpoint
 * commits.  Opening enf.enf uses the valid slot with the higher sequence
 * number; a checkpoint writes the other one, last.  Raw fixed-width
 * fields (host byte order, like the rest of the file).
 */
#define ENFMAGIC 0x31475558u /* "XUG1" */
#define ENFFORMAT 2          /* format version of enf.enf */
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
    uint32_t checksum; /* of all the bytes before it */
} typecheckpointslot;
_Static_assert(sizeof(typecheckpointslot) <= NUMBYTESINLOAF, "a checkpoint slot must fit a block");

/* The roots of the committed (or being committed) enfilades, and the
   sequence number of the last checkpoint (diskalloc.c). */
extern typediskloafptr granfroot, spanfroot;
extern uint64_t checkpointsequence;

/*
 * The partial-free-space table is stored on disk as raw structs (starting
 * at PARTIALFREEDISKLOCATION), so its fields have fixed widths: the same
 * enf.enf works with either XU_WORD_BITS.  (They were INT, which made the
 * table -- and so the file -- depend on the word size.)
 */
typedef struct {
    int32_t partialdiskblocknumber;
    unsigned short freespaceinloaf;
    SINT moreallignmentdummy;
} freediskentry;

#define NFREEENTRYS ((NUMBYTESINLOAF - sizeof(freediskentry)) / (sizeof(freediskentry)))
typedef struct {
    int32_t nextdiskblocknumber;
    int32_t numberofentrysinthisblock;
    freediskentry freeentryarray[NFREEENTRYS];
} freediskarray;
_Static_assert(sizeof(freediskentry) == 8, "on-disk free-space entry must be 8 bytes");
_Static_assert(sizeof(freediskarray) <= NUMBYTESINLOAF, "free-space table block must fit a block");

extern int varcrums; /* defined in entexit.c (was a tentative definition here) */

#define hgetfromloaf(ip, lp) (*(ip) = intof((humber)lp), (lp) = ((char *)lp) + lengthof((humber)lp))

/* Size of the block header described above typeuberdiskloaf. */
#define SIZEOFUBERDISKHEADER 6
/* The most a block can hold of packed loaves (1018 bytes): the largest loaf
   that can be stored. */
#define MAXUNTERLOAFSPACE ((INT)(NUMBYTESINLOAF - SIZEOFUBERDISKHEADER))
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
   no limit. */
extern INT diskwritelimit;
extern int diskcrashstatus;
void diskwritehook(void);

/* cashedisk.c */
void actuallyreadrawloaffromhash(typeuberrawdiskloaf *loafptr, INT blocknumber);
void writethruhash(typeuberrawdiskloaf *loafptr, INT blocknumber);
void removefromhash(INT blocknumber);
void addtohash(typeuberrawdiskloaf *loafptr, INT blocknumber);

/* corediskin.c */
typediskloaf *lookinsideloaffor(INT insidenumber, typediskloaf *uloafptr);
void inorglinternal(typecbc *granorglptr, typeuberrawdiskloaf *crumptr);

/* corediskout.c */
void deletefullcrumandgarbageddescendents(typediskloafptr diskptr, bool deletefullcrumflag,
                                          typediskloaf *loafp, typediskloafptr newdiskptr);
void deletewithgarbageddescendents(typediskloafptr diskptr, typecuc *father,
                                   bool deletefullcrumflag);

/* disk.c */
INT changeunterrefcount(typediskloaf *wholeloafp, char *originalloafp, INT delta);
void readloaf(typediskloaf *loafptr, typediskloafptr diskptr);
void actuallyreadrawloaf(typeuberrawdiskloaf *loafptr, INT blocknumber);
void writeloaf(typediskloaf *loafptr, typediskloafptr diskptr, INT newloaf);
void actuallywriteloaf(typeuberrawdiskloaf *loafptr, INT diskblocknumber);

/* multiloaf.c */
void dumpfreediskentry(freediskentry *ptr);
void addtofreediskstructures(freediskentry *diskentry);
void changefreediskstructures(freediskentry *diskentry, INT newsize);
freediskentry *findfreeenoughloafinbucket(INT size);
void deletefromfreediskstructures(freediskentry *diskentry);
INT deallocateinloaf(typeuberdiskloaf *loafp, INT insidediskblocknumber);
int findandallocateinsidediskblocknumber(INT diskblocknumber, INT size, typeuberdiskloaf *loafp);
INT numberofliveunterloafs(typeuberdiskloaf *loafp);
char *findinsideloaf(typeuberdiskloaf *loafp, INT ninsideloaf);
char *findendofunterloafs(typeuberdiskloaf *loafp);
UINT unterloafsize(char *lp, char *end);
void removefromfreediskstructures(INT diskblocknumber);
void adjustfreespaceinblock(INT diskblocknumber, INT delta);

#endif /* XU_COREDISK_H */
