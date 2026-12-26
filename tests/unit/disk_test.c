/*
 * disk_test.c -- scenario tests of the enf.enf disk layer: the block bitmap
 * (src/diskalloc.c), packing several loaves into one block and the
 * partial-free tables (src/multiloaf.c), readloaf/writeloaf
 * (src/disk.c) and the block cache (src/cashedisk.c).
 *
 * Usage: disk_test tests/unit/data/disk.txt
 * Each scenario runs in a fresh child process in an empty temporary
 * directory.  The operations are documented at the top of the data file.
 */
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "testlib.h"
#include "crum.h"
#include "coredisk.h"

/*
 * A test loaf is laid out like the ones corediskout.c packs: a 3-byte
 * humber with the loaf's size, then the humbers isapex (0), height (1),
 * enftype (1) and numberofsons (2), then payload bytes (no refcount since
 * format 3).  The payload depends only on the loaf's tag.
 */
#define MAXLOAVES 256
#define HEADERBYTES 7 /* size (3) + isapex, height, enftype, numberofsons */
#define NSONS 2

typedef struct {
    char name[16];
    typediskloafptr where;
    INT payload; /* number of payload bytes */
    INT size;    /* total size of the loaf */
    unsigned tag;
    typediskloaf data; /* expected contents */
} loafrec;

static loafrec loaves[MAXLOAVES];
static int nloaves;

/* The owner of the loaves "put" stores (op owner); the granfilade until
   set. */
static typeblockowner curowner = {OWNERGRANF, {0}};

static void setup(void) {
    inithash();
}

/* ---------------- helpers ---------------- */

static bool parse_block(const char *s, INT *b) {
    return tl_parse_int(s, b);
}

/* "BLOCK.INSIDE" */
static bool parse_where(const char *s, typediskloafptr *w) {
    char buf[64], *dot;

    snprintf(buf, sizeof(buf), "%s", s);
    if (!(dot = strchr(buf, '.'))) {
        tl_fail("bad location '%s' (want BLOCK.INSIDE)", s);
        return FALSE;
    }
    *dot = '\0';
    return tl_parse_int(buf, &w->diskblocknumber) &&
           tl_parse_int(dot + 1, &w->insidediskblocknumber);
}

static bool want_int(const char *what, long long got, const char *expect) {
    INT e;

    if (!expect)
        return TRUE;
    if (!tl_parse_int(expect, &e))
        return FALSE;
    if (got == (long long)e)
        return TRUE;
    tl_fail("%s: got %lld, expected %s", what, got, expect);
    return FALSE;
}

static bool want_bool(const char *what, bool got, const char *expect) {
    bool e;

    if (!expect)
        return TRUE;
    if (!tl_parse_bool(expect, &e))
        return FALSE;
    if (!got == !e)
        return TRUE;
    tl_fail("%s: got %s, expected %s", what, got ? "true" : "false", expect);
    return FALSE;
}

static void buildloaf(loafrec *l) {
    unsigned char *p = (unsigned char *)&l->data;
    UINT n;
    INT i;

    l->size = HEADERBYTES + l->payload;
    memset(&l->data, 0, sizeof(l->data));
    humber3put(l->size, p, &n);
    p += n;
    humberput(0, p, &n); /* isapex */
    p += n;
    humberput(1, p, &n); /* height */
    p += n;
    humberput(1, p, &n); /* enftype */
    p += n;
    humberput(NSONS, p, &n);
    p += n;
    for (i = 0; i < l->payload; ++i)
        *p++ = (unsigned char)((l->tag + (unsigned)i) % 255 + 1);
}

static loafrec *findloaf(const char *name) {
    int i;

    for (i = 0; i < nloaves; ++i)
        if (!strcmp(loaves[i].name, name))
            return &loaves[i];
    tl_fail("no loaf named '%s'", name);
    return NULL;
}

static loafrec *newloaf(const char *name) {
    loafrec *l;
    unsigned h = 0;
    const char *p;

    if (nloaves == MAXLOAVES) {
        tl_fail("too many loaves");
        return NULL;
    }
    l = &loaves[nloaves++];
    memset(l, 0, sizeof(*l));
    snprintf(l->name, sizeof(l->name), "%s", name);
    for (p = name; *p; ++p)
        h = h * 31 + (unsigned char)*p;
    l->tag = h;
    return l;
}

