/*
 * engine.h -- the engine's mutable state: struct xuengine xu.
 *
 * All mutable engine state lives in xu, one part per module (the source
 * file that owns it): xu.crum is credel.c's, xu.seg segment.c's, and so
 * on, function-local statics included.  A module touches only its own
 * part; other modules call its functions.  The exceptions -- a part read
 * or written elsewhere, as the globals they replace were -- are listed at
 * each part ("also: ...").  Settings (settings.c, and the test hooks:
 * crash injection, test geometry, test limits), constant tables,
 * front-end and connection state (be.c, bed.c, socketbe.c, xumain.c,
 * xufe.c, febeclient.c, init.c) and statistics (stats.c, recombine.c's
 * counters) are not engine state and stay where they are.
 *
 * So everything the engine has in core is found here, for restarting it
 * in-process (TODO 5): discard it all and reopen the store.  The initial
 * values are in the definition of xu (entexit.c); the existing init
 * functions named at each part set it up as the engine opens.
 */
#ifndef XU_ENGINE_H
#define XU_ENGINE_H

#include <setjmp.h>
#include <sys/types.h>
#include "xanadu.h"
#include "coredisk.h"
#include "segment.h"

/* credel.c: crums and the reaper (initgrimreaper()).  Also: allcrums by
   corediskout.c, stats.c, test.c; reservnumber by test.c. */
struct crumstate {
    typecorecrum *allcrums; /* every crum in memory: circular, through nextcrum / prevcrum */
    INT ingrimreaper;
    INT crumnumber;
    typecuc *candidates; /* the reaper's clock hand (see grimlyreap()); NULL if none */
    INT ncandidates;
    INT reservnumber;
    size_t crumbytesinuse;
    size_t crumbytespeak; /* the most since crummemoryresetpeak() */
    union slab *openslab; /* slabopen(): where crums come from now */
    bool nodeloading;     /* between slabopen() and slabclose() */
};

/* corediskout.c: the granfilade and the spanfilade in core, by their apex
   crums (initmagicktricks(), entexit.c).  Also: do1.c, fns.c, granf1.c,
   orglinks.c, sporgl.c, spanf1.c, stats.c, task.c, test.c, the unit tests. */
struct enfstate {
    typegranf granf;
    typespanf spanf;
};

/* genf.c: changes (ivemodified()).  Also: enfmodifications by xuerror.c;
   requeststamp by credel.c, xuerror.c and crumchanged() (protos.h). */
struct genfstate {
    /* Counts the changes, so that a request can tell whether it changed
       anything (xu_requestchanged()) when crums are already modified by the
       requests before it, since the last checkpoint. */
    uint64_t enfmodifications;
    /* The request being run, by number (xu_markrequeststart()); a crum
       created or changed by it (createcrum(), ivemodified()) records it in
       changedin, and recombine looks only at those (crumchanged(),
       protos.h): modified means "changed since the last checkpoint", which
       may be many requests ago (the request log).  0: crums read from disk
       (corediskin.c). */
    uint32_t requeststamp;
};

/* context.c: contexts alive (none between requests). */
typedef union livecontext {
    struct {
        union livecontext *prev, *next;
    } l;
    max_align_t align; /* the context follows */
} livecontext;
struct contextstate {
    INT contextnum;
    INT c2dontextnum;
    INT crumcontextnum;
    /* Every context and crum context alive is on one list, so that a request
       that fails in its read phase (xu_fail() jumps out of whatever was using
       them) can free them all: contextfreeall(), called by dorequest(). */
    livecontext livecontexts;
};

/* bert.c: open documents (the bert table). */
#define NUMBEROFBERTTABLE 1327
struct bertstate {
    struct conscell *berttable[NUMBEROFBERTTABLE];
};

/* disk.c: the enf.enf file and I/O counters (initenffile()).  Also:
   enffiledes by corediskout.c, diskalloc.c, the unit tests;
   diskwritesforbidden by credel.c, xuerror.c; nolread, nolwrote by stats.c,
   test.c. */
