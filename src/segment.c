/* Content outside the trees: segment files and the segment table (TODO 43).
 *
 * Inserted text is appended at once, in the change phase of its request
 * (segappend()), to the active segment, past its committed length; when the
 * active segment is full it is sealed and the next one, in a new file,
 * becomes active.  The checkpoint makes the appends durable before anything
 * that refers to them (segsync(), its first step), writes the changed
 * blocks of the segment table (segtablewrite()) and records in the slot the
 * active segment, its committed length, the segments' shift and the table's
 * root (segcheckpoint()).  Opening a store reads the table, cuts the active
 * segment to its committed length -- the appends of a request that did not
 * commit -- and removes the segment files that the table does not name,
 * made by a request that did not commit (segopen()).  Retrieval reads with
 * pread(), through the operating system's page cache (segread()).
 * docs/storage.md 2.12.
 *
 * The segment table maps each sealed segment (its number: a stream address
 * shifted right by segshift) to its file, the offset of its first byte in
 * the file and its length.  The active segment is not in it: its file is
 * named by its number, its bytes start at 0, and the slot has its length;
 * so a store whose first segment is not full has no table.  It is a copy-on-write radix tree of blocks in
 * enf.enf with the space map's block format (coredisk.h): an index block
 * holds the blocks of up to SPACEMAXFANOUT nodes below it; a leaf holds
 * SEGPERLEAF records of SEGRECORDBYTES bytes, for the segments from its
 * first on.  A checkpoint rewrites only the leaves that changed and their
 * paths to the root, into new blocks; the old ones are freed once it is
 * durable (segtablecheckpointed()), so the last checkpoint's table is never
 * written.  The table changes only when a segment is sealed or a file is
 * imported into segments of its own (and, later, when one is rewritten or
 * moved: TODO 44).
 *
 * An import (segimport(), TODO 45) puts a file's bytes into the segment
 * files in its request's read phase, where no checkpoint names them yet, so
 * that every failure -- an unreadable file, a full disk -- refuses the
 * request (import.c says why): a file smaller than import.append_max is appended to the active
 * segment, past its length, if it fits there; a larger one is cloned
 * (clonefile() on APFS, FICLONE on Linux) or else copied into a file of its
 * own, the segments after the active one.  segimportcommit(), in the change
 * phase, makes those bytes the segments' (the active segment's length, or
 * the table's records); segimportabandon() undoes segimport() when the
 * request fails before.
 */
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <sys/clonefile.h> /* fclonefileat() */
#elif defined(__linux__)
#include <linux/fs.h> /* FICLONE */
#include <sys/ioctl.h>
#endif
#include "segment.h"
#include "settings.h"
#include "stats.h"
#include "engine.h"

/* A segment table record on disk (little-endian, as every fixed-width field
   of enf.enf): */
#define SEGRECORDBYTES 32
#define SEGPERLEAF ((NUMBYTESINLOAF - SPACEMAPHEADERBYTES) / SEGRECORDBYTES)
#define SEGRECFILE 0    /* i64: the number of its file (enf.seg/<16 hex digits>) */
#define SEGRECOFFSET 8  /* i64: the offset of its first byte in the file */
#define SEGRECLENGTH 16 /* i64: its length */
#define SEGRECFLAGS 24  /* u32: SEGPRESENT, SEGSEALED */
#define SEGPRESENT 1u
#define SEGSEALED 2u

typedef struct segment {
    int64_t file, offset, length;
    uint32_t flags;
} typesegment;

/*
 * Crash injection for the segment files (as diskwritehook() for enf.enf,
 * docs/storage.md section 4): called before every append, sync of a segment
 * file and sync of a directory; when segwritelimit is 0 or more, that many
 * more are done and the process ends at the next one.
 */
INT segwritelimit = -1;

static void segwritehook(void) {
    if (segwritelimit < 0)
        return;
    if (segwritelimit == 0)
        _exit(diskcrashstatus);
    --segwritelimit;
}

static int64_t segrange(void) {
    return (int64_t)1 << xu.seg.segshift;
}

void segpath(int64_t file, char *buf, size_t size) {
    snprintf(buf, size, "%s/%016llx", SEGDIR, (unsigned long long)file);
}

_Noreturn static void segfail(const char *what, int64_t file) {
    char path[64];
    int e = errno;

    segpath(file, path, sizeof(path));
    fprintf(stderr, "%s: %s%s%s\n", path, what, e ? ": " : "", e ? strerror(e) : "");
    gerror("segment file: cannot use it\n");
}

static void *grow(void *p, int64_t *cap, int64_t need, size_t size) {
    int64_t n = *cap ? *cap : 16;

    if (need <= *cap)
        return p;
    while (n < need)
        n *= 2;
    if (!(p = realloc(p, (size_t)n * size)))
        gerror("segment table: out of memory\n");
    *cap = n;
    return p;
}

/* ------------------------------------------------------------ files */

/* Sync the file in cache slot i if it has unsynced appends. */
static void syncfd(int i) {
    if (xu.seg.segfds[i].fd < 0 || !xu.seg.segfds[i].dirty)
        return;
    xu.seg.segfds[i].dirty = FALSE;
    segwritehook();   /* (a crash point even without the syncs, for the tests) */
    if (unsafenosync) /* benchmarks only (settings.c) */
        return;
    ++xustats.syncs;
    if (fsync(xu.seg.segfds[i].fd) != 0)
        segfail("cannot sync", xu.seg.segfds[i].file);
}

/* Close cache slot i (its appends synced first: a checkpoint may count on
   them). */
static void closefd(int i) {
    if (!xu.seg.fdsready || xu.seg.segfds[i].fd < 0)
        return;
    syncfd(i);
    if (close(xu.seg.segfds[i].fd) != 0)
        perror("close segment");
    xu.seg.segfds[i].fd = -1;
}

