/*
 * engine_test.c -- scenario tests of engine pieces above the disk layer:
 * the core allocator (src/credel.c), retrieval contexts (src/context.c),
 * debugging dumps (src/test.c), crums whose sons are on disk (src/genf.c)
 * and whole FEBE requests run against an initialized engine.
 *
 * Usage: engine_test tests/unit/data/engine.txt
 * Each scenario runs in a fresh child process in an empty temporary
 * directory.  The operations are documented at the top of the data file.
 */
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>
#include <signal.h>
#include <sys/wait.h>
#include "testlib.h"
#include "coredisk.h"
#include "segment.h"
#include "alloc.h"
#include "settings.h"
#include "reqlog.h"
#include "stats.h"
#include "backup.h"
#include "engine.h"

static typetask task;
static bool engineup;
static uint64_t lastcheckpoint; /* checkpointsequence at the last "checkpoints" */

/* GOT matches EXPECT, EXPLEN bytes (which may include NULs: \x00); a NULL
   EXPECT matches anything. */
static bool want_bytes(const char *what, const char *got, size_t gotlen, const char *expect,
                       size_t explen) {
    if (!expect || (explen == gotlen && !memcmp(got, expect, gotlen)))
        return TRUE;
    tl_fail("%s: got \"%.*s\", expected \"%.*s\"", what, (int)gotlen, got, (int)explen, expect);
    return FALSE;
}

static bool want_str(const char *what, const char *got, size_t gotlen, const char *expect) {
    return want_bytes(what, got, gotlen, expect, expect ? strlen(expect) : 0);
}

static int hexdigit(char c) {
    return isdigit((unsigned char)c) ? c - '0'
           : c >= 'a' && c <= 'f'    ? c - 'a' + 10
           : c >= 'A' && c <= 'F'    ? c - 'A' + 10
                                     : -1;
}

/* Data-file strings cannot hold blanks: \s is a space, \n a newline, \\ a
   backslash, \xHH the byte HH (two hex digits; any byte, NUL included),
   and \ before any other character that character.  Decodes S up to its
   end or an unescaped STOP character ('\0' for none) into BUF, sets *ENDP
   (if not NULL) to where it stopped, and returns the decoded length. */
/* The most bytes of requests or replies a febe case handles (\\*N:X makes
   long texts): a request of MAXREQUESTSIZE and the reply that retrieves its
   text, with room to spare. */
#define FEBEBUF (2 * MAXREQUESTSIZE)

static size_t unescapeto(const char *s, char stop, char *buf, size_t size, const char **endp) {
    size_t n = 0;
    int hi, lo;

    for (; *s && *s != stop && n + 1 < size; ++s) {
        if (*s != '\\' || !s[1]) {
            buf[n++] = *s;
            continue;
        }
        ++s;                                             /* the escaped character, not NUL */
        if (*s == '*' && isdigit((unsigned char)s[1])) { /* \*N:X -- X, N times */
            char *colon;
            unsigned long count = strtoul(s + 1, &colon, 10);

            if (*colon == ':' && colon[1]) {
                for (; count > 0 && n + 1 < size; --count)
                    buf[n++] = colon[1];
                s = colon + 1;
                continue;
            }
        }
        if (*s == 'x' && (hi = hexdigit(s[1])) >= 0 && (lo = hexdigit(s[2])) >= 0) {
            buf[n++] = (char)(hi * 16 + lo); /* a byte, 0 .. 255 */
            s += 2;
        }
        else {
            buf[n++] = *s == 's' ? ' ' : *s == 'n' ? '\n' : *s;
        }
    }
    buf[n] = '\0';
    if (endp)
        *endp = s;
    return n;
}

static size_t unescape(const char *s, char *buf, size_t size) {
    return unescapeto(s, '\0', buf, size, NULL);
}

/* ---------------- the allocator ---------------- */

/* COUNT ealloc()s of SIZE bytes, each written to, before any crum exists
   (so there is nothing for the grim reaper to reap). */
static bool op_ealloc(char **in, char **out) {
    (void)out;
    INT count, size, i;
    char *p;

    if (!tl_parse_int(in[0], &count) || !tl_parse_int(in[1], &size))
        return FALSE;
    for (i = 0; i < count; ++i) {
        p = (char *)ealloc((unsigned)size);
        memset(p, 0x5a, (size_t)size);
    }
    return TRUE;
}

/* A slab with room for one granfilade crum and EXTRA bytes of what crums
   own (slabopen(), credel.c): an orgl crum with the inline node NODE1, then
   a second crum, which does not fit, with NODE2 (each with its apex
   record).  Freeing both must give back all the memory (and not free()
   NODE2 as if it were its own allocation when it is in the first crum's
   slab).  (Until TODO 43 the crums were text crums holding the texts.) */
static bool op_slabspill(char **in, char **out) {
    (void)out;
    char node1[256], node2[256];
    size_t len1, len2, before = crummemoryinuse();
    INT extra;
    typecbc *c1, *c2;

    if (!tl_parse_int(in[0], &extra))
        return FALSE;
    len1 = unescape(in[1], node1, sizeof(node1));
    len2 = unescape(in[2], node2, sizeof(node2));
    slabopen(1, crumsize(0, GRAN), (size_t)extra);
    c1 = (typecbc *)createcrum(0, GRAN);
    c1->cinfo.infotype = GRANORGL;
    crumapexsetinline(c1, node1, (unsigned)len1);
    c2 = (typecbc *)createcrum(0, GRAN);
    c2->cinfo.infotype = GRANORGL;
    crumapexsetinline(c2, node2, (unsigned)len2);
    slabclose();
    if (memcmp(c1->cinfo.granstuff.orglstuff.apex->inlinenode, node1, len1) != 0 ||
        memcmp(c2->cinfo.granstuff.orglstuff.apex->inlinenode, node2, len2) != 0) {
        tl_fail("the nodes were not kept");
        return FALSE;
    }
    freecrum((typecorecrum *)c2);
    freecrum((typecorecrum *)c1);
    if (crummemoryinuse() != before) {
        tl_fail("%zu bytes of crum memory left, %zu before", crummemoryinuse(), before);
        return FALSE;
    }
    return TRUE;
}

/* What leafslabs counts: granfilade leaves that fill their slab exactly,
   those of them without orgl crums, and the inline POOM nodes in them. */
typedef struct {
    INT leaves, textleaves, inlinenodes;
} typeleafslabs;

/* The granfilade leaves in memory under ptr (nodes of height 1 whose sons
   are in memory, as read from disk): each must fill its slab exactly
   (slabfitsnode(), credel.c). */
static bool leafslabsfit(typecuc *ptr, typeleafslabs *n) {
    typecorecrum *son;
    typeapexrecord *apex;
    INT orgls = 0, inlinenodes = 0;
    int fits;

    if (ptr->height == 1) {
        if ((fits = slabfitsnode(ptr)) == 0) {
            tl_fail("a granfilade leaf of %" XU_PRId " sons does not fill its slab exactly",
                    ptr->numberofsons);
            return FALSE;
        }
        if (fits < 0)
            return TRUE;
        for (son = ptr->leftson; son; son = son->rightbro) {
            if (((typecbc *)son)->cinfo.infotype != GRANORGL)
                continue;
            ++orgls;
            apex = ((typecbc *)son)->cinfo.granstuff.orglstuff.apex;
            inlinenodes += apex && apex->inlinenode;
        }
        ++n->leaves;
        n->textleaves += orgls == 0;
        n->inlinenodes += inlinenodes;
        return TRUE;
    }
    for (son = ptr->leftson; son; son = son->rightbro)
        if (!leafslabsfit((typecuc *)son, n))
            return FALSE;
    return TRUE;
}

/* leafslabs LEAVES TEXTLEAVES INLINE: every granfilade leaf in memory as
   read from disk fills its slab exactly -- its crums, the apex records of
   its orgl crums and their inline POOM nodes, no more -- and there are at
   least LEAVES of them, at least TEXTLEAVES with no orgl crum (so no room
   besides the crums), holding at least INLINE inline nodes.  (Built with
   AddressSanitizer there are no slabs: nothing to check.) */
static bool op_leafslabs(char **in, char **out) {
    (void)out;
    typeleafslabs n = {0, 0, 0};
    INT leaves, textleaves, inlinenodes;

    if (!engineup) {
        tl_fail("leafslabs before init");
        return FALSE;
    }
    if (!tl_parse_int(in[0], &leaves) || !tl_parse_int(in[1], &textleaves) ||
        !tl_parse_int(in[2], &inlinenodes))
        return FALSE;
    if (!leafslabsfit((typecuc *)xu.enf.granf, &n))
        return FALSE;
    if (slabsinuse() &&
        (n.leaves < leaves || n.textleaves < textleaves || n.inlinenodes < inlinenodes)) {
        tl_fail("%" XU_PRId " granfilade leaves as read, %" XU_PRId " of text, %" XU_PRId
                " inline nodes in them",
                n.leaves, n.textleaves, n.inlinenodes);
        return FALSE;
    }
    return TRUE;
}

/* ---------------- dumps ---------------- */

/* dumpinfo() of a GRANTEXT crum whose extent is STREAMADDR and LEN bytes
   prints OUT (after "text:  "). */
