/*
 * tumbler_test.c -- data-driven tests of tumbler arithmetic (src/tumble.c)
 * and the humber / vartumbler encoding (src/tumbleari.c).
 *
 * Usage: tumbler_test tests/unit/data/tumbler.txt
 * The operations are documented at the top of the data file.
 */
#include "testlib.h"

#define T(var, s)                                                                                  \
    tumbler var;                                                                                   \
    if (!tl_parse_tumbler((s), &var))                                                              \
    return FALSE

static char b1[TL_BUFSIZE], b2[TL_BUFSIZE];

/* Compare a tumbler result with the expected one. */
static bool want_tumbler(const char *what, const tumbler *got, const char *expect) {
    tumbler e;

    if (!expect)
        return TRUE; /* an abort was expected */

    if (!tl_parse_tumbler(expect, &e))
        return FALSE;
    if (!tl_tumbler_has_role(expect)) {
        tumbler g = *got; /* no role expected: the role is not compared */

        g.role = ROLE_NONE;
        if (tl_tumbler_same(&g, &e))
            return TRUE;
    }
    else if (tl_tumbler_same(got, &e))
        return TRUE;
    tl_fail("%s: got %s, expected %s", what, tl_fmt_tumbler(got, b1, sizeof(b1)),
            tl_fmt_tumbler(&e, b2, sizeof(b2)));
    return FALSE;
}

static bool want_int(const char *what, long long got, const char *expect) {
    INT e;

    if (!expect)
        return TRUE; /* an abort was expected */

    if (!tl_parse_int(expect, &e))
        return FALSE;
    if (got == (long long)e)
        return TRUE;
    tl_fail("%s: got %lld, expected %s", what, got, expect);
    return FALSE;
}

static bool want_uint(const char *what, unsigned long long got, const char *expect) {
    UINT e;

    if (!expect)
        return TRUE; /* an abort was expected */

    if (!tl_parse_uint(expect, &e))
        return FALSE;
    if (got == (unsigned long long)e)
        return TRUE;
    tl_fail("%s: got %llu, expected %s", what, got, expect);
    return FALSE;
}

static bool want_bool(const char *what, bool got, const char *expect) {
    bool e;

    if (!expect)
        return TRUE; /* an abort was expected */

    if (!tl_parse_bool(expect, &e))
        return FALSE;
    if (!got == !e)
        return TRUE;
    tl_fail("%s: got %s, expected %s", what, got ? "true" : "false", expect);
    return FALSE;
}

typedef struct {
    const char *name;
    INT value;
} namedval;

static const namedval cmpnames[] = {
    {"LESS", LESS}, {"EQUAL", EQUAL}, {"GREATER", GREATER}, {NULL, 0}};
static const namedval intervalnames[] = {
    {"TOMYLEFT", TOMYLEFT},   {"ONMYLEFTBORDER", ONMYLEFTBORDER},
    {"THRUME", THRUME},       {"ONMYRIGHTBORDER", ONMYRIGHTBORDER},
    {"TOMYRIGHT", TOMYRIGHT}, {NULL, 0}};

static bool want_named(const char *what, INT got, const char *expect, const namedval *names) {
    const char *gotname = "?";
    int i;
    bool found = FALSE;

    if (!expect)
        return TRUE; /* an abort was expected */

    for (i = 0; names[i].name; ++i) {
        if (names[i].value == got)
            gotname = names[i].name;
        if (!strcmp(names[i].name, expect)) {
            found = TRUE;
            if (names[i].value == got)
                return TRUE;
        }
    }
    if (!found)
        tl_fail("unknown result name '%s'", expect);
    else
        tl_fail("%s: got %s (%" XU_PRId "), expected %s", what, gotname, got, expect);
    return FALSE;
}

/* ---------------- comparison ---------------- */

static bool op_cmp(char **in, char **out) {
    T(a, in[0]);
    T(b, in[1]);
    return want_named("tumblercmp", tumblercmp(&a, &b), out[0], cmpnames);
}

static bool op_eq(char **in, char **out) {
    T(a, in[0]);
    T(b, in[1]);
    return want_bool("tumblereq", tumblereq(&a, &b), out[0]);
}

static bool op_accounteq(char **in, char **out) {
    T(a, in[0]);
    T(b, in[1]);
    return want_bool("tumbleraccounteq", tumbleraccounteq(&a, &b), out[0]);
}