struct diskstate {
    int enffiledes;   /* enfilade file descriptor where disk stuff is */
    bool enffileread; /* yeah another external */
    bool enffileopen; /* initenffile() has opened enf.enf */
    int inits;        /* initenffile()'s calls: it runs once */
    /* While a request runs (xu_runrequest()) and while the reaper frees
       crums between requests (reaptobudget()), nothing may be written to
       enf.enf: every write belongs to the checkpoint at the end of a request
       (docs/storage.md, TODO 2).  diskwritehook() aborts a write then. */
    bool diskwritesforbidden;
    INT nolread;  /* number of blocks read from disk in session */
    INT nolwrote; /* same for writes */
};

/* cashedisk.c: the block cache (inithash()) and the unwritten blocks. */
#define HASHSIZE 301
typedef struct hashfoo {
    typediskloafptrdigit blocknumber;
    typeuberrawdiskloaf urdloaf;
} hashtable;
#define DIRTYBUCKETS 1024
struct cachestate {
    hashtable xhashtable[HASHSIZE];
    struct dirtyblock *dirtytable[DIRTYBUCKETS];
    INT ndirtyblocks;
};

/* diskalloc.c: the committed roots and the blocks in use (initheader(),
   readallocinfo()).  Also: granfroot, spanfroot by corediskin.c,
   corediskout.c, disk.c, disksweep.c, entexit.c, the unit tests;
   checkpointsequence by disk.c, the unit tests. */
struct allocstate {
    /* The apexes of the committed (or being committed) granfilade and
       spanfilade, and the sequence number of the last checkpoint. */
    typeapexrecord granfroot, spanfroot;
    uint64_t checkpointsequence;
    bool maximumsetupsizehasbeenhit;
    /* Blocks in use: a bit per block below highwater. */
    unsigned char *inuse;
    INT inusesize; /* bytes of inuse */
    typediskloafptrdigit highwater;
    typediskloafptrdigit lowestfree;     /* no free block below this */
    typecheckpoint slotread;             /* the slot readcheckpoint() chose, for readallocinfo() */
    unsigned char storeid[STOREIDBYTES]; /* the store's id (the slot's; made with the store) */
    tumbler storenode;  /* the store's node (the slot's; chosen with the store: store.node) */
    INT sonptrbytesnow; /* sonptrbytes() (diskalloc.c) */
};

/* diskspace.c: the space map (spacereset(), spacemapnew(), spacemapread()). */
typedef struct {
    unsigned char *bits;
    INT size; /* bytes */
} typebitmap;
/* A growable list of block numbers. */
typedef struct {
    INT *blocks;
    INT n, size;
} typeblocklist;
#define SPACEMAXLEVELS 64 /* enough for XU_BLOCK_MAX blocks with leaves of 1 and a fan-out of 2 */
struct spacestate {
    typebitmap listed;       /* holds a node the next checkpoint uses */
    typebitmap fresh;        /* written since the last checkpoint */
    typebitmap dirty;        /* on the dirty list */
    typebitmap reached;      /* the last sweep reached it */
    typeblocklist dirtylist; /* blocks whose listed bit changed since the last checkpoint */
    typeblocklist deadlist;  /* dead committed blocks, freed after the next checkpoint */
    INT leafspan, fanout;    /* this file's geometry */
    int maplevel;            /* the root's level */
    typediskloafptrdigit *mapnodes[SPACEMAXLEVELS];
    INT nmapnodes[SPACEMAXLEVELS];      /* entries of mapnodes[k] */
    typediskloafptrdigit *oldmapblocks; /* replaced at the last checkpoint written */
    INT noldmapblocks, oldmapsize;
    INT mapwrites; /* map blocks written by the last checkpoint */
};

