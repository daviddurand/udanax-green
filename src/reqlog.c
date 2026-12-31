/*
 * reqlog.c -- the request log (headers/reqlog.h; docs/storage.md 2.13).
 *
 * enf.log, beside enf.enf: a header, then one record per changing request
 * since the last checkpoint, each synced before its reply is sent -- in the
 * daemon, one sync for a round of requests (group commit: reqlogdefersync(),
 * reqlogsync(); the replies are written after it).  All
 * fixed-width fields are little-endian (as the slot's, coredisk.h):
 *
 *   header (LOGHEADERBYTES): u32 magic "XULG", u32 LOGFORMAT, u32 ENFFORMAT,
 *     u32 LOGPROTOCOL (the FEBE protocol of the requests)
 *   record: u32 length (of the whole record), u64 sequence number, u32
 *     connection, u8 flags (LOGOPENVERSION, LOGIMPORT), u8 1 if there is a
 *     base; the account and (if any) the base as packed tumblers (humbers,
 *     as in a node); with LOGIMPORT, i64 the stream address and i64 the
 *     length of the bytes the import put in the segments; u32 n and the n
 *     bytes of the request as the client framed it (without "LENGTH:", and
 *     without an upload's body); u64 FNV-1a of everything before it.
 *
 * An import (IMPORT, IMPORTDOCUMENT, UPLOAD, UPLOADDOCUMENT) is logged by
 * the stream address of its bytes, which are in the segment files already
 * and are made durable before the record is written (segimportsync()); its
 * replay takes them where they are (segreattach()) instead of reading the
 * file or the body again.
 *
 * Sequence numbers go up by one per record and never restart; the
 * checkpoint slot records the last one it includes (lastrequest), so after
 * a checkpoint the log is cut back to its header without a sync (the next
 * record's sync makes the cut durable too, and records that a crash brings
 * back are skipped by their numbers).  Opening the store (reqlogopen())
 * replays the records after the slot's, in replay mode -- no reply, no
 * checkpoint per request, no bert -- then checkpoints and cuts the log.  A
 * short record or a bad checksum ends the log: it and anything after it
 * were never acknowledged (their sync had not returned) and are dropped --
 * under group commit a crash can tear any record of the last round, as
 * their writes reach the disk in any order.  A gap in the numbers or a
 * record that does not replay is an internal error.
 */
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "xanadu.h"
#include "coredisk.h"
#include "reqlog.h"
#include "settings.h"
#include "alloc.h"
#include "stats.h"
#include "engine.h"
#include "segment.h"

#define LOGFILE "enf.log"
#define LOGMAGIC 0x474c5558u /* "XULG" */
#define LOGFORMAT 2
#define LOGPROTOCOL 2 /* FEBE protocol 2 (docs/protocol.md section 1) */
#define LOGHEADERBYTES 16
#define RECFIXED 18  /* length, sequence, connection, flags, hasbase */
#define RECTRAILER 8 /* the checksum */
#define RECIMPORT 16 /* with LOGIMPORT: the stream address and the length */

INT logwritelimit = -1;

static uint64_t fnv64(const unsigned char *p, size_t n) {
    uint64_t h = 0xcbf29ce484222325u;

    while (n--) {
        h ^= *p++;
        h *= 0x100000001b3u;
    }
    return h;
}

/* Crash injection: the steps of an append are before it, half way through
   the record (a torn record), after it and after its sync. */
static void loghook(void) {
    if (logwritelimit < 0)
        return;
    if (logwritelimit == 0)
        _exit(diskcrashstatus);
    --logwritelimit;
}

static _Noreturn void logfail(const char *what) {
    fprintf(stderr, "enf.log: %s (%s)\n", what, strerror(errno));
    gerror("enf.log: cannot write the request log\n");
}

/* ------------------------------------------------------------ slot */

void reqlogsetlast(uint64_t seq) {
    xu.log.lastseq = xu.log.checkpointed = seq;
}

uint64_t reqloglast(void) {
    return (xu.log.lastseq);
}

/* A checkpoint is durable (writecheckpoint()): it includes every record,
   so the log is cut back to its header -- not while replaying, whose
   records are still to be read (reqlogopen() cuts it at the end). */