/* Allocate space for a loaf with partialdiskalloc() and write it. */
static bool store(loafrec *l, INT size, const char *expwhere, const char *expnew) {
    INT isnew = -1;
    typediskloafptr w;
    bool ok = TRUE;

    l->payload = size - HEADERBYTES;
    if (l->payload < 0) {
        tl_fail("loaf size %" XU_PRId " too small for its header", size);
        return FALSE;
    }
    buildloaf(l);
    w = partialdiskalloc(l->size, &curowner, &isnew);
    l->where = w;
    if (expwhere) {
        typediskloafptr e;
        if (!parse_where(expwhere, &e))
            return FALSE;
        if (e.diskblocknumber != w.diskblocknumber ||
            e.insidediskblocknumber != w.insidediskblocknumber) {
            tl_fail("partialdiskalloc: got %" XU_PRId ".%" XU_PRId ", expected %s",
                    w.diskblocknumber, w.insidediskblocknumber, expwhere);
            ok = FALSE;
        }
    }
    if (expnew && strcmp(expnew, isnew ? "new" : "old")) {
        tl_fail("partialdiskalloc: got a%s block, expected %s", isnew ? " new" : "n old", expnew);
        ok = FALSE;
    }
    writeloaf(&l->data, w, isnew);
    return ok;
}

static void readblock(INT block, typeuberrawdiskloaf *b) {
    actuallyreadrawloaffromhash(b, block);
}

/* Simulate a restart: forget everything in memory and read enf.enf again,
   as initenffile() does for an existing file.  (initenffile() itself can
   only be called once per process.)  Normally preceded by closediskfile(). */
static bool restart(const char *expect) {
    int fd;
    bool existing;

    inithash();
    initincorealloctables();
    if ((fd = open("enf.enf", O_RDWR)) < 0) {
        tl_fail("cannot reopen enf.enf");
        return FALSE;
    }
    enffiledes = fd;
    existing = readcheckpoint(fd) && readallocinfo(fd);
    if (expect && strcmp(expect, existing ? "existing" : "new")) {
        tl_fail("reopen: file was %s, expected %s", existing ? "existing" : "new", expect);
        return FALSE;
    }
    return TRUE;
}

/* ---------------- file ---------------- */

static bool op_open(char **in, char **out) {
    bool existing = initenffile();

    if (out[0] && strcmp(out[0], existing ? "existing" : "new")) {
        tl_fail("initenffile: file was %s, expected %s", existing ? "existing" : "new", out[0]);
        return FALSE;
    }
    return TRUE;
}

/* A checkpoint, then closediskfile() (which no longer writes one). */
static bool op_close(char **in, char **out) {
    writecheckpoint(enffiledes);
    closediskfile();
    return TRUE;
}

static bool op_reopen(char **in, char **out) {
    return restart(out[0]);
}

/* Overwrite checkpoint slot N (0 or 1) with garbage. */
static bool op_corruptslot(char **in, char **out) {
    INT n;
    char junk[64];

    if (!tl_parse_int(in[0], &n) || (n != 0 && n != 1))
        return FALSE;
    int fd = open("enf.enf", O_RDWR);
    bool ok;

    memset(junk, 0x5a, sizeof(junk));
    ok = fd >= 0 &&
         pwrite(fd, junk, sizeof(junk), (off_t)n * NUMBYTESINLOAF) == (ssize_t)sizeof(junk);
    if (fd >= 0)
        close(fd);
    if (!ok)
        tl_fail("cannot write slot %d", (int)n);
    return ok;
}

static bool op_sequence(char **in, char **out) {
    return want_int("checkpoint sequence", (long long)checkpointsequence, out[0]);
}

static bool op_filesize(char **in, char **out) {
    struct stat st;

    if (stat("enf.enf", &st) < 0) {
        tl_fail("cannot stat enf.enf");
        return FALSE;
    }
    return want_int("size of enf.enf", (long long)st.st_size, out[0]);
}

