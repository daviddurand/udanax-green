/*
 * backup.c -- backups of a live store (TODO 48; docs/storage.md 2.14).
 *
 * A consistent copy of a store is a checkpoint: its slot, the blocks it
 * names (nodes, space map, segment table) and the bytes of the segment
 * files its segments use -- the sealed segments, which never change, and
 * the active one up to its committed length.  So a backup starts with a
 * checkpoint, between requests, and takes note of it: the slot as on disk,
 * the blocks in use then (diskinusecopy()) and the segment files
 * (segfileranges()).  Requests go on while it copies, in steps between
 * rounds of requests (backupstep()); nothing it needs is written again:
 *
 *  - a committed block is never written (docs/storage.md 2.7), and the
 *    checkpoint's blocks that later checkpoints free are kept in use until
 *    the backup is done (the pin: backupdefer(), from diskfree()), so they
 *    are never reused;
 *  - sealed segments never change, and the active segment's file only grows
 *    past the checkpoint's committed length (every cut, an abandoned import
 *    or the opening's, is back to a later checkpoint's length).
 *
 * The copy is a store directory: enf.enf with the checkpoint's blocks at
 * their block numbers and nothing (holes) in between, the slot in its slot
 * and the other slot empty; enf.seg/ with the files, cloned where the file
 * system can, else copied (a sealed file that the previous backup of the
 * same store has, with the same length, is hard-linked to it instead); no
 * request log; and backup.manifest, which names the store (its id), the
 * checkpoint and the files.  It is made in DEST.partial, everything synced,
 * the slot written last and synced, then renamed to DEST and the rename
 * synced: a copy cut off at any point has no valid slot or still has the
 * .partial name, and is never taken for a backup.  A failure (a full disk)
 * removes the partial copy; the live store is only read.  Nothing of a
 * backup is persistent in the store: a crash of the server during one
 * leaves the store as any crash does, and the partial copy behind.
 *
 * backupverify() checks a copy where it lies, writing nothing (backend -V).
 */
/* flock() is hidden on Darwin by the Makefile's _XOPEN_SOURCE unless
   _DARWIN_C_SOURCE is set (as in disk.c). */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#endif
#include <assert.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "coredisk.h"
#include "segment.h"
#include "settings.h"
#include "reqlog.h"
#include "backup.h"
#include "engine.h"

enum { PHASEBLOCKS, PHASEFILES, PHASEFINISH };

#define MANIFESTVERSION 1
#define BACKUPCHUNK (1 << 20) /* bytes copied at a time */

/*
 * Crash injection (as segwritelimit, docs/storage.md section 4): before
 * every write, link, clone, sync and rename of a backup; when
 * backupwritelimit is 0 or more, that many more are done and the process
 * ends at the next one.  test.backup_fault makes the Nth one fail instead,
 * as on a full disk.
 */
INT backupwritelimit = -1;

/* Before an operation on the copy: FALSE (errno ENOSPC) if test.backup_fault
   says it fails. */
static bool backuphook(void) {
    if (backupwritelimit == 0)
        _exit(diskcrashstatus);
    if (backupwritelimit > 0)
        --backupwritelimit;
    if (++xu.backup.ops == testbackupfault) {
        errno = ENOSPC;
        return FALSE;
    }
    return TRUE;
}

/* ------------------------------------------------------------ paths */

/* dir/name into buf; FALSE if it does not fit. */
static bool joinpath(char *buf, size_t size, const char *dir, const char *name) {
    int n = snprintf(buf, size, "%s/%s", dir, name);

    return n > 0 && (size_t)n < size;
}

/* The directory a path is in, into buf ("." for none). */
static void parentdir(const char *path, char *buf, size_t size) {
    const char *slash = strrchr(path, '/');

    if (!slash)
        snprintf(buf, size, ".");
    else if (slash == path)
        snprintf(buf, size, "/");
    else
        snprintf(buf, size, "%.*s", (int)(slash - path), path);
}

/* Sync the directory dir (a name made or removed in it); FALSE on failure. */
static bool syncdirectory(const char *dir) {
    int fd;
    bool ok;

    if (!backuphook())
        return FALSE;
    if (unsafenosync) /* benchmarks and the unit tests (settings.c) */
        return TRUE;
    if ((fd = open(dir, O_RDONLY)) < 0)
        return FALSE;
    ok = fsync(fd) == 0;
    close(fd);
    return ok;
}

static bool syncfd(int fd) {
    if (!backuphook())
        return FALSE;
    return unsafenosync || fsync(fd) == 0;
}

/* A segment file's name in a copy: dir/enf.seg/<16 hex digits>. */
static bool copysegpath(char *buf, size_t size, const char *dir, int64_t file) {
    char name[64];

    segpath(file, name, sizeof(name));
    return joinpath(buf, size, dir, name);
}