static void closefds(void) {
    int i;

    for (i = 0; i < SEGFDS; ++i) {
        closefd(i);
        xu.seg.segfds[i].fd = -1;
        xu.seg.segfds[i].dirty = FALSE;
    }
    xu.seg.fdsready = TRUE;
}

/* The cache slot of segment file `file', opened (and made, with the
   directory, if create) as need be; -1 if it does not exist and !create. */
static int segslot(int64_t file, bool create) {
    char path[64];
    int i, fd;

    for (i = 0; i < SEGFDS; ++i)
        if (xu.seg.segfds[i].fd >= 0 && xu.seg.segfds[i].file == file)
            return i;
    segpath(file, path, sizeof(path));
    errno = 0;
    if (create && mkdir(SEGDIR, 0777) == 0)
        xu.seg.dirnew = TRUE;
    else if (create && errno != EEXIST)
        segfail("cannot make the directory", file);
    errno = 0;
    if ((fd = open(path, O_RDWR | (create ? O_CREAT : 0), 0666)) < 0) {
        if (!create && errno == ENOENT)
            return -1;
        segfail("cannot open", file);
    }
    if (create)
        xu.seg.filesnew = TRUE; /* (or left by a crash: syncing its name is harmless) */
    i = xu.seg.nextfd;
    xu.seg.nextfd = (xu.seg.nextfd + 1) % SEGFDS;
    closefd(i);
    xu.seg.segfds[i].file = file;
    xu.seg.segfds[i].fd = fd;
    xu.seg.segfds[i].dirty = FALSE;
    return i;
}

/* Its descriptor, or -1. */
static int segfd(int64_t file, bool create) {
    int i = segslot(file, create);

    return i < 0 ? -1 : xu.seg.segfds[i].fd;
}

/* ------------------------------------------------------------ the table */

static void marksegdirty(int64_t n) {
    int64_t leaf = n / SEGPERLEAF;

    xu.seg.dirtyleaves =
        grow(xu.seg.dirtyleaves, &xu.seg.dirtycap, xu.seg.ndirty + 1, sizeof(*xu.seg.dirtyleaves));
    xu.seg.dirtyleaves[xu.seg.ndirty++] = leaf;
}

/* Seal the active segment: it goes into the table, with its length, and
   segment n, in a file of its own, is the active one. */
static void sealsegment(int64_t n) {
    int64_t s = xu.seg.activeseg;

    xu.seg.segs = grow(xu.seg.segs, &xu.seg.segcap, s + 1, sizeof(*xu.seg.segs));
    while (xu.seg.nsegs <= s)
        memset(&xu.seg.segs[xu.seg.nsegs++], 0, sizeof(*xu.seg.segs));
    xu.seg.segs[s].file = s;
    xu.seg.segs[s].offset = 0;
    xu.seg.segs[s].length = xu.seg.written;
    xu.seg.segs[s].flags = SEGPRESENT | SEGSEALED;
    marksegdirty(s);
    xu.seg.activeseg = n;
    xu.seg.committed = xu.seg.written = 0;
}

/* Segment s's file, the offset of its first byte there and its length; s
   is the active segment or in the table. */
static int64_t segfile(int64_t s) {
    return s == xu.seg.activeseg ? s : xu.seg.segs[s].file;
}
static int64_t segoffset(int64_t s) {
    return s == xu.seg.activeseg ? 0 : xu.seg.segs[s].offset;
}
static int64_t seglength(int64_t s) {
    return s == xu.seg.activeseg ? xu.seg.written : xu.seg.segs[s].length;
}
static bool segexists(int64_t s) {
    return s == xu.seg.activeseg ||
           (s >= SEGFIRST && s < xu.seg.nsegs && (xu.seg.segs[s].flags & SEGPRESENT));
}

static void tableclear(void) {
    int k;

    for (k = 0; k < SEGTABLEMAXLEVELS; ++k) {
        free(xu.seg.tablenodes[k]);
        xu.seg.tablenodes[k] = NULL;
        xu.seg.ntablenodes[k] = 0;
    }
    xu.seg.tablelevel = 0;
    xu.seg.ndirty = xu.seg.noldtable = 0;
    xu.seg.nsegs = 0;
}

/* The segments a node of level k covers (more than the possible segments
   is all the same). */
static int64_t tablespan(int k) {
    int64_t s = SEGPERLEAF;

    while (k-- > 0 && s <= INT64_MAX / SPACEMAXFANOUT)
        s *= SPACEMAXFANOUT;
    return s;
}

static typediskloafptrdigit tablenodeget(int k, int64_t i) {
    return i < xu.seg.ntablenodes[k] ? xu.seg.tablenodes[k][i] : DISKPTRNULL;
}

static void tablenodeset(int k, int64_t i, typediskloafptrdigit block) {
    int64_t cap = xu.seg.ntablenodes[k], old = xu.seg.ntablenodes[k];

    if (i >= xu.seg.ntablenodes[k]) {
        xu.seg.tablenodes[k] = grow(xu.seg.tablenodes[k], &cap, i + 1, sizeof(**xu.seg.tablenodes));
        for (xu.seg.ntablenodes[k] = cap; old < cap; ++old)
            xu.seg.tablenodes[k][old] = DISKPTRNULL;
    }
    xu.seg.tablenodes[k][i] = block;
}