static bool op_dumpinfo(char **in, char **out) {
    typegranbottomcruminfo *info;
    char buf[256], expect[256];
    FILE *f;
    int saved;
    size_t n;
    INT textlen;
    uint64_t addr;
    bool ok;

    if (!tl_parse_u64(in[0], &addr) || !tl_parse_int(in[1], &textlen))
        return FALSE;
    info = malloc(sizeof(*info));
    memset(info, 0, sizeof(*info));
    info->infotype = GRANTEXT;
    info->granstuff.textstuff.streamaddr = (int64_t)addr;
    info->granstuff.textstuff.textlength = textlen;
    fflush(stderr);
    if (!(f = tmpfile())) {
        tl_fail("op_dumpinfo: tmpfile");
        free(info);
        return FALSE;
    }
    if ((saved = dup(2)) < 0 || dup2(fileno(f), 2) < 0) {
        tl_fail("op_dumpinfo: cannot redirect stderr");
        fclose(f);
        free(info);
        return FALSE;
    }
    dumpinfo(info, GRAN);
    fflush(stderr);
    dup2(saved, 2);
    close(saved);
    n = fseek(f, 0, SEEK_SET) == 0 ? fread(buf, 1, sizeof(buf), f) : 0;
    fclose(f);
    free(info);
    if (out[0]) {
        char text[200];
        unescape(out[0], text, sizeof(text));
        snprintf(expect, sizeof(expect), "text:  %s\n", text);
    }
    ok = want_str("dumpinfo", buf, n, out[0] ? expect : NULL);
    return ok;
}

/* ---------------- contexts ---------------- */

/* context2vtext() for a text crum starting at I-address START holding TEXT,
   restricted to the ispan ISTART + IWIDTH: the text found, or none. */
static bool op_vtext(char **in, char **out) {
    typecontext *c;
    typeispan ispan;
    typetext *t;
    char text[4096];
    size_t len;
    bool ok;

    c = createcontext(GRAN);
    memset(&ispan, 0, sizeof(ispan));
    if (!tl_parse_tumbler(in[0], &c->totaloffset.dsas[WIDTH]) ||
        !tl_parse_tumbler(in[2], &ispan.stream) || !tl_parse_tumbler(in[3], &ispan.width))
        return FALSE;
    len = unescape(in[1], text, sizeof(text));
    c->contextinfo.granbottomcruminfo.infotype = GRANTEXT;
    /* the text in a segment of a store of its own (TODO 43) */
    segnewstore();
    if (len > 0) {
        INT done;

        /* all of it: a new store's first segment has room */
        c->contextinfo.granbottomcruminfo.granstuff.textstuff.streamaddr =
            segappend(text, (INT)len, &done);
    }
    c->contextinfo.granbottomcruminfo.granstuff.textstuff.textlength = (INT)len;
    t = malloc(sizeof(*t));
    memset(t, 0, sizeof(*t));
    context2vtext(&task, c, &ispan, (typevstuffset)t);
    if (!strcmp(out[0], "none")) {
        ok = t->length == 0;
        if (!ok)
            tl_fail("context2vtext: got %" XU_PRId " bytes \"%.*s\", expected none", t->length,
                    (int)(t->length > 0 && t->length < 100 ? t->length : 0), t->string);
    }
    else if (t->length < 0 || t->length > (INT)len) {
        tl_fail("context2vtext: length %" XU_PRId, t->length);
        ok = FALSE;
    }
    else {
        unescape(out[0], text, sizeof(text));
        ok = want_str("context2vtext", t->string, (size_t)t->length, text);
    }
    free(t);
    contextfree(c);
    return ok;
}

/* A POOM/SPAN context can be used as a whole typecontext. */
static bool op_context2d(char **in, char **out) {
    (void)in;
    (void)out;
    typecontext *c = createcontext(POOM);

    memset(&c->contextinfo, 0x33, sizeof(c->contextinfo));
    ((type2dcontext *)c)->context2dinfo.homedoc.exp = 0;
    contextfree(c);
    return TRUE;
}

/* Change a setting (as -o KEY=VALUE does), e.g. a tiny crum budget; before
   init. */
static bool op_set(char **in, char **out) {
    (void)out;
    char msg[600];

    if (!settingsset(in[0], msg, sizeof(msg)) || !settingscheck(msg, sizeof(msg))) {
        tl_fail("%s", msg);
        return FALSE;
    }
    return TRUE;
}

/* A setting that must be rejected (unknown, of the wrong type, out of
   range, or inconsistent with the others). */
static bool op_badset(char **in, char **out) {
    (void)out;
    char msg[600];

    if (settingsset(in[0], msg, sizeof(msg)) && settingscheck(msg, sizeof(msg))) {
        tl_fail("%s was accepted", in[0]);
        return FALSE;
    }
    return TRUE;
}

/* ---------------- the whole engine ---------------- */

/* Initialize the engine as backend does, in the current (empty)
   directory, with account 1.1.0.1. */
/* Settings for every scenario, from the environment: XU_TEST_SETTINGS is a
   comma-separated list of KEY=VALUE (e.g. a tiny memory pool for the whole
   file).  Applied before the first allocation. */
static char rootdir[512]; /* the scenario's directory (before "enter") */
#define ENTERFILE ".enter"

static void envsettings(void) {
    const char *env = getenv("XU_TEST_SETTINGS");
    char buf[1024], msg[600], *p, *next, dir[1024];
    FILE *f;

    /* "enter DIR" (backups): the steps run in DIR until "leave". */
    if (!getcwd(rootdir, sizeof(rootdir)))
        rootdir[0] = '\0';
    if ((f = fopen(ENTERFILE, "r"))) {
        if (fgets(dir, sizeof(dir), f)) {
            dir[strcspn(dir, "\n")] = '\0';
            if (chdir(dir) != 0) {
                perror(dir);
                exit(2);
            }
        }
        fclose(f);
    }

    /* A checkpoint for every changing request, as the scenarios about
       checkpoints expect; the request log's scenarios set a larger number
       (engine-log.txt). */
    if (!settingsset("log.checkpoint_requests=1", msg, sizeof(msg))) {
        fprintf(stderr, "%s\n", msg);
        exit(2);
    }
    if (!env || !*env)
        return;
    snprintf(buf, sizeof(buf), "%s", env);
    for (p = buf; p; p = next) {
        if ((next = strchr(p, ',')))
            *next++ = '\0';
        if (*p && !settingsset(p, msg, sizeof(msg))) {
            fprintf(stderr, "XU_TEST_SETTINGS: %s\n", msg);
            exit(2);
        }
    }
}

static bool op_init(char **in, char **out) {
    (void)in;
    (void)out;

    febelog = logfile = nulllog = fopen("/dev/null", "a");
    debug = FALSE;
    init(1);
    inittask(&task);
    initmagicktricks();
    defaultaccount(&task.account);
    setbase(&task, &task.account);
    lastcheckpoint = xu.alloc.checkpointsequence;
    engineup = TRUE;
    return TRUE;
}

/* Build the FEBE input for REQUESTS: requests separated by '|' (a literal
   '|' is written \|), each unescaped and sent as "LENGTH:request". */
static size_t framerequests(const char *requests, char *buf, size_t size) {
    static char body[FEBEBUF];
    size_t n = 0, len;
    const char *s = requests;

    buf[0] = '\0';
    for (;;) {
        len = unescapeto(s, '|', body, sizeof(body), &s);
        if (n + len + 24 >= size)
            break;
        n += (size_t)snprintf(buf + n, size - n, "%zu:", len);
        memcpy(buf + n, body, len);
        n += len;
        if (*s != '|')
            break;
        ++s;
    }
    return n;
}

/* Unframe the replies in GOT (GOTLEN bytes): each is "LENGTH:" and the
   reply.  A success reply is copied as it is; a failure reply,
   "?CODE~MESSAGE", becomes "?CODE~" (the cases check the code, not the
   message, which must not be empty).  Returns the length of the result in
   BUF, or -1 (after tl_fail()) if GOT is not a sequence of well-formed
   replies. */
static long unframereplies(const char *got, size_t gotlen, char *buf, size_t size) {
    size_t pos = 0, n = 0, len, body, keep, k;

    while (pos < gotlen) {
        len = 0;
        for (body = pos; body < gotlen && isdigit((unsigned char)got[body]); ++body) {
            len = len * 10 + (size_t)(got[body] - '0');
            if (len > gotlen)
                break;
        }
        if (body == pos || body >= gotlen || got[body] != ':' || len > gotlen - body - 1) {
            tl_fail("reply not framed at byte %zu: \"%.*s\"", pos,
                    (int)(gotlen - pos > 200 ? 200 : gotlen - pos), got + pos);
            return -1;
        }
        ++body; /* the reply is got[body .. body + len) */
        keep = len;
        if (len > 0 && got[body] == '?') {
            for (k = body + 1; k < body + len && isdigit((unsigned char)got[k]); ++k)
                ;
            if (k == body + 1 || k + 1 >= body + len || got[k] != '~') {
                tl_fail("malformed failure reply \"%.*s\"", (int)len, got + body);
                return -1;
            }
            keep = k + 1 - body; /* "?CODE~" */
        }
        if (n + keep >= size) {
            tl_fail("replies too long");
            return -1;
        }
        memcpy(buf + n, got + body, keep);
        n += keep;
        pos = body + len;
    }
    return (long)n;
}

/* Run the FEBE requests REQ and expect the output OUT; febe frames each
   request (see framerequests()) and unframes the replies
   (unframereplies()); feberaw sends REQ (escaped as above) as it is and
   compares the output as it is, framing and messages included, to test the
   framing itself. */