/* Whether name is a segment file's: 16 hex digits. */
static bool issegname(const char *name) {
    int i;

    for (i = 0; i < 16; ++i)
        if (!name[i] || !strchr("0123456789abcdef", name[i]))
            return FALSE;
    return name[16] == '\0';
}

/*
 * Remove a partial copy (a failed backup, or one cut off by a crash): only
 * the names a backup makes -- enf.enf, backup.manifest, enf.seg/ and the
 * segment files in it -- so that a directory that is not a partial copy is
 * never emptied: then it stays, and FALSE.
 */
static bool removepartial(const char *dir) {
    char path[BACKUPPATHMAX + 64], seg[BACKUPPATHMAX + 64];
    DIR *d;
    struct dirent *e;

    if (!joinpath(seg, sizeof(seg), dir, SEGDIR))
        return FALSE;
    if ((d = opendir(seg))) {
        while ((e = readdir(d))) {
            if (issegname(e->d_name) && joinpath(path, sizeof(path), seg, e->d_name))
                (void)unlink(path);
        }
        closedir(d);
        (void)rmdir(seg);
    }
    if (joinpath(path, sizeof(path), dir, "enf.enf"))
        (void)unlink(path);
    if (joinpath(path, sizeof(path), dir, BACKUPMANIFEST))
        (void)unlink(path);
    if (rmdir(dir) != 0 && errno != ENOENT) {
        fprintf(stderr, "backup: cannot remove %s (%s): not a partial backup?\n", dir,
                strerror(errno));
        return FALSE;
    }
    return TRUE;
}

/* ------------------------------------------------------------ manifests */

typedef struct {
    unsigned char storeid[STOREIDBYTES];
    uint64_t sequence;
    int64_t highwater;
    typesegfilerange *files;
    int64_t nfiles, cap;
} typemanifest;

static bool hexbytes(const char *hex, unsigned char *out, size_t n) {
    size_t i;
    unsigned v;

    if (strlen(hex) != 2 * n)
        return FALSE;
    for (i = 0; i < n; ++i) {
        if (!isxdigit((unsigned char)hex[2 * i]) || !isxdigit((unsigned char)hex[2 * i + 1]) ||
            sscanf(hex + 2 * i, "%2x", &v) != 1)
            return FALSE;
        out[i] = (unsigned char)v; /* two hex digits: at most 255 */
    }
    return TRUE;
}

/*
 * Read dir/backup.manifest into m, checking that it is complete (its last
 * line "end") and made by a build like this one.  FALSE, with the reason in
 * err, if not.  The caller frees m->files.
 */
static bool readmanifest(const char *dir, typemanifest *m, char *err, size_t errsize) {
    char path[BACKUPPATHMAX + 64], line[256], word[64], arg[64], kind[16];
    FILE *f;
    long long a, b;
    bool ended = FALSE, havestore = FALSE, haveseq = FALSE, ok = TRUE;
    int version = 0;

    memset(m, 0, sizeof(*m));
    if (!joinpath(path, sizeof(path), dir, BACKUPMANIFEST) || !(f = fopen(path, "r"))) {
        snprintf(err, errsize, "%s: no %s: not a complete backup", dir, BACKUPMANIFEST);
        return FALSE;
    }
    while (ok && !ended && fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%63s", word) != 1)
            continue;
        if (!strcmp(word, "xanadu-backup"))
            ok = sscanf(line, "%*s %d", &version) == 1 && version == MANIFESTVERSION;
        else if (!strcmp(word, "store"))
            ok = havestore =
                sscanf(line, "%*s %63s", arg) == 1 && hexbytes(arg, m->storeid, STOREIDBYTES);
        else if (!strcmp(word, "format"))
            ok = sscanf(line, "%*s %lld", &a) == 1 && a == ENFFORMAT;
        else if (!strcmp(word, "words"))
            ok = sscanf(line, "%*s %lld", &a) == 1 && a == XU_WORD_BITS;
        else if (!strcmp(word, "places"))
            ok = sscanf(line, "%*s %lld", &a) == 1 && a == NPLACES;
        else if (!strcmp(word, "blocksize"))
            ok = sscanf(line, "%*s %lld", &a) == 1 && a == NUMBYTESINLOAF;
        else if (!strcmp(word, "checkpoint"))
            ok = haveseq = sscanf(line, "%*s %lld", &a) == 1 && a > 0 &&
                           (m->sequence = (uint64_t)a, TRUE); /* (a > 0) */
        else if (!strcmp(word, "highwater"))
            ok = sscanf(line, "%*s %lld", &a) == 1 && a >= FIRSTDATABLOCK && a <= XU_BLOCK_MAX &&
                 (m->highwater = a, TRUE);
        else if (!strcmp(word, "file")) {
            a = 0;
            ok = sscanf(line, "%*s %63s %lld %15s", arg, &b, kind) == 3 && issegname(arg) &&
                 b > 0 && (!strcmp(kind, "sealed") || !strcmp(kind, "active"));
            if (ok)
                a = (long long)strtoull(arg, NULL, 16); /* 16 hex digits: the file's number */
            ok = ok && a >= SEGFIRST && (m->nfiles == 0 || a > m->files[m->nfiles - 1].file);
            if (ok) {
                if (m->nfiles == m->cap) {
                    m->cap = m->cap ? 2 * m->cap : 16;
                    if (!(m->files = realloc(m->files, (size_t)m->cap * sizeof(*m->files))))
                        gerror("backup: out of memory\n");
                }
                m->files[m->nfiles].file = a;
                m->files[m->nfiles].length = b;
                m->files[m->nfiles].sealed = !strcmp(kind, "sealed");
                ++m->nfiles;
            }
        }
        else if (!strcmp(word, "end"))
            ended = TRUE;
        else
            ok = FALSE;
    }
    fclose(f);
    if (!ok || !ended || version != MANIFESTVERSION || !havestore || !haveseq ||
        m->highwater == 0) {
        snprintf(err, errsize,
                 "%s: %s is incomplete, damaged, or made by another build (format %d, %d-bit "
                 "digits, %d places, %d-byte blocks)",
                 dir, BACKUPMANIFEST, ENFFORMAT, XU_WORD_BITS, NPLACES, (int)NUMBYTESINLOAF);
        free(m->files);
        m->files = NULL;
        return FALSE;
    }
    return TRUE;
}