/* Fill mb as node i of level k; FALSE if it would hold nothing. */
static bool tablepack(typespacemapblock *mb, int k, int64_t i) {
    int64_t first = i * tablespan(k), n;
    int j;
    bool any = FALSE;

    memset(mb, 0, sizeof(*mb));
    diskput32(mb->level, (uint32_t)k);
    diskputi64(mb->first, first);
    if (k == 0) {
        for (j = 0; j < SEGPERLEAF && (n = first + j) < xu.seg.nsegs; ++j) {
            unsigned char *r = mb->data + SEGRECORDBYTES * j;

            if (!(xu.seg.segs[n].flags & SEGPRESENT))
                continue;
            diskputi64(r + SEGRECFILE, xu.seg.segs[n].file);
            diskputi64(r + SEGRECOFFSET, xu.seg.segs[n].offset);
            diskputi64(r + SEGRECLENGTH, xu.seg.segs[n].length);
            diskput32(r + SEGRECFLAGS, xu.seg.segs[n].flags);
            any = TRUE;
        }
    }
    else {
        for (j = 0; j < SPACEMAXFANOUT; ++j) {
            typediskloafptrdigit child = tablenodeget(k - 1, i * SPACEMAXFANOUT + j);

            diskputi64(mb->data + 8 * j, child);
            any |= child != DISKPTRNULL;
        }
    }
    return any;
}

static uint32_t tablechecksum(const typespacemapblock *mb) {
    return enfchecksum((const unsigned char *)mb + sizeof(mb->checksum),
                       sizeof(*mb) - sizeof(mb->checksum));
}

/* Rewrite node i of level k into a new block (or none); its old block is
   freed after the checkpoint. */
static void tablewritenode(int fd, int k, int64_t i) {
    typespacemapblock mb;
    typediskloafptrdigit old = tablenodeget(k, i), block = DISKPTRNULL;

    if (tablepack(&mb, k, i)) {
        block = diskalloc().diskblocknumber;
        diskput32(mb.checksum, tablechecksum(&mb));
        diskwritehook(block);
        if (!writefully(fd, (off_t)block * NUMBYTESINLOAF, &mb, sizeof(mb))) {
            fprintf(stderr, "cannot write the segment table (%s)\n", strerror(errno));
            gerror("enf.enf: write failed\n");
        }
    }
    if (old != DISKPTRNULL) {
        xu.seg.oldtableblocks = grow(xu.seg.oldtableblocks, &xu.seg.oldtablecap,
                                     xu.seg.noldtable + 1, sizeof(*xu.seg.oldtableblocks));
        xu.seg.oldtableblocks[xu.seg.noldtable++] = old;
    }
    tablenodeset(k, i, block);
}

static int cmpint64(const void *a, const void *b) {
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;

    return x < y ? -1 : x > y;
}

/*
 * segtablewrite(fd, cp) -- a step of the checkpoint: rewrite the leaves of
 * the segment table that changed and every node above them, bottom up, each
 * into a new block, and record the root and its level in cp.  New levels go
 * above the old root when a segment is past its range.
 */
void segtablewrite(int fd, typecheckpoint *cp) {
    int64_t i, m, n = xu.seg.ndirty;
    int k, level = xu.seg.tablelevel;

    while (tablespan(level) < xu.seg.nsegs)
        ++level;
    if (level >= SEGTABLEMAXLEVELS)
        gerror("segtablewrite: the segment table is too deep\n");
    qsort(xu.seg.dirtyleaves, (size_t)n, sizeof(*xu.seg.dirtyleaves), cmpint64);
    xu.seg.dirtyleaves = grow(xu.seg.dirtyleaves, &xu.seg.dirtycap, n + SEGTABLEMAXLEVELS + 1,
                              sizeof(*xu.seg.dirtyleaves));
    for (k = 0; k <= level && n > 0; ++k) {
        for (i = 0, m = 0; i < n; ++i)
            if (m == 0 || xu.seg.dirtyleaves[m - 1] != xu.seg.dirtyleaves[i])
                xu.seg.dirtyleaves[m++] = xu.seg.dirtyleaves[i];
        n = m;
        if (k > xu.seg.tablelevel && xu.seg.dirtyleaves[0] != 0) { /* a new level: its node 0 too */
            memmove(xu.seg.dirtyleaves + 1, xu.seg.dirtyleaves,
                    (size_t)n * sizeof(*xu.seg.dirtyleaves));
            xu.seg.dirtyleaves[0] = 0;
            ++n;
        }
        for (i = 0; i < n; ++i) {
            tablewritenode(fd, k, xu.seg.dirtyleaves[i]);
            xu.seg.dirtyleaves[i] /= SPACEMAXFANOUT; /* its father */
        }
    }
    xu.seg.ndirty = 0;
    xu.seg.tablelevel = level;
    cp->tableroot = tablenodeget(level, 0);
    cp->tablelevel = (uint16_t)level;
}

/* After a durable checkpoint: free the table blocks it replaced. */
void segtablecheckpointed(void) {
    int64_t i;

    for (i = 0; i < xu.seg.noldtable; ++i)
        diskfree(xu.seg.oldtableblocks[i]);
    xu.seg.noldtable = 0;
}

static void tabledamaged(typediskloafptrdigit block, const char *what) {
    fprintf(stderr, "enf.enf: segment-table block %" XU_PRId ": %s\n", block, what);
    gerror("enf.enf: the segment table is damaged\n");
}