static bool op_interval(char **in, char **out) {
    T(l, in[0]);
    T(r, in[1]);
    T(x, in[2]);
    return want_named("intervalcmp", intervalcmp(&l, &r, &x), out[0], intervalnames);
}

/* ---------------- arithmetic ---------------- */

/*
 * Run a three-tumbler function c = f(a, b) normally and with the result
 * aliased to each operand (the engine often does tumbleradd(&x, &y, &x)).
 */
static bool binop(const char *name, void (*f)(tumbler *, tumbler *, tumbler *), char **in,
                  char **out) {
    tumbler c, x, y;
    char what[80];
    bool ok;
    T(a, in[0]);
    T(b, in[1]);

    f(&a, &b, &c);
    ok = want_tumbler(name, &c, out[0]);
    if (!ok)
        return FALSE;
    x = a;
    f(&x, &b, &x);
    snprintf(what, sizeof(what), "%s with result in the first operand", name);
    ok = want_tumbler(what, &x, out[0]);
    y = b;
    f(&a, &y, &y);
    snprintf(what, sizeof(what), "%s with result in the second operand", name);
    return want_tumbler(what, &y, out[0]) && ok;
}

static void addfn(tumbler *a, tumbler *b, tumbler *c) {
    tumbleradd(a, b, c);
}

static bool op_add(char **in, char **out) {
    return binop("tumbleradd", addfn, in, out);
}

static bool op_max(char **in, char **out) {
    return binop("tumblermax", tumblermax, in, out);
}

static bool op_min(char **in, char **out) {
    return binop("tumblermin", tumblermin, in, out);
}

/* add1 / sub1: without the aliased variants */
static bool op_add1(char **in, char **out) {
    tumbler c;
    T(a, in[0]);
    T(b, in[1]);
    tumbleradd(&a, &b, &c);
    return want_tumbler("tumbleradd", &c, out[0]);
}

static bool op_sub1(char **in, char **out) {
    tumbler c;
    T(a, in[0]);
    T(b, in[1]);
    tumblersub(&a, &b, &c);
    return want_tumbler("tumblersub", &c, out[0]);
}

static bool op_sub(char **in, char **out) {
    return binop("tumblersub", tumblersub, in, out);
}

static bool op_absadd(char **in, char **out) {
    return binop("absadd", absadd, in, out);
}

static bool op_strongsub(char **in, char **out) {
    return binop("strongsub", strongsub, in, out);
}

static bool op_weaksub(char **in, char **out) {
    return binop("weaksub", weaksub, in, out);
}

static bool op_incr(char **in, char **out) {
    tumbler c, x;
    INT shift, n;
    T(a, in[0]);

    if (!tl_parse_int(in[1], &shift) || !tl_parse_int(in[2], &n))
        return FALSE;
    tumblerincrement(&a, shift, n, &c);
    if (!out[0])
        return TRUE;
    if (!want_tumbler("tumblerincrement", &c, out[0]))
        return FALSE;
    x = a;
    tumblerincrement(&x, shift, n, &x);
    return want_tumbler("tumblerincrement in place", &x, out[0]);
}

static bool op_intdiff(char **in, char **out) {
    T(a, in[0]);
    T(b, in[1]);
    return want_int("tumblerintdiff", tumblerintdiff(&a, &b), out[0]);
}

static bool op_justify(char **in, char **out) {
    T(a, in[0]);
    tumblerjustify(&a);
    return want_tumbler("tumblerjustify", &a, out[0]);
}

static bool op_partialjustify(char **in, char **out) {
    T(a, in[0]);
    partialtumblerjustify(&a);
    return want_tumbler("partialtumblerjustify", &a, out[0]);
}

static bool op_truncate(char **in, char **out) {
    tumbler c;
    INT n;
    T(a, in[0]);

    if (!tl_parse_int(in[1], &n))
        return FALSE;
    tumblertruncate(&a, n, &c);
    return want_tumbler("tumblertruncate", &c, out[0]);
}

static bool op_prefix(char **in, char **out) {
    tumbler c;
    INT n;
    T(a, in[0]);

    if (!tl_parse_int(in[1], &n))
        return FALSE;
    prefixtumbler(&a, n, &c);
    return want_tumbler("prefixtumbler", &c, out[0]);
}

