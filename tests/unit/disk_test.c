/*
 * disk_test.c -- scenario tests of the enf.enf disk layer: the block bitmap
 * (src/diskalloc.c), one node per block and the space accounting
 * (src/diskspace.c), readnodeblock()/writenewnode() (src/disk.c) and the
 * block cache (src/cashedisk.c).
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
#include "engine.h"

/*
 * A test node is laid out like the ones corediskout.c packs (packnode()):
 * the block's owner, then the humbers isapex (0), height (1), enftype (1)
 * and numberofsons (2), then payload bytes that depend only on the node's
 * tag; the rest of the block is zero.  Its size counts everything but the
 * owner.
 */
#define MAXNODES 256
#define HEADERBYTES 4 /* isapex, height, enftype, numberofsons */
#define NSONS 2

typedef struct {
    char name[16];
    typediskloafptr where;
    typeblockowner owner;
    INT size; /* the node's bytes, after the owner */
    unsigned tag;
    typeuberrawdiskloaf data; /* the block's expected contents */
} noderec;

static noderec nodes[MAXNODES];
static int nnodes;

/* The owner of the nodes "put" stores (op owner); the granfilade until
   set. */
static typeblockowner curowner = {OWNERGRANF, {0}};

static void setup(void) {
    inithash();
}

/* ---------------- helpers ---------------- */