void reqlogcheckpointed(void) {
    xu.log.checkpointed = xu.log.lastseq;
    if (xu.log.logfd < 0 || xu.log.reqlogreplaying || xu.log.logend == LOGHEADERBYTES)
        return;
    if (ftruncate(xu.log.logfd, LOGHEADERBYTES) != 0)
        logfail("cannot cut it after a checkpoint");
    xu.log.logend = LOGHEADERBYTES;
    xu.log.unsynced = FALSE; /* the checkpoint includes them */
}

/* Group commit (the daemon): reqlogcommit() appends without syncing, and
   the caller syncs once for a round of requests (reqlogsync()) before it
   sends their replies. */
void reqlogdefersync(void) {
    xu.log.defersync = TRUE;
}

/* Make the records appended since the last sync durable (group commit):
   then the replies of the requests they record may be sent. */
void reqlogsync(void) {
    if (!xu.log.unsynced)
        return;
    loghook();
    syncfile(xu.log.logfd);
    loghook();
    xu.log.unsynced = FALSE;
    ++xustats.logsyncs;
}

/* Closing the store (closediskfile()): what is logged stays for the next
   opening to replay. */
void reqlogclose(void) {
    if (xu.log.logfd >= 0 && close(xu.log.logfd) != 0)
        logfail("cannot close it");
    xu.log.logfd = -1;
}

/* A restart (enginerestart()): forget the log's state, without writing
   anything; reqlogopen() then replays the records the last checkpoint does
   not include -- those appended unsynced in the round (group commit) among
   them -- and checkpoints them. */
void reqlogdiscard(void) {
    if (xu.log.logfd >= 0)
        (void)close(xu.log.logfd); /* (nothing to lose: nothing is buffered) */
    xu.log.logfd = -1;
    xu.log.unsynced = FALSE;
    xu.log.reqlogreplaying = FALSE;
    xu.log.forcecheckpoint = FALSE;
    xu.log.flags = xu.log.replayflags = 0;
    xu.log.replayimportused = FALSE;
}

bool reqlogpending(void) {
    return (xu.log.lastseq != xu.log.checkpointed);
}

uint64_t reqlogpendingcount(void) {
    return (xu.log.lastseq - xu.log.checkpointed);
}

/* Milliseconds on a clock that only goes forward (not the time of day,
   which can be set back or forward). */