/* append A B C|none: tumblerappend(A, B), C = A.B; none: it refuses (FALSE) */
static bool op_append(char **in, char **out) {
    tumbler c;
    T(a, in[0]);
    T(b, in[1]);
    if (!out[0]) { /* expected to abort */
        tumblerappend(&a, &b, &c);
        return TRUE;
    }
    if (strcmp(out[0], "none") == 0) {
        if (!tumblerappend(&a, &b, &c))
            return TRUE;
        tl_fail("tumblerappend: succeeded, expected none");
        return FALSE;
    }
    if (!tumblerappend(&a, &b, &c)) {
        tl_fail("tumblerappend: none, expected %s", out[0]);
        return FALSE;
    }
    return want_tumbler("tumblerappend", &c, out[0]);
}

static bool op_behead(char **in, char **out) {
    tumbler c;
    T(a, in[0]);
    beheadtumbler(&a, &c);
    return want_tumbler("beheadtumbler", &c, out[0]);
}

static bool op_docvstream(char **in, char **out) {
    tumbler c;
    T(d, in[0]);
    T(v, in[1]);
    docidandvstream2tumbler(&d, &v, &c);
    return want_tumbler("docidandvstream2tumbler", &c, out[0]);
}

/* ---------------- roles (TODO 7) ---------------- */

static bool op_tag(char **in, char **out) {
    unsigned r;
    T(a, in[0]);
    if (!tl_parse_role(in[1], &r))
        return FALSE;
    tumblertag(&a, r);
    return want_tumbler("tumblertag", &a, out[0]);
}

static bool op_rolefits(char **in, char **out) {
    unsigned r;
    T(a, in[0]);
    if (!tl_parse_role(in[1], &r))
        return FALSE;
    return want_bool("tumblerrolefits", tumblerrolefits(&a, r), out[0]);
}

static bool op_fromorigin(char **in, char **out) {
    unsigned r;
    tumbler c;
    T(d, in[0]);
    if (!tl_parse_role(in[1], &r))
        return FALSE;
    tumblerfromorigin(&d, r, &c);
    if (!want_tumbler("tumblerfromorigin", &c, out[0]))
        return FALSE;
    tumblerfromorigin(&d, r, &d); /* in place */
    return want_tumbler("tumblerfromorigin in place", &d, out[0]);
}

/* ---------------- shape ---------------- */

static bool op_is1story(char **in, char **out) {
    T(a, in[0]);
    return want_bool("is1story", is1story(&a), out[0]);
}

static bool op_iaddress(char **in, char **out) {
    T(a, in[0]);
    return want_bool("isvalidiaddress", isvalidiaddress(&a), out[0]);
}

static bool op_vposition(char **in, char **out) {
    T(a, in[0]);
    return want_bool("isvalidvposition", isvalidvposition(&a), out[0]);
}

static bool op_node(char **in, char **out) {
    T(a, in[0]);
    return want_bool("isvalidnode", isvalidnode(&a), out[0]);
}

static bool op_idisp(char **in, char **out) {
    T(a, in[0]);
    return want_bool("isvalididisplacement", isvalididisplacement(&a), out[0]);
}

static bool op_vdisp(char **in, char **out) {
    T(a, in[0]);
    return want_bool("isvalidvdisplacement", isvalidvdisplacement(&a), out[0]);
}

static bool op_subinverts(char **in, char **out) {
    T(a, in[0]);
    T(b, in[1]);
    return want_bool("subinverts", subinverts(&a, &b), out[0]);
}

static bool op_spankey(char **in, char **out) {
    T(a, in[0]);
    return want_bool("isvalidspankey", isvalidspankey(&a), out[0]);
}

static bool op_nstories(char **in, char **out) {
    T(a, in[0]);
    return want_int("nstories", nstories(&a), out[0]);
}

static bool op_length(char **in, char **out) {
    T(a, in[0]);
    return want_int("tumblerlength", tumblerlength(&a), out[0]);
}

static bool op_lastdigit(char **in, char **out) {
    T(a, in[0]);
    return want_int("lastdigitintumbler", lastdigitintumbler(&a), out[0]);
}

static bool op_digitroom(char **in, char **out) {
    T(a, in[0]);
    return want_int("tumblerdigitroom", tumblerdigitroom(&a), out[0]);
}

static bool op_check(char **in, char **out) {
    bool r;
    T(a, in[0]);
    r = tumblercheck(&a);
    return out[0] ? want_bool("tumblercheck", r, out[0]) : TRUE;
}

/* ---------------- humbers ---------------- */