/* Read node i of level k of the table from block, and the nodes below. */
static void tableread(int fd, int k, int64_t i, typediskloafptrdigit block) {
    typespacemapblock mb;
    int64_t first = i * tablespan(k), c, n;
    int j;

    if (!diskmarkinuse(block))
        tabledamaged(block, "not a block of the file, or used twice");
    if (!readfully(fd, (off_t)block * NUMBYTESINLOAF, &mb, sizeof(mb)) ||
        diskget32(mb.checksum) != tablechecksum(&mb))
        tabledamaged(block, "short, or bad checksum");
    if (diskget32(mb.level) != (uint32_t)k || diskgeti64(mb.first) != first)
        tabledamaged(block, "not the node expected here");
    tablenodeset(k, i, block);
    if (k > 0) {
        for (j = 0; j < SPACEMAXFANOUT; ++j) {
            if ((c = diskgeti64(mb.data + 8 * j)) == DISKPTRNULL)
                continue;
            if (c < FIRSTDATABLOCK || c > XU_BLOCK_MAX)
                tabledamaged(block, "names a block not in the file");
            tableread(fd, k - 1, i * SPACEMAXFANOUT + j, (typediskloafptrdigit)c); /* checked */
        }
        return;
    }
    for (j = 0; j < SEGPERLEAF; ++j) {
        const unsigned char *r = mb.data + SEGRECORDBYTES * j;
        uint32_t flags = diskget32(r + SEGRECFLAGS);

        if (!(flags & SEGPRESENT))
            continue;
        n = first + j;
        if (n < SEGFIRST || n > INT64_MAX >> xu.seg.segshift || (flags & ~(SEGPRESENT | SEGSEALED)))
            tabledamaged(block, "a record out of range");
        xu.seg.segs = grow(xu.seg.segs, &xu.seg.segcap, n + 1, sizeof(*xu.seg.segs));
        while (xu.seg.nsegs <= n)
            memset(&xu.seg.segs[xu.seg.nsegs++], 0, sizeof(*xu.seg.segs));
        xu.seg.segs[n].file = diskgeti64(r + SEGRECFILE);
        xu.seg.segs[n].offset = diskgeti64(r + SEGRECOFFSET);
        xu.seg.segs[n].length = diskgeti64(r + SEGRECLENGTH);
        xu.seg.segs[n].flags = flags;
        if (xu.seg.segs[n].file < SEGFIRST || xu.seg.segs[n].offset < 0 ||
            xu.seg.segs[n].length < 0 || xu.seg.segs[n].length > segrange())
            tabledamaged(block, "a record out of range");
    }
}

/* CHECK_DISK, after a checkpoint: the table on disk is the one in memory. */
void checksegtable(int fd) {
    int k;
    int64_t i;
    typespacemapblock mb, want;

    for (k = 0; k <= xu.seg.tablelevel; ++k) {
        for (i = 0; i < xu.seg.ntablenodes[k]; ++i) {
            typediskloafptrdigit block = xu.seg.tablenodes[k][i];

            if (block == DISKPTRNULL)
                continue;
            if (!goodblock(block) ||
                !readfully(fd, (off_t)block * NUMBYTESINLOAF, &mb, sizeof(mb)) ||
                diskget32(mb.checksum) != tablechecksum(&mb) || !tablepack(&want, k, i) ||
                memcmp((unsigned char *)&mb + sizeof(mb.checksum),
                       (unsigned char *)&want + sizeof(want.checksum),
                       sizeof(mb) - sizeof(mb.checksum)) != 0)
                gerror("checksegtable: the segment table on disk is not the one in memory\n");
        }
    }
}

/* ------------------------------------------------------------ the store */

/* A new store: segment SEGFIRST is active, its file made at its first
   append; its shift is test.segment_shift's (32 unless a test chose). */
void segnewstore(void) {
    closefds();
    tableclear();
    xu.seg.segshift = testsegmentshift;
    xu.seg.dirnew = xu.seg.filesnew = FALSE;
    xu.seg.activeseg = SEGFIRST;
    xu.seg.committed = xu.seg.written = 0;
}

/* The staging file of the upload arriving on a connection: enf.seg/upload.<id>
   (no segment file's name, which is 16 hex digits). */
void segstagingpath(uint32_t connection, char *buf, size_t size) {
    snprintf(buf, size, "%s/upload.%" PRIu32, SEGDIR, connection);
}

/* Make the segments' directory, if there is none. */
static void makesegdir(void) {
    errno = 0;
    if (mkdir(SEGDIR, 0777) == 0)
        xu.seg.dirnew = TRUE;
    else if (errno != EEXIST)
        segfail("cannot make the directory", xu.seg.activeseg);
}

/* Open a new staging file for an upload (segstagingpath()): its descriptor,
   or -1 (errno). */
int segstagingopen(uint32_t connection) {
    char path[64];

    makesegdir();
    segstagingpath(connection, path, sizeof(path));
    return open(path, O_RDWR | O_CREAT | O_TRUNC, 0666);
}

/* Remove the segment files no segment names: made by a request that did
   not commit (a new segment, or an import's own); and, when the process
   first opens the store, the upload staging files a crash left. */
static void removeorphans(void) {
    DIR *d = opendir(SEGDIR);
    struct dirent *e;
    char path[sizeof(SEGDIR) + 300], *end;
    unsigned long long file;
    int64_t n;
    bool named;

    if (!d)
        return;
    while ((e = readdir(d))) {
        if (!strncmp(e->d_name, "upload.", 7)) {
            if (xu.seg.openedbefore) /* a restart (enginerestart(), entexit.c): */
                continue;            /* a live connection's upload, arriving */
            /* an upload's staging file, left by a crash */
            snprintf(path, sizeof(path), "%s/%s", SEGDIR, e->d_name);
            fprintf(stderr, "removing %s: an upload that was never committed\n", path);
            if (unlink(path) != 0)
                perror(path);
            continue;
        }
        if (strlen(e->d_name) != 16)
            continue; /* not a segment file's name */
        errno = 0;
        file = strtoull(e->d_name, &end, 16);
        if (*end || errno)
            continue;
        named = (unsigned long long)xu.seg.activeseg == file;
        for (n = SEGFIRST; n < xu.seg.nsegs && !named; ++n)
            named = (xu.seg.segs[n].flags & SEGPRESENT) &&
                    (unsigned long long)xu.seg.segs[n].file == file;
        if (named)
            continue;
        snprintf(path, sizeof(path), "%s/%s", SEGDIR, e->d_name);
        fprintf(stderr, "removing %s: no checkpoint names it\n", path);
        if (unlink(path) != 0) {
            perror(path);
            gerror("segment file: cannot remove an orphan\n");
        }
    }
    closedir(d);
}

/*
 * segreadtable(fd, cp) -- read the segment table cp names (its blocks are
 * marked in use; diskalloc.c knows the high-water mark) and take the active
 * segment and its committed length from cp; nothing is written, and no
 * segment file is opened (segopen(); backup.c verifies a copy with this).
 * A table that is not as the checkpoint says means the store is damaged:
 * stop.
 */
