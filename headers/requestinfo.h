/*
 * requestinfo.h -- what is known about each request apart from its handler:
 * its name, a short mnemonic, a one-line summary, whether the FEBE front
 * ends have it, and the shapes of its arguments and of its reply.  The
 * table (src/requestinfo.c) includes no engine header, so front ends that
 * link no engine code (xufe) can use it; the engine's request names and
 * xumain's help (src/init.c, src/get2.c) and docs/operations.md
 * (tools/operations.py) come from it too.
 */
#ifndef XU_REQUESTINFO_H
#define XU_REQUESTINFO_H

/* The shape of an argument, as the request's get*() function in
   src/get1fe.c reads it (docs/protocol.md section 1). */
typedef enum {
    XU_ARG_NONE = 0, /* (the end of the list) */
    XU_ARG_ADDRESS,  /* an I-address, full or relative ("+.0.1~"); 0 where allowed */
    XU_ARG_VADDRESS, /* a V-address (a tumbler) */
    XU_ARG_VSPAN,    /* a span: two tumblers, start and width */
    XU_ARG_SPECSET,  /* a spec set: a count, then V-specs and I-spans */
    XU_ARG_ISPANSET, /* a span set of I-spans: a count, then spans */
    XU_ARG_TEXTSET,  /* a text set: a count, then text items */
    XU_ARG_TEXT,     /* one text item (a file name) */
    XU_ARG_NUMBER,   /* a number */
    XU_ARG_OPENTYPE, /* a number: 0 none, 1 read, 2 write */
    XU_ARG_OPENMODE, /* a number: 1 only, 2 copy if needed, 3 copy */
    XU_ARG_LINKEND,  /* a number: 1 from, 2 to, 3 three */
    XU_ARG_CUTS,     /* a count (3 or 4), then that many V-addresses */
    XU_ARG_BODY      /* not in the request: the upload's body (LENGTH/SIZE: frame) */
} xu_argkind;

/* The shape of a part of a success reply, after the request number
   (src/putfe.c). */
typedef enum {
    XU_REPLY_END = 0,   /* (the end of the list) */
    XU_REPLY_ADDRESS,   /* a tumbler */
    XU_REPLY_NUMBER,    /* a number */
    XU_REPLY_SPAN,      /* two tumblers, start and width */
    XU_REPLY_SPANSET,   /* a count, then spans */
    XU_REPLY_ADDRESSES, /* a count, then tumblers */
    XU_REPLY_ITEMSET,   /* a count, then texts, V-specs and I-spans */
    XU_REPLY_SPANPAIRS  /* a count, then (start in 1, start in 2, width) */
} xu_replykind;

#define XU_MAXARGS 6  /* FINDNEXTNLINKSFROMTOTHREE */
#define XU_MAXREPLY 3 /* RETRIEVEENDSETS */

struct xu_requestarg {
    xu_argkind kind;
    const char *name; /* as the request's failures name it (argument(), src/get1fe.c) */
};

struct xu_requestinfo {
    const char *name;     /* the request's name, INSERT */
    const char *mnemonic; /* a short name for typing (xufe), ins; NULL for xumain's own */
    const char *summary;  /* one line, for help and docs/operations.md */
    int febe;             /* 1: the FEBE front ends have it (0: xumain's only); not bool,
                             which the engine defines as its own (common.h) */
    struct xu_requestarg args[XU_MAXARGS]; /* in order; none for xumain's own */
    xu_replykind reply[XU_MAXREPLY];       /* the success reply, after the request number */
};

/* The request numbered N; NULL if there is no such request. */
const struct xu_requestinfo *xu_request(long long n);

#endif /* XU_REQUESTINFO_H */