#define HBUF (MAXPACKEDTUMBLER + 16) /* a packed tumbler, with room to spare */

static bool want_bytes(const char *what, const unsigned char *got, int ngot, const char *expect) {
    unsigned char e[HBUF];
    int n;

    if (!expect)
        return TRUE; /* an abort was expected */
    n = tl_parse_hex(expect, e, HBUF);

    if (n < 0)
        return FALSE;
    if (n == ngot && !memcmp(got, e, (size_t)n))
        return TRUE;
    tl_fail("%s: got %s, expected %s", what, tl_fmt_hex(got, ngot, b1, sizeof(b1)),
            tl_fmt_hex(e, n, b2, sizeof(b2)));
    return FALSE;
}

static bool op_humberput(char **in, char **out) {
    unsigned char buf[HBUF];
    UINT len = 0;
    INT v;
    humber r;

    if (!tl_parse_int(in[0], &v))
        return FALSE;
    memset(buf, 0xee, sizeof(buf));
    r = humberput(v, buf, &len);
    if (!out[0])
        return TRUE;
    if (r != buf) {
        tl_fail("humberput did not return its buffer");
        return FALSE;
    }
    if (len > MAXPACKEDHUMBER) {
        tl_fail("humberput length %" XU_PRIu " > MAXPACKEDHUMBER", len);
        return FALSE;
    }
    return want_bytes("humberput", buf, (int)len, out[0]);
}

static bool op_humber3put(char **in, char **out) {
    unsigned char buf[HBUF];
    UINT len = 0;
    INT v;

    if (!tl_parse_int(in[0], &v))
        return FALSE;
    humber3put(v, buf, &len);
    if (!out[0])
        return TRUE;
    if (len > 5) {
        tl_fail("humber3put length %" XU_PRIu " > 5", len);
        return FALSE;
    }
    return want_bytes("humber3put", buf, (int)len, out[0]);
}

static int hexarg(const char *s, unsigned char *buf) {
    int n;

    memset(buf, 0, HBUF);
    n = tl_parse_hex(s, buf, HBUF);
    if (n == 0)
        tl_fail("empty hex string");
    return n;
}

static bool op_intof(char **in, char **out) {
    unsigned char buf[HBUF];
    INT f, m;

    if (hexarg(in[0], buf) <= 0)
        return FALSE;
    f = functionintof(buf);
    if (!out[0])
        return TRUE;
    m = intof(buf);
    return want_int("functionintof", f, out[0]) & want_int("intof", m, out[0]);
}

static bool op_lengthof(char **in, char **out) {
    unsigned char buf[HBUF];
    UINT f, m;

    if (hexarg(in[0], buf) <= 0)
        return FALSE;
    f = functionlengthof(buf);
    if (!out[0])
        return TRUE;
    m = lengthof(buf);
    return want_uint("functionlengthof", f, out[0]) & want_uint("lengthof", m, out[0]);
}

static bool op_lengthoflength(char **in, char **out) {
    unsigned char buf[HBUF];
    UINT r;

    if (hexarg(in[0], buf) <= 0)
        return FALSE;
    r = lengthoflength(buf);
    return out[0] ? want_uint("lengthoflength", r, out[0]) : TRUE;
}

static bool op_intlengthoflength(char **in, char **out) {
    UINT v, r;

    if (!tl_parse_uint(in[0], &v))
        return FALSE;
    r = intlengthoflength(v);
    return out[0] ? want_uint("intlengthoflength", r, out[0]) : TRUE;
}

static bool op_totallength(char **in, char **out) {
    UINT v, r;

    if (!tl_parse_uint(in[0], &v))
        return FALSE;
    r = calculatetotallength(v);
    return out[0] ? want_uint("calculatetotallength", r, out[0]) : TRUE;
}

/* humber64put: the encoding of any 64-bit value (and its length). */
static bool op_humber64put(char **in, char **out) {
    unsigned char buf[HBUF];
    UINT len = 0;
    uint64_t v;

    if (!tl_parse_u64(in[0], &v))
        return FALSE;
    memset(buf, 0xee, sizeof(buf));
    if (humber64put(v, buf, &len) != buf) {
        tl_fail("humber64put did not return its buffer");
        return FALSE;
    }
    if (len != humber64length(v)) {
        tl_fail("humber64put length %" XU_PRIu " != humber64length %" XU_PRIu, len,
                humber64length(v));
        return FALSE;
    }
    return want_bytes("humber64put", buf, (int)len, out[0]);
}