void segreadtable(int fd, const typecheckpoint *cp) {
    closefds();
    tableclear();
    xu.seg.dirnew = xu.seg.filesnew = FALSE;
    if (cp->segshift < 4 || cp->segshift > 40 || cp->tablelevel >= SEGTABLEMAXLEVELS ||
        cp->activesegment < SEGFIRST || cp->activelength < 0 ||
        cp->activelength > ((int64_t)1 << cp->segshift))
        gerror("enf.enf: bad checkpoint slot (segments)\n");
    xu.seg.segshift = cp->segshift;
    xu.seg.tablelevel = cp->tablelevel;
    if (cp->tableroot != DISKPTRNULL) {
        if (cp->tableroot < FIRSTDATABLOCK || cp->tableroot >= cp->highwater)
            gerror("enf.enf: bad checkpoint slot (segment table)\n");
        tableread(fd, xu.seg.tablelevel, 0, (typediskloafptrdigit)cp->tableroot); /* < highwater */
    }
    xu.seg.activeseg = cp->activesegment;
    if (xu.seg.activeseg < xu.seg.nsegs && (xu.seg.segs[xu.seg.activeseg].flags & SEGPRESENT))
        gerror("enf.enf: the active segment is in the segment table, sealed\n");
    xu.seg.committed = xu.seg.written = cp->activelength;
}

/*
 * segopen(fd, cp) -- opening a store: read the segment table cp names
 * (segreadtable()) and check that every segment's file holds its bytes.  A
 * file that is not as the checkpoint says means the store is damaged: stop.
 * What lies beyond them is cut off or removed after the replay
 * (segreplayed()).
 */
void segopen(int fd, const typecheckpoint *cp) {
    struct stat st;
    int64_t n;
    int f;

    segreadtable(fd, cp);
    for (n = SEGFIRST; n < xu.seg.nsegs || n == xu.seg.activeseg; ++n) {
        if (!segexists(n))
            continue;
        if ((f = segfd(segfile(n), FALSE)) < 0) {
            if (seglength(n) != 0)
                segfail("missing, but the checkpoint has bytes in it", segfile(n));
            continue;
        }
        if (fstat(f, &st) != 0)
            segfail("cannot stat", segfile(n));
        if (st.st_size < segoffset(n) + seglength(n))
            segfail("shorter than the checkpoint says", segfile(n));
    }
}

/*
 * segreplayed() -- the end of opening a store, once the request log is
 * replayed (reqlogopen()): cut the active segment to its length and remove
 * the segment files no segment names -- the bytes of requests that were
 * never answered.  Not before the replay: an import's bytes, which its record
 * names by stream address (segreattach()), lie past the checkpoint's committed
 * length or in a file no checkpoint names; an insert's replay writes its
 * bytes again where they were.
 */
void segreplayed(void) {
    struct stat st;
    int f;

    if ((f = segfd(xu.seg.activeseg, FALSE)) >= 0) {
        if (fstat(f, &st) != 0)
            segfail("cannot stat", xu.seg.activeseg);
        if (st.st_size > xu.seg.written && ftruncate(f, (off_t)xu.seg.written) != 0)
            segfail("cannot cut the bytes past its length", xu.seg.activeseg);
    }
    removeorphans();
    xu.seg.openedbefore = TRUE;
}

void segclose(void) {
    closefds();
}

/* The bytes the active segment can still take (at most XU_INT_MAX). */
INT segroom(void) {
    int64_t room = segrange() - xu.seg.written;

    return room > XU_INT_MAX ? XU_INT_MAX : (INT)room; /* fits: just checked */
}

/* Whether n more bytes can be appended, sealing segments as they fill: the
   segment numbers must not run out (the read phase's check). */
bool segcanappend(INT n) {
    int64_t more = n <= segroom() ? 0 : (n - segroom() + segrange() - 1) / segrange();

    return xu.seg.activeseg <= (INT64_MAX >> xu.seg.segshift) - more;
}

/*
 * segappend(bytes, n, &len) -- append the first *len <= n bytes at bytes to
 * the active segment: as many as it takes, after sealing it and starting
 * the next if it is full.  Returns their stream address; the caller appends
 * the rest with further calls (an extent never spans segments).
 */
typestreamaddr segappend(const char *bytes, INT n, INT *len) {
    typestreamaddr a;
    int i;

    if (n <= 0)
        gerror("segappend: nothing to append\n");
    if (segroom() == 0) { /* seal it; the next one is active */
        if (xu.seg.activeseg >= INT64_MAX >> xu.seg.segshift)
            gerror("segappend: no segment numbers left\n");
        sealsegment(xu.seg.activeseg + 1);
    }
    *len = min(n, segroom());
    i = segslot(xu.seg.activeseg, TRUE); /* the active segment's file: its number */
    xu.seg.segfds[i].dirty = TRUE;
    segwritehook();
    if (!writefully(xu.seg.segfds[i].fd, (off_t)xu.seg.written, bytes, (size_t)*len))
        segfail("cannot write", xu.seg.activeseg);
    a = xu.seg.activeseg * segrange() + xu.seg.written;
    xu.seg.written += *len;
    return a;
}

/* The n bytes at stream address a lie in one segment's bytes (an extent
   read from enf.enf must name only such bytes). */
bool segextentvalid(typestreamaddr a, INT n) {
    int64_t s = a >> xu.seg.segshift;

    return a >= 0 && n >= 0 && segexists(s) && (a & (segrange() - 1)) <= seglength(s) - n;
}

/* Bytes at stream address start continue an extent that ends at end: the
   same address, and not the start of the next segment (an extent never
   spans segments). */
bool segcontinues(typestreamaddr end, typestreamaddr start) {
    return end == start && (start & (segrange() - 1)) != 0;
}

