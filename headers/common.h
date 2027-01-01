/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/

/* common xanadu header file */
#ifndef XU_COMMON_H
#define XU_COMMON_H

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "tags.h"
#include "defs.h"
#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif
#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif

#include "diskformat.h" /* XUBUFSIZ: the block size, and the other disk-format sizes */

/*
 * The engine's own boolean.  It is deliberately NOT C99/C17 <stdbool.h>
 * bool: it is an int, appears inside on-disk/in-core structures, and some
 * code stores values other than 0/1 in it.  Never include <stdbool.h>.
 */
typedef int bool;
#define TRUE 1
#define FALSE 0
#define ERROR -1
#define stdprint 2
#define INTLEN 7
#define NAMELEN 103  /* size of filename */
#define metachar int /* a getc() result: a char or EOF */

#define BIT
#define ESC '\033'                /* Standard ASCII 'escape' character */
#define OK 0                      /* General purpose "no error" return value */
#define MAXLINE 400               /* Longest line of input expected from the console */
#define NPLACES XU_TUMBLER_PLACES /* the narrow digits a tumbler holds (headers/config.h) */
/* The most digits of a store's node (isvalidnode(), tumble.c), leaving 9
   places for an atom of a version of a version, node.0.1.0.D.V.W.0.1.N. */
#define NODEMAXDIGITS (NPLACES - 9)
#define RECURSIVE
typedef unsigned char *humber;
#define TUMBLERMINUS 129
typedef UINT tdigit;
/*
 * XU_WIDE_DIGITS: whether a tumbler can hold digits of 2^32 or more (the
 * ordinary build, 64-bit digits); the small build's digits are at most
 * XU_INT_MAX = 2^31 - 1 and always narrow.
 */
#define XU_WIDE_DIGITS (XU_WORD_BITS == 64)
/* The most digits of a wide tumbler (one with a digit of 2^32 or more). */
#define NWIDEPLACES (NPLACES / 2)
/* tumbler (TODO 9; docs/tumblers.md section 1): a digit count, a sign, an
   exponent and the significant digits, inline in one of two widths: up to
   NPLACES digits of 32 bits (narrow), or, when some digit is 2^32 or more,
   up to NWIDEPLACES digits of 64 bits (wide).  ndigits is the number of
   digits up to the last non-zero one, 0 for zero (so zeroed memory is the
   zero tumbler); the storage from ndigits on is not part of the value and
   is not kept zero.  A tumbler is wide exactly when one of its digits needs
   it.  Code outside tumble.c reads digits with tumblerdigit() (0 from
   ndigits on) and writes them with tumblersetdigit(), never through the
   union.  tumblerwellformed() checks the form, and CHECK_TUMBLER asserts
   the digit count on the operands of tumblercmp(), tumbleradd() and
   tumblersub() (docs/tumblers.md sections 1 and 7).  role is the
   tumbler's role tag (TODO 7; below). */
typedef struct structtumbler {
    unsigned char ndigits; /* 0 .. NPLACES narrow, .. NWIDEPLACES wide */
    char sign BIT;         /* 1 if negative, otherwise 0 */
    unsigned char role;    /* the role tag: ROLE_NONE (unknown) or a ROLE_ */
    unsigned char wide;    /* 1: the digits are d.w[], otherwise d.n[] */
    short exp;
    union {
        uint32_t n[NPLACES]; /* narrow digits */
#if XU_WIDE_DIGITS
        uint64_t w[NWIDEPLACES]; /* wide digits */
#endif
    } d;
} tumbler;

/*
 * tumblerdigit(t, i) -- t's significant digit i (0 .. NPLACES - 1), 0 from
 * its digit count on.  Any kind.
 */
static inline tdigit tumblerdigit(const tumbler *t, INT i) {
    if (i >= t->ndigits)
        return 0;
#if XU_WIDE_DIGITS
    if (t->wide)
        return t->d.w[i];
#endif
    return t->d.n[i];
}

extern tumbler ZEROTUMBLERvar; /* EXTERNAL BEWARE */

/*
 * Role tags (TODO 7; docs/tumblers.md section 7.4).  A tumbler's role byte
 * says what it is, where that is certain: a space (bits 2 and up) and a
 * kind within it (bits 0 and 1), either of them possibly unknown.  0,
 * ROLE_NONE, is the role of a tumbler nobody has tagged (zeroed memory,
 * tumblerclear(), the packed form on disk): it matches anything.  The
 * arithmetic of tumble.c gives its answers the role section 4's kind rules
 * say; the request readers, address allocation, the crums and the spans
 * tag their tumblers; CHECK_TUMBLER checks the roles of the operands of
 * the compares and the arithmetic, and that a tagged value is of its kind.
 * Never stored on disk.
 */