/* humber64get of HEX: N (decimal, any 64-bit value). */
static bool op_humber64get(char **in, char **out) {
    unsigned char buf[HBUF];
    uint64_t v, want;

    if (hexarg(in[0], buf) <= 0)
        return FALSE;
    v = humber64get(buf);
    if (!out[0])
        return TRUE;
    if (!tl_parse_u64(out[0], &want))
        return FALSE;
    if (v != want) {
        tl_fail("humber64get = %llu, expected %s", (unsigned long long)v, out[0]);
        return FALSE;
    }
    return TRUE;
}

/* humberput, then decode with intof/lengthof: must give the value back. */
static bool op_humber(char **in, char **out) {
    (void)out;
    unsigned char buf[HBUF];
    UINT len = 0;
    INT i, v;
    bool ok = TRUE;

    if (!tl_parse_int(in[0], &i))
        return FALSE;
    memset(buf, 0, sizeof(buf));
    humberput(i, buf, &len);
    v = intof(buf);
    if (v != i) {
        tl_fail("intof(humberput(%s)) = %" XU_PRId, in[0], v);
        ok = FALSE;
    }
    if (lengthof(buf) != len) {
        tl_fail("lengthof = %" XU_PRIu ", humberput length = %" XU_PRIu, (UINT)lengthof(buf), len);
        ok = FALSE;
    }
    return ok;
}

/* tumblerfixedtoptr (encode) then packedtumbler (decode). */
static bool vartumbler(char **in, const char *expect) {
    unsigned char buf[HBUF];
    tumbler back;
    typepackreader r;
    INT n, m;
    T(a, in[0]);

    memset(buf, 0xee, sizeof(buf));
    n = tumblerfixedtoptr(&a, buf);
    if (n <= 0 || n > HBUF) {
        tl_fail("tumblerfixedtoptr returned length %" XU_PRId, n);
        return FALSE;
    }
    if (expect && !want_bytes("tumblerfixedtoptr", buf, (int)n, expect))
        return FALSE;
    if (intof(buf) != n) {
        tl_fail("length field %" XU_PRId " != returned length %" XU_PRId, intof(buf), n);
        return FALSE;
    }
    if (tumblerpackedsize(&a) != (UINT)n) {
        tl_fail("tumblerpackedsize = %" XU_PRIu ", encoded %" XU_PRId, (UINT)tumblerpackedsize(&a),
                n);
        return FALSE;
    }
    r.p = (char *)buf;
    r.end = (char *)buf + n;
    packedtumbler(&r, &back, "test tumbler");
    m = (INT)(r.p - (char *)buf); /* within buf: at most HBUF */
    if (m != n) {
        tl_fail("packedtumbler read %" XU_PRId " bytes, encoded %" XU_PRId, m, n);
        return FALSE;
    }
    if (!tl_tumbler_same(&back, &a)) {
        tl_fail("decoded %s from %s", tl_fmt_tumbler(&back, b1, sizeof(b1)),
                tl_fmt_hex(buf, (int)n, b2, sizeof(b2)));
        return FALSE;
    }
    return TRUE;
}

/* tumblerpackedsize alone: also for tumblers that packing refuses (a digit
   of 2^31 or more counts as the longest humber). */
static bool op_packedsize(char **in, char **out) {
    T(a, in[0]);
    return want_int("tumblerpackedsize", (INT)tumblerpackedsize(&a), out[0]);
}

/* A reader of exactly the bytes HEX gives, in their own allocation (so that
   the sanitizer sees a read past them); NULL if HEX is not hex. */
static char *packedarg(const char *hex, typepackreader *r) {
    unsigned char buf[HBUF];
    int n = hexarg(hex, buf);
    char *copy;

    if (n <= 0)
        return NULL;
    copy = malloc((size_t)n);
    if (!copy) {
        tl_fail("out of memory");
        return NULL;
    }
    memcpy(copy, buf, (size_t)n);
    r->p = copy;
    r->end = copy + n;
    return copy;
}

/* packedhumber() of exactly the bytes HEX: the value and the bytes read. */
static bool op_packedhumber(char **in, char **out) {
    typepackreader r;
    char *start = packedarg(in[0], &r);
    INT v;
    bool ok;

    if (!start)
        return FALSE;
    v = packedhumber(&r, "test humber");
    ok = !out[0] ||
         (want_int("packedhumber", v, out[0]) & want_int("bytes read", r.p - start, out[1]));
    free(start);
    return ok;
}