/* For the tests: the sealed segments, and the table root's level. */
int64_t segsealedcount(void) {
    int64_t n, count = 0;

    for (n = SEGFIRST; n < xu.seg.nsegs; ++n)
        count += (xu.seg.segs[n].flags & SEGSEALED) != 0;
    return count;
}
int segtablelevel(void) {
    return xu.seg.tablelevel;
}

/* Read the n bytes at stream address a into buf. */
void segread(typestreamaddr a, char *buf, INT n) {
    int64_t s = a >> xu.seg.segshift;
    int f;

    if (!segextentvalid(a, n))
        gerror("segread: an extent beyond what the segments hold\n");
    if (n == 0)
        return;
    if ((f = segfd(segfile(s), FALSE)) < 0 ||
        !readfully(f, (off_t)(segoffset(s) + (a & (segrange() - 1))), buf, (size_t)n))
        segfail("cannot read", segfile(s));
}

/* Make a directory's entries durable. */
static void syncdir(const char *dir) {
    int fd;

    segwritehook();   /* (a crash point even without the syncs, for the tests) */
    if (unsafenosync) /* benchmarks only (settings.c) */
        return;
    fd = open(dir, O_RDONLY);
    if (fd < 0 || fsync(fd) != 0) {
        perror(dir);
        gerror("segment file: cannot sync its directory\n");
    }
    close(fd);
}

/*
 * segsync() -- the first step of a checkpoint: make the appends since the
 * last one durable -- the active segment's and, if one was sealed since, the
 * sealed ones' (any open file with new bytes) -- and a new file's and
 * directory's names, before the nodes and the table that refer to them.  A
 * plain fsync(): on macOS the checkpoint's F_FULLFSYNC of enf.enf that
 * follows flushes the drive's cache for both.
 */
void segsync(void) {
    int i;

    for (i = 0; i < SEGFDS; ++i)
        syncfd(i); /* (a file evicted from the cache was synced then) */
    if (xu.seg.filesnew)
        syncdir(SEGDIR);
    if (xu.seg.dirnew)
        syncdir(".");
}

/* The slot's segment fields for the checkpoint being written (the table's
   root and level are segtablewrite()'s); from now on the appends are
   committed (once the slot is durable). */
void segcheckpoint(typecheckpoint *cp) {
    assert(!xu.seg.imp.pending); /* committed or abandoned in its request */
    cp->segshift = (uint16_t)xu.seg.segshift;
    cp->activesegment = xu.seg.activeseg;
    cp->activelength = xu.seg.written;
    xu.seg.committed = xu.seg.written;
    xu.seg.dirnew = xu.seg.filesnew = FALSE;
}

/* ------------------------------------------------------------ imports */

#define IMPORTCHUNK (1 << 20) /* bytes copied at a time */

/* Copy the first n bytes of the file srcfd into fd at offset off.  Returns
   the bytes copied (fewer if the file ends first), or -1 with errno set and
   *readfail telling a read from a write that failed. */
static int64_t copybytes(int srcfd, int fd, int64_t off, int64_t n, bool *readfail) {
    char *buf = malloc(IMPORTCHUNK);
    int64_t done = 0;
    ssize_t got;
    int e = 0;

    if (!buf)
        gerror("segimport: out of memory\n");
    while (done < n) {
        errno = 0;
        got = pread(srcfd, buf, (size_t)min(n - done, IMPORTCHUNK), (off_t)done);
        if (got < 0 && errno == EINTR)
            continue;
        if (testimportfault == 2) { /* for the tests: as if the file could not be read */
            got = -1;
            errno = EIO;
        }
        if (got < 0) {
            e = errno;
            *readfail = TRUE;
            done = -1;
            break;
        }
        if (got == 0)
            break;                /* the file is shorter now */
        if (testimportfault == 3) /* for the tests: as if the disk were full */
            errno = ENOSPC;
        if (testimportfault == 3 || !writefully(fd, (off_t)(off + done), buf, (size_t)got)) {
            e = errno ? errno : EIO;
            *readfail = FALSE;
            done = -1;
            break;
        }
        done += got;
    }
    free(buf);
    errno = e;
    return done;
}

/* Clone the file srcfd as a new file path, sharing its blocks: FALSE if
   the file system cannot (another device, no clones) -- copy it then. */
static bool clonebytes(int srcfd, const char *path) {
#if defined(__APPLE__)
    if (fclonefileat(srcfd, AT_FDCWD, path, 0) != 0)
        return FALSE;
    /* the clone has the file's mode, perhaps read-only: segment files are
       opened for writing (segslot()) */
    if (chmod(path, 0644) != 0) {
        (void)unlink(path); /* the copy makes it again */
        return FALSE;
    }
    return TRUE;
#elif defined(__linux__) && defined(FICLONE)
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    bool ok;

    if (fd < 0)
        return FALSE;
    ok = ioctl(fd, FICLONE, srcfd) == 0;
    if (close(fd) != 0)
        ok = FALSE;
    if (!ok)
        (void)unlink(path); /* the copy makes it again */
    return ok;
#else
    (void)srcfd;
    (void)path;
    return FALSE;
#endif
}

/* Forget the import's own file: closed without a sync, and removed. */
static void dropimportfile(void) {
    char path[64];
    int i;

    for (i = 0; i < SEGFDS; ++i) {
        if (xu.seg.segfds[i].fd >= 0 && xu.seg.segfds[i].file == xu.seg.imp.first) {
            xu.seg.segfds[i].dirty = FALSE;
            closefd(i);
        }
    }
    segpath(xu.seg.imp.first, path, sizeof(path));
    if (unlink(path) != 0 && errno != ENOENT)
        segfail("cannot remove an abandoned import", xu.seg.imp.first);
}