/* ---------------- bitmap ---------------- */

static bool op_alloc(char **in, char **out) {
    typediskloafptr p = diskalloc();

    if (p.insidediskblocknumber != 0) {
        tl_fail("diskalloc: insidediskblocknumber %" XU_PRId, p.insidediskblocknumber);
        return FALSE;
    }
    return want_int("diskalloc", p.diskblocknumber, out[0]);
}

static bool op_allocmany(char **in, char **out) {
    typediskloafptr p = {0, 0};
    INT n, i;

    if (!tl_parse_int(in[0], &n))
        return FALSE;
    for (i = 0; i < n; ++i)
        p = diskalloc();
    return want_int("last diskalloc", p.diskblocknumber, out[0]);
}

static bool op_free(char **in, char **out) {
    INT b;

    if (!parse_block(in[0], &b))
        return FALSE;
    diskfree(b);
    return TRUE;
}

static bool op_good(char **in, char **out) {
    INT b;

    if (!parse_block(in[0], &b))
        return FALSE;
    return want_bool("goodblock", goodblock(b), out[0]);
}

/* ---------------- raw blocks and the cache ---------------- */

static bool fillbyte(const char *s, unsigned char *c) {
    unsigned char b[2];

    if (tl_parse_hex(s, b, 1) != 1) {
        tl_fail("want one hex byte, got '%s'", s);
        return FALSE;
    }
    *c = b[0];
    return TRUE;
}

static bool checkfill(const char *what, const typeuberrawdiskloaf *b, unsigned char c) {
    size_t i;

    for (i = 0; i < sizeof(b->rawdiskloaf); ++i) {
        if ((unsigned char)b->rawdiskloaf[i] != c) {
            tl_fail("%s: byte %zu is %02x, expected %02x", what, i,
                    (unsigned char)b->rawdiskloaf[i], c);
            return FALSE;
        }
    }
    return TRUE;
}

static bool op_rawwrite(char **in, char **out) {
    typeuberrawdiskloaf b;
    unsigned char c;
    INT block;

    if (!parse_block(in[0], &block) || !fillbyte(in[1], &c))
        return FALSE;
    memset(&b, c, sizeof(b));
    actuallywriteloaf(&b, block);
    return TRUE;
}

static bool op_rawread(char **in, char **out) {
    typeuberrawdiskloaf b;
    unsigned char c = 0;
    INT block;

    if (!parse_block(in[0], &block) || (out[0] && !fillbyte(out[0], &c)))
        return FALSE;
    memset(&b, 0, sizeof(b));
    actuallyreadrawloaffromhash(&b, block);
    return !out[0] || checkfill("actuallyreadrawloaffromhash", &b, c);
}

static bool op_diskread(char **in, char **out) {
    typeuberrawdiskloaf b;
    unsigned char c = 0;
    INT block;

    if (!parse_block(in[0], &block) || (out[0] && !fillbyte(out[0], &c)))
        return FALSE;
    memset(&b, 0, sizeof(b));
    actuallyreadrawloaf(&b, block);
    return !out[0] || checkfill("actuallyreadrawloaf", &b, c);
}

static bool op_cached(char **in, char **out) {
    INT block;

    if (!parse_block(in[0], &block))
        return FALSE;
    return want_bool("blockisinhash", blockisinhash(block) >= 0, out[0]);
}

static bool op_dropcache(char **in, char **out) {
    inithash();
    return TRUE;
}

/* ---------------- loaves ---------------- */

static bool op_put(char **in, char **out) {
    INT size;
    loafrec *l;

    if (!tl_parse_int(in[1], &size))
        return FALSE;
    if (!(l = newloaf(in[0])))
        return FALSE;
    return store(l, size, out[0], out[1]);
}

static bool op_putmany(char **in, char **out) {
    INT n, size, first = 0, i;
    loafrec l;
    char name[32];

    if (!tl_parse_int(in[0], &n) || !tl_parse_int(in[1], &size) ||
        (out[0] && !tl_parse_int(out[0], &first)))
        return FALSE;
    for (i = 0; i < n; ++i) {
        char where[64];
        memset(&l, 0, sizeof(l));
        snprintf(name, sizeof(name), "many%" XU_PRId, i);
        l.tag = (unsigned)i * 7u;
        snprintf(where, sizeof(where), "%" XU_PRId ".0", out[0] ? first + i : 0);
        if (!store(&l, size, out[0] ? where : NULL, "new"))
            return FALSE;
    }
    return TRUE;
}