static bool runfebe(char **in, char **out, bool raw) {
    static char req[FEBEBUF], expect[FEBEBUF], unframed[FEBEBUF];
    char *got = NULL;
    size_t reqlen, explen, gotlen = 0;
    long len;
    long pos;
    FILE *inp, *outp;
    int c;
    bool ok;

    if (!engineup) {
        tl_fail("febe before init");
        return FALSE;
    }
    reqlen = raw ? unescape(in[0], req, sizeof(req)) : framerequests(in[0], req, sizeof(req));
    explen = unescape(out[0] ? out[0] : "", expect, sizeof(expect));
    inp = tmpfile();
    outp = tmpfile();
    if (!inp || !outp || fwrite(req, 1, reqlen, inp) != reqlen || fseek(inp, 0, SEEK_SET) != 0) {
        tl_fail("febe: cannot write the requests to a temporary file");
        if (inp)
            fclose(inp);
        if (outp)
            fclose(outp);
        return FALSE;
    }
    task.inp = inp;
    task.outp = outp;
    task.errp = stderr;
    task.charinbuff = FALSE;
    for (;;) {
        c = getc(inp);
        if (c == EOF)
            break;
        ungetc(c, inp);
        (void)dorequest(&task);
        sendresultoutput(&task);
        tfree(&task);
    }
    fflush(outp);
    if ((pos = ftell(outp)) < 0 || !(got = malloc((size_t)pos + 1)) ||
        fseek(outp, 0, SEEK_SET) != 0) {
        tl_fail("febe: cannot read the output");
        free(got);
        fclose(inp);
        fclose(outp);
        return FALSE;
    }
    gotlen = fread(got, 1, (size_t)pos, outp);
    if (raw || !out[0])
        ok = want_bytes("FEBE output", got, gotlen, out[0] ? expect : NULL, explen);
    else if ((len = unframereplies(got, gotlen, unframed, sizeof(unframed))) < 0)
        ok = FALSE;
    else
        ok = want_bytes("FEBE replies", unframed, (size_t)len, expect, explen);
    free(got);
    fclose(inp);
    fclose(outp);
    return ok;
}

static bool op_febe(char **in, char **out) {
    return runfebe(in, out, FALSE);
}

static bool op_feberaw(char **in, char **out) {
    return runfebe(in, out, TRUE);
}

/* XU_TEST_RESTART=kill (below). */
static bool restartkills(void) {
    const char *how = getenv("XU_TEST_RESTART");

    return (how != NULL && strcmp(how, "kill") == 0);
}

/* Shut the engine down as backend does on QUIT (what diskexit() does
   before its exit(): checkpoint the logged requests, close enf.enf).  The
   process then ends; the scenario goes on in a new process, whose init
   reads enf.enf back. */
static bool op_restart(char **in, char **out) {
    (void)in;
    (void)out;
    if (!engineup) {
        tl_fail("restart before init");
        return FALSE;
    }
    if (enfiladesmodified() && !reqlogpending()) {
        tl_fail("restart: changes that neither a checkpoint nor the log holds");
        return FALSE;
    }
    /* XU_TEST_RESTART=kill: every restart ends as kill does, so that the
       next init replays the log -- with a large log.checkpoint_requests,
       the scenarios' sessions are replayed (make check, REPLAY_FILES). */
    if (restartkills()) {
        engineup = FALSE;
        return TRUE;
    }
    reqlogcheckpointnow();
    closediskfile();
    engineup = FALSE;
    return TRUE;
}

/* reload: restart the engine in this process, as after an internal error
   (enginerestart()): its memory discarded, the store read again from the
   last checkpoint and the log replayed.  Crum memory must be empty between
   the two. */
static bool op_reload(char **in, char **out) {
    (void)in;
    (void)out;
    if (!engineup) {
        tl_fail("reload before init");
        return FALSE;
    }
    enginerestart();
    return TRUE;
}

/* restartable: dorequest() restarts the engine after an internal error, as
   in backend and backenddaemon (xu_allowrestarts()); without it, it aborts. */
static bool op_restartable(char **in, char **out) {
    (void)in;
    (void)out;
    xu_allowrestarts();
    return TRUE;
}

/* restarts N: the engine has restarted N times in this process. */
static bool op_restarts(char **in, char **out) {
    (void)out;
    INT n;

    if (!tl_parse_int(in[0], &n))
        return FALSE;
    if ((uint64_t)n != xustats.restarts) {
        tl_fail("%llu restarts, expected %lld", (unsigned long long)xustats.restarts, (long long)n);
        return FALSE;
    }
    return TRUE;
}

/* kill: end the process as a crash after the last reply would, with no
   checkpoint: what the request log holds is replayed by the next init (in a
   new process, as after restart). */
static bool op_kill(char **in, char **out) {
    (void)in;
    (void)out;
    if (!engineup) {
        tl_fail("kill before init");
        return FALSE;
    }
    engineup = FALSE;
    return TRUE;
}

/* Run the FEBE requests REQ (framed as for febe; the replies are not
   checked) with the writes to enf.enf cut off after N blocks: a crash in
   the middle of the checkpoint at the end of a request.  The process ends
   either at the (N+1)th write or, if there are no more than N, after the
   requests, as restart does.  Either way the scenario goes on in a new
   process. */
static bool op_crash(char **in, char **out) {
    char *noout[1] = {NULL};
    INT n;

    if (!engineup) {
        tl_fail("crash before init");
        return FALSE;
    }
    if (!tl_parse_int(in[0], &n) || n < 0)
        return FALSE;
    diskcrashstatus = TL_CRASH_EXIT;
    diskwritelimit = n;
    (void)runfebe(&in[1], noout, FALSE);
    diskwritelimit = -1;
    return op_restart(in, out);
}

/* segcrash N REQUESTS: as crash, with the steps on the segment files cut
   off after N -- the appends of the requests, then the syncs of the
   checkpoint's first step (each segment file with new bytes, then the
   directories of new files): the process ends at the (N+1)th, or after
   the requests if there are no more. */
static bool op_segcrash(char **in, char **out) {
    char *noout[1] = {NULL};
    INT n;

    if (!engineup) {
        tl_fail("segcrash before init");
        return FALSE;
    }
    if (!tl_parse_int(in[0], &n) || n < 0)
        return FALSE;
    diskcrashstatus = TL_CRASH_EXIT;
    segwritelimit = n;
    (void)runfebe(&in[1], noout, FALSE);
    segwritelimit = -1;
    return op_restart(in, out);
}

/* logcrash N REQUESTS: as crash, with the steps of the appends to the
   request log cut off after N -- four per record: before it is written,
   half of it written (a torn record), all of it, and after its sync: the
   process ends at the (N+1)th, or after the requests if there are no
   more (as kill: no checkpoint). */
static bool op_logcrash(char **in, char **out) {
    char *noout[1] = {NULL};
    INT n;

    if (!engineup) {
        tl_fail("logcrash before init");
        return FALSE;
    }
    if (!tl_parse_int(in[0], &n) || n < 0)
        return FALSE;
    diskcrashstatus = TL_CRASH_EXIT;
    logwritelimit = n;
    (void)runfebe(&in[1], noout, FALSE);
    logwritelimit = -1;
    return op_kill(in, out);
}

/* logged N: N requests are in the request log that no checkpoint
   includes. */
static bool op_logged(char **in, char **out) {
    (void)out;
    INT n;

    if (!tl_parse_int(in[0], &n))
        return FALSE;
    if (reqlogpendingcount() != (uint64_t)n) {
        tl_fail("%llu requests logged since the last checkpoint, expected %" XU_PRId,
                (unsigned long long)reqlogpendingcount(), n);
        return FALSE;
    }
    return TRUE;
}

/* idle SECONDS: as if no request had come for SECONDS after the last
   logged one, and the front end looked (the idle checkpoint, reqlogidle()). */
static bool op_idle(char **in, char **out) {
    (void)out;
    INT seconds;

    if (!tl_parse_int(in[0], &seconds) || seconds < 0)
        return FALSE;
    reqlogpretendidle((long)seconds);
    reqlogidle();
    return TRUE;
}

/* dropstore: remove enf.enf and the segment files, keeping enf.log, so that
   the next init replays the log into a new, empty store. */
static bool op_dropstore(char **in, char **out) {
    (void)in;
    (void)out;
    DIR *d;
    struct dirent *e;
    char path[512];

    if (engineup) {
        tl_fail("dropstore while the engine is up");
        return FALSE;
    }
    if (unlink("enf.enf") != 0) {
        tl_fail("dropstore: cannot remove enf.enf");
        return FALSE;
    }
    if ((d = opendir(SEGDIR)) != NULL) {
        while ((e = readdir(d)) != NULL) {
            if (e->d_name[0] == '.')
                continue;
            snprintf(path, sizeof(path), "%s/%s", SEGDIR, e->d_name);
            (void)unlink(path);
        }
        closedir(d);
    }
    return TRUE;
}

/* blockwrites: the blocks written to enf.enf in the current checkpoint
   (cleared when a checkpoint slot, block 0 or 1, is written: its end), the
   most any checkpoint wrote, and the first block written twice in one. */
static INT bw_blocks[4096];
static INT bw_n, bw_most, bw_twice;

static void bw_observe(INT block) {
    INT i;

    if (block < FIRSTDATABLOCK) {
        if (bw_n + 1 > bw_most)
            bw_most = bw_n + 1;
        bw_n = 0;
        return;
    }
    for (i = 0; i < bw_n; ++i)
        if (bw_blocks[i] == block && bw_twice < 0)
            bw_twice = block;
    if (bw_n < (INT)(sizeof(bw_blocks) / sizeof(bw_blocks[0])))
        bw_blocks[bw_n++] = block;
}

/* Run the FEBE requests REQ (framed as for febe; the replies are not
   checked): no checkpoint of theirs writes a block twice, and none writes
   more than MAX blocks (its loaves, space map and slot). */
static bool op_blockwrites(char **in, char **out) {
    (void)out;
    char *noout[1] = {NULL};
    INT max;

    if (!tl_parse_int(in[1], &max))
        return FALSE;
    bw_n = bw_most = 0;
    bw_twice = -1;
    diskwriteobserver = bw_observe;
    (void)runfebe(in, noout, FALSE);
    diskwriteobserver = NULL;
    tl_clearmessage();
    if (bw_twice >= 0) {
        tl_fail("a checkpoint wrote block %" XU_PRId " more than once", bw_twice);
        return FALSE;
    }
    if (bw_most > max) {
        tl_fail("a checkpoint wrote %" XU_PRId " blocks, expected at most %" XU_PRId, bw_most, max);
        return FALSE;
    }
    return TRUE;
}