/* Write the manifest of the backup being made into its directory, synced. */
static bool writemanifest(void) {
    char path[BACKUPPATHMAX + 64], id[2 * STOREIDBYTES + 1], *buf;
    size_t size = 512 + (size_t)xu.backup.nfiles * 64, n;
    int64_t i;
    int fd;
    bool ok;

    if (!(buf = malloc(size)))
        gerror("backup: out of memory\n");
    storeidstring(diskstoreid(), id);
    n = (size_t)snprintf(buf, size,
                         "xanadu-backup %d\nstore %s\nformat %d\nwords %d\nplaces %d\n"
                         "blocksize %d\ncheckpoint %llu\nhighwater %lld\n",
                         MANIFESTVERSION, id, ENFFORMAT, XU_WORD_BITS, NPLACES, (int)NUMBYTESINLOAF,
                         (unsigned long long)xu.backup.sequence, (long long)xu.backup.highwater);
    for (i = 0; i < xu.backup.nfiles; ++i)
        n += (size_t)snprintf(buf + n, size - n, "file %016llx %lld %s\n",
                              (unsigned long long)xu.backup.files[i].file,
                              (long long)xu.backup.files[i].length,
                              xu.backup.files[i].sealed ? "sealed" : "active");
    n += (size_t)snprintf(buf + n, size - n, "end\n");
    assert(n < size);
    fd = -1;
    if (joinpath(path, sizeof(path), xu.backup.partial, BACKUPMANIFEST))
        fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    ok = fd >= 0;
    if (ok) {
        ok = backuphook() && writefully(fd, 0, buf, n) && syncfd(fd);
        if (close(fd) != 0)
            ok = FALSE;
    }
    free(buf);
    return ok;
}

/* ------------------------------------------------------------ the pin */

static bool snapbit(typediskloafptrdigit n) {
    return n >= 0 && n / 8 < xu.backup.snapsize && (xu.backup.snap[n / 8] >> (n % 8)) & 1;
}

/*
 * From diskfree(): block n is being freed.  If it is one of the blocks of
 * the checkpoint the backup is copying, it stays in use -- so it is not
 * reused, and keeps what the backup reads -- until the backup is done
 * (unpin()); TRUE then.  Only the frees after a durable checkpoint can
 * reach such a block: the rest are of fresh blocks, written since.
 */
bool backupdefer(typediskloafptrdigit n) {
    typeblocklist *l = &xu.backup.pinned;

    if (!xu.backup.active || !snapbit(n))
        return FALSE;
    if (l->n == l->size) {
        l->size = l->size ? 2 * l->size : 256;
        if (!(l->blocks = realloc(l->blocks, (size_t)l->size * sizeof(*l->blocks))))
            gerror("backup: out of memory\n");
    }
    l->blocks[l->n++] = n; /* (once: it stays in use, so it is not freed again) */
    return TRUE;
}

/* The backup is over: free the blocks it kept in use (free: they are no
   checkpoint's since the checkpoint that freed them is durable). */
static void unpin(bool freethem) {
    INT i, n = xu.backup.pinned.n;

    xu.backup.active = FALSE;
    xu.backup.pinned.n = 0;
    for (i = 0; freethem && i < n; ++i)
        diskfree(xu.backup.pinned.blocks[i]);
    free(xu.backup.snap);
    xu.backup.snap = NULL;
    xu.backup.snapsize = 0;
}

/* ------------------------------------------------------------ the copy */