static bool parse_block(const char *s, INT *b) {
    return tl_parse_int(s, b);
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

/* Lay out n's block; FALSE if it does not fit. */
static bool buildnode(noderec *n) {
    unsigned char *p = (unsigned char *)n->data.rawdiskloaf;
    INT i, ownerbytes;
    UINT k;

    memset(&n->data, 0, sizeof(n->data));
    ownerbytes = ownerpack(&n->owner, (char *)p);
    if (n->size < HEADERBYTES || ownerbytes + n->size > NUMBYTESINLOAF) {
        tl_fail("a node of %" XU_PRId " bytes does not fit a block after its owner", n->size);
        return FALSE;
    }
    p += ownerbytes;
    humberput(0, p, &k); /* isapex */
    p += k;
    humberput(1, p, &k); /* height */
    p += k;
    humberput(1, p, &k); /* enftype */
    p += k;
    humberput(NSONS, p, &k);
    p += k;
    for (i = HEADERBYTES; i < n->size; ++i)
        *p++ = (unsigned char)((n->tag + (unsigned)i) % 255 + 1);
    return TRUE;
}

static noderec *findnode(const char *name) {
    int i;

    for (i = 0; i < nnodes; ++i)
        if (!strcmp(nodes[i].name, name))
            return &nodes[i];
    tl_fail("no node named '%s'", name);
    return NULL;
}

static noderec *newnode(const char *name) {
    noderec *n;
    unsigned h = 0;
    const char *p;

    if (nnodes == MAXNODES) {
        tl_fail("too many nodes");
        return NULL;
    }
    n = &nodes[nnodes++];
    memset(n, 0, sizeof(*n));
    snprintf(n->name, sizeof(n->name), "%s", name);
    for (p = name; *p; ++p)
        h = h * 31 + (unsigned char)*p;
    n->tag = h;
    return n;
}

/* Write a node of size bytes into a new block (writenewnode()); expect it
   in block expblock. */
static bool store(noderec *n, INT size, const char *expblock) {
    n->size = size;
    n->owner = curowner;
    if (!buildnode(n))
        return FALSE;
    n->where = writenewnode(&n->data);
    return want_int("writenewnode", n->where.diskblocknumber, expblock);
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
    xu.disk.enffiledes = fd;
    existing = readcheckpoint(fd) && readallocinfo(fd);
    if (expect && strcmp(expect, existing ? "existing" : "new")) {
        tl_fail("reopen: file was %s, expected %s", existing ? "existing" : "new", expect);
        return FALSE;
    }
    return TRUE;
}

/* ---------------- file ---------------- */

static bool op_open(char **in, char **out) {
    (void)in;
    bool existing = initenffile();

    if (out[0] && strcmp(out[0], existing ? "existing" : "new")) {
        tl_fail("initenffile: file was %s, expected %s", existing ? "existing" : "new", out[0]);
        return FALSE;
    }
    return TRUE;
}

/* A checkpoint, then closediskfile() (which no longer writes one). */
static bool op_close(char **in, char **out) {
    (void)in;
    (void)out;
    writecheckpoint(xu.disk.enffiledes);
    closediskfile();
    return TRUE;
}

static bool op_reopen(char **in, char **out) {
    (void)in;
    return restart(out[0]);
}

/* Overwrite checkpoint slot N (0 or 1) with garbage. */
static bool op_corruptslot(char **in, char **out) {
    (void)out;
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

/* slotset N FIELD VALUE: set a fixed field of checkpoint slot N and sign
   the slot again, as if a build of another configuration (or a corrupt
   one with a valid checksum) had written it. */
static bool op_slotset(char **in, char **out) {
    (void)out;
    typecheckpointslot slot;
    INT n;
    uint64_t v;
    int fd;
    bool ok;

    if (!tl_parse_int(in[0], &n) || (n != 0 && n != 1) || !tl_parse_u64(in[2], &v))
        return FALSE;
    fd = open("enf.enf", O_RDWR);
    ok = fd >= 0 && readfully(fd, (off_t)n * NUMBYTESINLOAF, &slot, sizeof(slot));
    if (ok) {
        if (!strcmp(in[1], "digitbits"))
            diskput16(slot.digitbits, (uint16_t)v);
        else if (!strcmp(in[1], "blocksize"))
            diskput32(slot.blocksize, (uint32_t)v);
        else if (!strcmp(in[1], "places"))
            diskput32(slot.places, (uint32_t)v);
        else if (!strcmp(in[1], "highwater"))
            diskput64(slot.highwater, v);
        else if (!strcmp(in[1], "maproot"))
            diskput64(slot.maproot, v);
        else {
            tl_fail("unknown slot field %s", in[1]);
            close(fd);
            return FALSE;
        }
        diskput32(slot.checksum, slotchecksum(&slot));
        ok = writefully(fd, (off_t)n * NUMBYTESINLOAF, &slot, sizeof(slot));
    }
    if (fd >= 0)
        close(fd);
    if (!ok)
        tl_fail("cannot rewrite slot %d", (int)n);
    return ok;
}

static bool op_sequence(char **in, char **out) {
    (void)in;
    return want_int("checkpoint sequence", (long long)xu.alloc.checkpointsequence, out[0]);
}

static bool op_filesize(char **in, char **out) {
    (void)in;
    struct stat st;

    if (stat("enf.enf", &st) < 0) {
        tl_fail("cannot stat enf.enf");
        return FALSE;
    }
    if (st.st_size % NUMBYTESINLOAF != 0) {
        tl_fail("enf.enf is not a whole number of blocks");
        return FALSE;
    }
    return want_int("blocks of enf.enf", (long long)(st.st_size / NUMBYTESINLOAF), out[0]);
}

/* ---------------- bitmap ---------------- */

static bool op_alloc(char **in, char **out) {
    (void)in;
    typediskloafptr p = diskalloc();

    return want_int("diskalloc", p.diskblocknumber, out[0]);
}

static bool op_allocmany(char **in, char **out) {
    typediskloafptr p = {0};
    INT n, i;

    if (!tl_parse_int(in[0], &n))
        return FALSE;
    for (i = 0; i < n; ++i)
        p = diskalloc();
    return want_int("last diskalloc", p.diskblocknumber, out[0]);
}

static bool op_free(char **in, char **out) {
    (void)out;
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
    (void)out;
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
    (void)in;
    (void)out;
    inithash();
    return TRUE;
}

/* ---------------- nodes ---------------- */

static bool op_put(char **in, char **out) {
    INT size;
    noderec *n;

    if (!tl_parse_int(in[1], &size))
        return FALSE;
    if (!(n = newnode(in[0])))
        return FALSE;
    return store(n, size, out[0]);
}

static bool op_putmany(char **in, char **out) {
    INT count, size, first = 0, i;
    noderec n;
    char where[32];

    if (!tl_parse_int(in[0], &count) || !tl_parse_int(in[1], &size) ||
        (out[0] && !tl_parse_int(out[0], &first)))
        return FALSE;
    for (i = 0; i < count; ++i) {
        memset(&n, 0, sizeof(n));
        n.tag = (unsigned)i * 7u;
        snprintf(where, sizeof(where), "%" XU_PRId, first + i);
        if (!store(&n, size, out[0] ? where : NULL))
            return FALSE;
    }
    return TRUE;
}

/* readnodeblock() gives back NAME's block exactly, its node after its
   owner. */
static bool op_get(char **in, char **out) {
    (void)out;
    typeuberrawdiskloaf buf;
    noderec *n;
    char *node;
    INT i;

    if (!(n = findnode(in[0])))
        return FALSE;
    memset(&buf, 0xcc, sizeof(buf));
    node = readnodeblock(&buf, n->where);
    if (node - buf.rawdiskloaf != ownersize(&n->owner)) {
        tl_fail("readnodeblock: the node starts at byte %td, expected %" XU_PRId,
                node - buf.rawdiskloaf, ownersize(&n->owner));
        return FALSE;
    }
    for (i = 0; i < NUMBYTESINLOAF; ++i) {
        if (buf.rawdiskloaf[i] != n->data.rawdiskloaf[i]) {
            tl_fail("readnodeblock: byte %" XU_PRId " is %02x, expected %02x", i,
                    (unsigned char)buf.rawdiskloaf[i], (unsigned char)n->data.rawdiskloaf[i]);
            return FALSE;
        }
    }
    return TRUE;
}

/* readnodeblock() of block B (for blocks that hold no node). */
static bool op_readat(char **in, char **out) {
    (void)out;
    typeuberrawdiskloaf buf;
    typediskloafptr w;

    if (!parse_block(in[0], &w.diskblocknumber))
        return FALSE;
    (void)readnodeblock(&buf, w);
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

/* The owner of the nodes put stores from now on. */
/* storeid: both slots name the same store id, not all zero, and it is the
   one in memory (TODO 48). */
static bool op_storeid(char **in, char **out) {
    (void)in;
    (void)out;
    unsigned char id[2][STOREIDBYTES], zero[STOREIDBYTES] = {0};
    int fd = open("enf.enf", O_RDONLY), i;
    bool ok = fd >= 0;

    for (i = 0; i < 2 && ok; ++i)
        ok = pread(fd, id[i], STOREIDBYTES,
                   (off_t)i * NUMBYTESINLOAF + (off_t)offsetof(typecheckpointslot, storeid)) ==
             STOREIDBYTES;
    if (fd >= 0)
        close(fd);
    if (!ok) {
        tl_fail("cannot read the slots' store ids");
        return FALSE;
    }
    if (memcmp(id[0], id[1], STOREIDBYTES) != 0 || !memcmp(id[0], zero, STOREIDBYTES) ||
        memcmp(id[0], diskstoreid(), STOREIDBYTES) != 0) {
        tl_fail("the slots' store ids differ, are zero, or are not the one in memory");
        return FALSE;
    }
    return TRUE;
}

static bool op_owner(char **in, char **out) {
    (void)out;
    return parse_owner(in[0], &curowner);
}

/* Block B records OWNER, and its node starts at byte OFFSET. */
static bool op_blockowner(char **in, char **out) {
    typeuberrawdiskloaf b;
    typeblockowner want, have;
    INT block;

    if (!parse_block(in[0], &block) || !parse_owner(out[0], &want))
        return FALSE;
    actuallyreadrawloaffromhash(&b, block);
    if (!blockowner(&b, &have)) {
        tl_fail("block %" XU_PRId ": corrupt owner", block);
        return FALSE;
    }
    if (!ownerequal(&have, &want)) {
        tl_fail("block %" XU_PRId ": another owner (kind %" XU_PRId ")", block, have.kind);
        return FALSE;
    }
    return want_int("node at", blocknodeoffset(&b), out[1]);
}

/* Cut enf.enf to BYTES bytes (as a crash or a full disk might). */
static bool op_truncate(char **in, char **out) {
    (void)out;
    INT blocks, bytes;

    if (!tl_parse_int(in[0], &blocks) || !tl_parse_int(in[1], &bytes))
        return FALSE;
    /* (off_t)bytes: a test's count of bytes, less than a block */
    if (truncate("enf.enf", (off_t)blocks * NUMBYTESINLOAF + (off_t)bytes) != 0) {
        tl_fail("cannot truncate enf.enf");
        return FALSE;
    }
    return TRUE;
}

/* The bytes of enf.enf at byte OFFSET of block B are HEX (two hex digits
   per byte, in file order): the layout of the fixed-width fields is
   checked on disk, whatever the host's byte order (TODO 16). */
static bool op_bytes(char **in, char **out) {
    (void)out;
    INT block, offset;
    unsigned char want[64], have[64];
    size_t n = strlen(in[2]) / 2, i;
    unsigned v;
    int fd;
    bool ok;

    if (!parse_block(in[0], &block) || !tl_parse_int(in[1], &offset) || offset < 0 ||
        strlen(in[2]) % 2 != 0 || n == 0 || n > sizeof(want))
        return FALSE;
    for (i = 0; i < n; ++i) {
        if (sscanf(in[2] + 2 * i, "%2x", &v) != 1)
            return FALSE;
        want[i] = (unsigned char)v;
    }
    fd = open("enf.enf", O_RDONLY);
    /* (off_t)offset: a test's offset in a block */
    ok = fd >= 0 && pread(fd, have, n, (off_t)block * NUMBYTESINLOAF + (off_t)offset) == (ssize_t)n;
    if (fd >= 0)
        close(fd);
    if (!ok) {
        tl_fail("cannot read %zu bytes of block %" XU_PRId " at %" XU_PRId, n, block, offset);
        return FALSE;
    }
    if (memcmp(have, want, n) != 0) {
        char got[2 * sizeof(have) + 1];

        for (i = 0; i < n; ++i)
            snprintf(got + 2 * i, 3, "%02x", have[i]);
        tl_fail("block %" XU_PRId " at %" XU_PRId ": %s, expected %s", block, offset, got, in[2]);
        return FALSE;
    }
    return TRUE;
}

/* writecheckpoint(): commit; the fresh blocks become committed. */
static bool op_checkpoint(char **in, char **out) {
    (void)in;
    (void)out;
    writecheckpoint(xu.disk.enffiledes);
    return TRUE;
}

/* spacemapgeometry(): the space map of a new enf.enf gets leaves of L
   blocks and index blocks of F children (before "open new"). */
static bool op_mapgeometry(char **in, char **out) {
    (void)out;
    INT l, f;

    if (!tl_parse_int(in[0], &l) || !tl_parse_int(in[1], &f))
        return FALSE;
    spacemapgeometry(l, f);
    return TRUE;
}

/* The level of the space map's root; the map blocks the last checkpoint
   wrote. */
static bool op_maplevel(char **in, char **out) {
    (void)in;
    return want_int("space map level", spacemaplevel(), out[0]);
}
static bool op_mapwrites(char **in, char **out) {
    (void)in;
    return want_int("map blocks written", spacemapwrites(), out[0]);
}

/* sonptrbytes N: the fan-out counts an unassigned disk pointer at N bytes;
   ptrbytesfor H N: it would for a file of high-water mark H. */
static bool op_sonptrbytes(char **in, char **out) {
    (void)in;
    return want_int("sonptrbytes", sonptrbytes(), out[0]);
}
static bool op_ptrbytesfor(char **in, char **out) {
    INT h;

    if (!tl_parse_int(in[0], &h) || h < FIRSTDATABLOCK || h > XU_BLOCK_MAX) {
        tl_fail("bad high-water mark %s", in[0]);
        return FALSE;
    }
    return want_int("pointer bytes", (INT)humber64length(sonptrbound(h)), out[0]);
}

/* spacekillblock(): NAME's node is dead (as when it is rewritten). */
static bool op_kill(char **in, char **out) {
    (void)out;
    noderec *n;

    if (!(n = findnode(in[0])))
        return FALSE;
    spacekillblock(n->where);
    return TRUE;
}

/* spacestate(): block B holds a fresh or committed node, or neither
   (unknown). */
static bool op_space(char **in, char **out) {
    INT block;
    const char *state;

    if (!parse_block(in[0], &block))
        return FALSE;
    state = spacestate(block);
    if (strcmp(state, out[0])) {
        tl_fail("block %" XU_PRId " is %s, expected %s", block, state, out[0]);
        return FALSE;
    }
    return TRUE;
}

static const tl_op ops[] = {
    {"open", 0, 1, op_open, FALSE},
    {"close", 0, 0, op_close, FALSE},
    {"reopen", 0, 1, op_reopen, FALSE},
    {"sequence", 0, 1, op_sequence, FALSE},
    {"corruptslot", 1, 0, op_corruptslot, FALSE},
    {"slotset", 3, 0, op_slotset, FALSE},
    {"filesize", 0, 1, op_filesize, FALSE},
    {"alloc", 0, 1, op_alloc, FALSE},
    {"allocmany", 1, 1, op_allocmany, FALSE},
    {"free", 1, 0, op_free, FALSE},
    {"good", 1, 1, op_good, FALSE},
    {"rawwrite", 2, 0, op_rawwrite, FALSE},
    {"rawread", 1, 1, op_rawread, FALSE},
    {"diskread", 1, 1, op_diskread, FALSE},
    {"cached", 1, 1, op_cached, FALSE},
    {"dropcache", 0, 0, op_dropcache, FALSE},
    {"put", 2, 1, op_put, FALSE},
    {"putmany", 2, 1, op_putmany, FALSE},
    {"get", 1, 0, op_get, FALSE},
    {"readat", 1, 0, op_readat, FALSE},
    {"truncate", 2, 0, op_truncate, FALSE},
    {"bytes", 3, 0, op_bytes, FALSE},
    {"storeid", 0, 0, op_storeid, FALSE},
    {"owner", 1, 0, op_owner, FALSE},
    {"blockowner", 1, 2, op_blockowner, FALSE},
    {"checkpoint", 0, 0, op_checkpoint, FALSE},
    {"kill", 1, 0, op_kill, FALSE},
    {"mapgeometry", 2, 0, op_mapgeometry, FALSE},
    {"maplevel", 0, 1, op_maplevel, FALSE},
    {"mapwrites", 0, 1, op_mapwrites, FALSE},
    {"sonptrbytes", 0, 1, op_sonptrbytes, FALSE},
    {"ptrbytesfor", 1, 1, op_ptrbytesfor, FALSE},
    {"space", 1, 1, op_space, FALSE},
    {NULL, 0, 0, NULL, FALSE},
};

int main(int argc, char **argv) {
    return tl_main(argc, argv, ops, TRUE, setup);
}