/* packedtumbler() of exactly the bytes HEX: the tumbler and the bytes read. */
static bool op_packedtumbler(char **in, char **out) {
    typepackreader r;
    char *start = packedarg(in[0], &r);
    tumbler t;
    bool ok;

    if (!start)
        return FALSE;
    packedtumbler(&r, &t, "test tumbler");
    ok = !out[0] ||
         (want_tumbler("packedtumbler", &t, out[0]) & want_int("bytes read", r.p - start, out[1]));
    free(start);
    return ok;
}

static bool op_vartumbler(char **in, char **out) {
    return vartumbler(in, out[0]);
}

static bool op_vtround(char **in, char **out) {
    (void)out;
    return vartumbler(in, NULL);
}

static const tl_op ops[] = {
    {"cmp", 2, 1, op_cmp, FALSE},
    {"eq", 2, 1, op_eq, FALSE},
    {"accounteq", 2, 1, op_accounteq, FALSE},
    {"interval", 3, 1, op_interval, FALSE},
    {"max", 2, 1, op_max, FALSE},
    {"min", 2, 1, op_min, FALSE},
    {"add", 2, 1, op_add, FALSE},
    {"add1", 2, 1, op_add1, FALSE},
    {"sub", 2, 1, op_sub, FALSE},
    {"sub1", 2, 1, op_sub1, FALSE},
    {"absadd", 2, 1, op_absadd, FALSE},
    {"strongsub", 2, 1, op_strongsub, FALSE},
    {"weaksub", 2, 1, op_weaksub, FALSE},
    {"incr", 3, 1, op_incr, FALSE},
    {"intdiff", 2, 1, op_intdiff, FALSE},
    {"justify", 1, 1, op_justify, FALSE},
    {"partialjustify", 1, 1, op_partialjustify, FALSE},
    {"truncate", 2, 1, op_truncate, FALSE},
    {"prefix", 2, 1, op_prefix, FALSE},
    {"append", 2, 1, op_append, FALSE},
    {"behead", 1, 1, op_behead, FALSE},
    {"docvstream", 2, 1, op_docvstream, FALSE},
    {"tag", 2, 1, op_tag, FALSE},
    {"rolefits", 2, 1, op_rolefits, FALSE},
    {"fromorigin", 2, 1, op_fromorigin, FALSE},
    {"is1story", 1, 1, op_is1story, FALSE},
    {"iaddress", 1, 1, op_iaddress, FALSE},
    {"vposition", 1, 1, op_vposition, FALSE},
    {"node", 1, 1, op_node, FALSE},
    {"idisp", 1, 1, op_idisp, FALSE},
    {"vdisp", 1, 1, op_vdisp, FALSE},
    {"spankey", 1, 1, op_spankey, FALSE},
    {"subinverts", 2, 1, op_subinverts, FALSE},
    {"nstories", 1, 1, op_nstories, FALSE},
    {"length", 1, 1, op_length, FALSE},
    {"lastdigit", 1, 1, op_lastdigit, FALSE},
    {"digitroom", 1, 1, op_digitroom, FALSE},
    {"check", 1, 1, op_check, FALSE},
    {"humberput", 1, 1, op_humberput, FALSE},
    {"humber3put", 1, 1, op_humber3put, FALSE},
    {"humber64put", 1, 1, op_humber64put, FALSE},
    {"humber64get", 1, 1, op_humber64get, FALSE},
    {"intof", 1, 1, op_intof, FALSE},
    {"lengthof", 1, 1, op_lengthof, FALSE},
    {"lengthoflength", 1, 1, op_lengthoflength, FALSE},
    {"intlengthoflength", 1, 1, op_intlengthoflength, FALSE},
    {"totallength", 1, 1, op_totallength, FALSE},
    {"humber", 1, 0, op_humber, FALSE},
    {"vartumbler", 1, 1, op_vartumbler, FALSE},
    {"packedsize", 1, 1, op_packedsize, FALSE},
    {"packedhumber", 1, 2, op_packedhumber, FALSE},
    {"packedtumbler", 1, 2, op_packedtumbler, FALSE},
    {"vtround", 1, 0, op_vtround, FALSE},
    {NULL, 0, 0, NULL, FALSE},
};

int main(int argc, char **argv) {
    return tl_main(argc, argv, ops, FALSE, NULL);
}