/* Run REQUESTS (in[0]) as febe does (replies not checked) and expect the
   counter to grow by at most in[1]; what names its units in the message. */
static bool stepsatmost(char **in, const uint64_t *counter, const char *what) {
    char *noout[1] = {NULL};
    INT max;
    uint64_t before, steps;

    if (!tl_parse_int(in[1], &max))
        return FALSE;
    before = *counter;
    (void)runfebe(in, noout, FALSE);
    tl_clearmessage();
    steps = *counter - before;
    if (steps > (uint64_t)max) {
        tl_fail("%llu %s, expected at most %" XU_PRId, (unsigned long long)steps, what, max);
        return FALSE;
    }
    return TRUE;
}

/* relationsteps REQUESTS MAX: run REQUESTS as febe does (replies not
   checked); the SHOWRELATIONOF2VERSIONS among them examine at most MAX
   pieces in their sweeps and look up at most MAX continuations in all
   (xustats.relationsteps, correspond.c): the work is linear in the pieces
   and the answer, not in their product (TODO 58). */
static bool op_relationsteps(char **in, char **out) {
    (void)out;
    return stepsatmost(in, &xustats.relationsteps, "relation steps");
}

/* wispsteps REQUESTS MAX: run REQUESTS as febe does (replies not checked);
   setwispnd() visits at most MAX sons in all (xustats.work[W_WISPSTEP], wisp.c):
   an edit fits the crums on its path to their sons, not every crum below
   them (TODO 69). */
static bool op_wispsteps(char **in, char **out) {
    (void)out;
    return stepsatmost(in, &xustats.work[W_WISPSTEP], "sons visited by setwispnd()");
}

/* wheresteps REQUESTS MAX: run REQUESTS as febe does (replies not
   checked); whereoncrum() is called at most MAX times in all
   (xustats.work[W_WHERE], retrie.c): an insert classifies the sons of the
   crums on its path, not those of every crum it would have cut (TODO 67). */
static bool op_wheresteps(char **in, char **out) {
    (void)out;
    return stepsatmost(in, &xustats.work[W_WHERE], "whereoncrum() calls");
}

/* Run the FEBE requests REQ (framed as for febe) and expect one of the two
   outputs OUT1 and OUT2 (e.g. the state before or after a checkpoint that
   a crash may have cut off). */
static bool op_febeoneof(char **in, char **out) {
    char *alt[1];
    char msg1[600];

    alt[0] = out[0];
    if (runfebe(in, alt, FALSE))
        return TRUE;
    snprintf(msg1, sizeof(msg1), "%s", tl_lastmessage());
    tl_clearmessage();
    alt[0] = out[1];
    if (runfebe(in, alt, FALSE))
        return TRUE;
    tl_fail("neither expected output (first: %.250s)", msg1);
    return FALSE;
}

/* Run the grim reaper COUNT times: each run writes out (if modified) and
   frees one crum that may be reaped, so later requests read it back. */
static bool op_reap(char **in, char **out) {
    (void)out;
    INT count, i;

    if (!engineup) {
        tl_fail("reap before init");
        return FALSE;
    }
    if (!tl_parse_int(in[0], &count))
        return FALSE;
    for (i = 0; i < count; ++i)
        grimlyreap();
    return TRUE;
}

/* The number of blocks of enf.enf in use. */
static INT blocksinuse(void) {
    return diskblocksinuse();
}

#define BLOCKMARKFILE "blocksmark" /* in the scenario's directory */

/* Remember the number of blocks in use (in a file, so that it survives a
   restart). */
static bool op_markblocks(char **in, char **out) {
    (void)in;
    (void)out;
    FILE *f;

    if (!engineup) {
        tl_fail("markblocks before init");
        return FALSE;
    }
    if (!(f = fopen(BLOCKMARKFILE, "w")) || fprintf(f, "%" XU_PRId "\n", blocksinuse()) < 0 ||
        fclose(f) != 0) {
        tl_fail("cannot write %s", BLOCKMARKFILE);
        return FALSE;
    }
    return TRUE;
}

/* The number of blocks in use may have grown by at most MAX since
   markblocks: disk space freed by rewriting crums must be reused, not
   leaked.  A failure prints the growth. */
/* Walk the trees on disk (sweepdisk(); right after a flush, while they are
   complete): N node blocks are orphans, reached by no tree. */
static bool op_orphans(char **in, char **out) {
    (void)out;
    INT want, orphans;

    if (!engineup) {
        tl_fail("orphans before init");
        return FALSE;
    }
    if (!tl_parse_int(in[0], &want))
        return FALSE;
    (void)sweepdisk(&orphans);
    if (orphans != want) {
        tl_fail("%" XU_PRId " orphaned blocks, expected %" XU_PRId, orphans, want);
        return FALSE;
    }
    return TRUE;
}

/* ---- corrupt TREE FIELD HEX: corrupt a field of a node on disk ---- */

/* The fields of the node cf_node() parsed: the first of each name, and
   where it starts (from the start of the block). */
#define CF_MAXFIELDS 64
static struct {
    char name[32];
    long offset;
} cf_fields[CF_MAXFIELDS];
static int cf_n;

static void cf_note(const char *prefix, const char *name, const char *at, const char *block) {
    char full[32];
    int i;

    snprintf(full, sizeof(full), "%s%s", prefix, name);
    for (i = 0; i < cf_n; ++i)
        if (!strcmp(cf_fields[i].name, full))
            return;
    if (cf_n < CF_MAXFIELDS) {
        snprintf(cf_fields[cf_n].name, sizeof(cf_fields[cf_n].name), "%s", full);
        cf_fields[cf_n++].offset = (long)(at - block);
    }
}

/* Parse the node r reads (packnode()'s format), noting its fields (prefix
   "inline." for those of a POOM apex node inline in it); its height, and
   its first son's block. */
static void cf_node(typepackreader r, const char *prefix, const char *block, INT *height,
                    INT *firstson) {
    INT enftype, nsons, i, k, nstreams, info, length, apexblock;
    INT h, son;
    typepackreader inl;
    char inlprefix[16];

    cf_note(prefix, "height", r.p, block);
    *height = packedhumber(&r, "height");
    cf_note(prefix, "enftype", r.p, block);
    enftype = packedhumber(&r, "enftype");
    cf_note(prefix, "sons", r.p, block);
    nsons = packedhumber(&r, "sons");
    nstreams = widsize(enftype);
    *firstson = 0;
    for (i = 0; i < nsons; ++i) {
        cf_note(prefix, "dsp", r.p, block);
        for (k = 0; k < nstreams; ++k)
            packedtumbler(&r, NULL, "dsp");
        cf_note(prefix, "wid", r.p, block);
        for (k = 0; k < nstreams; ++k)
            packedtumbler(&r, NULL, "wid");
        if (*height != 0) {
            cf_note(prefix, "sonblock", r.p, block);
            son = packedhumber(&r, "sonblock");
            if (i == 0)
                *firstson = son;
        }
        else if (enftype != GRAN) {
            cf_note(prefix, "homedoc", r.p, block);
            packedtumbler(&r, NULL, "homedoc");
        }
        else {
            cf_note(prefix, "infotype", r.p, block);
            info = packedhumber(&r, "infotype");
            if (info == GRANTEXT) {
                cf_note(prefix, "streamaddr", r.p, block);
                (void)packedhumber64(&r, "streamaddr");
                cf_note(prefix, "textlength", r.p, block);
                (void)packedhumber(&r, "textlength");
            }
            else if (info == GRANORGL) {
                cf_note(prefix, "apexheight", r.p, block);
                (void)packedhumber(&r, "apexheight");
                cf_note(prefix, "apexdsp", r.p, block);
                for (k = 0; k < 2 * widsize(POOM); ++k)
                    packedtumbler(&r, NULL, "apex dsp and wid");
                cf_note(prefix, "apexsonblock", r.p, block);
                apexblock = packedhumber(&r, "apexsonblock");
                if (apexblock == 0) {
                    cf_note(prefix, "inlinelength", r.p, block);
                    length = packedhumber(&r, "inlinelength");
                    inl.p = r.p;
                    inl.end = r.p + length;
                    snprintf(inlprefix, sizeof(inlprefix), "%sinline.", prefix);
                    cf_node(inl, inlprefix, block, &h, &son);
                    r.p += length;
                }
            }
        }
    }
}

/* corrupt TREE FIELD HEX: overwrite with the bytes HEX the first FIELD
   (cf_node()) in the nodes of TREE (granf or spanf) on its leftmost path
   from the top -- in enf.enf, not in memory -- and empty the block cache,
   so that the next read of the node reads them. */
static bool op_corrupt(char **in, char **out) {
    (void)out;
    typeuberrawdiskloaf block;
    typediskloafptr p;
    unsigned char bytes[64];
    char *node;
    INT height, son;
    int n, i;

    if (!engineup) {
        tl_fail("corrupt before init");
        return FALSE;
    }
    if (!strcmp(in[0], "granf"))
        p = xu.alloc.granfroot.sonorigin;
    else if (!strcmp(in[0], "spanf"))
        p = xu.alloc.spanfroot.sonorigin;
    else {
        tl_fail("corrupt: no tree %s (granf or spanf)", in[0]);
        return FALSE;
    }
    if ((n = tl_parse_hex(in[2], bytes, (int)sizeof(bytes))) <= 0)
        return FALSE;
    for (;;) {
        typepackreader r;

        if (p.diskblocknumber < FIRSTDATABLOCK) {
            tl_fail("corrupt: no %s in the nodes of %s", in[1], in[0]);
            return FALSE;
        }
        node = readnodeblock(&block, p);
        r.p = node;
        r.end = block.rawdiskloaf + sizeof(block.rawdiskloaf);
        cf_n = 0;
        cf_node(r, "", block.rawdiskloaf, &height, &son);
        for (i = 0; i < cf_n && strcmp(cf_fields[i].name, in[1]); ++i)
            ;
        if (i < cf_n)
            break;
        if (height == 0) {
            tl_fail("corrupt: no %s in the nodes of %s", in[1], in[0]);
            return FALSE;
        }
        p.diskblocknumber = son;
    }
    if (cf_fields[i].offset + n > NUMBYTESINLOAF ||
        !writefully(xu.disk.enffiledes,
                    (off_t)p.diskblocknumber * NUMBYTESINLOAF + cf_fields[i].offset, bytes,
                    (size_t)n)) {
        tl_fail("corrupt: cannot write block %" XU_PRId, p.diskblocknumber);
        return FALSE;
    }
    inithash();
    return TRUE;
}