/* disksweep.c: the sweep under way. */
struct sweepstate {
    INT nreached;
    bool descendorgls;             /* follow orgl crums into their POOMs */
    INT ninlinepooms, nblockpooms; /* POOM apex nodes inline / in blocks */
};

/* segment.c: the segment files and the segment table (segnewstore(),
   segopen()). */
#define SEGTABLEMAXLEVELS 64
#define SEGFDS 8
struct segfd {
    int64_t file;
    int fd; /* -1: none (fdsready) */
    bool dirty;
};
struct segstate {
    bool openedbefore;    /* opened by this process: a restart keeps it (removeorphans()) */
    int segshift;         /* this store's: log2 of a segment's range */
    struct segment *segs; /* segs[n]: sealed segment n, if SEGPRESENT */
    int64_t nsegs;        /* segs[0 .. nsegs - 1] */
    int64_t segcap;
    int64_t activeseg; /* the active segment's number */
    int64_t committed; /* its committed length (the last checkpoint's) */
    int64_t written;   /* its length: committed plus the appends since */
    bool dirnew;       /* enf.seg made since the last checkpoint */
    bool filesnew;     /* a segment file made since: sync the directory */
    /* The table's blocks: tablenodes[k][i] holds node i of level k (covering
       the segments from i * tablespan(k)), or DISKPTRNULL; dirty: the leaves
       to rewrite at the next checkpoint. */
    typediskloafptrdigit *tablenodes[SEGTABLEMAXLEVELS];
    int64_t ntablenodes[SEGTABLEMAXLEVELS];
    int tablelevel;
    int64_t *dirtyleaves;
    int64_t ndirty, dirtycap;
    typediskloafptrdigit *oldtableblocks; /* replaced: freed once the checkpoint is durable */
    int64_t noldtable, oldtablecap;
    /* Open segment files: a small cache, the active one among them; dirty:
       written since the last checkpoint's sync. */
    struct segfd segfds[SEGFDS];
    int nextfd;
    bool fdsready;
    /* The import between segimport() and segimportcommit() or
       segimportabandon(), if pending. */
    struct {
        bool pending;
        bool own;       /* in segments of its own (else appended to the active one) */
        int64_t first;  /* own: its first segment, whose number names its file */
        int64_t length; /* its bytes */
        int64_t file;   /* once committed: the file they are in (segimportsync()) */
    } imp;
};

/* import.c: the file of the running import. */
#define IMPORTNAMEMAX 255 /* the longest file name taken */
struct importstate {
    int importfd;           /* the request's file, open until importdone() */
    const char *importname; /* its name, for messages */
    char importnamebuf[IMPORTNAMEMAX + 1];
    char importstaged[64]; /* an upload's: its staging file (segstagingpath()), else "" */
};

/* reqlog.c: the request log (reqlogopen()).  Also: reqlogreplaying by
   bert.c. */
struct logstate {
    bool reqlogreplaying; /* replaying the log: no bert (bert.c) */
    int logfd;
    uint64_t lastseq;                 /* the last record written or replayed (or the slot's) */
    uint64_t checkpointed;            /* the last one the last checkpoint includes */
    off_t logend;                     /* where the next record goes */
    int64_t lastlogged;               /* when the last record was appended (nowms()) */
    bool forcecheckpoint;             /* the running request is checkpointed, not logged */
    bool defersync;                   /* group commit: reqlogsync() syncs the appends */
    bool unsynced;                    /* records appended since the last sync or checkpoint */
    int flags;                        /* the running request's record flags */
    int replayflags;                  /* the flags of the record being replayed */
    int64_t importaddr, importlength; /* the running request's import (LOGIMPORT) */
    int64_t replayaddr, replaylength; /* the replayed record's import (LOGIMPORT) */
    bool replayimportused;            /* the replayed request took them */
    /* What the running request runs with (reqlogbegin()). */
    tumbler beginaccount, beginbase;
    bool beginhasbase;
    unsigned char *commitbuf; /* reqlogcommit()'s record buffer */
    size_t commitbufsize;
};