/*
 * segimport(srcfd, staged, &length, &err) -- the read phase of an import:
 * put the first *length (> 0) bytes of the file srcfd into the segment
 * files, past anything a checkpoint names, so that nothing persistent
 * changes: appended to the active segment past its length if there are
 * fewer than import.append_max and they fit there; else cloned, or copied,
 * into a new file for the segments after the active one -- or, for an
 * upload (staged, the path of its staging file, segstagingpath(), which
 * srcfd has open), the staging file renamed to be that file.  *length becomes the bytes
 * there were, if the file has become shorter (a longer one is cut to
 * *length).  Returns SEGIMPORTED, or why not (the bytes undone; *err the
 * errno of a failed read or write).  segimportcommit() or
 * segimportabandon() follows in the same request; a crash in between
 * leaves bytes that opening the store cuts off or removes (segopen()).
 */
segimportstatus segimport(int srcfd, const char *staged, int64_t *length, int *err) {
    int64_t n = *length, got, k, size;
    bool readfail = FALSE, copy;
    char path[64];
    struct stat st;
    int i, fd;

    assert(!xu.seg.imp.pending && n > 0);
    *err = 0;
    if (n < importappendmax && n <= segrange() - xu.seg.written) {
        i = segslot(xu.seg.activeseg, TRUE);
        xu.seg.segfds[i].dirty = TRUE;
        segwritehook(); /* as an append */
        if ((got = copybytes(srcfd, xu.seg.segfds[i].fd, xu.seg.written, n, &readfail)) <= 0) {
            *err = errno;
            if (ftruncate(xu.seg.segfds[i].fd, (off_t)xu.seg.written) != 0)
                segfail("cannot cut an abandoned import off", xu.seg.activeseg);
            return got == 0 ? SEGIMPORTEMPTY : readfail ? SEGIMPORTREAD : SEGIMPORTWRITE;
        }
        xu.seg.imp.own = FALSE;
    }
    else {
        k = (n - 1) / segrange() + 1;
        if (xu.seg.activeseg > (INT64_MAX >> xu.seg.segshift) - k - 1)
            return SEGIMPORTNONUMBERS;
        xu.seg.imp.first = xu.seg.activeseg + 1;
        segpath(xu.seg.imp.first, path, sizeof(path));
        makesegdir();
        if (unlink(path) != 0 && errno != ENOENT) /* (an orphan: no checkpoint names it) */
            segfail("cannot remove", xu.seg.imp.first);
        segwritehook(); /* the clone, copy or rename */
        if (staged) {   /* an upload's staging file becomes the segment file */
            if (rename(staged, path) != 0) {
                *err = errno;
                return SEGIMPORTWRITE;
            }
            copy = FALSE;
        }
        else
            copy = testimportcopy || testimportfault || !clonebytes(srcfd, path);
        if (copy) {
            errno = 0;
            if ((fd = open(path, O_RDWR | O_CREAT | O_EXCL, 0666)) < 0) {
                *err = errno;
                return SEGIMPORTWRITE;
            }
            if (close(fd) != 0)
                perror("close segment");
        }
        xu.seg.filesnew = TRUE;
        i = segslot(xu.seg.imp.first, FALSE);
        if (i < 0)
            segfail("missing, just made", xu.seg.imp.first);
        xu.seg.segfds[i].dirty = TRUE;
        if (copy)
            got = copybytes(srcfd, xu.seg.segfds[i].fd, 0, n, &readfail);
        else if (fstat(xu.seg.segfds[i].fd, &st) != 0)
            segfail("cannot stat", xu.seg.imp.first);
        else if ((size = (int64_t)st.st_size) > n && ftruncate(xu.seg.segfds[i].fd, (off_t)n) != 0)
            segfail("cannot cut a clone to the file's length", xu.seg.imp.first);
        else
            got = min(size, n);
        if (got <= 0) {
            *err = errno;
            dropimportfile();
            return got == 0 ? SEGIMPORTEMPTY : readfail ? SEGIMPORTREAD : SEGIMPORTWRITE;
        }
        xu.seg.imp.own = TRUE;
    }
    xu.seg.imp.length = got;
    xu.seg.imp.pending = TRUE;
    *length = got;
    return SEGIMPORTED;
}

/* The change phase of an import: its bytes become the segments' -- the
   active segment's, or segments of their own after it, the next one active
   (the old one sealed, even if not full).  Returns the stream address of
   its first byte; they are contiguous, in pieces of at most a segment
   (segextentroom()). */
typestreamaddr segimportcommit(void) {
    typestreamaddr a;
    int64_t k, i, s;

    assert(xu.seg.imp.pending);
    xu.seg.imp.pending = FALSE;
    xu.seg.imp.file = xu.seg.imp.own ? xu.seg.imp.first : xu.seg.activeseg;
    if (!xu.seg.imp.own) {
        a = xu.seg.activeseg * segrange() + xu.seg.written;
        xu.seg.written += xu.seg.imp.length;
        return a;
    }
    k = (xu.seg.imp.length - 1) / segrange() + 1;
    sealsegment(xu.seg.imp.first + k);
    xu.seg.segs = grow(xu.seg.segs, &xu.seg.segcap, xu.seg.imp.first + k, sizeof(*xu.seg.segs));
    while (xu.seg.nsegs < xu.seg.imp.first + k)
        memset(&xu.seg.segs[xu.seg.nsegs++], 0, sizeof(*xu.seg.segs));
    for (i = 0; i < k; ++i) {
        s = xu.seg.imp.first + i;
        xu.seg.segs[s].file = xu.seg.imp.first;
        xu.seg.segs[s].offset = i * segrange();
        xu.seg.segs[s].length = min(segrange(), xu.seg.imp.length - i * segrange());
        xu.seg.segs[s].flags = SEGPRESENT | SEGSEALED;
        marksegdirty(s);
    }
    return xu.seg.imp.first * segrange();
}