/* pooms INLINE BLOCK: of the POOMs on disk (documents, links, accounts),
   INLINE have their apex node inline in their orgl crum and BLOCK in a
   block of its own (TODO 41; sweepdisk()). */
static bool op_pooms(char **in, char **out) {
    (void)out;
    INT inl, blk, orphans, nin, nblk;

    if (!engineup) {
        tl_fail("pooms before init");
        return FALSE;
    }
    if (!tl_parse_int(in[0], &inl) || !tl_parse_int(in[1], &blk))
        return FALSE;
    (void)sweepdisk(&orphans);
    sweeppooms(&nin, &nblk);
    if (nin != inl || nblk != blk) {
        tl_fail("%" XU_PRId " POOMs inline and %" XU_PRId " in blocks, expected %" XU_PRId
                " and %" XU_PRId,
                nin, nblk, inl, blk);
        return FALSE;
    }
    return TRUE;
}

/* The node blocks have N different owners (the granfilade, the
   spanfilade and each document with nodes on disk). */
/* spacemapgeometry(): the space map of a new enf.enf gets leaves of L
   blocks and index blocks of F children (before init; a reopened file
   keeps its own). */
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
    (void)out;
    INT want;

    if (!tl_parse_int(in[0], &want))
        return FALSE;
    if (spacemaplevel() != want) {
        tl_fail("space map root at level %" XU_PRId ", expected %" XU_PRId, spacemaplevel(), want);
        return FALSE;
    }
    return TRUE;
}
static bool op_mapwrites(char **in, char **out) {
    (void)out;
    INT want;

    if (!tl_parse_int(in[0], &want))
        return FALSE;
    if (spacemapwrites() != want) {
        tl_fail("the last checkpoint wrote %" XU_PRId " map blocks, expected %" XU_PRId,
                spacemapwrites(), want);
        return FALSE;
    }
    return TRUE;
}

static bool op_owners(char **in, char **out) {
    (void)out;
    INT want;

    if (!engineup) {
        tl_fail("owners before init");
        return FALSE;
    }
    if (!tl_parse_int(in[0], &want))
        return FALSE;
    if (spacedistinctowners() != want) {
        tl_fail("%" XU_PRId " different block owners, expected %" XU_PRId, spacedistinctowners(),
                want);
        return FALSE;
    }
    return TRUE;
}

static bool op_blocksgrown(char **in, char **out) {
    (void)out;
    long mark;
    INT max, n;
    FILE *f;

    if (!engineup) {
        tl_fail("blocksgrown before init");
        return FALSE;
    }
    if (!tl_parse_int(in[0], &max))
        return FALSE;
    if (!(f = fopen(BLOCKMARKFILE, "r")) || fscanf(f, "%ld", &mark) != 1) {
        tl_fail("no %s (markblocks first)", BLOCKMARKFILE);
        if (f)
            fclose(f);
        return FALSE;
    }
    fclose(f);
    n = blocksinuse();
    if (n - mark > max) {
        tl_fail("%" XU_PRId " blocks in use, %ld more than at markblocks (at most %" XU_PRId
                " expected)",
                n, (long)(n - mark), max);
        return FALSE;
    }
    return TRUE;
}

/* Check every enfilade in core: the granfilade, the spanfilade and each
   document's POOM that is in core (the consistency checks of test.c:
   assertsubtreeisok(), checkwholesubtree()).  They abort with a dump when
   something is wrong. */
static void checkorglsin(typecorecrum *ptr) {
    typecorecrum *son;
    typecbc *bottom;

    if (ptr->height > 0) {
        for (son = ((typecuc *)ptr)->leftson; son; son = son->rightbro)
            checkorglsin(son);
        return;
    }
    bottom = (typecbc *)ptr;
    if (bottom->cinfo.infotype == GRANORGL && bottom->cinfo.granstuff.orglstuff.orglincore) {
        assertsubtreeisok((typecorecrum *)bottom->cinfo.granstuff.orglstuff.orglptr);
        checkwholesubtree(bottom->cinfo.granstuff.orglstuff.orglptr);
    }
}

static bool op_checktrees(char **in, char **out) {
    (void)in;
    (void)out;
    if (!engineup) {
        tl_fail("checktrees before init");
        return FALSE;
    }
    assertsubtreeisok((typecorecrum *)xu.enf.granf);
    checkwholesubtree((typecuc *)xu.enf.granf);
    assertsubtreeisok((typecorecrum *)xu.enf.spanf);
    checkwholesubtree((typecuc *)xu.enf.spanf);
    checkorglsin((typecorecrum *)xu.enf.granf);
    return TRUE;
}

/* diskflush(): write everything, free all crums and reload the granf/spanf
   tops from disk. */
static bool op_flush(char **in, char **out) {
    (void)in;
    (void)out;
    diskflush();
    return TRUE;
}

/* findleftson() of the granf apex while it is RESERVED and its sons are
   still on disk must load them (it used to abort in reserve()). */
static bool op_reservedleftson(char **in, char **out) {
    (void)in;
    (void)out;
    typecuc *apex = (typecuc *)xu.enf.granf;
    typecorecrum *son;

    if (apex->leftson != NULL) {
        tl_fail("precondition: the granf's sons are already in core");
        return FALSE;
    }
    reserve((typecorecrum *)apex);
    son = findleftson(apex);
    if (!apex->reserved) {
        tl_fail("findleftson() released a crum reserved by its caller");
        return FALSE;
    }
    unreserve((typecorecrum *)apex);
    if (!son) {
        tl_fail("findleftson() returned NULL");
        return FALSE;
    }
    return TRUE;
}

/* ---------------- request checkpoints (docs/storage.md, TODO 2) -------- */

/* checkpoints N: N checkpoints have been made since init or the last
   "checkpoints", and nothing is left modified (every change is written). */
static bool op_checkpoints(char **in, char **out) {
    (void)out;
    INT n;
    uint64_t made = xu.alloc.checkpointsequence - lastcheckpoint;

    if (!tl_parse_int(in[0], &n))
        return FALSE;
    lastcheckpoint = xu.alloc.checkpointsequence;
    if (enfiladesmodified() && !reqlogpending()) {
        tl_fail("changes that neither a checkpoint nor the log holds");
        return FALSE;
    }
    if (made != (uint64_t)n) {
        tl_fail("%llu checkpoints, expected %" XU_PRId, (unsigned long long)made, n);
        return FALSE;
    }
    return TRUE;
}

/* crummemory MAX: at most MAX bytes of crums in memory (between requests
   the reaper trims crum memory to memory.crum_budget). */
static bool op_crummemory(char **in, char **out) {
    (void)out;
    INT max;

    if (!tl_parse_int(in[0], &max))
        return FALSE;
    if (crummemoryinuse() > (size_t)max) {
        tl_fail("%zu bytes of crums in memory", crummemoryinuse());
        return FALSE;
    }
    return TRUE;
}

/* Every node of the tree under c, read in from enf.enf as needed, fits a
   loaf and has sons, and the sons of a crum of height h have height h - 1.
   Counts the nodes. */
static bool treefits(typecuc *c, INT *nodes) {
    typecorecrum *son;

    if (c->height == 0)
        return TRUE;
    ++*nodes;
    if (!findleftson(c) && !c->isapex) {
        tl_fail("a %s crum of height %d has no sons", enftypestring(c->cenftype), c->height);
        return FALSE;
    }
    if (toomanysons(c)) {
        tl_fail("a %s crum of height %d has %" XU_PRId " sons of %" XU_PRId " bytes, more than %d",
                enftypestring(c->cenftype), c->height, c->numberofsons, sonsbytes(c),
                (int)SONSPAYLOAD);
        return FALSE;
    }
    for (son = findleftson(c); son; son = son->rightbro) {
        if (son->height != c->height - 1) {
            tl_fail("a son of height %d under a crum of height %d", son->height, c->height);
            return FALSE;
        }
        if (!treefits((typecuc *)son, nodes))
            return FALSE;
    }
    return TRUE;
}

/* The text crums (extents) of the tree under c, read in as needed. */
static INT countextents(typecorecrum *c) {
    typecorecrum *son;
    INT n = 0;

    if (c->height == 0)
        return ((typecbc *)c)->cinfo.infotype == GRANTEXT;
    for (son = findleftson((typecuc *)c); son; son = son->rightbro)
        n += countextents(son);
    return n;
}

/* extents N: the granfilade holds N text crums (TODO 43: contiguous inserts
   widen one). */
static bool op_extents(char **in, char **out) {
    (void)out;
    INT want, got;

    if (!tl_parse_int(in[0], &want))
        return FALSE;
    if ((got = countextents((typecorecrum *)xu.enf.granf)) != want) {
        tl_fail("%" XU_PRId " text crums, expected %" XU_PRId, got, want);
        return FALSE;
    }
    return TRUE;
}

/* segsize N: the active segment's file holds N bytes (stat()ed: what was
   appended, committed or not). */