/* task.c: the argument being read, for the failure messages. */
struct taskstate {
    const char *argname;
    INT argitem; /* counting from 1; 0: the argument as a whole */
};

/* xuerror.c: the request being run by xu_runrequest(), if any.  The backend
   is single threaded and runs one request at a time. */
/* xuerror.c: a reply, collected while its request runs (dorequest()) */
struct replystate {
    FILE *client; /* where the reply goes */
    char *bytes;  /* open_memstream()'s buffer */
    size_t len;
};

struct requeststate {
    jmp_buf *requestjmp; /* NULL: no request */
    bool inreadphase;
    bool changing; /* the request has entered its change phase */
    char failmessage[256];
    xu_status failcode;
    xu_status refusal;             /* xu_refuse()'s code, XU_OK if none */
    typetask *runningtask;         /* the task of the request being run */
    uint64_t modificationsatstart; /* enfmodifications then */
    bool modifiedatstart;          /* enfiladesmodified() then */
    /* dorequest(): the request it runs, kept out of its frame, so that it
       is known after an internal error has jumped back there
       (restartrequest()) */
    jmp_buf *restartjmp; /* dorequest()'s, while it runs a request */
    char internalmessage[200];
    struct {
        typerequest request; /* -1 until getrequest() has accepted one */
        struct replystate reply;
        bool collecting;     /* taskptr->outp is the reply's memory stream */
        bool committing;     /* being made durable (reqlogcommit()) */
        bool replied;        /* its reply or failure reply is written */
        uint64_t seqbefore;  /* reqloglast() before reqlogcommit() */
        uint64_t ckptbefore; /* checkpointsequence then */
    } running;
    /* test.internal_error: the request it names is armed, and has its
       internal error where test.internal_error_at says */
    long long requestcount; /* requests accepted by getrequest() */
    bool injectarmed;
    long long injectchanges; /* the armed request's changes so far */
};

/* backup.c: the backup being made, if any (backupstart()); its pin keeps
   the blocks of the checkpoint it copies from being reused until it is
   done (backupdefer(), from diskfree()). */
#define BACKUPPATHMAX 1024
struct backupstate {
    bool active;
    int phase; /* backup.c: the blocks, the segment files, the end */
    char dest[BACKUPPATHMAX];
    char partial[BACKUPPATHMAX + sizeof(".partial")];
    char prev[BACKUPPATHMAX]; /* "" if none */
    typecheckpointslot slot;  /* the checkpoint's slot, as on disk */
    uint64_t sequence;
    typediskloafptrdigit highwater;
    unsigned char *snap; /* the blocks in use at the checkpoint: a bit each */
    INT snapsize;        /* bytes of snap */
    typediskloafptrdigit nextblock;
    typeblocklist pinned; /* blocks of the checkpoint freed since: freed at the end */
    typesegfilerange *files, *prevfiles;
    int64_t nfiles, nprevfiles, nextfile;
    int64_t fileoff; /* the bytes of files[nextfile] copied so far */
    int srcfd, dstfd, enffd;
    INT blocks;                            /* blocks copied */
    int64_t linked, cloned, copied, bytes; /* files linked, cloned, copied; bytes copied */
    long long ops;                         /* I/O operations so far (test.backup_fault) */
};

struct xuengine {
    struct crumstate crum;
    struct enfstate enf;
    struct genfstate genf;
    struct contextstate context;
    struct bertstate bert;
    struct diskstate disk;
    struct cachestate cache;
    struct allocstate alloc;
    struct spacestate space;
    struct sweepstate sweep;
    struct segstate seg;
    struct importstate import;
    struct logstate log;
    struct taskstate task;
    struct requeststate request;
    struct backupstate backup;
};

extern struct xuengine xu; /* entexit.c */

#endif /* XU_ENGINE_H */
