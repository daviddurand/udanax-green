/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/* enf.h */
/* general enfilade header file - expects common.h to have been included */
#ifndef XU_ENF_H
#define XU_ENF_H

#include "common.h"

/* wid and dsp index for gr */
#define WIDTH 0

/* wid and dsp indexes for sp */
#define ORGLRANGE 0
#define SPANRANGE 1

/* wid and dsp indexes for pm */
#define I 0
#define V 1

#define DSPSIZEGR 1
#define WIDSIZEGR 1
#define DSPSIZESP 2
#define WIDSIZESP 2
#define DSPSIZEPM 2
#define WIDSIZEPM 2

/*
**        Note that dsp's of gr are not stored on crums
**          themselves, but are discovered thru tree walking
**
**                    wid             dsp
**         -----------------------------------------
**        |
**   gr:  |           WIDTH           WIDTH
**        |
**   sp:  |         ORGLRANGE         ORGLRANGE
**        |           SPANRANGE         SPANRANGE
**        |
**   pm:  |             I                     I
**        |               V                     V
**        |
*/

#define MAXLOXIZE 2

struct structwid {
    tumbler dsas[MAXLOXIZE];
};
typedef struct structwid typewid;
typedef typewid typedsp;
typedef typewid typewisp;

/*  wid & dsp */
#define movewisp(A, B) movmem((A), (B), sizeof(typewisp))
/*#define movewisp(A,B)  ((typewisp)(*(B))) = ((typewisp)(*(A)))*/
#define widsize(A) ((A) == GRAN ? WIDSIZEGR : ((A) == SPAN ? WIDSIZESP : WIDSIZEPM))
#define dspsize(A) ((A) == GRAN ? DSPSIZEGR : ((A) == SPAN ? DSPSIZESP : DSPSIZEPM))

/*#define moveinfo(A,B) ((typebottomcruminfo)(*(B))) = ((typebottomcruminfo)(*(A)))*/
/*#define move2dinfo(A,B) ((type2dbottomcruminfo)(*(B))) = ((type2dbottomcruminfo)(*(A)))*/

#define GRAN 1
#define POOM 2
#define SPAN 3

/* A block number of enf.enf: FIRSTDATABLOCK .. XU_BLOCK_MAX (coredisk.h),
   or DISKPTRNULL / DISKPTRINLINE.  INT wide: 64 bits in the ordinary build,
   32 in the small one (WORD_BITS=32); 64 bits in the slot and the space map
   whatever the build (TODO 42). */
typedef INT typediskloafptrdigit;

/* A disk pointer: the block holding a node (docs/storage.md 2.4).  (It
   was a block and the index of a loaf inside it, until TODO 36b.) */
typedef struct disktypeloafstruct {
    typediskloafptrdigit diskblocknumber;
} typediskloafptr;

#define DISKPTRNULL -1 /* invalid disk pointer */
/* The sons of a POOM apex are not in a block but inline in the apex record
   in its orgl crum (typeapexrecord; TODO 41, docs/storage.md 2.4). */
#define DISKPTRINLINE -2

/* The fan-out (SONSPAYLOAD, by bytes): diskformat.h */

#define GRANNULL 0
#define GRANTEXT 1
#define GRANORGL 2
#define GRANCLEARLYILLEGALINFO 42

/* typegrantext: the content of a granfilade text crum, an extent: its
   textlength bytes are in the segment files from stream address streamaddr
   on (segment.h, TODO 43).  The crum holds no bytes.  (Until TODO 43 it held
   them, at most GRANTEXTLENGTH, the most that fitted a node, in its own
   allocation; before TODO 36b in an array of that size, whatever its
   length.) */
typedef struct structgrantext {
    int64_t streamaddr; /* typestreamaddr */
    INT textlength;
} typegrantext;

/*
 * typeapexrecord: an apex as its father records it (docs/storage.md 2.4,
 * TODO 36b) -- a POOM's apex in its orgl crum in the granfilade, the
 * granfilade's and the spanfilade's in the checkpoint slot (granfroot,
 * spanfroot): its height, enftype, wid and dsp and the block of its sons
 * (DISKPTRNULL: never written).  An apex has no block of its own.  On disk
 * it is packed as the height, the dsp and wid tumblers and the son block
 * (hputapex(), corediskout.c); the enftype is the father's to know.
 * A small POOM's apex node is inline instead (TODO 41): sonorigin is
 * DISKPTRINLINE and inlinenode holds the node's inlinebytes bytes as
 * packnode() packs a node, without the block owner -- the orgl crum's own
 * allocation or part of its node's slab (crumapexsetinline(), credel.c).
 * Otherwise inlinenode is NULL and inlinebytes 0.
 */