static void closefds(void) {
    if (xu.backup.srcfd >= 0)
        close(xu.backup.srcfd);
    if (xu.backup.dstfd >= 0)
        close(xu.backup.dstfd);
    if (xu.backup.enffd >= 0)
        close(xu.backup.enffd);
    xu.backup.srcfd = xu.backup.dstfd = xu.backup.enffd = -1;
}

/* End the backup: its descriptors closed, its lists freed, the pin taken
   off (the blocks freed if freethem). */
static void finishbackup(bool freethem) {
    closefds();
    free(xu.backup.files);
    free(xu.backup.prevfiles);
    xu.backup.files = xu.backup.prevfiles = NULL;
    xu.backup.nfiles = xu.backup.nprevfiles = 0;
    unpin(freethem);
}

/* The backup failed: say why, remove the partial copy, end it. */
static backupstatus backupfail(const char *fmt, ...) {
    va_list ap;
    int e = errno;

    fprintf(stderr, "backup %s failed: ", xu.backup.dest);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "%s%s; the store is not affected\n", e ? ": " : "", e ? strerror(e) : "");
    closefds();
    (void)removepartial(xu.backup.partial);
    finishbackup(TRUE);
    return BACKUPFAILED;
}

/*
 * After an internal error (enginerestart(), entexit.c) or when the server
 * stops: the backup being made, if any, is given up and its partial copy
 * removed.  The pinned blocks are not freed: the engine is reopened (or the
 * process ends), and with it the blocks in use.
 */
void backupabandon(const char *why) {
    if (!xu.backup.active)
        return;
    fprintf(stderr, "backup %s abandoned: %s\n", xu.backup.dest, why);
    closefds();
    (void)removepartial(xu.backup.partial);
    finishbackup(FALSE);
}

/* For the tests: forget a backup without touching anything (the process
   simulates a crash). */
void backupforget(void) {
    closefds();
    finishbackup(FALSE);
}

bool backuprunning(void) {
    return xu.backup.active;
}

/* The file the previous backup has as f, if it is sealed there and here
   with the same length: link it. */
static bool prevhas(const typesegfilerange *f) {
    int64_t i;

    if (!f->sealed)
        return FALSE;
    for (i = 0; i < xu.backup.nprevfiles; ++i) {
        if (xu.backup.prevfiles[i].file == f->file)
            return xu.backup.prevfiles[i].sealed && xu.backup.prevfiles[i].length == f->length;
    }
    return FALSE;
}

/*
 * Take note of the checkpoint just made and start copying it into
 * xu.backup.partial (made here; xu.backup.dest is where it goes).
 */
static bool begincopy(char *err, size_t errsize) {
    char path[BACKUPPATHMAX + 64];
    int fd = xu.disk.enffiledes;

    assert(!enfiladesmodified() && !xu.backup.active);
    xu.backup.sequence = xu.alloc.checkpointsequence;
    if (!readfully(fd, (off_t)(xu.backup.sequence & 1) * NUMBYTESINLOAF, &xu.backup.slot,
                   sizeof(xu.backup.slot))) {
        snprintf(err, errsize, "cannot read the checkpoint slot: %s", strerror(errno));
        return FALSE;
    }
    if (lstat(xu.backup.partial, &(struct stat){0}) == 0 && !removepartial(xu.backup.partial)) {
        snprintf(err, errsize, "%s is in the way", xu.backup.partial);
        return FALSE;
    }
    errno = 0;
    if (!backuphook() || mkdir(xu.backup.partial, 0777) != 0 ||
        !joinpath(path, sizeof(path), xu.backup.partial, SEGDIR) || !backuphook() ||
        mkdir(path, 0777) != 0 || !joinpath(path, sizeof(path), xu.backup.partial, "enf.enf") ||
        (xu.backup.enffd = open(path, O_RDWR | O_CREAT | O_EXCL, 0644)) < 0) {
        snprintf(err, errsize, "cannot make %s: %s", xu.backup.partial,
                 errno ? strerror(errno) : "path too long");
        (void)removepartial(xu.backup.partial);
        return FALSE;
    }
    /* The blocks in use now are the checkpoint's; its high-water mark is the
       slot's (taken before the checkpoint cut the file's free tail: the
       blocks between are free, holes in the copy; the cast fits: the slot
       was written from the high-water mark in memory). */
    xu.backup.snap = diskinusecopy(&xu.backup.snapsize, &xu.backup.highwater);
    xu.backup.highwater = (typediskloafptrdigit)diskgeti64(xu.backup.slot.highwater);
    xu.backup.nfiles = segfileranges(&xu.backup.files);
    xu.backup.nextblock = FIRSTDATABLOCK;
    xu.backup.nextfile = 0;
    xu.backup.fileoff = 0;
    xu.backup.blocks = 0;
    xu.backup.linked = xu.backup.cloned = xu.backup.copied = xu.backup.bytes = 0;
    xu.backup.phase = PHASEBLOCKS;
    xu.backup.pinned.n = 0;
    xu.backup.active = TRUE;
    fprintf(stderr, "backup %s: checkpoint %llu, %" XU_PRId " blocks, %lld segment files%s%s\n",
            xu.backup.dest, (unsigned long long)xu.backup.sequence, xu.backup.highwater,
            (long long)xu.backup.nfiles, xu.backup.prev[0] ? ", after " : "", xu.backup.prev);
    return TRUE;
}