/*
 * segimportsync() -- before the record of an import is appended to the
 * request log (reqlogcommit()): make its bytes durable, with any other
 * appends and new names since the last checkpoint -- through the drive's
 * cache (syncfile(): F_FULLFSYNC on macOS), since the record, written next,
 * could otherwise reach the disk before them, and a replay would find a
 * record whose bytes are not there.
 */
void segimportsync(void) {
    int i = segslot(xu.seg.imp.file, FALSE);

    if (i < 0)
        segfail("missing, though an import's bytes are in it", xu.seg.imp.file);
    xu.seg.segfds[i].dirty = FALSE; /* synced below, through the drive's cache */
    segsync();
    segwritehook();
    syncfile(xu.seg.segfds[i].fd);
    xu.seg.dirnew = xu.seg.filesnew = FALSE; /* (their names are durable) */
}

/*
 * segreattach(a, length) -- in a replay (reqlog.c), instead of segimport():
 * the bytes of an import whose record names them, length bytes from stream
 * address a, are taken as segimport() left them, for segimportcommit().
 * They must be where the import put them -- appended to the active segment
 * or in a file of its own after it -- and the replay must have brought the
 * segments to the same state; a file that does not hold them means the
 * store is damaged (they were made durable before the record was written,
 * segimportsync()): stop.
 */
void segreattach(typestreamaddr a, int64_t length) {
    struct stat st;
    int64_t file, need;
    int f;

    assert(!xu.seg.imp.pending);
    if (length <= 0)
        gerror("enf.log: an import of no bytes\n");
    if (a == xu.seg.activeseg * segrange() + xu.seg.written &&
        length <= segrange() - xu.seg.written) {
        xu.seg.imp.own = FALSE;
        file = xu.seg.activeseg;
        need = xu.seg.written + length;
    }
    else if (xu.seg.activeseg <= (INT64_MAX >> xu.seg.segshift) - (length - 1) / segrange() - 2 &&
             a == (xu.seg.activeseg + 1) * segrange()) { /* (the numbers segimport() checks) */
        xu.seg.imp.own = TRUE;
        xu.seg.imp.first = file = xu.seg.activeseg + 1;
        need = length;
    }
    else {
        fprintf(stderr,
                "enf.log: an import's bytes at stream address %lld, but the replay puts them at "
                "%lld or %lld\n",
                (long long)a, (long long)(xu.seg.activeseg * segrange() + xu.seg.written),
                (long long)((xu.seg.activeseg + 1) * segrange()));
        gerror("enf.log: an import that does not replay\n");
    }
    if ((f = segfd(file, FALSE)) < 0)
        segfail("missing, but the request log names an import's bytes in it", file);
    if (fstat(f, &st) != 0)
        segfail("cannot stat", file);
    if (st.st_size < need) {
        errno = 0;
        segfail("shorter than the request log says", file);
    }
    xu.seg.imp.length = length;
    xu.seg.imp.pending = TRUE;
}

/* The request failed after segimport(): its bytes are cut off the active
   segment, or its file removed.  Nothing to do without one. */
void segimportabandon(void) {
    int i;

    if (!xu.seg.imp.pending)
        return;
    xu.seg.imp.pending = FALSE;
    if (xu.seg.imp.own) {
        dropimportfile();
        return;
    }
    i = segslot(xu.seg.activeseg, TRUE);
    if (ftruncate(xu.seg.segfds[i].fd, (off_t)xu.seg.written) != 0)
        segfail("cannot cut an abandoned import off", xu.seg.activeseg);
}

/* The bytes from stream address a to the end of its segment's range (at
   most XU_INT_MAX): an extent never spans segments. */
INT segextentroom(typestreamaddr a) {
    int64_t room = segrange() - (a & (segrange() - 1));

    return room > XU_INT_MAX ? XU_INT_MAX : (INT)room; /* fits: just checked */
}

/* ------------------------------------------------------------ backups */

static int cmpfilerange(const void *a, const void *b) {
    int64_t x = ((const typesegfilerange *)a)->file, y = ((const typesegfilerange *)b)->file;

    return x < y ? -1 : x > y;
}

/* Clone the file srcfd as a new file path (clonebytes()): FALSE if the
   file system cannot; for backups (backup.c). */
bool segclonefile(int srcfd, const char *path) {
    return clonebytes(srcfd, path);
}

/*
 * segfileranges(&r) -- the segment files the store's segments are in, for a
 * backup (backup.c) made right after a checkpoint, when the segments in
 * memory are the checkpoint's: each file's number, the bytes of it the
 * segments use (from its start: a sealed segment's offset plus its length,
 * the largest over the segments in the file; the active segment's committed
 * length) and whether it is sealed -- never written again (the active
 * segment's file is not).  Files whose segments are empty are left out (a
 * checkpoint may name a file that was never made, segopen()).  Returns the
 * number of files, in *r (malloc()ed, in increasing order of file number;
 * the caller frees it).
 */
int64_t segfileranges(typesegfilerange **r) {
    typesegfilerange *out = NULL;
    int64_t n = 0, cap = 0, s, i, file, end;

    assert(xu.seg.committed == xu.seg.written && !xu.seg.imp.pending);
    for (s = SEGFIRST; s < xu.seg.nsegs || s == xu.seg.activeseg; ++s) {
        if (!segexists(s) || seglength(s) == 0)
            continue;
        file = segfile(s);
        end = segoffset(s) + seglength(s);
        for (i = 0; i < n && out[i].file != file; ++i)
            ;
        if (i == n) {
            out = grow(out, &cap, n + 1, sizeof(*out));
            out[n].file = file;
            out[n].length = 0;
            out[n].sealed = TRUE;
            ++n;
        }
        if (end > out[i].length)
            out[i].length = end;
        if (s == xu.seg.activeseg)
            out[i].sealed = FALSE;
    }
    if (n > 1)
        qsort(out, (size_t)n, sizeof(*out), cmpfilerange);
    *r = out;
    return n;
}