static int64_t nowms(void) {
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        gerror("clock_gettime(CLOCK_MONOTONIC) failed\n");
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* For the tests: as if the last record had been appended seconds earlier. */
void reqlogpretendidle(long seconds) {
    xu.log.lastlogged -= (int64_t)seconds * 1000;
}

/* ------------------------------------------------------------ requests */

void reqlogbegin(typetask *taskptr) {
    xu.log.beginaccount = taskptr->account;
    xu.log.beginbase = taskptr->base;
    xu.log.beginhasbase = taskptr->hasbase;
    xu.log.flags = 0;
    xu.log.forcecheckpoint = FALSE;
}

void reqlogflag(int flag) {
    xu.log.flags |= flag;
}

int reqlogreplayflags(void) {
    return (xu.log.replayflags);
}

/* The running request imported length bytes at stream address a
   (importtextgr()): its record names them. */
void reqlogimport(int64_t a, int64_t length) {
    xu.log.flags |= LOGIMPORT;
    xu.log.importaddr = a;
    xu.log.importlength = length;
}

/* In a replay: whether the record being replayed is an import's, and if
   so the stream address and length of its bytes (for segreattach()). */
bool reqlogreplayimport(int64_t *a, int64_t *length) {
    if (!xu.log.reqlogreplaying)
        return (FALSE);
    if (!(xu.log.replayflags & LOGIMPORT))
        gerror("enf.log: an import whose record does not name its bytes\n");
    xu.log.replayimportused = TRUE;
    *a = xu.log.replayaddr;
    *length = xu.log.replaylength;
    return (TRUE);
}

void reqlogforcecheckpoint(void) {
    xu.log.forcecheckpoint = TRUE;
}

void reqlogcheckpointnow(void) {
    if (enfiladesmodified())
        checkpointenfilades();
    else
        assert(!reqlogpending()); /* a logged change stays modified until a checkpoint */
}

static size_t putrecord(unsigned char *buf, typetask *taskptr) {
    unsigned char *p = buf + RECFIXED;
    size_t n;

    diskput64(buf + 4, xu.log.lastseq + 1);
    diskput32(buf + 12, taskptr->connection);
    buf[16] = (unsigned char)xu.log.flags;
    buf[17] = xu.log.beginhasbase ? 1 : 0;
    p += tumblerfixedtoptr(&xu.log.beginaccount, (humber)p);
    if (xu.log.beginhasbase)
        p += tumblerfixedtoptr(&xu.log.beginbase, (humber)p);
    if (xu.log.flags & LOGIMPORT) {
        diskput64(p, (uint64_t)xu.log.importaddr); /* (>= 0: a stream address) */
        diskput64(p + 8, (uint64_t)xu.log.importlength);
        p += RECIMPORT;
    }
    diskput32(p, (uint32_t)taskptr->reqlen); /* <= MAXREQUESTSIZE */
    p += 4;
    memcpy(p, taskptr->reqbuf, (size_t)taskptr->reqlen);
    p += taskptr->reqlen;
    n = (size_t)(p - buf) + RECTRAILER;
    diskput32(buf, (uint32_t)n);
    diskput64(p, fnv64(buf, (size_t)(p - buf)));
    return (n);
}

/*
 * After a request that changed something has succeeded: make it durable,
 * before its reply goes (dorequest()).  It is checkpointed instead of logged
 * when a checkpoint is due anyway -- every log.checkpoint_requests requests,
 * or when the log would pass log.checkpoint_bytes -- or when it must be: a
 * request longer than log.record_max (its text would be written twice),
 * xumain (it reads prompts, not FEBE requests), no log open, backend -i.
 * An import's bytes are made durable before its record is written.
 */
void reqlogcommit(typetask *taskptr) {
    size_t need, n;

    assert(!xu.log.reqlogreplaying);
    /* The record's length (putrecord()). */
    need = RECFIXED + tumblerpackedsize(&xu.log.beginaccount) +
           (xu.log.beginhasbase ? tumblerpackedsize(&xu.log.beginbase) : 0) +
           (xu.log.flags & LOGIMPORT ? RECIMPORT : 0) + 4 + (size_t)taskptr->reqlen + RECTRAILER;
    if (xu.log.logfd < 0 || xu.log.forcecheckpoint || taskptr->interactive || !taskptr->framed ||
        taskptr->reqlen > logrecordmax ||
        (long long)(xu.log.lastseq - xu.log.checkpointed) + 1 >= logcheckpointrequests ||
        (long long)(xu.log.logend + (off_t)need) > logcheckpointbytes) {
        reqlogcheckpointnow();
        return;
    }
    if (need > xu.log.commitbufsize) {
        unsigned char *b = realloc(xu.log.commitbuf, need);

        if (!b)
            gerror("no memory for a request log record\n");
        xu.log.commitbuf = b;
        xu.log.commitbufsize = need;
    }
    assert(xu.log.commitbuf); /* need > 0, so it was allocated above if not before */
    n = putrecord(xu.log.commitbuf, taskptr);
    assert(n == need);
    if (xu.log.flags & LOGIMPORT)
        segimportsync(); /* its bytes before the record that names them */
    loghook();
    if (logwritelimit == 0) { /* the next step crashes: tear the record */
        (void)writefully(xu.log.logfd, xu.log.logend, xu.log.commitbuf, n / 2);
        loghook();
    }
    if (!writefully(xu.log.logfd, xu.log.logend, xu.log.commitbuf, n))
        logfail("cannot append a record");
    loghook();
    xu.log.logend += (off_t)n;
    xu.log.unsynced = TRUE;
    if (!xu.log.defersync)
        reqlogsync(); /* (a front end with one client: one request a round) */
    ++xu.log.lastseq;
    ++xustats.logged;
    xu.log.lastlogged = nowms();
}

void reqlogmemory(void) {
    if (crumbudget && crummemoryinuse() > crumbudget && enfiladesmodified()) {
        reqlogcheckpointnow();
        reaptobudget();
    }
}

long reqlogidlems(void) {
    int64_t idle;

    if (!reqlogpending() || logcheckpointidle == 0)
        return (-1);
    /* Fixed: the idle time was measured in whole seconds of the time of
       day (time()): a request logged at x.99 s counted as a whole second
       idle at x+1.0, so log.checkpoint_idle checkpointed up to a second
       early (with 1, at once) and the wait returned could be a second too
       short; and setting the clock back put the checkpoint off.
       engine-log.txt's log-trigger-idle (4 s idle against 5) failed now
       and then on a loaded machine.  It is measured in milliseconds on
       the monotonic clock. */
    idle = nowms() - xu.log.lastlogged;
    if (idle >= (int64_t)logcheckpointidle * 1000)
        return (0);
    return ((long)((int64_t)logcheckpointidle * 1000 - idle)); /* < 86400000: fits */
}

void reqlogidle(void) {
    if (reqlogidlems() == 0)
        reqlogcheckpointnow();
}

/* ------------------------------------------------------------ replay */

static void putheader(void) {
    unsigned char h[LOGHEADERBYTES];

    diskput32(h, LOGMAGIC);
    diskput32(h + 4, LOGFORMAT);
    diskput32(h + 8, ENFFORMAT);
    diskput32(h + 12, LOGPROTOCOL);
    if (ftruncate(xu.log.logfd, 0) != 0 || !writefully(xu.log.logfd, 0, h, sizeof(h)))
        logfail("cannot write its header");
    xu.log.logend = LOGHEADERBYTES;
}

/* Read the record at off into *bufp (grown as needed); its length, or 0
   at the end of the log or for a torn record (short or a bad checksum). */
static size_t readrecord(off_t off, off_t size, unsigned char **bufp, size_t *bufsize) {
    unsigned char len[4];
    size_t n;

    if (size - off < RECFIXED + RECTRAILER || !readfully(xu.log.logfd, off, len, 4))
        return (0);
    n = diskget32(len);
    if (n < RECFIXED + 4 + RECTRAILER || (off_t)n > size - off)
        return (0);
    if (n > *bufsize) {
        unsigned char *b = realloc(*bufp, n);

        if (!b)
            gerror("no memory to replay the request log\n");
        *bufp = b;
        *bufsize = n;
    }
    if (!readfully(xu.log.logfd, off, *bufp, n) ||
        diskget64(*bufp + n - RECTRAILER) != fnv64(*bufp, n - RECTRAILER))
        return (0);
    return (n);
}

/* Replay the record buf (n bytes, its checksum good) with task. */
static void replay(typetask *taskptr, unsigned char *buf, size_t n, uint64_t seq) {
    typepackreader r;
    uint32_t reqlen;
    INT request = 0;
    INT i;
    xu_status code;

    r.p = (char *)buf + RECFIXED;
    r.end = (char *)buf + n - RECTRAILER;
    packedtumbler(&r, &taskptr->account, "request log record (account)");
    taskptr->hasbase = buf[17] != 0;
    if (taskptr->hasbase)
        packedtumbler(&r, &taskptr->base, "request log record (base)");
    else
        tumblerclear(&taskptr->base);
    if (buf[16] & LOGIMPORT) {
        if (r.end - r.p < RECIMPORT)
            gerror("enf.log: an import's record too short for its bytes' address\n");
        xu.log.replayaddr = (int64_t)diskget64((unsigned char *)r.p);
        xu.log.replaylength = (int64_t)diskget64((unsigned char *)r.p + 8);
        r.p += RECIMPORT;
    }
    if (r.end - r.p < 4 || (reqlen = diskget32((unsigned char *)r.p)) != (size_t)(r.end - r.p - 4))
        gerror("enf.log: a record whose request does not fill it\n");
    taskptr->reqbuf = r.p + 4;
    taskptr->reqlen = taskptr->reqcap = (INT)reqlen;
    taskptr->reqpos = 0;
    taskptr->framed = TRUE;
    taskptr->charinbuff = FALSE;
    /* The request number, as getrequest() reads it (it was accepted then). */
    for (i = 0; i < taskptr->reqlen && taskptr->reqbuf[i] >= '0' && taskptr->reqbuf[i] <= '9' &&
                request < NREQUESTS;
         ++i)
        request = request * 10 + (taskptr->reqbuf[i] - '0');
    if (i == 0 || i == taskptr->reqlen ||
        (taskptr->reqbuf[i] != '~' && taskptr->reqbuf[i] != '\n') || request >= NREQUESTS ||
        requestfns[request] == nullfun) {
        fprintf(stderr, "enf.log: request %llu is not a request\n", (unsigned long long)seq);
        gerror("enf.log: a record that is not a request\n");
    }
    taskptr->reqpos = i + 1;
    xu.log.replayflags = buf[16];
    xu.log.replayimportused = FALSE;
    xu_clearfailure();
    code = xu_runrequest(requestfns[request], taskptr);
    if (code == XU_OK)
        code = xu_refusal();
    if (code == XU_OK && (xu.log.replayflags & LOGIMPORT) && !xu.log.replayimportused) {
        fprintf(stderr,
                "enf.log: request %llu (%" XU_PRId ") names an import's bytes but did not "
                "import them\n",
                (unsigned long long)seq, request);
        gerror("enf.log: a request that does not replay\n");
    }
    if (code != XU_OK || !xu_requestchanged()) {
        fprintf(stderr, "enf.log: request %llu (%" XU_PRId ") %s on replay: %s\n",
                (unsigned long long)seq, request, code != XU_OK ? "failed" : "changed nothing",
                xu_failmessage());
        gerror("enf.log: a request that does not replay\n");
    }
    xu.log.lastseq = seq;
    tfree(taskptr);
    reaptobudget();
    reqlogmemory(); /* as dorequest() does: the same checkpoints for memory */
    taskptr->reqbuf = NULL;
    taskptr->reqcap = taskptr->reqlen = 0;
    taskptr->framed = FALSE;
}

/*
 * Open enf.log (made if there is none) once the trees are open, replay the
 * records after the last checkpoint's, checkpoint what they changed, and
 * cut the log back to its header.  A log of another format or protocol is
 * replayed by nothing: with records still to replay it is refused, else
 * started afresh (a clean exit leaves none).
 */
void reqlogopen(void) {
    unsigned char h[LOGHEADERBYTES], *buf = NULL;
    size_t bufsize = 0, n;
    off_t size, off;
    uint64_t seq, replayed = 0;
    bool samekind;
    typetask task;
    FILE *sink;

    if ((xu.log.logfd = open(LOGFILE, O_RDWR | O_CREAT, 0666)) < 0)
        logfail("cannot open it");
    if ((size = lseek(xu.log.logfd, 0, SEEK_END)) < 0)
        logfail("cannot find its end");
    if (size < LOGHEADERBYTES || !readfully(xu.log.logfd, 0, h, sizeof(h))) {
        segreplayed();
        putheader(); /* new, or made by a process that ended before writing its header */
        return;
    }
    if (diskget32(h) != LOGMAGIC)
        gerror("enf.log is not a request log: refusing to use the store\n");
    samekind = diskget32(h + 4) == LOGFORMAT && diskget32(h + 8) == ENFFORMAT &&
               diskget32(h + 12) == LOGPROTOCOL;
    inittask(&task);
    if (!(sink = fopen("/dev/null", "w")))
        gerror("cannot open /dev/null\n");
    task.outp = sink;
    for (off = LOGHEADERBYTES; (n = readrecord(off, size, &buf, &bufsize)) != 0; off += (off_t)n) {
        seq = diskget64(buf + 4);
        if (seq <= xu.log.lastseq)
            continue; /* the last checkpoint includes it */
        if (seq != xu.log.lastseq + 1) {
            fprintf(stderr, "enf.log: request %llu follows %llu\n", (unsigned long long)seq,
                    (unsigned long long)xu.log.lastseq);
            gerror("enf.log: requests missing\n");
        }
        if (!samekind) {
            fprintf(stderr,
                    "enf.log has requests that the last checkpoint does not include, written by "
                    "another version of the backend (log format %u, enf.enf format %u, protocol "
                    "%u): run that version on this store to checkpoint them\n",
                    (unsigned)diskget32(h + 4), (unsigned)diskget32(h + 8),
                    (unsigned)diskget32(h + 12));
            gerror("enf.log was written by another version\n");
        }
        if (isxumain) {
            fprintf(stderr, "enf.log has requests that the last checkpoint does not include; "
                            "xumain cannot replay them: run backend on this store first\n");
            gerror("enf.log needs a replay\n");
        }
        if (!xu.log.reqlogreplaying)
            fprintf(stderr, "enf.log: replaying from request %llu\n", (unsigned long long)seq);
        xu.log.reqlogreplaying = TRUE;
        replay(&task, buf, n, seq);
        ++replayed;
    }
    /* A torn record ends the log: it and anything after it were never
       acknowledged (no reply before their sync). */
    if (xu.log.reqlogreplaying)
        fprintf(stderr, "enf.log: %llu requests replayed\n", (unsigned long long)replayed);
    xu.log.reqlogreplaying = FALSE;
    free(buf);
    fclose(sink);
    tfree(&task);
    segreplayed(); /* the bytes of requests never answered */
    reqlogcheckpointnow();
    putheader();
}