static bool setpaths(const char *dest, const char *prev, char *err, size_t errsize) {
    if (strlen(dest) == 0 || strlen(dest) >= BACKUPPATHMAX || strlen(prev) >= BACKUPPATHMAX) {
        snprintf(err, errsize, "bad backup path");
        return FALSE;
    }
    snprintf(xu.backup.dest, sizeof(xu.backup.dest), "%s", dest);
    snprintf(xu.backup.partial, sizeof(xu.backup.partial), "%s%s", dest, BACKUPPARTIAL);
    snprintf(xu.backup.prev, sizeof(xu.backup.prev), "%s", prev);
    return TRUE;
}

/* The previous backup's files, if it is one of this store and build. */
static bool takeprev(const char *prev, bool strict, char *err, size_t errsize) {
    typemanifest m;

    xu.backup.prevfiles = NULL;
    xu.backup.nprevfiles = 0;
    if (!prev[0])
        return TRUE;
    if (!readmanifest(prev, &m, err, errsize))
        return !strict;
    if (memcmp(m.storeid, diskstoreid(), STOREIDBYTES) != 0) {
        free(m.files);
        snprintf(err, errsize, "%s is a backup of another store", prev);
        return !strict;
    }
    xu.backup.prevfiles = m.files;
    xu.backup.nprevfiles = m.nfiles;
    return TRUE;
}

/*
 * backupstart(dest, prev, err) -- between requests: checkpoint, and start
 * a backup of that checkpoint into the new directory dest (which must not
 * exist); prev, if not "", is an earlier backup of this store whose sealed
 * segment files are linked rather than copied.  Then backupstep() until it
 * is done.  FALSE, with the reason in err, if it cannot start (nothing
 * made then).
 */
bool backupstart(const char *dest, const char *prev, char *err, size_t errsize) {
    struct stat st;

    if (xu.backup.active) {
        snprintf(err, errsize, "a backup (%s) is being made", xu.backup.dest);
        return FALSE;
    }
    if (!setpaths(dest, prev, err, errsize))
        return FALSE;
    if (lstat(dest, &st) == 0) {
        snprintf(err, errsize, "%s exists", dest);
        return FALSE;
    }
    if (!takeprev(prev, TRUE, err, errsize))
        return FALSE;
    reqlogcheckpointnow();
    if (!begincopy(err, errsize)) {
        free(xu.backup.prevfiles);
        xu.backup.prevfiles = NULL;
        xu.backup.nprevfiles = 0;
        return FALSE;
    }
    return TRUE;
}

/*
 * backupstartin(dir, err) -- as backupstart(), into a new directory in dir
 * named by the time (UTC) and the checkpoint, YYYYMMDDTHHMMSSZ-N (SIGUSR1:
 * backup.directory).  Partial copies left in dir are removed first; the
 * complete backup there of this store with the latest checkpoint is the
 * previous one.
 */
bool backupstartin(const char *dir, char *err, size_t errsize) {
    DIR *d;
    struct dirent *e;
    char path[BACKUPPATHMAX + 300], best[BACKUPPATHMAX + 300] = "", name[64], why[256];
    uint64_t bestseq = 0;
    size_t len;
    typemanifest m;
    time_t now;
    struct tm tm;
    struct stat st;

    if (xu.backup.active) {
        snprintf(err, errsize, "a backup (%s) is being made", xu.backup.dest);
        return FALSE;
    }
    if (!(d = opendir(dir))) {
        snprintf(err, errsize, "cannot open %s: %s", dir, strerror(errno));
        return FALSE;
    }
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.' || !joinpath(path, sizeof(path), dir, e->d_name))
            continue;
        len = strlen(e->d_name);
        if (len > strlen(BACKUPPARTIAL) &&
            !strcmp(e->d_name + len - strlen(BACKUPPARTIAL), BACKUPPARTIAL)) {
            fprintf(stderr, "backup: removing %s, left by a backup that did not finish\n", path);
            (void)removepartial(path);
            continue;
        }
        if (!readmanifest(path, &m, why, sizeof(why)))
            continue;
        free(m.files);
        /* the newest: the latest checkpoint of this store (its checkpoint
           numbers only grow; a store restored from a backup has a new id) */
        if (!memcmp(m.storeid, diskstoreid(), STOREIDBYTES) && (!best[0] || m.sequence > bestseq) &&
            strlen(path) < BACKUPPATHMAX) {
            snprintf(best, sizeof(best), "%s", path);
            bestseq = m.sequence;
        }
    }
    closedir(d);
    if (!takeprev(best, FALSE, err, errsize))
        return FALSE;
    reqlogcheckpointnow(); /* (the name needs its number) */
    now = time(NULL);
    gmtime_r(&now, &tm);
    strftime(name, sizeof(name), "%Y%m%dT%H%M%SZ", &tm);
    snprintf(name + strlen(name), sizeof(name) - strlen(name), "-%llu",
             (unsigned long long)xu.alloc.checkpointsequence);
    if (!joinpath(path, sizeof(path), dir, name) || !setpaths(path, best, err, errsize)) {
        snprintf(err, errsize, "backup.directory is too long");
        goto fail;
    }
    if (lstat(path, &st) == 0) {
        snprintf(err, errsize, "%s exists", path);
        goto fail;
    }
    if (begincopy(err, errsize))
        return TRUE;