#define ROLE_NONE 0u
#define ROLE_POINT 1u /* kinds */
#define ROLE_DISP 2u
#define ROLE_I (1u << 2)              /* spaces, kind unknown: I-space */
#define ROLE_V (2u << 2)              /* V-space (of one document) */
#define ROLE_S (3u << 2)              /* span keys, the spanfilade's ORGLRANGE */
#define ROLE_K (4u << 2)              /* doc-V keys (correspond.c) */
#define ROLE_IA (ROLE_I | ROLE_POINT) /* an I-address */
#define ROLE_ID (ROLE_I | ROLE_DISP)  /* an I-displacement */
#define ROLE_VP (ROLE_V | ROLE_POINT) /* a V-position */
#define ROLE_VD (ROLE_V | ROLE_DISP)  /* a V-displacement */
#define ROLE_SK (ROLE_S | ROLE_POINT) /* a span key */
#define ROLE_SD (ROLE_S | ROLE_DISP)  /* a span-key displacement */
#define ROLE_DK (ROLE_K | ROLE_POINT) /* a doc-V key */
#define ROLE_MAX (ROLE_K | ROLE_DISP)
#define rolespace(r) ((r) & ~3u) /* ROLE_NONE if unknown */
#define rolekind(r) ((r) & 3u)   /* ROLE_POINT, ROLE_DISP or 0 (unknown) */

/*
 * Tumbler macros (kinds as in docs/tumblers.md and src/tumble.c):
 *   tumblerclear(t)     t = zero: the origin point or the null displacement,
 *                       of no role (ROLE_NONE)
 *   iszerotumbler(t)    is t zero (no digits)
 *   movetumbler(a, b)   *b = *a, any kind, with its role
 *   tumbleradd(a, d, c) functiontumbleradd(): point/displacement + displacement
 */
/*
 * asserttumbler(ok, t, what) -- a debug assertion about tumbler t (its kind,
 * docs/tumblers.md section 7): if ok is false, tumblerassertfailed() reports
 * what was expected, t and the place, and aborts (an internal error).  Use
 * it under #if CHECK_TUMBLER (or another CHECK_ switch), never for client
 * input or enf.enf contents.
 */
#define asserttumbler(ok, t, what)                                                                 \
    ((ok) ? (void)0 : tumblerassertfailed((what), (t), __FILE__, __LINE__))
#define tumblerclear(tumblerptr) ((*(tumblerptr)) = ZEROTUMBLERvar)
#define iszerotumbler(tumblerptr) ((tumblerptr)->ndigits == 0)
#define movetumbler(A, B) (*((tumbler *)(B)) = *((tumbler *)(A)))
/*#define movetumbler(A,B) tumblercopy((A),(B)) */

/* relationship between tumblers */
/* "<" and ">" type comparisons are allowed, so don't change */

#define GREATER 1
#define EQUAL 0
#define LESS -1

/* relationship between tumbler interval and address */
/* "<" and ">" type comparisons are allowed, so don't change */

#define TOMYLEFT -2
#define ONMYLEFTBORDER -1
#define THRUME 0
#define ONMYRIGHTBORDER 1
#define TOMYRIGHT 2

#define typetthingheader struct structtthingheader
struct structtthingheader {
    typetthingheader *tlast;
    typetthingheader *tnext;
};

/* Where framefeed() (get2fe.c) is in a request's frame: before it (newlines
   skipped), in its "LENGTH", in an upload's "/SIZE", in the request, in an
   upload's body. */
enum { FRAMESTART, FRAMELENGTH, FRAMESIZE, FRAMEBODY, FRAMEUPLOAD };

typedef struct structtask {
    FILE *inp, *outp, *errp;
    typetthingheader *tempspacehead; /* doubly linked talloc space so */
    typetthingheader *tempspacetail; /* that single items can be freed */
    tumbler account;
    /* The session's base address, for relative I-addresses in requests
       ("+.0.1", getisa()); hasbase is FALSE after BASE cleared it. */
    tumbler base;
    bool hasbase;
    /* The daemon's connection has not logged in yet: its next request must
       be XACCOUNT (validrequest()); FALSE in the other front ends. */
    bool loginrequired;
    /* The session's connection: the key of its opens in bert and recorded
       with its logged requests (reqlog.c).  The daemon numbers its
       connections from 1, never two open at once with the same number
       (socketbe.c); backend and xumain have the one session, 0. */
    uint32_t connection;
    bool charinbuff;
    char charbuff;
    /* The FEBE request being parsed (getrequest() reads a whole
       length-prefixed request; pullc() then reads from it). */
    bool framed;  /* pullc() reads from reqbuf */
    char *reqbuf; /* malloc'ed, reqcap bytes */
    INT reqcap;
    INT reqlen; /* bytes in the request */
    INT reqpos; /* next byte for pullc() */
    /* The next request's frame as it is read (framefeed()): where in it the
       reader is, its length once known and the bytes of it in reqbuf so
       far; frameready once it is whole (the next getrequest() takes it). */
    int framestate;
    INT framelen;
    INT framefill;
    bool frameready;
    /* An upload's body ("LENGTH/SIZE:", the SIZE bytes after the request):
       streamed into a staging file as it arrives (uploadbegin(),
       uploadwrite(), import.c), or discarded, with the errno of why
       (uploaderr: EFBIG over upload.max, else a failed write).  bodysize
       is 0 for a request without one. */
    int64_t bodysize;
    int64_t bodyfill;
    int bodyfd; /* the staging file, or -1 */
    int uploaderr;
    /* Orgls (POOM apexes) a request uses, reserved so that the grim reaper
       leaves them alone until the request ends (findorgl(), tfree()). */
    struct structcorecrumhedr *pinned[32];
    int npinned;
    /* xumain: a handler writes to outp (its terminal) as it runs, rather
       than into the reply buffer dorequest() sends at the end. */
    bool interactive;
} typetask;

