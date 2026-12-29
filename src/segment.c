/* Content outside the trees: the active segment file (TODO 43).
 *
 * Inserted text is appended to the active segment at once, in the change
 * phase of its request (segappend()), past the committed length; the
 * checkpoint makes it durable before anything that refers to it
 * (segsync(), the first step of writecheckpoint()) and records the new
 * committed length in the slot (segcheckpoint()).  Bytes past the committed
 * length -- of a request that aborted, or a crash -- are cut off when the
 * store is opened (segopen()).  Retrieval reads with pread(), through the
 * operating system's page cache (segread()).  docs/storage.md 2.12.
 */
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "segment.h"
#include "settings.h"
#include "stats.h"

static int64_t activeseg;    /* the active segment's number */
static int64_t committed;    /* its committed length (the last checkpoint's) */
static int64_t written;      /* its length: committed plus this checkpoint's appends */
static int segfd = -1;       /* its file, once opened */
static bool dirnew, filenew; /* created since the last checkpoint: sync their directories */

static void segpath(int64_t seg, char *buf, size_t size) {
    snprintf(buf, size, "%s/%016llx", SEGDIR, (unsigned long long)seg);
}

static void segfail(const char *what, int64_t seg) {
    char path[64];

    segpath(seg, path, sizeof(path));
    fprintf(stderr, "%s: %s (%s)\n", path, what, errno ? strerror(errno) : "");
    gerror("segment file: cannot use it\n");
}

/* Open the active segment's file, creating it (and the directory) if need
   be. */
static void segopenfile(bool create) {
    char path[64];

    if (segfd >= 0)
        return;
    segpath(activeseg, path, sizeof(path));
    errno = 0;
    if (create && mkdir(SEGDIR, 0777) == 0)
        dirnew = TRUE;
    else if (create && errno != EEXIST)
        segfail("cannot make the directory", activeseg);
    errno = 0;
    segfd = open(path, O_RDWR | (create ? O_CREAT : 0), 0666);
    if (segfd < 0) {
        if (!create && errno == ENOENT)
            return;
        segfail("cannot open", activeseg);
    }
    if (create)
        filenew = TRUE; /* (or it was left by a crash: syncing is harmless) */
}

/* A new store: no segment written yet; the first append makes SEGFIRST. */
void segnewstore(void) {
    segclose();
    activeseg = SEGFIRST;
    committed = written = 0;
    dirnew = filenew = FALSE;
}

/*
 * segopen(cp) -- opening a store: the active segment and its committed
 * length from the slot cp.  The file is cut to that length (the appends of
 * a request that did not commit); one that is shorter, or missing while
 * the slot counts bytes in it, means the store is damaged: stop.
 */
void segopen(const typecheckpoint *cp) {
    struct stat st;

    segclose();
    dirnew = filenew = FALSE;
    if (cp->activesegment < SEGFIRST || cp->activelength < 0 || cp->activelength > SEGRANGE)
        gerror("enf.enf: bad checkpoint slot (segment)\n");
    activeseg = cp->activesegment;
    committed = written = cp->activelength;
    segopenfile(FALSE);
    if (segfd < 0) {
        if (committed != 0)
            segfail("missing, but the checkpoint has bytes in it", activeseg);
        return;
    }
    if (fstat(segfd, &st) != 0)
        segfail("cannot stat", activeseg);
    if (st.st_size < committed)
        segfail("shorter than the checkpoint says", activeseg);
    if (st.st_size > committed && ftruncate(segfd, (off_t)committed) != 0)
        segfail("cannot cut the bytes past its committed length", activeseg);
}

void segclose(void) {
    if (segfd >= 0 && close(segfd) != 0)
        perror("close segment");
    segfd = -1;
}

/* The bytes the active segment can still take (at most XU_INT_MAX). */
INT segroom(void) {
    int64_t room = SEGRANGE - written;

    return room > XU_INT_MAX ? XU_INT_MAX : (INT)room; /* fits: just checked */
}

/*
 * segappend(bytes, n) -- append n bytes to the active segment; their stream
 * address.  The caller has checked segroom() in its read phase.
 */
typestreamaddr segappend(const char *bytes, INT n) {
    typestreamaddr a;

    if (n < 0 || n > segroom())
        gerror("segappend: no room in the active segment\n");
    segopenfile(TRUE);
    if (!writefully(segfd, (off_t)written, bytes, (size_t)n))
        segfail("cannot write", activeseg);
    a = activeseg * SEGRANGE + written;
    written += n;
    return a;
}

/* The n bytes at stream address a are written (an extent read from enf.enf
   must name only such bytes). */
bool segextentvalid(typestreamaddr a, INT n) {
    return a >= 0 && n >= 0 && a / SEGRANGE == activeseg && a % SEGRANGE <= written - n;
}

/* Read the n bytes at stream address a into buf. */
void segread(typestreamaddr a, char *buf, INT n) {
    if (!segextentvalid(a, n))
        gerror("segread: an extent beyond what the segments hold\n");
    if (n == 0)
        return;
    segopenfile(FALSE);
    if (segfd < 0 || !readfully(segfd, (off_t)(a % SEGRANGE), buf, (size_t)n))
        segfail("cannot read", activeseg);
}

/* Make a directory's entries durable. */
static void syncdir(const char *dir) {
    int fd = open(dir, O_RDONLY);

    if (fd < 0 || fsync(fd) != 0) {
        perror(dir);
        gerror("segment file: cannot sync its directory\n");
    }
    close(fd);
}

/*
 * segsync() -- the first step of a checkpoint: make this checkpoint's
 * appends durable, and a new file's and directory's names, before the
 * nodes that refer to them.  A plain fsync(): on macOS the checkpoint's
 * F_FULLFSYNC of enf.enf that follows flushes the drive's cache for both.
 */
void segsync(void) {
    if (written == committed && !filenew && !dirnew)
        return;
    if (unsafenosync) /* benchmarks only (settings.c) */
        return;
    ++xustats.syncs;
    if (segfd >= 0 && fsync(segfd) != 0)
        segfail("cannot sync", activeseg);
    if (filenew)
        syncdir(SEGDIR);
    if (dirnew)
        syncdir(".");
}

/* The slot's segment fields for the checkpoint being written; from now on
   its appends are committed (once the slot is durable). */
void segcheckpoint(typecheckpoint *cp) {
    cp->segshift = SEGSHIFT;
    cp->activesegment = activeseg;
    cp->activelength = written;
    committed = written;
    dirnew = filenew = FALSE;
}