fail:
    free(xu.backup.prevfiles);
    xu.backup.prevfiles = NULL;
    xu.backup.nprevfiles = 0;
    return FALSE;
}

/* Copy up to budget bytes of the checkpoint's blocks; TRUE when all are. */
static bool stepblocks(int64_t *budget, bool *failed) {
    typeuberrawdiskloaf raw;
    typediskloafptrdigit n;
    off_t off;

    for (n = xu.backup.nextblock; n < xu.backup.highwater && *budget > 0; ++n) {
        if (!snapbit(n))
            continue;
        off = (off_t)n * NUMBYTESINLOAF;
        if (!readfully(xu.disk.enffiledes, off, &raw, sizeof(raw))) {
            xu.backup.nextblock = n;
            backupfail("cannot read block %" XU_PRId " of enf.enf", n);
            *failed = TRUE;
            return FALSE;
        }
        if (!backuphook() || !writefully(xu.backup.enffd, off, &raw, sizeof(raw))) {
            backupfail("cannot write block %" XU_PRId, n);
            *failed = TRUE;
            return FALSE;
        }
        ++xu.backup.blocks;
        *budget -= NUMBYTESINLOAF;
    }
    xu.backup.nextblock = n;
    return n >= xu.backup.highwater;
}

/* Copy (link, clone) up to budget bytes of the segment files; TRUE when
   all are done. */
static bool stepfiles(int64_t *budget, bool *failed) {
    char src[64], dst[BACKUPPATHMAX + 64], old[BACKUPPATHMAX + 64];
    const typesegfilerange *f;
    char *buf = NULL;
    ssize_t got;
    int64_t want;
    struct stat st;

    while (xu.backup.nextfile < xu.backup.nfiles && *budget > 0) {
        f = &xu.backup.files[xu.backup.nextfile];
        segpath(f->file, src, sizeof(src));
        if (!copysegpath(dst, sizeof(dst), xu.backup.partial, f->file)) {
            backupfail("path too long");
            goto failed;
        }
        if (xu.backup.srcfd < 0) { /* a new file: link, clone, or start copying it */
            if (prevhas(f) && copysegpath(old, sizeof(old), xu.backup.prev, f->file) &&
                stat(old, &st) == 0 && st.st_size == f->length) {
                if (!backuphook()) {
                    backupfail("cannot link %s", dst);
                    goto failed;
                }
                if (link(old, dst) == 0) {
                    ++xu.backup.linked;
                    ++xu.backup.nextfile;
                    *budget -= NUMBYTESINLOAF;
                    continue;
                }
                /* (another device: clone or copy it) */
            }
            if ((xu.backup.srcfd = open(src, O_RDONLY)) < 0) {
                backupfail("cannot open %s", src);
                goto failed;
            }
            if (!testbackupcopy) {
                if (!backuphook()) {
                    backupfail("cannot clone %s", src);
                    goto failed;
                }
                if (segclonefile(xu.backup.srcfd, dst)) {
                    close(xu.backup.srcfd);
                    xu.backup.srcfd = -1;
                    if ((xu.backup.dstfd = open(dst, O_RDWR)) < 0 ||
                        fstat(xu.backup.dstfd, &st) != 0 || st.st_size < f->length) {
                        backupfail("cannot clone %s", src);
                        goto failed;
                    }
                    /* the active segment's appends since the checkpoint go */
                    if ((st.st_size > f->length &&
                         (!backuphook() || ftruncate(xu.backup.dstfd, (off_t)f->length) != 0)) ||
                        !syncfd(xu.backup.dstfd)) {
                        backupfail("cannot write %s", dst);
                        goto failed;
                    }
                    close(xu.backup.dstfd);
                    xu.backup.dstfd = -1;
                    ++xu.backup.cloned;
                    ++xu.backup.nextfile;
                    *budget -= NUMBYTESINLOAF;
                    continue;
                }
            }
            if (!backuphook() ||
                (xu.backup.dstfd = open(dst, O_WRONLY | O_CREAT | O_EXCL, 0644)) < 0) {
                backupfail("cannot make %s", dst);
                goto failed;
            }
            xu.backup.fileoff = 0;
        }
        if (!buf && !(buf = malloc(BACKUPCHUNK)))
            gerror("backup: out of memory\n");
        while (xu.backup.fileoff < f->length && *budget > 0) {
            want = f->length - xu.backup.fileoff;
            if (want > BACKUPCHUNK)
                want = BACKUPCHUNK;
            if (want > *budget) /* a step copies about backup.step_bytes */
                want = *budget;
            got = pread(xu.backup.srcfd, buf, (size_t)want, (off_t)xu.backup.fileoff);
            if (got < 0 && errno == EINTR)
                continue;
            if (got <= 0) {
                if (got == 0)
                    errno = 0;
                backupfail("cannot read %s (%s)", src, got == 0 ? "shorter than its segments" : "");
                goto failed;
            }
            if (!backuphook() ||
                !writefully(xu.backup.dstfd, (off_t)xu.backup.fileoff, buf, (size_t)got)) {
                backupfail("cannot write %s", dst);
                goto failed;
            }
            xu.backup.fileoff += got;
            xu.backup.bytes += got;
            *budget -= got;
        }
        if (xu.backup.fileoff < f->length)
            break; /* (the budget is spent) */
        if (!syncfd(xu.backup.dstfd)) {
            backupfail("cannot sync %s", dst);
            goto failed;
        }
        close(xu.backup.srcfd);
        close(xu.backup.dstfd);
        xu.backup.srcfd = xu.backup.dstfd = -1;
        ++xu.backup.copied;
        ++xu.backup.nextfile;
    }
    free(buf);
    return xu.backup.nextfile >= xu.backup.nfiles;
failed:
    free(buf);
    *failed = TRUE;
    return FALSE;
}