static bool op_segsize(char **in, char **out) {
    (void)out;
    struct stat st;
    char path[64];
    INT want;

    if (!tl_parse_int(in[0], &want))
        return FALSE;
    snprintf(path, sizeof(path), "%s/%016llx", SEGDIR, (unsigned long long)SEGFIRST);
    if (stat(path, &st) != 0) {
        tl_fail("segsize: cannot stat %s", path);
        return FALSE;
    }
    if ((INT)st.st_size != want) { /* a test's file: small */
        tl_fail("the segment has %lld bytes, expected %" XU_PRId, (long long)st.st_size, want);
        return FALSE;
    }
    return TRUE;
}

/* segfiles COUNT BYTES: enf.seg holds COUNT segment files of BYTES bytes in
   all. */
static bool op_segfiles(char **in, char **out) {
    (void)out;
    INT wantn, wantb, n = 0, bytes = 0;
    DIR *d;
    struct dirent *e;
    struct stat st;
    char path[sizeof(SEGDIR) + 300];

    if (!tl_parse_int(in[0], &wantn) || !tl_parse_int(in[1], &wantb))
        return FALSE;
    if ((d = opendir(SEGDIR))) {
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.')
                continue;
            snprintf(path, sizeof(path), "%s/%s", SEGDIR, e->d_name);
            if (stat(path, &st) == 0) {
                ++n;
                bytes += (INT)st.st_size; /* a test's files: small */
            }
        }
        closedir(d);
    }
    if (n != wantn || bytes != wantb) {
        tl_fail("%" XU_PRId " segment files of %" XU_PRId " bytes, expected %" XU_PRId
                " of %" XU_PRId,
                n, bytes, wantn, wantb);
        return FALSE;
    }
    return TRUE;
}

/* segtable SEALED LEVEL: SEALED segments are sealed (in the segment table),
   whose root is at level LEVEL. */
static bool op_segtable(char **in, char **out) {
    (void)out;
    INT sealed, level;

    if (!tl_parse_int(in[0], &sealed) || !tl_parse_int(in[1], &level))
        return FALSE;
    if (segsealedcount() != sealed || segtablelevel() != level) {
        tl_fail("%lld sealed segments, table at level %d; expected %" XU_PRId " and %" XU_PRId,
                (long long)segsealedcount(), segtablelevel(), sealed, level);
        return FALSE;
    }
    return TRUE;
}

/* segremove N: remove the file of segment N (a damaged store). */
static bool op_segremove(char **in, char **out) {
    (void)out;
    INT seg;
    char path[64];

    if (!tl_parse_int(in[0], &seg))
        return FALSE;
    snprintf(path, sizeof(path), "%s/%016llx", SEGDIR, (unsigned long long)seg);
    if (unlink(path) != 0) {
        tl_fail("segremove: cannot remove %s", path);
        return FALSE;
    }
    return TRUE;
}

/* ---------------- files to import (TODO 45) ---------------- */

/* Make the directories of path (relative, in the test's directory). */
static bool makeparents(const char *path) {
    char dir[512];
    const char *p;

    for (p = path; (p = strchr(p, '/')) != NULL; ++p) {
        if ((size_t)(p - path) >= sizeof(dir)) {
            tl_fail("path too long: %s", path);
            return FALSE;
        }
        memcpy(dir, path, (size_t)(p - path));
        dir[p - path] = '\0';
        if (mkdir(dir, 0777) != 0 && errno != EEXIST) {
            tl_fail("cannot make the directory %s: %s", dir, strerror(errno));
            return FALSE;
        }
    }
    return TRUE;
}

/* file PATH CONTENT: write the file PATH (its directories made as need be)
   holding CONTENT (escaped as for febe; \*N:X makes long ones). */
static bool op_file(char **in, char **out) {
    (void)out;
    static char content[FEBEBUF];
    size_t n = unescape(in[1], content, sizeof(content));
    FILE *f;

    if (!makeparents(in[0]))
        return FALSE;
    if (!(f = fopen(in[0], "wb")) || fwrite(content, 1, n, f) != n || fclose(f) != 0) {
        tl_fail("cannot write %s", in[0]);
        return FALSE;
    }
    return TRUE;
}

/* sparsefile PATH SIZE: the file PATH of SIZE bytes, all of them holes
   (zeros): an empty file, or one too large to import. */
static bool op_sparsefile(char **in, char **out) {
    (void)out;
    long long size;
    char *end;
    int fd;

    errno = 0;
    size = strtoll(in[1], &end, 10); /* 64 bits in every build */
    if (*end || errno || size < 0) {
        tl_fail("bad size '%s'", in[1]);
        return FALSE;
    }
    if (!makeparents(in[0]))
        return FALSE;
    if ((fd = open(in[0], O_WRONLY | O_CREAT | O_TRUNC, 0666)) < 0 ||
        ftruncate(fd, (off_t)size) != 0 || close(fd) != 0) {
        tl_fail("cannot make %s of %lld bytes", in[0], size);
        return FALSE;
    }
    return TRUE;
}

/* symlink TARGET PATH: the symbolic link PATH to TARGET. */
static bool op_symlink(char **in, char **out) {
    (void)out;

    if (!makeparents(in[1]) || symlink(in[0], in[1]) != 0) {
        tl_fail("cannot make the link %s", in[1]);
        return FALSE;
    }
    return TRUE;
}

/* height WHICH MAX: the granfilade (granf), the spanfilade (spanf) or the
   POOM of a document (its address) is at most MAX high, and every node of
   it fits a loaf (the fan-out by bytes, TODO 36a). */
static bool op_height(char **in, char **out) {
    (void)out;
    typecuc *apex;
    tumbler doc;
    INT max, nodes = 0;

    if (!engineup) {
        tl_fail("height before init");
        return FALSE;
    }
    if (!tl_parse_int(in[1], &max))
        return FALSE;
    if (!strcmp(in[0], "granf"))
        apex = (typecuc *)xu.enf.granf;
    else if (!strcmp(in[0], "spanf"))
        apex = (typecuc *)xu.enf.spanf;
    else {
        if (!tl_parse_tumbler(in[0], &doc))
            return FALSE;
        if (!(apex = (typecuc *)fetchorglgr(xu.enf.granf, &doc))) {
            tl_fail("no orgl at %s", in[0]);
            return FALSE;
        }
    }
    if (!treefits(apex, &nodes))
        return FALSE;
    if (apex->height > max) {
        tl_fail("%s is %d high (%" XU_PRId " nodes), more than %" XU_PRId, in[0], apex->height,
                nodes, max);
        return FALSE;
    }
    return TRUE;
}

/* ---------------- 2D retrieval (src/retrie.c) ---------------- */

/* The POOM of the document whose address (as in tumbler.txt) is s. */
static typecuc *docpoom(const char *s) {
    tumbler doc;
    typecuc *apex;

    if (!engineup) {
        tl_fail("a POOM before init");
        return NULL;
    }
    if (!tl_parse_tumbler(s, &doc))
        return NULL;
    if (!(apex = (typecuc *)fetchorglgr(xu.enf.granf, &doc)))
        tl_fail("no orgl at %s", s);
    return apex;
}

/* A list of POOM contexts as "none" or "V/I/W/HOME;..." (V- and I-start,
   V-width, the bottom crum's homedoc), in list order. */
static void fmtcontexts(typecontext *c, char *buf, size_t size) {
    char v[200], i[200], w[200], h[200];
    size_t n = 0;

    buf[0] = '\0';
    if (!c)
        snprintf(buf, size, "none");
    for (; c && n < size; c = c->nextcontext) {
        n += (size_t)snprintf(
            buf + n, size - n, "%s%s/%s/%s/%s", n ? ";" : "",
            tl_fmt_tumbler(&c->totaloffset.dsas[V], v, sizeof(v)),
            tl_fmt_tumbler(&c->totaloffset.dsas[I], i, sizeof(i)),
            tl_fmt_tumbler(&c->contextwid.dsas[V], w, sizeof(w)),
            tl_fmt_tumbler(&((type2dcontext *)c)->context2dinfo.homedoc, h, sizeof(h)));
    }
}

static bool want_contexts(const char *what, typecontext *c, const char *expect) {
    char got[8192];

    fmtcontexts(c, got, sizeof(got));
    contextfree(c);
    if (strcmp(got, expect)) {
        tl_fail("%s: got %s, expected %s", what, got, expect);
        return FALSE;
    }
    return TRUE;
}

/* retrievend DOC v|i ADDRESS OUT: retrieve() in the document's POOM (its
   SPAN/POOM branch, findcbcnd(), which no request uses) finds the bottom
   crum whose V- (v) or I-extent (i) contains ADDRESS; OUT is the address
   it maps ADDRESS to in the other dimension, or "none". */
static bool op_retrievend(char **in, char **out) {
    typecuc *apex;
    typecontext *c;
    tumbler address, other;
    INT index, n;
    char got[200];

    if (!(apex = docpoom(in[0])) || !tl_parse_tumbler(in[2], &address))
        return FALSE;
    if (!strcmp(in[1], "v"))
        index = V;
    else if (!strcmp(in[1], "i"))
        index = I;
    else {
        tl_fail("dimension %s: v or i", in[1]);
        return FALSE;
    }
    if (!(c = retrieve(apex, &address, index)))
        snprintf(got, sizeof(got), "none");
    else {
        n = tumblerintdiff(&address, &c->totaloffset.dsas[index]);
        tumblerincrement(&c->totaloffset.dsas[index == V ? I : V], 0, n, &other);
        tl_fmt_tumbler(&other, got, sizeof(got));
        contextfree(c);
    }
    return want_str("retrieve", got, strlen(got), out[0]);
}

/* retrieverestricted DOC VSTART VWIDTH HOMEDOC OUT: retrieverestricted()
   in the document's POOM: the bottom crums within the V-span (- -: all)
   whose homedoc is HOMEDOC (-: any; no request asks for one), as
   fmtcontexts() writes them. */