typedef struct structapexrecord {
    INT height;
    INT enftype;
    typewid cwid;
    typedsp cdsp;
    typediskloafptr sonorigin;
    char *inlinenode;
    unsigned inlinebytes;
} typeapexrecord;

/* typegranorgl: an orgl crum of the granfilade.  apex is its POOM's apex
   record as of the last checkpoint that wrote it (NULL until one has: a
   new document), the crum's own allocation (crumapexrecord(), credel.c);
   orglptr is the POOM's apex crum when it is in memory (orglincore).
   (Until TODO 36b the apex had a loaf of its own, and the orgl crum kept
   its disk pointer, diskorglptr.) */
typedef struct structgranorgl {
    struct structcuc *orglptr;
    typeapexrecord *apex;
    bool orglincore;
} typegranorgl;

/* typegranstuff */
typedef union uniongranstuff {
    typegrantext textstuff;
    typegranorgl orglstuff;
} typegranstuff;

/* typegranbottomcruminfo */
typedef struct structgranbottomcruminfo {
    typegranstuff granstuff;
    INT infotype;
} typegranbottomcruminfo;

/* type2dbottomcruminfo */
typedef struct struct2dbottomcruminfo {
    tumbler homedoc;
} type2dbottomcruminfo;
#define move2dinfo(A, B) movmem((A), (B), sizeof(type2dbottomcruminfo))

/* typebottomcruminfo */
typedef union unionbottomcruminfo {
    typegranbottomcruminfo granbottomcruminfo;
    type2dbottomcruminfo x2dbottomcruminfo;
} typebottomcruminfo;
/* (moveinfo() copied the whole union; a granfilade crum's cinfo is a
   typegranbottomcruminfo, smaller than the union now that its text is not
   an array, so it is copied by assignment.) */

/* enf stuff */

/* typecorecrumhedr */
struct structcorecrumhedr {
    bool isapex BIT; /* TRUE if this is the fullcrum */
    SINT height;     /* 0 => this is bottom crum */
    SINT cenftype;   /* GRAN, SPAN, or POOM */
    bool modified BIT;
    bool isleftmost BIT; /* whether I'm leftmost sibling */
    struct structcorecrumhedr *nextcrum, *prevcrum;
    /* doubly linked circular list of */
    /*   all corecrums for grim reaping */
    bool reserved;      /* protected from the grim reaper (reserve()) */
    uint32_t changedin; /* the request that last changed it (crumchanged()) */
    struct structcorecrumhedr *leftbroorfather;
    /* if it is NULL then this is fullcrum */
    /* father if leftmost, else leftbro */
    struct structcorecrumhedr *rightbro;
    /* if none, this == NULL */
    typewid cwid;
    typedsp cdsp;
};
typedef struct structcorecrumhedr typecorecrumhedr;
typedef typecorecrumhedr typecorecrum;

/* typecuc */ /* core upper crum */
struct structcuc {
    /*        typecorecrumhedr        xcorecrumhedr;*/
    bool isapex BIT; /* TRUE if this is the fullcrum */
    SINT height;     /* 0 => this is bottom crum */
    SINT cenftype;   /* GRAN, SPAN, or POOM */
    bool modified BIT;
    bool isleftmost BIT; /* whether I'm leftmost sibling */
    typecorecrum *nextcrum, *prevcrum;
    /* doubly linked circular list of */
    /*   all corecrums for grim reaping */
    bool reserved;      /* protected from the grim reaper (reserve()) */
    uint32_t changedin; /* the request that last changed it (crumchanged()) */
    typecorecrum *leftbroorfather;
    /* if it is NULL then this is fullcrum */
    /* father if leftmost, else leftbro */
    typecorecrum *rightbro;
    /* if none, this == NULL */
    typewid cwid;
    typedsp cdsp;

    /*bottom of hedr*/
    typediskloafptr sonorigin;
    /* if son didn't come from disk, this should */
    /* be DISKPTRNULL */
    typecorecrum *leftson;
    /* if no sons in core this == NULL */
    INT numberofsons;

    /* The grim reaper's unit is a node: the sons of an upper crum (for a
       POOM apex, its whole orgl), kept here in the father (credel.c,
       docs/storage.md 2.8). */
    struct structcuc *nodenext, *nodeprev; /* on the reaper's candidate list
                                              (circular); NULL if not on it */
    INT busysons;                          /* sons with something in memory below them (sons, or
                        an orgl): a node is a candidate only at 0 */
    bool referenced;                       /* descended into since the reaper's clock last passed */
    /* sonsbytes() of a 2D crum, kept (TODO 69): -1 when not known, and
       the sonptrbytes() it was computed with; forgotten (sonschanged(),
       genf.c) whenever the crum is marked modified or gains or loses a
       son. */
    INT keptsonsbytes;
    INT keptptrbytes;
};
typedef struct structcuc typecuc;