/* The end: enf.enf synced, the manifest, the slot written last, the
   directory renamed. */
static backupstatus finish(void) {
    char path[BACKUPPATHMAX + 64], parent[BACKUPPATHMAX];

    if (!backuphook() ||
        ftruncate(xu.backup.enffd, (off_t)xu.backup.highwater * NUMBYTESINLOAF) != 0 ||
        !syncfd(xu.backup.enffd))
        return backupfail("cannot write enf.enf");
    if (!writemanifest())
        return backupfail("cannot write %s", BACKUPMANIFEST);
    if (!joinpath(path, sizeof(path), xu.backup.partial, SEGDIR) || !syncdirectory(path))
        return backupfail("cannot sync %s", SEGDIR);
    /* The slot, marked as a backup's (a store opened from it takes a new
       id: diskrestored()): from now on the copy is a store. */
    diskput32(xu.backup.slot.flags, diskget32(xu.backup.slot.flags) | SLOTBACKUPCOPY);
    diskput32(xu.backup.slot.checksum, slotchecksum(&xu.backup.slot));
    if (!backuphook() ||
        !writefully(xu.backup.enffd, (off_t)(xu.backup.sequence & 1) * NUMBYTESINLOAF,
                    &xu.backup.slot, sizeof(xu.backup.slot)) ||
        !syncfd(xu.backup.enffd))
        return backupfail("cannot write the checkpoint slot");
    close(xu.backup.enffd);
    xu.backup.enffd = -1;
    if (!syncdirectory(xu.backup.partial))
        return backupfail("cannot sync %s", xu.backup.partial);
    if (!backuphook() || rename(xu.backup.partial, xu.backup.dest) != 0)
        return backupfail("cannot rename %s", xu.backup.partial);
    parentdir(xu.backup.dest, parent, sizeof(parent));
    if (!syncdirectory(parent)) {
        /* The copy is complete; only the rename may not be durable yet. */
        fprintf(stderr, "backup %s: cannot sync %s (%s)\n", xu.backup.dest, parent,
                strerror(errno));
    }
    fprintf(stderr,
            "backup %s done: checkpoint %llu, %" XU_PRId
            " blocks; segment files: %lld linked, %lld cloned, %lld copied (%lld bytes)\n",
            xu.backup.dest, (unsigned long long)xu.backup.sequence, xu.backup.blocks,
            (long long)xu.backup.linked, (long long)xu.backup.cloned, (long long)xu.backup.copied,
            (long long)xu.backup.bytes);
    finishbackup(TRUE);
    return BACKUPDONE;
}

/*
 * backupstep(budget) -- between requests: copy about budget bytes more of
 * the backup being made (a clone or a link counts as a block).  Returns
 * BACKUPRUNNING while there is more, BACKUPDONE when this step finished it,
 * BACKUPFAILED when it failed (reported, the partial copy removed), and
 * BACKUPIDLE if no backup is being made.
 */