/* Allocate loaves of SIZE until partialdiskalloc() needs a new block;
   expect COUNT allocations in existing blocks before that. */
static bool op_fillall(char **in, char **out) {
    INT size, count = 0, isnew;
    loafrec l;

    if (!tl_parse_int(in[0], &size))
        return FALSE;
    for (;;) {
        memset(&l, 0, sizeof(l));
        l.tag = (unsigned)count;
        l.payload = size - HEADERBYTES;
        buildloaf(&l);
        isnew = 0;
        l.where = partialdiskalloc(l.size, &curowner, &isnew);
        writeloaf(&l.data, l.where, isnew);
        if (isnew)
            break;
        if (++count > 100000) {
            tl_fail("partialdiskalloc never asked for a new block");
            return FALSE;
        }
    }
    return want_int("allocations in existing blocks", count, out[0]);
}

static bool op_get(char **in, char **out) {
    typediskloaf buf;
    const unsigned char *got = (const unsigned char *)&buf;
    const unsigned char *exp;
    loafrec *l;
    INT i;

    if (!(l = findloaf(in[0])))
        return FALSE;
    exp = (const unsigned char *)&l->data;
    memset(&buf, 0xcc, sizeof(buf));
    readloaf(&buf, l->where);
    if ((INT)intof((humber)got) != l->size) {
        tl_fail("readloaf: size field %" XU_PRIu ", expected %" XU_PRId, (UINT)intof((humber)got),
                l->size);
        return FALSE;
    }
    for (i = 0; i < l->size; ++i) {
        if (got[i] != exp[i]) {
            tl_fail("readloaf: byte %" XU_PRId " of %" XU_PRId " is %02x, expected %02x", i,
                    l->size, got[i], exp[i]);
            return FALSE;
        }
    }
    return TRUE;
}

static bool op_rewrite(char **in, char **out) {
    loafrec *l;

    if (!(l = findloaf(in[0])))
        return FALSE;
    l->tag += 101;
    buildloaf(l);
    writeloaf(&l->data, l->where, FALSE);
    return TRUE;
}

/* "granf", "spanf" or a document's address. */
static bool parse_owner(const char *s, typeblockowner *o) {
    memset(o, 0, sizeof(*o));
    if (!strcmp(s, "granf"))
        o->kind = OWNERGRANF;
    else if (!strcmp(s, "spanf"))
        o->kind = OWNERSPANF;
    else if (tl_parse_tumbler(s, &o->doc))
        o->kind = OWNERDOCUMENT;
    else
        return FALSE;
    return TRUE;
}

/* The owner of the loaves put stores from now on. */
static bool op_owner(char **in, char **out) {
    return parse_owner(in[0], &curowner);
}

/* Block B's header records OWNER, and its loaves start at byte OFFSET. */
static bool op_blockowner(char **in, char **out) {
    typeuberrawdiskloaf b;
    typeblockowner want, have;
    INT block;

    if (!parse_block(in[0], &block) || !parse_owner(out[0], &want))
        return FALSE;
    actuallyreadrawloaffromhash(&b, block);
    if (!blockowner((typeuberdiskloaf *)&b, &have)) {
        tl_fail("block %" XU_PRId ": corrupt owner", block);
        return FALSE;
    }
    if (!ownerequal(&have, &want)) {
        tl_fail("block %" XU_PRId ": another owner (kind %" XU_PRId ")", block, have.kind);
        return FALSE;
    }
    return want_int("first loaf at", blockloavesoffset((typeuberdiskloaf *)&b), out[1]);
}

/* Cut enf.enf to BYTES bytes (as a crash or a full disk might). */
static bool op_truncate(char **in, char **out) {
    INT n;

    if (!tl_parse_int(in[0], &n))
        return FALSE;
    if (truncate("enf.enf", (off_t)n) != 0) {
        tl_fail("cannot truncate enf.enf");
        return FALSE;
    }
    return TRUE;
}