static bool op_retrieverestricted(char **in, char **out) {
    typecuc *apex;
    typespan vspan, *vspanptr = NULL;
    tumbler home, *homeptr = NULL;

    if (!(apex = docpoom(in[0])))
        return FALSE;
    memset(&vspan, 0, sizeof(vspan));
    if (strcmp(in[1], "-")) {
        if (!tl_parse_tumbler(in[1], &vspan.stream) || !tl_parse_tumbler(in[2], &vspan.width))
            return FALSE;
        vspanptr = &vspan;
    }
    if (strcmp(in[3], "-")) {
        if (!tl_parse_tumbler(in[3], &home))
            return FALSE;
        homeptr = &home;
    }
    return want_contexts("retrieverestricted",
                         retrieverestricted(apex, vspanptr, V, NULL, I, homeptr), out[0]);
}

/* A request that writes to enf.enf (as the reaper used to, mid-request). */
static void wr_request(typetask *taskptr) {
    (void)taskptr;
    diskwritehook(FIRSTDATABLOCK);
}

/* writeinrequest: a write to enf.enf while a request runs aborts. */
static bool op_writeinrequest(char **in, char **out) {
    (void)in;
    (void)out;
    (void)xu_runrequest(wr_request, &task);
    return TRUE;
}

/* ---------------- request-level errors (src/xuerror.c) ---------------- */

static const char *xf_phase;
static xu_status xf_code;

/* A request body: enter the phase named by xf_phase, then fail (or not). */
static void xf_request(typetask *taskptr) {
    (void)taskptr;
    if (!strcmp(xf_phase, "read") || !strcmp(xf_phase, "nofail")) {
        xu_readphase();
    }
    else if (!strcmp(xf_phase, "readchange")) {
        xu_readphase();
        (void)xu_changephase();
    }
    else if (!strcmp(xf_phase, "readchangeread")) {
        xu_readphase();
        (void)xu_changephase();
        xu_readphase(); /* must not reopen the read phase */
    }
    /* "change": the default phase of a request */
    if (strcmp(xf_phase, "nofail") != 0)
        xu_fail(xf_code, "test failure in phase %s", xf_phase);
}

static bool xf_parse_code(const char *s, xu_status *code) {
    static const struct {
        const char *name;
        xu_status code;
    } names[] = {{"input", XU_EINPUT}, {"overflow", XU_EOVERFLOW}, {"limit", XU_ELIMIT}};
    size_t i;

    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (!strcmp(s, names[i].name)) {
            *code = names[i].code;
            return TRUE;
        }
    }
    tl_fail("unknown error code %s", s);
    return FALSE;
}

/* xufail PHASE CODE RESULT: run a request that enters PHASE (read, change,
   readchange = read then change, nofail = read without failing) and calls
   xu_fail(CODE); RESULT is what xu_runrequest() returns (ok or the code
   name), or "abort".  PHASE "outside" calls xu_readphase() and xu_fail()
   with no request running; "after" does so after a request that failed in
   its read phase (the request state must have been reset). */
static bool op_xufail(char **in, char **out) {
    xu_status code, got;

    if (!xf_parse_code(in[1], &code))
        return FALSE;
    xf_code = code;
    if (!strcmp(in[0], "outside") || !strcmp(in[0], "after")) {
        if (!strcmp(in[0], "after")) {
            xf_phase = "read";
            if (xu_runrequest(xf_request, &task) != code) {
                tl_fail("the read-phase failure was not returned");
                return FALSE;
            }
        }
        xu_readphase();
        xu_fail(code, "test failure outside a request");
    }
    xf_phase = in[0];
    got = xu_runrequest(xf_request, &task);
    if (!out[0]) {
        tl_fail("xu_runrequest() returned %s instead of aborting", xu_statusname(got));
        return FALSE;
    }
    if (got == XU_OK ? strcmp(out[0], "ok") != 0
                     : (xf_parse_code(out[0], &code) && code != got) || !out[0][0]) {
        tl_fail("xu_runrequest() returned %s, expected %s", xu_statusname(got), out[0]);
        return FALSE;
    }
    if (got != XU_OK && strcmp(xu_failmessage(), "test failure in phase read") != 0) {
        tl_fail("message \"%s\"", xu_failmessage());
        return FALSE;
    }
    return TRUE;
}

/* ---------------- backups (src/backup.c) ---------------- */

static bool backupstatusis(backupstatus got, const char *want) {
    const char *names[] = {"idle", "running", "done", "failed"};

    if (strcmp(names[got], want) != 0) {
        tl_fail("the backup is %s, expected %s", names[got], want);
        return FALSE;
    }
    return TRUE;
}

/* backup DEST PREV RESULT: backupstart(); PREV "-" is none; RESULT is "ok",
   or a text the failure's reason must contain. */
static bool op_backup(char **in, char **out) {
    char err[300] = "", want[200];
    bool ok;

    if (!engineup) {
        tl_fail("backup before init");
        return FALSE;
    }
    ok = backupstart(in[0], strcmp(in[1], "-") ? in[1] : "", err, sizeof(err));
    unescape(out[0], want, sizeof(want));
    if (!strcmp(want, "ok") ? !ok : ok || !strstr(err, want)) {
        tl_fail("backupstart: %s (\"%s\"), expected %s", ok ? "started" : "failed", err, want);
        return FALSE;
    }
    return TRUE;
}

/* backupstep BUDGET STATUS: one backupstep(); STATUS idle, running, done or
   failed. */
static bool op_backupstep(char **in, char **out) {
    INT budget;

    if (!tl_parse_int(in[0], &budget))
        return FALSE;
    return backupstatusis(backupstep(budget), out[0]);
}

/* backuprun BUDGET STATUS: steps of BUDGET bytes until the backup is not
   running; STATUS is how it ended. */
static bool op_backuprun(char **in, char **out) {
    INT budget;
    backupstatus st;

    if (!tl_parse_int(in[0], &budget))
        return FALSE;
    while ((st = backupstep(budget)) == BACKUPRUNNING)
        ;
    return backupstatusis(st, out[0]);
}

/* backupall DEST PREV BUDGET STATUS: backupstart() and every step (as
   backend -b); a start that fails counts as "failed". */
static bool op_backupall(char **in, char **out) {
    char err[300];
    INT budget;
    backupstatus st = BACKUPFAILED;

    if (!tl_parse_int(in[2], &budget))
        return FALSE;
    if (backupstart(in[0], strcmp(in[1], "-") ? in[1] : "", err, sizeof(err))) {
        while ((st = backupstep(budget)) == BACKUPRUNNING)
            ;
    }
    return backupstatusis(st, out[0]);
}

/* backupcrash N DEST PREV: a whole backup with the process ending after N
   operations on the copy (test.backup_write_limit), or as restart does if it
   has fewer; the scenario goes on in a new process. */
static bool op_backupcrash(char **in, char **out) {
    char err[300];
    INT n;

    if (!engineup) {
        tl_fail("backupcrash before init");
        return FALSE;
    }
    if (!tl_parse_int(in[0], &n) || n < 0)
        return FALSE;
    diskcrashstatus = TL_CRASH_EXIT;
    backupwritelimit = n;
    if (!backupstart(in[1], strcmp(in[2], "-") ? in[2] : "", err, sizeof(err))) {
        tl_fail("backupstart: %s", err);
        return FALSE;
    }
    while (backupstep(1 << 20) == BACKUPRUNNING)
        ;
    backupwritelimit = -1;
    return op_restart(in, out);
}

/* backuprunning yes|no: a backup is being made. */
static bool op_backuprunning(char **in, char **out) {
    (void)out;

    if (backuprunning() != !strcmp(in[0], "yes")) {
        tl_fail("a backup is %sbeing made", backuprunning() ? "" : "not ");
        return FALSE;
    }
    return TRUE;
}

/* backuppinned MIN: the running backup keeps at least MIN blocks of its
   checkpoint in use that later checkpoints freed (the pin). */
static bool op_backuppinned(char **in, char **out) {
    (void)out;
    INT min;

    if (!tl_parse_int(in[0], &min))
        return FALSE;
    if (xu.backup.pinned.n < min) {
        tl_fail("%" XU_PRId " blocks pinned, expected at least %" XU_PRId, xu.backup.pinned.n, min);
        return FALSE;
    }
    return TRUE;
}

/* backuplinked N, backupcopied N, backupops N: the last backup linked /
   copied N segment files; the backups of this process made N operations on
   their copies in all (the crash and fault points of
   test.backup_write_limit and test.backup_fault). */
static bool backupcounted(const char *what, int64_t got, const char *want) {
    INT n;

    if (!tl_parse_int(want, &n))
        return FALSE;
    if (got != n) {
        tl_fail("%lld %s, expected %" XU_PRId, (long long)got, what, n);
        return FALSE;
    }
    return TRUE;
}

static bool op_backuplinked(char **in, char **out) {
    (void)out;
    return backupcounted("segment files linked", xu.backup.linked, in[0]);
}

static bool op_backupcopied(char **in, char **out) {
    (void)out;
    return backupcounted("segment files copied", xu.backup.copied, in[0]);
}

static bool op_backupops(char **in, char **out) {
    (void)out;
    return backupcounted("operations", xu.backup.ops, in[0]);
}

/* exists PATH yes|no */
static bool op_exists(char **in, char **out) {
    (void)out;
    struct stat st;
    bool there = lstat(in[0], &st) == 0;

    if (there != !strcmp(in[1], "yes")) {
        tl_fail("%s %s", in[0], there ? "exists" : "does not exist");
        return FALSE;
    }
    return TRUE;
}

/* remove PATH: unlink a file. */
static bool op_remove(char **in, char **out) {
    (void)out;

    if (unlink(in[0]) != 0) {
        tl_fail("cannot remove %s", in[0]);
        return FALSE;
    }
    return TRUE;
}