/* typecbc */ /* core bottom crum */
struct structcbc {
    /*        typecorecrumhedr        xcorecrumhedr;*/
    bool isapex BIT; /* TRUE if this is the fullcrum */
    SINT height;     /* 0 => this is bottom crum */
    SINT cenftype;   /* GRAN, SPAN, or POOM */
    bool modified BIT;
    bool isleftmost BIT; /* whether I'm leftmost sibling */
    typecorecrum *nextcrum, *prevcrum;
    /* doubly linked circular list of */
    /*   all corecrums for grim reaping */
    bool reserved;      /* protected from the grim reaper (reserve()) */
    uint32_t changedin; /* the request that last changed it (crumchanged()) */
    typecorecrum *leftbroorfather;
    /* if it is NULL then this is fullcrum */
    /* father if leftmost, else leftbro */
    typecorecrum *rightbro;
    /* if none, this == NULL */
    typewid cwid;
    typedsp cdsp;
    /*bottom of hedr*/
    typegranbottomcruminfo cinfo;
};
typedef struct structcbc typecbc;
/* type2dcbc */ /* 2d core bottom crum */
struct struct2dcbc {
    /*        typecorecrumhedr        xcorecrumhedr;*/
    bool isapex BIT; /* TRUE if this is the fullcrum */
    SINT height;     /* 0 => this is bottom crum */
    SINT cenftype;   /* GRAN, SPAN, or POOM */
    bool modified BIT;
    bool isleftmost BIT; /* whether I'm leftmost sibling */
    typecorecrum *nextcrum, *prevcrum;
    /* doubly linked circular list of */
    /*   all corecrums for grim reaping */
    bool reserved;      /* protected from the grim reaper (reserve()) */
    uint32_t changedin; /* the request that last changed it (crumchanged()) */
    typecorecrum *leftbroorfather;
    /* if it is NULL then this is fullcrum */
    /* father if leftmost, else leftbro */
    typecorecrum *rightbro;
    /* if none, this == NULL */
    typewid cwid;
    typedsp cdsp;
    /*bottom of hedr*/
    type2dbottomcruminfo c2dinfo;
};
typedef struct struct2dcbc type2dcbc;

/* relatives  used as parameters to adopt*/
#define LEFTMOSTSON 0
#define RIGHTMOSTSON 1
#define SON LEFTMOSTSON
#define LEFTBRO 2
#define RIGHTBRO 3

typedef struct structcontext {
    struct structcontext *nextcontext;
    INT contexttype;
    typedsp totaloffset;
    typewid contextwid;
    typebottomcruminfo contextinfo;
} typecontext;

typedef struct struct2dcontext {
    /*typecontext*/ struct struct2dcontext *nextcontext;
    INT contexttype;
    typedsp totaloffset;
    typewid contextwid;
    /* aligned as contextinfo, a union with pointers: a tumbler with 32-bit
       digits needs only 4 bytes' alignment (TODO 69) */
    _Alignas(typebottomcruminfo) type2dbottomcruminfo context2dinfo;
} type2dcontext;
/* A type2dcontext is allocated as a typecontext and used through either. */
_Static_assert(sizeof(type2dcontext) <= sizeof(typecontext) &&
                   offsetof(type2dcontext, context2dinfo) == offsetof(typecontext, contextinfo),
               "type2dcontext must be a prefix of typecontext");

typedef struct structcrumcontext {
    struct structcrumcontext *nextcrumcontext;
    typecbc *corecrum;
    typedsp totaloffset;
} typecrumcontext;

/* this is nd internal version of cutseq */
typedef struct structknives {
    INT nblades;
    tumbler blades[MAXCUTS];
    INT dimension; /* always V, assigned by rearrange2d */
} typeknives;

/* An edit of a POOM by descent (editbydescentpm(), edit.c; TODO 67): what
   becomes of a son that lies wholly in a section between the knives --
   section i has i knives at or before the son's start. */
typedef enum { SECTIONSTAYS, SECTIONSHIFTS, SECTIONFREED } typesectionaction;

typedef struct {
    typeknives knives;                     /* sorted */
    typesectionaction action[MAXCUTS + 1]; /* for each section */
    tumbler shift[MAXCUTS + 1];            /* by how much, if it shifts */
    /* a deletion: section 1 is freed and what follows it moves back to
       its start (shift[2] is ignored) */
    bool closesgap;
    /* an insert's gap: the fathers of sliced crums are not split, the
       insertion into them splits them (makegappm()) */
    bool insertfollows;
    typecuc *sliced[MAXCUTS]; /* fathers of the bottom crums sliced */
    INT nsliced;
} typedescent;

#define isfullcrum(x) ((bool)((typecorecrum *)(x))->isapex)

#endif /* XU_ENF_H */