/* writecheckpoint(): commit; the fresh blocks become committed. */
static bool op_checkpoint(char **in, char **out) {
    writecheckpoint(enffiledes);
    return TRUE;
}

/* spacemapgeometry(): the space map of a new enf.enf gets leaves of L
   blocks and index blocks of F children (before "open new"). */
static bool op_mapgeometry(char **in, char **out) {
    INT l, f;

    if (!tl_parse_int(in[0], &l) || !tl_parse_int(in[1], &f))
        return FALSE;
    spacemapgeometry(l, f);
    return TRUE;
}

/* The level of the space map's root; the map blocks the last checkpoint
   wrote. */
static bool op_maplevel(char **in, char **out) {
    return want_int("space map level", spacemaplevel(), out[0]);
}
static bool op_mapwrites(char **in, char **out) {
    return want_int("map blocks written", spacemapwrites(), out[0]);
}

/* spacekillloaf(): NAME's loaf is dead (as when its node is rewritten). */
static bool op_kill(char **in, char **out) {
    loafrec *l;

    if (!(l = findloaf(in[0])))
        return FALSE;
    spacekillloaf(l->where);
    return TRUE;
}

/* spacestate(): block B is fresh, committed or unknown, with LOAVES live
   loaves of BYTES bytes. */
static bool op_space(char **in, char **out) {
    INT block, nlive, bytes;
    const char *state;

    if (!parse_block(in[0], &block))
        return FALSE;
    state = spacestate(block, &nlive, &bytes);
    if (strcmp(state, out[0])) {
        tl_fail("block %" XU_PRId " is %s, expected %s", block, state, out[0]);
        return FALSE;
    }
    return want_int("live loaves", nlive, out[1]) && want_int("live bytes", bytes, out[2]);
}

static bool op_count(char **in, char **out) {
    typeuberrawdiskloaf b;
    INT block;

    if (!parse_block(in[0], &block))
        return FALSE;
    readblock(block, &b);
    return want_int("numberofunterloafs", b.xuberdiskloaf.numberofunterloafs, out[0]);
}

static bool op_live(char **in, char **out) {
    typeuberrawdiskloaf b;
    INT block;

    if (!parse_block(in[0], &block))
        return FALSE;
    readblock(block, &b);
    return want_int("numberofliveunterloafs", numberofliveunterloafs((typeuberdiskloaf *)&b),
                    out[0]);
}

/* readloaf() at an arbitrary B.I (for loaves that do not exist). */
static bool op_readat(char **in, char **out) {
    typediskloaf buf;
    typediskloafptr w;

    if (!parse_where(in[0], &w))
        return FALSE;
    readloaf(&buf, w);
    return TRUE;
}

static bool want_offset(const char *what, const char *p, const void *base, const char *expect) {
    char got[32];

    if (p)
        snprintf(got, sizeof(got), "%td", p - (const char *)base);
    else
        snprintf(got, sizeof(got), "none");
    if (!expect || !strcmp(got, expect))
        return TRUE;
    tl_fail("%s: got %s, expected %s", what, got, expect);
    return FALSE;
}

/* findinsideloaf(): offset of loaf I in block B, or none. */
static bool op_inside(char **in, char **out) {
    typeuberrawdiskloaf b;
    INT block, i;

    if (!parse_block(in[0], &block) || !tl_parse_int(in[1], &i))
        return FALSE;
    readblock(block, &b);
    return want_offset("findinsideloaf", findinsideloaf((typeuberdiskloaf *)&b, i), &b, out[0]);
}

/* findendofunterloafs(): offset after the last loaf of block B, or none. */
static bool op_loafend(char **in, char **out) {
    typeuberrawdiskloaf b;
    INT block;

    if (!parse_block(in[0], &block))
        return FALSE;
    readblock(block, &b);
    return want_offset("findendofunterloafs", findendofunterloafs((typeuberdiskloaf *)&b), &b,
                       out[0]);
}

/* deallocateinloaf() on loaf I of block B (then written back); it returns
   the bytes freed. */