/* Largest FEBE request accepted (its length prefix): 10 MiB.  The request
   is read whole into the task's buffer (readrequest()), which keeps the
   size of the largest request seen. */
#define MAXREQUESTSIZE (10L << 20)

/* Most bytes given to one read(), write(), pread() or pwrite(): macOS
   refuses a count above INT_MAX (EINVAL) where Linux transfers part, so
   the loops that move more (readfully(), writefully(), connwrite()) do it
   in pieces of at most this. */
#define IOMAX ((size_t)1 << 30)

/* Request-level errors: xu_fail() etc. (needs typetask). */
#include "xuerror.h"

#define MAXCUTS 4

typedef struct structcutseq {
    INT numberofcuts;
    tumbler cutsarray[MAXCUTS];
} typecutseq;

extern INT debug; /* defined in init.c */

#define gerror(s) qerror(s)

typedef unsigned tagtype; /* for tagging allocated things -- see credel.d*/

/*
 * Bytes reserved in front of each tagged allocation (see credel.c).  The
 * original code reserved exactly sizeof(tagtype) (4) bytes, which leaves the
 * returned pointer only 4-byte aligned -- wrong for 64-bit targets, where the
 * structs stored there contain 8-byte pointers.  The slot is rounded up to the
 * strictest fundamental alignment so the user pointer stays aligned.
 * NOTE: tags are still read and written through a char pointer at the start
 * of the slot (see efree/eallocwithtag), so only the low byte is meaningful.
 */
#define TAGSLOTSIZE                                                                                \
    (((sizeof(tagtype) + _Alignof(max_align_t) - 1) / _Alignof(max_align_t)) *                     \
     _Alignof(max_align_t))

extern long ntaskorcommand; /* defined in init.c */

/* Release a reserve()d crum (any crum type).  Fixed: this was
   rejuvinate(), which also made the crum young (age = NEW) for the grim
   reaper; recency now belongs to nodes (the reference bit, credel.c), and
   the per-crum age, with rejuvinateifnotRESERVED(), is gone. */
#define unreserve(x) unreservecrum((typecorecrum *)(x))

#define getrightbro(x) routinegetrightbro((typecorecrum *)(x))

/*#define findrightbro(A) macrogetrightbro(A)*/
#define findrightbro(A) funcfindrightbro(A)

#define lengthoftumbler(x) intof((x))
#define SIZEOFZEROHUMBER 3
/* clear(ptr, nbytes) and movmem(source, dest, nbytes) -- note the argument
   order of movmem is source first, unlike memmove. */
#define clear(a, b) memset((void *)(a), 0, (size_t)(b))
#define movmem(a, b, c) memmove((void *)(b), (const void *)(a), (size_t)(c))
#define NOBERTREQUIRED 0
#define READBERT 1
#define WRITEBERT 2

#define BERTMODEONLY 1
#define BERTMODECOPYIF 2
#define BERTMODECOPY 3

/*
 * A reader of packed data from enf.enf -- humbers and vartumblers
 * (docs/storage.md 2.4): the next byte, and the end of what holds it (a
 * node's block, an inline node, a checkpoint slot).  The readers
 * (packedhumber(), packedtumbler(), tumbleari.c) never read at or past end.
 */
typedef struct {
    char *p;
    const char *end;
} typepackreader;

/*
 * intof(h), lengthof(h) -- the value (0 .. XU_INT_MAX) and the length in bytes of
 * the humber at h; the one-byte case inline.
 * Fixed: a leading "(UINT)" cast applied only to the comparison result
 * (casts bind tighter than ?:), not to the value of the whole expression as
 * was presumably intended (harmless, but misleading).
 */
#define intof(x) ((unsigned)((humber)(x))[0] <= 127 ? (INT)((humber)(x))[0] : functionintof(x))
#define lengthof(x) ((unsigned)((humber)(x))[0] <= 127 ? (UINT)1 : functionlengthof(x))
#define weakfindfather(x)                                                                          \
    ((!(((typecuc *)(x))->isapex) && (((typecuc *)(x))->isleftmost))                               \
         ? (typecuc *)(((typecuc *)(x))->leftbroorfather)                                          \
         : functionweakfindfather((typecorecrum *)(x)))
/*#define tumbleradd(x,y,z) if(iszerotumbler(y)){movetumbler(x,z);}else{functiontumbleradd(x,y,z);}*/
#define tumbleradd(x, y, z) functiontumbleradd(x, y, z)

#endif /* XU_COMMON_H */