backupstatus backupstep(int64_t budget) {
    bool failed = FALSE;

    if (!xu.backup.active)
        return BACKUPIDLE;
    if (xu.backup.phase == PHASEBLOCKS) {
        if (!stepblocks(&budget, &failed))
            return failed ? BACKUPFAILED : BACKUPRUNNING;
        xu.backup.phase = PHASEFILES;
    }
    if (xu.backup.phase == PHASEFILES) {
        if (!stepfiles(&budget, &failed))
            return failed ? BACKUPFAILED : BACKUPRUNNING;
        xu.backup.phase = PHASEFINISH;
    }
    return finish();
}

/* ------------------------------------------------------------ verifying */

static int verifyfail(const char *dir, const char *fmt, ...) {
    va_list ap;

    printf("backup %s: BAD: ", dir);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
    return 1;
}

/*
 * backupverify(dir) -- backend -V: check the backup in dir where it lies,
 * writing nothing: its manifest (complete, of this build); enf.enf's
 * checkpoint (the manifest's store and number), space map and segment
 * table, and every tree on disk (the sweep: every node reachable, in a
 * block of the map, none shared or orphaned, every extent within the
 * segments); and the segment files (those the manifest and the segments
 * name, each of its length).  Prints OK or what is wrong; the exit status
 * to give: 0 if it is good.  A damaged enf.enf may abort (gerror()), as
 * opening it would.
 */
int backupverify(const char *dir) {
    char err[512], path[BACKUPPATHMAX + 64], id[2 * STOREIDBYTES + 1];
    typemanifest m;
    typesegfilerange *files;
    int64_t n, i, bytes = 0;
    INT unreached, reached;
    struct stat st;
    int fd;

    if (strlen(dir) >= BACKUPPATHMAX)
        return verifyfail(dir, "path too long");
    if (!readmanifest(dir, &m, err, sizeof(err)))
        return verifyfail(dir, "%s", err);
    if (!joinpath(path, sizeof(path), dir, "enf.enf") || (fd = open(path, O_RDONLY)) < 0)
        return verifyfail(dir, "no enf.enf");
    if (flock(fd, LOCK_EX | LOCK_NB) != 0)
        return verifyfail(dir, "enf.enf is in use by another process: not a backup");
    if (chdir(dir) != 0) /* (the segment files are named relative to the store) */
        return verifyfail(dir, "cannot enter it");
    inithash();
    readcheckpoint(fd); /* (no valid slot: a partial copy -- gerror()) */
    /* Fixed: the manifest's high-water mark was the one in memory after the
       checkpoint, which trimfile() (diskalloc.c) had lowered by cutting the
       file's free tail, while the copied slot holds the mark from before the
       cut: so verify said BAD for a good copy whenever the checkpoint cut a
       tail (most small stores).  begincopy() takes the slot's mark. */
    if (!(xu.alloc.slotread.flags & SLOTBACKUPCOPY))
        return verifyfail(dir, "enf.enf's checkpoint is not a backup's (a store opened since?)");
    if (xu.alloc.checkpointsequence != m.sequence ||
        memcmp(xu.alloc.storeid, m.storeid, STOREIDBYTES) != 0 ||
        xu.alloc.slotread.highwater != m.highwater)
        return verifyfail(dir, "enf.enf's checkpoint is not the one %s names", BACKUPMANIFEST);
    if (fstat(fd, &st) != 0 || st.st_size != (off_t)m.highwater * NUMBYTESINLOAF)
        return verifyfail(dir, "enf.enf is not %lld blocks long", (long long)m.highwater);
    diskreadonly(fd);
    checkspacemap(fd);
    checksegtable(fd);
    reached = sweepdisk(&unreached);
    if (unreached != 0)
        return verifyfail(dir, "%" XU_PRId " blocks in the space map no tree reaches", unreached);
    n = segfileranges(&files);
    if (n != m.nfiles)
        return verifyfail(dir, "the segments use %lld files, %s names %lld", (long long)n,
                          BACKUPMANIFEST, (long long)m.nfiles);
    for (i = 0; i < n; ++i) {
        segpath(files[i].file, path, sizeof(path));
        if (files[i].file != m.files[i].file || files[i].length != m.files[i].length ||
            files[i].sealed != m.files[i].sealed)
            return verifyfail(dir, "%s: not as %s says", path, BACKUPMANIFEST);
        if (stat(path, &st) != 0)
            return verifyfail(dir, "%s is missing", path);
        if (st.st_size != files[i].length)
            return verifyfail(dir, "%s has %lld bytes, not %lld", path, (long long)st.st_size,
                              (long long)files[i].length);
        bytes += files[i].length;
    }
    free(files);
    free(m.files);
    close(fd);
    storeidstring(m.storeid, id);
    printf("backup %s: OK: store %s, checkpoint %llu, %" XU_PRId
           " blocks reached, %lld segment files, %lld bytes of content\n",
           dir, id, (unsigned long long)m.sequence, reached, (long long)n, (long long)bytes);
    fflush(stdout);
    return 0;
}