static bool op_dealloc(char **in, char **out) {
    typeuberrawdiskloaf b;
    INT block, i, r;

    if (!parse_block(in[0], &block) || !tl_parse_int(in[1], &i))
        return FALSE;
    readblock(block, &b);
    r = deallocateinloaf((typeuberdiskloaf *)&b, i);
    actuallywriteloaf(&b, block);
    return want_int("deallocateinloaf", r, out[0]);
}

/* addtofreediskstructures() with a raw entry. */
static bool op_addfree(char **in, char **out) {
    freediskentry e;
    INT block, space;

    if (!parse_block(in[0], &block) || !tl_parse_int(in[1], &space))
        return FALSE;
    memset(&e, 0, sizeof(e));
    e.partialdiskblocknumber = diskhtonl((int32_t)block);
    e.freespaceinloaf = (unsigned short)space;
    addtofreediskstructures(&e);
    return TRUE;
}

/* Rewrite NAME in place with new contents of a different total SIZE. */
static bool op_resize(char **in, char **out) {
    loafrec *l;
    INT size;

    if (!(l = findloaf(in[0])) || !tl_parse_int(in[1], &size))
        return FALSE;
    l->payload = size - HEADERBYTES;
    if (l->payload < 0) {
        tl_fail("loaf size %" XU_PRId " too small for its header", size);
        return FALSE;
    }
    l->tag += 7;
    buildloaf(l);
    writeloaf(&l->data, l->where, FALSE);
    return TRUE;
}

static bool op_fits(char **in, char **out) {
    freediskentry *e;
    INT size;
    char got[32];

    if (!tl_parse_int(in[0], &size))
        return FALSE;
    e = findfreeenoughloafinbucket(size, &curowner);
    if (e)
        snprintf(got, sizeof(got), "%" PRId32, (int32_t)diskntohl(e->partialdiskblocknumber));
    else
        snprintf(got, sizeof(got), "none");
    if (!out[0] || !strcmp(got, out[0]))
        return TRUE;
    tl_fail("findfreeenoughloafinbucket: got %s, expected %s", got, out[0]);
    return FALSE;
}

static const tl_op ops[] = {
    {"open", 0, 1, op_open},
    {"close", 0, 0, op_close},
    {"reopen", 0, 1, op_reopen},
    {"sequence", 0, 1, op_sequence},
    {"corruptslot", 1, 0, op_corruptslot},
    {"filesize", 0, 1, op_filesize},
    {"alloc", 0, 1, op_alloc},
    {"allocmany", 1, 1, op_allocmany},
    {"free", 1, 0, op_free},
    {"good", 1, 1, op_good},
    {"rawwrite", 2, 0, op_rawwrite},
    {"rawread", 1, 1, op_rawread},
    {"diskread", 1, 1, op_diskread},
    {"cached", 1, 1, op_cached},
    {"dropcache", 0, 0, op_dropcache},
    {"put", 2, 2, op_put},
    {"putmany", 2, 1, op_putmany},
    {"fillall", 1, 1, op_fillall},
    {"get", 1, 0, op_get},
    {"rewrite", 1, 0, op_rewrite},
    {"truncate", 1, 0, op_truncate},
    {"owner", 1, 0, op_owner},
    {"blockowner", 1, 2, op_blockowner},
    {"checkpoint", 0, 0, op_checkpoint},
    {"kill", 1, 0, op_kill},
    {"mapgeometry", 2, 0, op_mapgeometry},
    {"maplevel", 0, 1, op_maplevel},
    {"mapwrites", 0, 1, op_mapwrites},
    {"space", 1, 3, op_space},
    {"count", 1, 1, op_count},
    {"live", 1, 1, op_live},
    {"fits", 1, 1, op_fits},
    {"readat", 1, 0, op_readat},
    {"inside", 2, 1, op_inside},
    {"loafend", 1, 1, op_loafend},
    {"dealloc", 2, 1, op_dealloc},
    {"addfree", 2, 0, op_addfree},
    {"resize", 2, 0, op_resize},
    {NULL, 0, 0, NULL},
};

int main(int argc, char **argv) {
    return tl_main(argc, argv, ops, TRUE, setup);
}