/* nlink PATH N: the file has N hard links. */
static bool op_nlink(char **in, char **out) {
    (void)out;
    struct stat st;
    INT n;

    if (!tl_parse_int(in[1], &n))
        return FALSE;
    if (stat(in[0], &st) != 0) {
        tl_fail("cannot stat %s", in[0]);
        return FALSE;
    }
    if ((INT)st.st_nlink != n) {
        tl_fail("%s has %lld links, expected %" XU_PRId, in[0], (long long)st.st_nlink, n);
        return FALSE;
    }
    return TRUE;
}

/* backend -V on DIR, in a child process (it enters DIR and reads the copy
   into the engine's globals, so the engine must not be up: after leave,
   enter or a crash).  Returns "ok" (its output "backup DIR: OK", exit 0),
   "bad" ("BAD", exit 1), "abort" (as opening a copy without a valid
   checkpoint does), or "?" for anything else; the output is in BUF. */
static const char *verifydir(const char *dir, char *buf, size_t size) {
    FILE *f = tmpfile();
    size_t n;
    int status = 0;
    pid_t pid;

    buf[0] = '\0';
    if (!f)
        return "?";
    fflush(stdout);
    fflush(stderr);
    if ((pid = fork()) == 0) {
        dup2(fileno(f), 1);
        _exit(backupverify(dir));
    }
    while (pid > 0 && waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    n = fseek(f, 0, SEEK_SET) == 0 ? fread(buf, 1, size - 1, f) : 0;
    buf[n] = '\0';
    fclose(f);
    if (pid < 0)
        return "?";
    if (WIFSIGNALED(status))
        return WTERMSIG(status) == SIGABRT ? "abort" : "?";
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0 && strstr(buf, ": OK: "))
        return "ok";
    if (WIFEXITED(status) && WEXITSTATUS(status) == 1 && strstr(buf, ": BAD: "))
        return "bad";
    return "?";
}

/* verify DIR ok|bad|abort: what verifydir() says. */
static bool op_verify(char **in, char **out) {
    (void)out;
    char buf[1024];
    const char *got;

    if (engineup) {
        tl_fail("verify while the engine is up (leave first: it reads the copy as a new process)");
        return FALSE;
    }
    got = verifydir(in[0], buf, sizeof(buf));
    if (strcmp(got, in[1]) != 0) {
        tl_fail("verify %s: %s, expected %s (output \"%s\")", in[0], got, in[1], buf);
        return FALSE;
    }
    return TRUE;
}

/* crashed DEST: after a backup that was cut off (backupcrash), in a new
   process: either DEST does not exist, or it is the whole backup and
   verifies ("ok") -- and DEST.partial is then gone; and a DEST.partial that
   is there is not a backup unless it verifies (it is not a store without a
   valid slot: "bad" or "abort", never anything else). */
static bool op_crashed(char **in, char **out) {
    (void)out;
    char buf[1024], partial[600];
    struct stat st;
    const char *got;

    if (engineup) {
        tl_fail("crashed while the engine is up");
        return FALSE;
    }
    snprintf(partial, sizeof(partial), "%s.partial", in[0]);
    if (lstat(in[0], &st) == 0) {
        got = verifydir(in[0], buf, sizeof(buf));
        if (strcmp(got, "ok") != 0) {
            tl_fail("%s exists but is %s: %s", in[0], got, buf);
            return FALSE;
        }
        if (lstat(partial, &st) == 0) {
            tl_fail("%s and %s both exist", in[0], partial);
            return FALSE;
        }
    }
    else if (lstat(partial, &st) == 0) {
        got = verifydir(partial, buf, sizeof(buf));
        if (!strcmp(got, "?")) {
            tl_fail("verify of %s: neither OK nor BAD nor an abort: %s", partial, buf);
            return FALSE;
        }
    }
    return TRUE;
}

/* enter DIR: end the process as restart does; the scenario goes on in a new
   one inside DIR (made if need be, relative to the current directory), until
   "leave".  An "init" there opens the store in DIR. */
static bool op_enter(char **in, char **out) {
    char dir[1024], here[512], marker[600];
    FILE *f;

    if (engineup && !op_restart(in, out))
        return FALSE;
    if (in[0][0] == '/') {
        snprintf(dir, sizeof(dir), "%s", in[0]);
    }
    else {
        if (!getcwd(here, sizeof(here))) {
            tl_fail("getcwd");
            return FALSE;
        }
        snprintf(dir, sizeof(dir), "%s/%s", here, in[0]);
    }
    if (mkdir(dir, 0777) != 0 && errno != EEXIST) {
        tl_fail("cannot make %s", dir);
        return FALSE;
    }
    snprintf(marker, sizeof(marker), "%s/" ENTERFILE, rootdir);
    if (!(f = fopen(marker, "w")) || fprintf(f, "%s\n", dir) < 0 || fclose(f) != 0) {
        tl_fail("cannot write %s", marker);
        return FALSE;
    }
    return TRUE;
}

/* leave: back to the scenario's directory, in a new process. */
static bool op_leave(char **in, char **out) {
    char marker[600];

    if (engineup && !op_restart(in, out))
        return FALSE;
    snprintf(marker, sizeof(marker), "%s/" ENTERFILE, rootdir);
    (void)unlink(marker);
    return TRUE;
}

static const tl_op ops[] = {
    {"set", 1, 0, op_set, FALSE},
    {"backup", 2, 1, op_backup, FALSE},
    {"backupstep", 1, 1, op_backupstep, FALSE},
    {"backuprun", 1, 1, op_backuprun, FALSE},
    {"backupall", 3, 1, op_backupall, FALSE},
    {"backupcrash", 3, 0, op_backupcrash, TRUE},
    {"backuprunning", 1, 0, op_backuprunning, FALSE},
    {"backuppinned", 1, 0, op_backuppinned, FALSE},
    {"backuplinked", 1, 0, op_backuplinked, FALSE},
    {"backupcopied", 1, 0, op_backupcopied, FALSE},
    {"backupops", 1, 0, op_backupops, FALSE},
    {"exists", 2, 0, op_exists, FALSE},
    {"nlink", 2, 0, op_nlink, FALSE},
    {"remove", 1, 0, op_remove, FALSE},
    {"verify", 2, 0, op_verify, FALSE},
    {"crashed", 1, 0, op_crashed, FALSE},
    {"enter", 1, 0, op_enter, TRUE},
    {"leave", 0, 0, op_leave, TRUE},
    {"badset", 1, 0, op_badset, FALSE},
    {"ealloc", 2, 0, op_ealloc, FALSE},
    {"slabspill", 3, 0, op_slabspill, FALSE},

    {"dumpinfo", 2, 1, op_dumpinfo, FALSE},
    {"vtext", 4, 1, op_vtext, FALSE},
    {"context2d", 0, 0, op_context2d, FALSE},
    {"init", 0, 0, op_init, FALSE},
    {"febe", 1, 1, op_febe, FALSE},
    {"feberaw", 1, 1, op_feberaw, FALSE},
    {"flush", 0, 0, op_flush, FALSE},
    {"restart", 0, 0, op_restart, TRUE},
    {"reap", 1, 0, op_reap, FALSE},
    {"crash", 2, 0, op_crash, TRUE},
    {"segcrash", 2, 0, op_segcrash, TRUE},
    {"kill", 0, 0, op_kill, TRUE},
    {"reload", 0, 0, op_reload, FALSE},
    {"restartable", 0, 0, op_restartable, FALSE},
    {"restarts", 1, 0, op_restarts, FALSE},
    {"logcrash", 2, 0, op_logcrash, TRUE},
    {"logged", 1, 0, op_logged, FALSE},
    {"idle", 1, 0, op_idle, FALSE},
    {"dropstore", 0, 0, op_dropstore, FALSE},
    {"febeoneof", 1, 2, op_febeoneof, FALSE},
    {"blockwrites", 2, 0, op_blockwrites, FALSE},
    {"relationsteps", 2, 0, op_relationsteps, FALSE},
    {"wispsteps", 2, 0, op_wispsteps, FALSE},
    {"wheresteps", 2, 0, op_wheresteps, FALSE},
    {"checktrees", 0, 0, op_checktrees, FALSE},
    {"extents", 1, 0, op_extents, FALSE},
    {"segsize", 1, 0, op_segsize, FALSE},
    {"segfiles", 2, 0, op_segfiles, FALSE},
    {"segtable", 2, 0, op_segtable, FALSE},
    {"segremove", 1, 0, op_segremove, FALSE},
    {"file", 2, 0, op_file, FALSE},
    {"sparsefile", 2, 0, op_sparsefile, FALSE},
    {"symlink", 2, 0, op_symlink, FALSE},
    {"markblocks", 0, 0, op_markblocks, FALSE},
    {"blocksgrown", 1, 0, op_blocksgrown, FALSE},
    {"orphans", 1, 0, op_orphans, FALSE},
    {"owners", 1, 0, op_owners, FALSE},
    {"pooms", 2, 0, op_pooms, FALSE},
    {"corrupt", 3, 0, op_corrupt, FALSE},
    {"mapgeometry", 2, 0, op_mapgeometry, FALSE},
    {"maplevel", 1, 0, op_maplevel, FALSE},
    {"mapwrites", 1, 0, op_mapwrites, FALSE},
    {"reservedleftson", 0, 0, op_reservedleftson, FALSE},
    {"xufail", 2, 1, op_xufail, FALSE},
    {"checkpoints", 1, 0, op_checkpoints, FALSE},
    {"crummemory", 1, 0, op_crummemory, FALSE},
    {"leafslabs", 3, 0, op_leafslabs, FALSE},
    {"height", 2, 0, op_height, FALSE},
    {"writeinrequest", 0, 0, op_writeinrequest, FALSE},
    {"retrievend", 3, 1, op_retrievend, FALSE},
    {"retrieverestricted", 4, 1, op_retrieverestricted, FALSE},
    {NULL, 0, 0, NULL, FALSE},
};

int main(int argc, char **argv) {
    return tl_main(argc, argv, ops, TRUE, envsettings);
}
