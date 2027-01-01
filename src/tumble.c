/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* tumble.d -  tumbler arithmetic routines */

/*
 * Contracts.  The comment on each function below states which kinds of
 * tumbler it takes and returns, in the terms of docs/tumblers.md:
 *   IA  I-address (point; single zero digits separate fields)
 *   ID  I-displacement (width or offset in I-space)
 *   VP  V-position (point; subspace.position, no zeros)
 *   VD  V-displacement (width or offset in V-space; leading zeros only)
 *   SK  span key (spantype.IA), DK doc-V key (IA.0.VP)
 *   P / D  any point / any displacement; X  any kind
 *   count  a plain integer
 * "Same space" means both I or both V.  The kind validators below
 * (isvalidiaddress() ...) and the debug assertions built on them check
 * these expectations (docs/tumblers.md section 7).
 *
 * Every function here takes tumblers whose digit count (ndigits) and width
 * are those of their digits and returns them so (headers/common.h;
 * docs/tumblers.md section 1); code elsewhere writes digits only with
 * tumblersetdigit().
 */

#include <assert.h>

#include "xanadu.h"
#include "stats.h"
/* EXTERNAL VARIABLE BEWARE!!*/
tumbler ZEROTUMBLERvar;

static INT abscmp(tumbler *aptr, tumbler *bptr);
static INT rawcmp(tumbler *aptr, tumbler *bptr);
static bool tumblerwellformed(tumbler *ptr, bool verbose);
static bool spankeyshape(tumbler *t, bool maxtype);

/* ---------------- The digits (TODO 69, TODO 9) -------------- */

/*
 * The form (headers/common.h; docs/tumblers.md section 1): ndigits
 * significant digits, narrow (d.n[], 32 bits) unless one of them is 2^32
 * or more (d.w[], 64 bits, at most NWIDEPLACES); the storage from ndigits
 * on is not part of the value.  The common case, both operands narrow, is
 * handled on d.n[] directly; everything else goes through dig() or an
 * array of tdigits and store().
 */

/* t's digit i, i < t->ndigits. */
static inline tdigit dig(const tumbler *t, INT i) {
#if XU_WIDE_DIGITS
    if (t->wide)
        return t->d.w[i];
#endif
    return t->d.n[i];
}

/* Whether t is narrow (always, in the small build). */
static inline bool isnarrow(const tumbler *t) {
#if XU_WIDE_DIGITS
    return !t->wide;
#else
    (void)t;
    return TRUE;
#endif
}

/* Copy t's n significant digits to m. */
static void loaddigits(const tumbler *t, tdigit *m) {
    INT i, n = t->ndigits;

    for (i = 0; i < n; ++i)
        m[i] = dig(t, i);
}

/* Whether digits m[0 .. n), the last of them not 0, fit a tumbler (n <=
   NPLACES, and n <= NWIDEPLACES if one of them is 2^32 or more); *wide
   gets whether they need the wide form. */
static bool digitsfit(const tdigit *m, INT n, bool *wide) {
    INT i;

    *wide = FALSE;
    if (n > NPLACES)
        return (FALSE);
    for (i = 0; i < n; ++i) {
        if (m[i] > (tdigit)UINT32_MAX)
            *wide = TRUE;
    }
    return (!*wide || n <= NWIDEPLACES);
}

/* The overflow of a result that does not fit (digitsfit()): a failure of
   the request, XU_EOVERFLOW. */
static _Noreturn void digitsoverflow(INT n) {
    if (n > NPLACES)
        /* failure: any request */
        xu_fail(XU_EOVERFLOW, "tumbler overflow: more than %d digits", NPLACES);
    /* failure: any request */
    xu_fail(XU_EOVERFLOW, "tumbler overflow: more than %d digits with one of 2^32 or more",
            NWIDEPLACES);
}

/*
 * storedigits(t, m, n, exp, sign) -- t = the tumbler of digits m[0 .. n)
 * (n <= NPLACES), exponent exp and sign: trailing zero digits are dropped,
 * leading ones become the exponent (normalized; zero is the canonical
 * zero), and the form is narrow unless a digit needs it wide.  m may be
 * the caller's scratch only (not t's own storage).  A result that does not
 * fit is xu_fail(XU_EOVERFLOW), and an exponent the short cannot hold
 * xu_fail(XU_ELIMIT), both before t is written.  t's role is ROLE_NONE:
 * the public functions give their answers' roles afterwards.
 */
static void storedigits(tumbler *t, const tdigit *m, INT n, INT exp, char sign) {
    INT first, i;
    bool wide;

    while (n > 0 && m[n - 1] == 0)
        --n;
    for (first = 0; first < n && m[first] == 0; ++first)
        ;
    if (first >= n) {
        tumblerclear(t);
        return;
    }
    if (!digitsfit(m + first, n - first, &wide))
        digitsoverflow(n - first);
    if (exp - first < SHRT_MIN)
        /* failure: any request */
        xu_fail(XU_ELIMIT, "limit exceeded: a tumbler exponent below %d", SHRT_MIN);
    t->exp = (short)(exp - first); /* checked above; exp <= 0 */
    t->sign = sign;
    t->role = 0;
    t->ndigits = (unsigned char)(n - first); /* at most NPLACES (<= 32) */
#if XU_WIDE_DIGITS
    t->wide = wide ? 1 : 0;
    if (wide) {
        for (i = first; i < n; ++i)
            t->d.w[i - first] = m[i];
        return;
    }
#else
    t->wide = 0;
#endif
    for (i = first; i < n; ++i)
        t->d.n[i - first] = (uint32_t)m[i]; /* below 2^32: not wide */
}

/*
 * tumblersetdigit(t, i, v) -- set t's digit i (0 .. NPLACES - 1) to v, for
 * code outside this file that builds a tumbler digit by digit (the front
 * ends' readers, constants built in place): the digits between t's last
 * and i become 0, the digit count follows, and t turns wide or narrow as
 * its digits need.  Nothing is normalized: a first digit 0 stays (the
 * readers refuse it with tumblerisvalid()), and the exponent is left
 * alone.  Returns FALSE, leaving t as it was, if the digits would not fit
 * (i >= NPLACES, or more than NWIDEPLACES with one of 2^32 or more).  Any
 * kind.
 */
bool tumblersetdigit(tumbler *t, INT i, tdigit v) {
    tdigit m[NPLACES];
    INT n, k;
    bool wide;

    if (i < 0 || i >= NPLACES)
        return (FALSE);
    n = t->ndigits;
    loaddigits(t, m);
    for (k = n; k <= i; ++k)
        m[k] = 0;
    m[i] = v;
    if (i >= n)
        n = i + 1;
    while (n > 0 && m[n - 1] == 0)
        --n;
    if (!digitsfit(m, n, &wide))
        return (FALSE);
    t->ndigits = (unsigned char)n; /* at most NPLACES (<= 32) */
#if XU_WIDE_DIGITS
    t->wide = wide ? 1 : 0;
    if (wide) {
        for (k = 0; k < n; ++k)
            t->d.w[k] = m[k];
        return (TRUE);
    }
#else
    (void)wide;
#endif
    for (k = 0; k < n; ++k)
        t->d.n[k] = (uint32_t)m[k]; /* below 2^32: not wide */
    return (TRUE);
}

/*
 * tumblerrawdigits(t) -- how many of t's digits tumblerdigit() may read
 * even if t is not well formed: its digit count, but at most what its
 * width holds.  For printing a tumbler raw (put.c, test.c).
 */
INT tumblerrawdigits(const tumbler *t) {
    INT cap = tumblerplaces(t);

    return (t->ndigits < cap ? t->ndigits : cap);
}

/*
 * assertdigitcount(t) -- a CHECK_TUMBLER assertion: t's digit count and
 * width are those of its digits (an internal error if not: some code
 * wrote the digits without tumblersetdigit()): at most NPLACES digits (or
 * NWIDEPLACES wide), the last of them not 0, and wide exactly when one of
 * them is 2^32 or more.
 */
static bool digitcountok(const tumbler *t) {
    tdigit m[NPLACES];
    bool wide;

    if (t->ndigits > (isnarrow(t) ? NPLACES : NWIDEPLACES))
        return (FALSE);
    if (t->ndigits == 0)
        return (!t->wide);
    loaddigits(t, m);
    return (m[t->ndigits - 1] != 0 && digitsfit(m, t->ndigits, &wide) && wide == !isnarrow(t));
}

void assertdigitcount(tumbler *t) {
    asserttumbler(digitcountok(t), t, "the digit count and width are those of the digits");
}

/* ---------------- Routines to test tumblers -------------- */

/*
 * tumblereq(a, b) -- exact equality.
 * Kinds: X, X -> bool, both of the same kind.  Both must be normalized (see
 * tumblerjustify); sign counts; the roles do not (CHECK_TUMBLER checks
 * them as tumblercmp() does).
 */
bool tumblereq(tumbler *a, tumbler *b) {
    return (tumblercmp(a, b) == EQUAL);
}

/*
 * tumbleraccounteq(doc, account) -- is doc under account?
 * Kinds: IA, IA -> bool.  TRUE if the digits agree up to and including
 * account's second zero, i.e. doc has the same node and account fields
 * (node.0.account.0...).  Assumes account = node.0.account; TRUE also when
 * doc == account.
 */
bool tumbleraccounteq(tumbler *aptr, tumbler *bptr) {
    INT i, j;

    if (aptr->exp != bptr->exp || aptr->sign != bptr->sign) {
        return (FALSE);
    }
    for (j = 0, i = 0; i < NPLACES; i++) {
        if (tumblerdigit(aptr, i) != tumblerdigit(bptr, i)) {
            return (FALSE);
        }
        if (tumblerdigit(aptr, i) == 0 && ++j == 2) {
            return (TRUE);
        }
    }
    return (TRUE);
}

/*
 * tumblercmp(a, b) -- total order: LESS, EQUAL or GREATER.
 * Kinds: X, X (same kind; displacements may be negative).  Negative < zero <
 * positive.  For equal signs the digits are compared lexicographically after
 * aligning by level (more leading zeros = smaller; missing digits are 0).
 * For addresses this is document order: an address precedes everything
 * under it, and everything under a field precedes the next sibling.
 * Roles: CHECK_TUMBLER asserts one space and, where both are known, one
 * kind (zero's kind is not checked: the origin and the null displacement;
 * checkcmproles()).
 */
INT tumblercmp(register tumbler *aptr, register tumbler *bptr) {
#if XU_MEASURE
    measuretumblerop(0, aptr, bptr);
#endif
#if CHECK_TUMBLER
    assertdigitcount(aptr);
    assertdigitcount(bptr);
    checkcmproles(aptr, bptr);
#endif
    return (rawcmp(aptr, bptr));
}

/* rawcmp(a, b) -- tumblercmp() without its checks: for the arithmetic
   here, which compares operands of different kinds (a point with the
   displacement it is moved by). */
static INT rawcmp(tumbler *aptr, tumbler *bptr) {
    if (iszerotumbler(aptr)) {
        if (iszerotumbler(bptr))
            return (EQUAL);
        else
            return (bptr->sign ? GREATER : LESS);
    }
    if (iszerotumbler(bptr))
        return (aptr->sign ? LESS : GREATER);
    if (aptr->sign == bptr->sign)
        return (aptr->sign ? abscmp(bptr, aptr) : abscmp(aptr, bptr));
    return (aptr->sign ? LESS : GREATER);
}
/*
 * abscmp(a, b) -- compare magnitudes, ignoring sign (internal).
 */
static INT abscmp(tumbler *aptr, tumbler *bptr) {
    INT i, n;

    if (aptr->exp != bptr->exp) {
        if (aptr->exp < bptr->exp) {
            return (LESS);
        }
        else {
            return (GREATER);
        }
    }
    /* Fixed: the digits (unsigned tdigits) were compared by signed
       subtraction through INT *, which overflowed (undefined behaviour, and
       the wrong order in practice) for digits that differ by more than
       INT_MAX, e.g. a digit >= 2^31 with 32-bit INT. */
    /* Only up to the shorter one's last digit (TODO 69): if those agree,
       the longer one is the greater (it has a non-zero digit further on). */
    n = aptr->ndigits < bptr->ndigits ? aptr->ndigits : bptr->ndigits;
    if (isnarrow(aptr) && isnarrow(bptr)) { /* the common case (TODO 9) */
        for (i = 0; i < n; ++i) {
            if (aptr->d.n[i] != bptr->d.n[i])
                return (aptr->d.n[i] < bptr->d.n[i] ? LESS : GREATER);
        }
    }
    else {
        for (i = 0; i < n; ++i) {
            if (dig(aptr, i) != dig(bptr, i))
                return (dig(aptr, i) < dig(bptr, i) ? LESS : GREATER);
        }
    }
    if (aptr->ndigits == bptr->ndigits)
        return (EQUAL);
    return (aptr->ndigits < bptr->ndigits ? LESS : GREATER);
}

/*
 * intervalcmp(left, right, x) -- where is x relative to [left, right)?
 * Kinds: P, P, P, all of one space, left <= right.  Returns TOMYLEFT
 * (x < left), ONMYLEFTBORDER (x == left), THRUME (left < x < right),
 * ONMYRIGHTBORDER (x == right) or TOMYRIGHT (x > right).  [left, right) is a
 * span: right = left + width.
 */
INT intervalcmp(tumbler *left, tumbler *right, tumbler *address) {
    register INT cmp;

    cmp = tumblercmp(address, left);
    if (cmp == LESS)
        return (TOMYLEFT);
    else if (cmp == EQUAL)
        return (ONMYLEFTBORDER);
    cmp = tumblercmp(address, right);
    if (cmp == LESS)
        return (THRUME);
    else if (cmp == EQUAL)
        return (ONMYRIGHTBORDER);
    else
        return (TOMYRIGHT);
}

/* ---------------- Role tags (TODO 7) -------------- */

/*
 * rolewellformed(r) -- is r a role (headers/common.h): ROLE_NONE, or a
 * space with its kind point, displacement or unknown.
 */
static bool rolewellformed(unsigned r) {
    return (r == ROLE_NONE || (r <= ROLE_MAX && rolespace(r) != 0 && rolekind(r) != 3));
}

/*
 * rolename(r) -- a short name for role r, for messages: "IA", "I" (the
 * I-space, kind unknown), "none", ...
 */
const char *rolename(unsigned r) {
    static const char *const names[] = {"none", "?", "?", "?",  "I",  "IA", "ID", "?",  "V", "VP",
                                        "VD",   "?", "S", "SK", "SD", "?",  "K",  "DK", "KD"};

    return (r <= ROLE_MAX ? names[r] : "?");
}

/*
 * tumblerrolefits(t, r) -- is t of role r: well formed, and, for a role of
 * known space and kind, of that kind by the validators below (a span key
 * of any span type, as the end of a span may be beyond the last; a
 * span-key displacement as an I-displacement, one level deeper; a doc-V
 * key not negative, exp 0).  Any tumbler fits ROLE_NONE and a role of
 * unknown kind (I, V, S, K): they say nothing about the value.
 */
bool tumblerrolefits(tumbler *t, unsigned r) {
    if (!rolewellformed(r))
        return (FALSE);
    if (rolekind(r) == 0)
        return (TRUE); /* says nothing about the value */
    if (!tumblerwellformed(t, FALSE))
        return (FALSE);
    switch (r) {
        case ROLE_IA:
            return (isvalidiaddress(t));
        case ROLE_ID:
        case ROLE_SD:
            return (isvalididisplacement(t));
        case ROLE_VP:
            return (isvalidvposition(t));
        case ROLE_VD:
            return (isvalidvdisplacement(t));
        case ROLE_SK:
            return (spankeyshape(t, FALSE)); /* a span's end may be beyond DOCISPAN */
        case ROLE_DK:
            return (!t->sign && t->exp == 0);
        default:
            return (TRUE);
    }
}

/*
 * tumblertag(t, r) -- give t the role r, where the caller knows it (a
 * request argument of its kind, a new address, a crum's dimension, a
 * constructed span).  CHECK_TUMBLER asserts that t is of role r.
 */
void tumblertag(tumbler *t, unsigned r) {
    assert(rolewellformed(r));
    t->role = (unsigned char)r; /* at most ROLE_MAX */
#if CHECK_TUMBLER
    assertrole(t);
#endif
}

/*
 * tumblerfromorigin(d, r, c) -- c = the point of role r (a point role)
 * that displacement d reaches from the origin of its space (section 6:
 * the root of an enfilade starts at the origin, so its width is also its
 * reach): d's value, with role r.  c may alias d.  CHECK_TUMBLER asserts
 * that d is a displacement of r's space (or of unknown role) and that c is
 * a point of role r.
 */
void tumblerfromorigin(tumbler *d, unsigned r, tumbler *c) {
    tumbler origin;

    assert(rolekind(r) == ROLE_POINT);
    tumblerclear(&origin);
    origin.role = (unsigned char)r; /* a role: asserted above */
    tumbleradd(&origin, d, c);
}

/*
 * rolesfailed(what, a, b) -- the roles of two operands do not
 * go together (a CHECK_TUMBLER check): prints both and aborts with
 * gerror(), an internal error.
 */
_Noreturn void rolesfailed(const char *what, tumbler *a, tumbler *b) {
    fprintf(stderr, "tumbler role check failed: %s: ", what);
    printtumbler(stderr, a);
    fprintf(stderr, " (%s), ", rolename(a->role));
    printtumbler(stderr, b);
    fprintf(stderr, " (%s)\n", rolename(b->role));
    gerror("tumbler role check failed\n");
}

/* Whether roles a and b can be of one space: equal or either unknown. */
static inline bool samespace(unsigned a, unsigned b) {
    return (rolespace(a) == rolespace(b) || rolespace(a) == 0 || rolespace(b) == 0);
}

/*
 * addrole(a, d) -- the role of a + d (section 4: P + D -> P, D + D -> D):
 * a's space (d's if a's is unknown), and a's kind; a point if d is a
 * point and a is zero (the origin) or of unknown kind (only zero + P is
 * valid then).
 */
static inline unsigned addrole(const tumbler *a, const tumbler *d) {
    unsigned space = rolespace(a->role) ? rolespace(a->role) : rolespace(d->role);
    unsigned kind = rolekind(a->role);

    if ((kind == 0 || iszerotumbler(a)) && rolekind(d->role) == ROLE_POINT)
        kind = ROLE_POINT; /* the origin moved to a point */
    return (space | kind); /* a kind only with a space: d's point has one */
}

/*
 * subrole(a, b) -- the role of a - b (P - P -> D, P - D -> P, D - D -> D):
 * a's space (b's if unknown); a displacement if b is a point, a's kind if
 * b is a displacement, and if b's kind is unknown a displacement only when
 * a is one (D - P is invalid).
 */
static inline unsigned subrole(const tumbler *a, const tumbler *b) {
    unsigned space = rolespace(a->role) ? rolespace(a->role) : rolespace(b->role);
    unsigned kind;

    if (rolekind(b->role) == ROLE_POINT)
        kind = ROLE_DISP;
    else if (rolekind(b->role) == ROLE_DISP || rolekind(a->role) == ROLE_DISP)
        kind = rolekind(a->role);
    else
        kind = 0;
    return (space ? space | kind : ROLE_NONE);
}

/* The kind of t's role as the checks see it: unknown for zero, which is
   both the origin and the null displacement (section 2). */
static inline unsigned checkedkind(const tumbler *t) {
    return (iszerotumbler(t) ? 0 : rolekind(t->role));
}

/* CHECK_TUMBLER: the operands of a compare (X, X: one space, and one kind
   where both are known), an addition (no space mixed, nothing + P but
   zero or a tumbler of unknown kind) and a subtraction (no space mixed, no
   D - P); a zero operand's kind is not checked. */
void checkcmproles(tumbler *a, tumbler *b) {
    if (!samespace(a->role, b->role) ||
        (checkedkind(a) && checkedkind(b) && checkedkind(a) != checkedkind(b)))
        rolesfailed("a compare of tumblers of different roles", a, b);
}

void checkaddroles(tumbler *a, tumbler *d) {
    if (!samespace(a->role, d->role))
        rolesfailed("an addition across spaces", a, d);
    if (checkedkind(d) == ROLE_POINT && checkedkind(a) != 0)
        rolesfailed("a point added to a point or a displacement", a, d);
}

void checksubroles(tumbler *a, tumbler *b) {
    if (!samespace(a->role, b->role))
        rolesfailed("a subtraction across spaces", a, b);
    if (checkedkind(a) == ROLE_DISP && checkedkind(b) == ROLE_POINT)
        rolesfailed("a point subtracted from a displacement", a, b);
}

/* CHECK_TUMBLER: an answer of the arithmetic is of the role it was given
   (a point stays a point of its space, section 4). */
void assertrole(tumbler *c) {
    if (!tumblerrolefits(c, c->role)) {
        fprintf(stderr, "not of its role %s: ", rolename(c->role));
        tumblerassertfailed("a tumbler of its role", c, __FILE__, __LINE__);
    }
}

/* Whether *ptr is well formed; if verbose (and DEBUG_TUMBLER), say on
   stderr what is wrong.  Never aborts. */
/*
 * tumblerwellformed(t, verbose) -- structural validity, any kind.
 * The digit count and width those of the digits (at most NPLACES digits,
 * or NWIDEPLACES wide, the last not 0, wide exactly when a digit needs it:
 * TODO 69, 9), normalized (the first digit not 0 unless zero), exp <= 0,
 * no negative zero, no digit that is negative as an INT (above
 * XU_INT_MAX), and a role byte that is a role (rolewellformed(); it
 * need not fit the value: tumblerrolefits()).  Says nothing about the
 * kind; the kind validators (isvalidiaddress() and the others, below)
 * build on this.
 */
static bool tumblerwellformed(tumbler *ptr, bool verbose) {
    bool wrong;
    INT i;
    wrong = FALSE;
#if !DEBUG_TUMBLER
    verbose = FALSE;
#endif
    if (!digitcountok(ptr)) {
        if (verbose)
            fprintf(stderr, "digit count %d%s, not that of the digits", ptr->ndigits,
                    ptr->wide ? " (wide)" : "");
        return (FALSE); /* the digits cannot be read */
    }
    if (ptr->exp > 0) {
        if (verbose)
            fprintf(stderr, "bad exp ");
        wrong = TRUE;
    }
    if (ptr->sign && iszerotumbler(ptr)) {
        if (verbose)
            fprintf(stderr, " negative zero ");
        wrong = TRUE;
    }
    if (ptr->exp && iszerotumbler(ptr)) {
        if (verbose)
            fprintf(stderr, "zero with an exponent");
        wrong = TRUE;
    }
    if (!iszerotumbler(ptr) && dig(ptr, 0) == 0) {
        if (verbose)
            fprintf(stderr, "not normalized");
        wrong = TRUE;
    }
    for (i = 0; i < ptr->ndigits; ++i) {
        if ((INT)dig(ptr, i) < 0) {
            if (verbose)
                fprintf(stderr, "negative digit");
            wrong = TRUE;
        }
    }
    if (!rolewellformed(ptr->role)) {
        if (verbose)
            fprintf(stderr, "role %d", ptr->role);
        wrong = TRUE;
    }
    return (!wrong);
}

/* ------- Kind validators (docs/tumblers.md sections 2 and 7) ------- */

/*
 * zerodigits(t, adjacent) -- the number of zero digits among t's
 * significant digits (from the first to the last non-zero one; leading
 * zeros are the exponent and not counted), and whether two of them are
 * adjacent.  0 for zero.
 */
static INT zerodigits(tumbler *t, bool *adjacent) {
    INT i, n, zeros;

    *adjacent = FALSE;
    if (iszerotumbler(t))
        return (0);
    n = nstories(t);
    zeros = 0;
    for (i = 1; i < n; ++i) {
        if (dig(t, i) == 0) {
            ++zeros;
            if (dig(t, i - 1) == 0)
                *adjacent = TRUE;
        }
    }
    return (zeros);
}

/*
 * The kind validators: whether t is a well-formed tumbler of one kind.
 * Each accepts zero (the origin of a space and the null displacement) and
 * never aborts.  They check the shape only, not that an address exists or
 * fits a context; the request code uses them to refuse client arguments
 * (task.c) and CHECK_TUMBLER / CHECK_ENF assertions to check the engine's
 * own values (docs/tumblers.md section 7).
 *
 * isvalidiaddress(t) -- an I-address (IA): not negative, no leading zeros
 * (exp 0), at most three zero digits, never two adjacent (single zeros
 * separate the fields node.0.account.0.document.0.atomtype.position).
 */
bool isvalidiaddress(tumbler *t) {
    bool adjacent;

    if (!tumblerwellformed(t, FALSE))
        return (FALSE);
    if (iszerotumbler(t))
        return (TRUE);
    return (!t->sign && t->exp == 0 && zerodigits(t, &adjacent) <= 3 && !adjacent);
}

/*
 * isvalidvposition(t) -- a V-position (VP): not negative, no leading zeros,
 * no zero digits.  Any number of digits; the request code requires exactly
 * two (subspace.position) where a client names a position to insert at.
 */
bool isvalidvposition(tumbler *t) {
    bool adjacent;

    if (!tumblerwellformed(t, FALSE))
        return (FALSE);
    if (iszerotumbler(t))
        return (TRUE);
    return (!t->sign && t->exp == 0 && zerodigits(t, &adjacent) == 0);
}

/*
 * isvalidnode(t) -- a store's node address (store.node, the checkpoint
 * slot): one field of an I-address -- not negative, exp 0, no zero digit --
 * with 1 to NODEMAXDIGITS digits, each below 2^32 (narrow).  Unlike the other validators it refuses
 * zero: a store has a node.  The limit leaves 9 places under the node for
 * an atom of a version of a version of a document of its default account
 * (node.0.1.0.D.V.W.0.1.N, docs/tumblers.md section 2.1).
 */
bool isvalidnode(tumbler *t) {
    bool adjacent;

    if (!tumblerwellformed(t, FALSE) || iszerotumbler(t))
        return (FALSE);
    return (!t->sign && t->exp == 0 && zerodigits(t, &adjacent) == 0 &&
            nstories(t) <= NODEMAXDIGITS && isnarrow(t));
}

/*
 * isvalididisplacement(t) -- an I-displacement (ID): any sign (whether an
 * I-displacement can be negative is open, docs/tumblers.md section 8),
 * leading zeros are its level; after its first significant digit, digits
 * taken from an address: at most three zeros, never two adjacent.
 */
bool isvalididisplacement(tumbler *t) {
    bool adjacent;

    if (!tumblerwellformed(t, FALSE))
        return (FALSE);
    return (zerodigits(t, &adjacent) <= 3 && !adjacent);
}

/*
 * isvalidvdisplacement(t) -- a V-displacement (VD): any sign, leading zeros
 * are its level, no zero digit after the first significant one.
 */
bool isvalidvdisplacement(tumbler *t) {
    bool adjacent;

    if (!tumblerwellformed(t, FALSE))
        return (FALSE);
    return (zerodigits(t, &adjacent) == 0);
}

/*
 * isvalidspankey(t) -- a span key (SK, the spanfilade's ORGLRANGE points):
 * spantype.IA with the span type 1..4 (LINKFROMSPAN .. DOCISPAN) and the
 * I-address following without a separator; the span type alone is the
 * start of its range.
 */
/* Whether t has the shape of a span key: zero, or not negative, exp 0, a
   first digit from 1 (up to DOCISPAN if maxtype), then nothing or an
   I-address (no separator after the span type). */
static bool spankeyshape(tumbler *t, bool maxtype) {
    tumbler rest;

    if (!tumblerwellformed(t, FALSE))
        return (FALSE);
    if (iszerotumbler(t))
        return (TRUE);
    if (t->sign || t->exp != 0 || tumblerdigit(t, 0) < LINKFROMSPAN ||
        (maxtype && tumblerdigit(t, 0) > DOCISPAN))
        return (FALSE);
    if (nstories(t) == 1)
        return (TRUE);
    if (tumblerdigit(t, 1) == 0)
        return (FALSE); /* a separator after the span type */
    rest = *t;
    rest.role = ROLE_NONE; /* so that beheadtumbler() asserts no role */
    beheadtumbler(&rest, &rest);
    return (isvalidiaddress(&rest));
}

bool isvalidspankey(tumbler *t) {
    return (spankeyshape(t, TRUE));
}

/*
 * iaddressfields(t) -- the number of fields of an I-address: its zero
 * digits (separators) plus one, so 1 for a node (1.1), 2 for an account
 * (1.1.0.1), 3 for a document (1.1.0.1.0.1) and 4 for an atom; 0 for zero.
 * Kinds: IA -> count (meaningless for other kinds).
 */
INT iaddressfields(tumbler *t) {
    bool adjacent;

    if (iszerotumbler(t))
        return (0);
    return (zerodigits(t, &adjacent) + 1);
}

/*
 * tumbleraddfits(a, d) -- whether tumbleradd(a, d) has a result, i.e. does
 * not fail with XU_EOVERFLOW: d's digits fit after a's digits above d's
 * level (docs/tumblers.md section 4), the digit sum fits in a tdigit, and
 * an answer with a digit of 2^32 or more has at most NWIDEPLACES digits.
 * Kinds: P, D (or D, D), neither negative.  For checking client spans
 * before anything is computed with them (spanarg(), task.c).
 */
bool tumbleraddfits(tumbler *aptr, tumbler *dptr) {
    tdigit m[NPLACES];
    INT i, temp, n;
    tdigit x;
    bool wide;

    assert(!aptr->sign && !dptr->sign);
    if (iszerotumbler(aptr) || iszerotumbler(dptr) || aptr->exp < dptr->exp)
        return (TRUE);            /* the result is one of them */
    temp = aptr->exp - dptr->exp; /* d's first digit adds to a's digit temp */
    n = temp + dptr->ndigits;     /* the answer's digits */
    if (temp >= NPLACES || n > NPLACES)
        return (FALSE);
    x = tumblerdigit(aptr, temp);
    if (x > (tdigit)-1 - dig(dptr, 0))
        return (FALSE);
    for (i = 0; i < temp; ++i)
        m[i] = tumblerdigit(aptr, i);
    m[temp] = x + dig(dptr, 0);
    for (i = 1; i < dptr->ndigits; ++i)
        m[temp + i] = dig(dptr, i);
    return (digitsfit(m, n, &wide));
}

/*
 * tumblerassertfailed(what, t, file, line) -- an assertion about t failed
 * (asserttumbler(), headers/common.h): prints where, what was expected and
 * t, and aborts with gerror() -- an internal error, never bad input.
 */
_Noreturn void tumblerassertfailed(const char *what, tumbler *t, const char *file, int line) {
    fprintf(stderr, "%s:%d: tumbler assertion failed: %s: ", file, line, what);
    printtumbler(stderr, t);
    fprintf(stderr, "\n");
    gerror("tumbler assertion failed\n");
}

/* tumblercheckptr() without the abort (for printing; see put.c). */
/*
 * tumblerisvalid(t) -- tumblerwellformed() without messages or abort.
 */
bool tumblerisvalid(tumbler *ptr) {
    return (tumblerwellformed(ptr, FALSE));
}

/*
 * tumblercheckptr(t, crum) / tumblercheck(t) -- tumblerwellformed(), but an
 * invalid tumbler (and the crum, if given) is dumped and gerror() aborts.
 */
bool tumblercheckptr(tumbler *ptr, typecorecrum *crumptr) {
    (void)crumptr;
    if (!tumblerwellformed(ptr, TRUE)) {
#if DEBUG_TUMBLER
        dumptumbler(ptr);
        if (crumptr) {
            dump(crumptr);
        }
        fprintf(stderr, "\n\n invalid tumbler \n\n");
        if (crumptr) {
            dumpwholetree(crumptr);
        }
#endif
        gerror("  invalid tumbler\n");
        return (FALSE);
    }
    return (TRUE);
}

bool tumblercheck(tumbler *ptr) {
    return (tumblercheckptr(ptr, NULL));
}

/*
 * is1story(d) -- is d a single significant digit?
 * Kinds: D -> bool (TRUE for zero).  Used to check that a width is a count
 * at one level, whatever that level (exp is ignored).
 */
bool is1story(tumbler *tumblerptr) {
    return (tumblerptr->ndigits <= 1);
}

/*
 * nstories(t) -- number of significant digits (index of the last non-zero
 * digit + 1); 1 for zero.  Any kind.
 */
INT nstories(tumbler *tumblerptr) {
    return (tumblerptr->ndigits ? tumblerptr->ndigits : 1); /* the count, TODO 69 */
}

/*
 * tumblerlength(t) -- nstories(t) - exp: the number of digit positions
 * including leading zeros, i.e. the level of the last significant digit + 1.
 * Any kind; for an IA or VP the number of digits of the address.  Callers
 * use "tumblerlength(t) - 1" as "the last level of t".
 */
INT tumblerlength(tumbler *tumblerptr) {
    return (nstories(tumblerptr) - tumblerptr->exp);
}

/*
 * lastdigitintumbler(t) -- the last significant digit.  Any kind; for a
 * one-story D it is the count (widdiffs() checks the POOM invariant that a
 * bottom crum's I and V widths have the same count).
 */
INT lastdigitintumbler(tumbler *tumblerptr) {
    INT n, digit;

    n = nstories(tumblerptr);
    digit = (INT)tumblerdigit(tumblerptr, n - 1); /* at most XU_INT_MAX in a valid tumbler */
    return (digit);
}

/*
 * tumblerdigitroom(t) -- how much t's last digit can grow and t stay a
 * tumbler: up to XU_INT_MAX, or below 2^32 if t has more digits than a
 * wide tumbler holds (NWIDEPLACES; TODO 9).  Kinds: IA -> count (the room
 * for a document's text after its last atom, inserttextgr()).
 */
INT tumblerdigitroom(tumbler *t) {
    tdigit limit = (tdigit)XU_INT_MAX;

    if (t->ndigits > NWIDEPLACES && limit > (tdigit)UINT32_MAX)
        limit = (tdigit)UINT32_MAX;
    return ((INT)(limit - tumblerdigit(t, nstories(t) - 1))); /* the last digit is at most limit */
}

/*
 * tumblerplaces(t) -- how many digits a tumbler holds at t's width:
 * NPLACES, or NWIDEPLACES if one of t's digits is 2^32 or more (a wide
 * tumbler, docs/tumblers.md section 1).  Kinds: any -> count (a new
 * document's room for its content's addresses, createorglgr()).
 */
INT tumblerplaces(const tumbler *t) {
    return (isnarrow(t) ? NPLACES : NWIDEPLACES);
}

/* --------- Routines below set and change tumblers -------- */

/* t's exponent after shift leading zero digits move into it; an exponent
   the short cannot hold is xu_fail(XU_ELIMIT). */
static short justifiedexp(tumbler *t, INT shift) {
    if (t->exp - shift < SHRT_MIN)
        /* failure: any request */
        xu_fail(XU_ELIMIT, "limit exceeded: a tumbler exponent below %d", SHRT_MIN);
    return (short)(t->exp - shift);
}

/*
 * tumblerjustify(t) -- normalize in place: leading zero digits move into exp;
 * zero becomes the canonical zero (exp 0, sign 0).  Any kind.  Every
 * operation that can leave a first digit 0 must call it (those of this
 * file that build their answer with storedigits() are normalized already).
 */
void tumblerjustify(register tumbler *tumblerptr) {
    if (tumblerptr->ndigits > 0 && dig(tumblerptr, 0) != 0) {
        return;
    }
    partialtumblerjustify(tumblerptr);
}

/*
 * partialtumblerjustify(t) -- tumblerjustify() for a caller that has already
 * found the first digit 0.
 */
/* Fixed: exp is a short and nothing bounded it from below (found by
   -Wconversion): a client may send exponents down to -SHRT_MAX
   (gettumbler()), and justifying a result with leading zeros near there
   (@-32767:0.0.5) shifted exp below SHRT_MIN, where it wrapped to a large
   positive exponent (an invalid tumbler).  It is xu_fail(XU_ELIMIT)
   (storedigits()).  The same in prefixtumbler(). */
void partialtumblerjustify(register tumbler *tumblerptr) {
    tdigit m[NPLACES];

    loaddigits(tumblerptr, m);
    storedigits(tumblerptr, m, tumblerptr->ndigits, tumblerptr->exp, tumblerptr->sign);
}

/*
 * tumblercopy(from, to) -- *to = *from (same as movetumbler).  Any kind.
 */
void tumblercopy(tumbler *fromptr, tumbler *toptr) {
    movetumbler(fromptr, toptr);
}

/*
 * tumblermax(a, b, c) / tumblermin(a, b, c) -- c = the larger / smaller of
 * a and b (b if equal).  Kinds: X, X -> X, same kind; the answer is a
 * copy, with its role (tumblercmp()'s checks).  c may alias a or b;
 * c is written only if it does not already hold the answer (lockmax() and
 * lockmin() fold a son into a running max or min with c == a, wisp.c: a
 * copy of the whole tumbler for every son, TODO 69).
 */
void tumblermax(register tumbler *aptr, register tumbler *bptr, register tumbler *cptr) {
    tumbler *answer = tumblercmp(aptr, bptr) == GREATER ? aptr : bptr;

    if (answer != cptr)
        movetumbler(answer, cptr);
}

void tumblermin(register tumbler *aptr, register tumbler *bptr, register tumbler *cptr) {
    tumbler *answer = tumblercmp(aptr, bptr) == LESS ? aptr : bptr;

    if (answer != cptr)
        movetumbler(answer, cptr);
}

/*
 * functiontumbleradd(a, d, c), normally called as tumbleradd() --
 * c = a moved by displacement d (docs/tumblers.md section 4).
 * Kinds: P + D -> P, or D + D -> D, within one space.  With L the level of
 * d's first significant digit: a's digits above L are kept, d's first digit
 * is added at L, and the digits below L come from d (a's lower digits are
 * dropped).  Not commutative: 1.1 + 0.13 = 1.14, 1.5 + 1.1 = 2.1,
 * 1.5 + 1 = 2.  Zero is the identity on either side.  Signed: adding a
 * displacement of the other sign moves backwards -- a + -d is the shortest
 * x with x + d = a (weaksub(): 1.5 + -0.3 = 1.2, 0.2 + -0.13 = -0.11), and
 * if there is no such x (1.5 + -1.2, 1.2 + -0.5) it is
 * xu_fail(XU_EINPUT).  c may alias a or d.  Result normalized; a result
 * that does not fit is xu_fail(XU_EOVERFLOW).  Role: a's space (d's if
 * a's is unknown) and a's kind, a point if d is a point and a is zero or
 * of unknown kind (addrole()); CHECK_TUMBLER asserts that the operands
 * are of one space and d is no point unless a is zero or of unknown kind
 * (checkaddroles()), and that c is of its role.
 */
void functiontumbleradd(/* tumbler add is ~50% of cpu so has been */
                        /*tightened somewhat */
                        register tumbler *aptr, register tumbler *bptr, register tumbler *cptr) {
    char asign, bsign;
    unsigned role = addrole(aptr, bptr); /* before c, which may alias, is written */

#if XU_MEASURE
    measuretumblerop(1, aptr, bptr);
#endif
#if CHECK_TUMBLER
    assertdigitcount(aptr);
    assertdigitcount(bptr);
    checkaddroles(aptr, bptr);
#endif
    if (iszerotumbler(bptr)) {
        if (cptr != aptr)
            movetumbler(aptr, cptr);
        cptr->role = (unsigned char)role; /* a role: rolewellformed() */
        return;
    }
    else if (iszerotumbler(aptr)) {
        if (cptr != bptr)
            movetumbler(bptr, cptr);
        cptr->role = (unsigned char)role;
#if CHECK_TUMBLER
        assertrole(cptr);
#endif
        return;
    }
    /* Fixed: the result's sign was copied from aptr / bptr after
       absadd() / strongsub() / weaksub() had written cptr, so when cptr
       aliased that operand (an in-place add) the new sign was copied, not
       the original: -1.1 + -0.1 gave 1.2.  The signs are now read first. */
    asign = aptr->sign;
    bsign = bptr->sign;
    if (asign == bsign) {
        absadd(aptr, bptr, cptr);
        cptr->sign = asign;
        /*absadd returns justified result so no need to justify*/
        /* I'm not so sure of the subtracts, they aren't used much*/
    }
    /* Fixed (behaviour change): mixed signs used strongsub(), the
       difference, when a was the larger (1.5 + -0.3 = 1.5 - 0.3 = 1.5), and
       weaksub(), a move backwards, when it was the smaller; now both are a
       move backwards (docs/tumblers.md section 4). */
    else if (abscmp(aptr, bptr) == EQUAL) {
        tumblerclear(cptr); /* a + -a */
    }
    else if (abscmp(aptr, bptr) == GREATER) {
        weaksub(aptr, bptr, cptr); /* not zero: |a| > |d| */
        cptr->sign = asign;
    }
    else {
        weaksub(bptr, aptr, cptr); /* not zero: |d| > |a| */
        cptr->sign = bsign;
    }
    cptr->role = (unsigned char)role;
#if CHECK_TUMBLER
    assertrole(cptr);
#endif
/*  tumblercheck (cptr);*/
/*
 if (cptr->sign) {
 fprintf(stderr,"TUMBLERADD NEGATIVE OUTPUT\n");
 dumptumbler(cptr);
 fprintf(stderr,"\n");
 }
 */}

/*
 * tumblersub(a, b, c) -- c = the displacement with b + c == a.
 * Kinds: P - P -> D; P - D -> P; D - D -> D, within one space.
 * 1.14 - 1.1 = 0.13, 2.1 - 1.5 = 1.1, 1.5 - 0.3 = 1.5 (since 0.3 + 1.5 =
 * 1.5), 1.2 - 1.5 = -(1.5 - 1.2) = -0.3, 1.7 - 2.3 = -1.3.  For a and b
 * of the same sign and |a| >= |b|, tumbleradd(b, c) == a; for |a| < |b| it
 * holds when a has no digits below the first place where it differs from b
 * (docs/tumblers.md section 4; subinverts()), and CHECK_TUMBLER asserts it
 * wherever it holds.  c may alias a or b.  Result normalized.  Role: a's
 * space (b's if a's is unknown); a displacement if b is a point, a's kind
 * if b is a displacement, and if b's kind is unknown a displacement only
 * when a is one (subrole()); CHECK_TUMBLER asserts one space and no
 * D - P (checksubroles()), and that c is of its role.
 */
/* Fixed: this computed a + (-b), which went through weaksub() (then
   wrong) for |a| < |b|, so 1.2 - 1.5 gave 0; and with a + -d now a move
   backwards, a + (-b) is no longer the difference.  The difference is now
   computed directly: strongsub() for like signs, absadd() for unlike. */
/*
 * subinverts(a, b) -- whether tumbleradd(b, a - b) == a is guaranteed
 * (docs/tumblers.md section 4): a or b zero; same signs and |a| >= |b|; or
 * same signs, |a| < |b| at the same level, and a without digits below the
 * first place where it differs from b.  For tumblersub()'s CHECK_TUMBLER
 * assertion.
 */
bool subinverts(tumbler *aptr, tumbler *bptr) {
    INT i;

    if (iszerotumbler(aptr) || iszerotumbler(bptr))
        return (TRUE);
    if (aptr->sign != bptr->sign)
        return (FALSE);
    if (abscmp(aptr, bptr) != LESS)
        return (TRUE);
    if (aptr->exp != bptr->exp)
        return (FALSE);
    for (i = 0; i < NPLACES && tumblerdigit(aptr, i) == tumblerdigit(bptr, i); ++i)
        ;
    return (aptr->ndigits <= i + 1); /* no digit of a after the first that differs */
}

void tumblersub(register tumbler *aptr, register tumbler *bptr, register tumbler *cptr) {
    char asign = aptr->sign;
    unsigned role = subrole(aptr, bptr); /* before c, which may alias, is written */
#if CHECK_TUMBLER
    tumbler a = *aptr, b = *bptr, d, back; /* cptr may alias either */
#endif

#if XU_MEASURE
    measuretumblerop(2, aptr, bptr);
#endif
#if CHECK_TUMBLER
    assertdigitcount(aptr);
    assertdigitcount(bptr);
    checksubroles(aptr, bptr);
#endif

    if (iszerotumbler(bptr))
        movetumbler(aptr, cptr);
    else if (rawcmp(aptr, bptr) == EQUAL)
        tumblerclear(cptr);
    else if (iszerotumbler(aptr)) {
        movetumbler(bptr, cptr);
        cptr->sign = !cptr->sign;
    }
    else if (aptr->sign != bptr->sign) {
        absadd(aptr, bptr, cptr); /* a - -b = a + b; -a - b = -(a + b) */
        cptr->sign = asign;
    }
    else if (abscmp(aptr, bptr) == GREATER) {
        strongsub(aptr, bptr, cptr);
        cptr->sign = asign;
    }
    else {
        strongsub(bptr, aptr, cptr);
        cptr->sign = !asign;
    }
    tumblerjustify(cptr);
    cptr->role = (unsigned char)role; /* a role: rolewellformed() */
#if CHECK_TUMBLER
    assertrole(cptr);
    /* the round trip b + (a - b) == a, where it holds; on untagged
       copies, as P - D = P and then D + P has no role */
    if (subinverts(&a, &b)) {
        d = *cptr;
        a.role = b.role = d.role = ROLE_NONE;
        tumbleradd(&b, &d, &back);
        asserttumbler(tumblereq(&back, &a), cptr, "b + (a - b) == a");
    }
#endif
}

/* x + y for two digits; xu_fail(XU_EOVERFLOW) if the sum does not fit. */
static tdigit digitsum(tdigit x, tdigit y) {
    if (x > (tdigit)-1 - y)
        /* failure: any request */
        xu_fail(XU_EOVERFLOW, "tumbler overflow: a digit beyond its range");
    return (x + y);
}

/*
 * absadd(a, d, c) -- |a| moved by |d| (internal; the unsigned core of
 * tumbleradd).  Same digit rule as tumbleradd; result positive and
 * normalized, of no role (the callers give it).  A result that needs more than NPLACES digits, or a digit
 * that does not fit, is xu_fail(XU_EOVERFLOW).
 */
void absadd(tumbler *aptr, tumbler *bptr, tumbler *cptr) {
    INT temp, n, an, bn, i;

    /* Fixed: none of the branches bounded the exponent difference "temp" by
       NPLACES, so with |aptr->exp - bptr->exp| >= NPLACES (exp is a short and
       can be e.g. -rightshift from tumblerincrement) the copy loops indexed
       past mantissa[NPLACES-1] (out-of-bounds reads and a stack overflow of
       the answer).  Now: if b's first digit lies beyond the last place of a,
       it is an overflow, as are b's trailing digits that do not fit below;
       if b is at a higher level than a, the result is b. */
    /* Fixed: a result that needs more than NPLACES digits (b's first digit
       at or beyond a's last place, or b's lower digits running past it) was
       silently cut to NPLACES digits, so different results could compare
       equal, and a digit sum beyond the largest tdigit wrapped around.  Both
       are now xu_fail(XU_EOVERFLOW).  (This also covers prefixtumbler(),
       which is built on tumbleradd().) */
    /* The answer is written in place, and only the digits there are are
       moved (TODO 69): it was built in a local tumbler, all NPLACES digits,
       and then copied whole to c, a third of the time of absadd().  Every
       check is made before c is written, so a failure leaves it as it was;
       c may alias a or b.  The digits past the answer are not cleared
       (TODO 9: they are not part of the value). */
    if (aptr->exp < bptr->exp) {
        if (cptr != bptr)
            movetumbler(bptr, cptr);
        cptr->sign = 0;
        return;
    }
    temp = aptr->exp - bptr->exp; /* b's first digit adds to a's digit temp */
    bn = bptr->ndigits;           /* at least 1: b is not zero */
    if (temp >= NPLACES)
        /* failure: any request */
        xu_fail(XU_EOVERFLOW, "tumbler overflow: a displacement that starts beyond %d digits",
                NPLACES);
    if (temp + bn > NPLACES)
        /* failure: any request */
        xu_fail(XU_EOVERFLOW, "tumbler overflow: a sum of more than %d digits", NPLACES);
    an = aptr->ndigits;
    n = temp + bn; /* b's last digit is the answer's last (the sum is not 0) */
    if (isnarrow(aptr) && isnarrow(bptr)) { /* the common case (TODO 9) */
        uint64_t sum = (uint64_t)(temp < an ? aptr->d.n[temp] : 0) + bptr->d.n[0];

        if (sum <= UINT32_MAX) {
            /* a's digits above temp, the sum, b's digits after its first;
               b's are moved first, back to front, as they are under a's
               when c is b.  Loops, not memmove() and friends: a call costs
               more than the digit or two there usually are. */
            for (i = bn - 1; i >= 1; --i)
                cptr->d.n[temp + i] = bptr->d.n[i];
            cptr->d.n[temp] = (uint32_t)sum; /* checked above */
            i = temp < an ? temp : an;
            if (cptr != aptr) {
                INT k;

                for (k = 0; k < i; ++k)
                    cptr->d.n[k] = aptr->d.n[k];
            }
            for (; i < temp; ++i)
                cptr->d.n[i] = 0;             /* a ends above b's level */
            cptr->ndigits = (unsigned char)n; /* at most NPLACES: checked */
            cptr->exp = aptr->exp;
            cptr->sign = 0;
            cptr->role = 0;
            cptr->wide = 0;
            return;
        }
    }
    /* a wide operand or answer: through an array of digits */
    {
        tdigit m[NPLACES];

        for (i = 0; i < temp; ++i)
            m[i] = tumblerdigit(aptr, i);
        m[temp] = digitsum(tumblerdigit(aptr, temp), dig(bptr, 0));
        for (i = 1; i < bn; ++i)
            m[temp + i] = dig(bptr, i);
        storedigits(cptr, m, n, aptr->exp, 0);
    }
}

/*
 * strongsub(a, b, c) -- |a| - |b| for |a| >= |b|, the displacement d with
 * |b| + d = |a| (internal; used by tumblersub()).  If b is at a lower level than a's first
 * digit the result is a (b + a = a).  Otherwise the common leading digits
 * are skipped (each makes the result one level lower), the first differing
 * digit is subtracted, and a's remaining digits follow.  Result positive;
 * its role is tumblersub()'s to give.
 */
void strongsub(register tumbler *aptr, register tumbler *bptr, tumbler *cptr) {
    tdigit m[NPLACES];
    register INT i, j;
    INT an;

    if (rawcmp(aptr, bptr) == EQUAL) {
        tumblerclear(cptr);
        return;
    }
    if (bptr->exp < aptr->exp) {
        if (aptr != cptr)
            movetumbler(aptr, cptr);
        return;
    }
    /* Fixed: the bound test "i >= NPLACES" was inside the body, after
       mantissa[i] had already been read in the loop condition, so mantissas
       that match in all NPLACES digits (different sign, or bptr->exp >
       aptr->exp) read mantissa[NPLACES] out of bounds.  The digits are now
       compared only up to NPLACES; if all match the result is zero. */
    an = aptr->ndigits;
    for (i = 0; i < NPLACES && tumblerdigit(aptr, i) == tumblerdigit(bptr, i); ++i)
        ;
    if (i >= NPLACES) {
        tumblerclear(cptr);
        return;
    }
    /* |a| > |b|, so a's digit i is the larger, not 0, and a's digits i to
       its last are the answer's, one level lower for each common digit */
    m[0] = tumblerdigit(aptr, i) - tumblerdigit(bptr, i);
    for (j = 1; i + j < an; ++j)
        m[j] = dig(aptr, i + j);
    storedigits(cptr, m, j, aptr->exp - i, 0);
}

/*
 * weaksub(a, d, c) -- |a| moved back by |d|, for |a| > |d| (internal; used
 * by tumbleradd() for mixed signs): the shortest x with x + |d| = |a|.  With
 * L the level of d's first digit, a's digits above L are kept, d's first
 * digit is subtracted from a's digit at L, and a's digits below L -- which
 * x + d takes from d -- must equal d's and are dropped: 1.5 - 0.3 -> 1.2,
 * 2.1 - 1.1 -> 1, 0.13 - 0.2 -> 0.11.  If there is no such x (a's lower
 * digits differ from d's, or a's digit at L is smaller than d's) it is
 * xu_fail(XU_EINPUT).  Result positive and normalized; its role is
 * tumbleradd()'s to give.
 */
/* Fixed: weaksub() subtracted d's first digit and silently dropped a's and
   d's lower digits whatever they were, and a digit that went below zero
   wrapped around; it is now the exact inverse of addition or fails.  (It
   also cannot need more than NPLACES digits, the old truncation note.) */
void weaksub(register tumbler *aptr, register tumbler *bptr, tumbler *cptr) {
    tdigit m[NPLACES];
    register INT i;
    INT expdiff;

    if (rawcmp(aptr, bptr) == EQUAL) {
        tumblerclear(cptr);
        return;
    }
    expdiff = aptr->exp - bptr->exp; /* d's first digit is a's digit expdiff */
    if (expdiff < 0 || expdiff >= NPLACES || tumblerdigit(aptr, expdiff) < tumblerdigit(bptr, 0))
        /* failure: any request */
        xu_fail(XU_EINPUT, "bad argument: moving back by a displacement leaves no tumbler "
                           "(a digit would be negative)");
    for (i = 1; i < NPLACES; ++i) {
        if ((expdiff + i < NPLACES ? tumblerdigit(aptr, expdiff + i) : 0) != tumblerdigit(bptr, i))
            /* failure: any request */
            xu_fail(XU_EINPUT, "bad argument: moving back by a displacement leaves no tumbler "
                               "(lower digits differ)");
    }
    for (i = 0; i < expdiff; ++i)
        m[i] = tumblerdigit(aptr, i);
    m[expdiff] = tumblerdigit(aptr, expdiff) - tumblerdigit(bptr, 0);
    storedigits(cptr, m, expdiff + 1, aptr->exp, 0); /* the last digit can be 0 */
}

/*
 * tumblerintdiff(a, b) -- the count of units between a and b: the first
 * significant digit of a - b, its level ignored.
 * Kinds: P, P -> count (or D, D).  Meaningful only when a - b is one-story,
 * i.e. a and b differ at a single level (two positions in one text span,
 * or I-width minus zero); otherwise the lower digits would be lost, and
 * CHECK_TUMBLER asserts it (and the roles, as tumblersub()).
 */
INT tumblerintdiff(tumbler *aptr, tumbler *bptr) {
    tumbler c;

    tumblersub(aptr, bptr, &c);
#if CHECK_TUMBLER
    asserttumbler(is1story(&c), &c, "a one-story difference (tumblerintdiff)");
#endif
    return ((INT)tumblerdigit(&c, 0)); /* at most XU_INT_MAX in a valid tumbler */
}

/*
 * tumblerincrement(t, shift, n, c) -- c = t with count n added at level
 * lastlevel(t) + shift (lastlevel = tumblerlength(t) - 1).  If t is zero, c
 * is n at level shift (count -> one-story D; zero if n is 0).  n may be
 * negative, but a digit must not go below 0.  Distinct uses, by shift:
 *   0   advance a point by n at its last level (P -> P)
 *   1   first child in the same field: a version, a sub-node (IA -> IA);
 *       or the first position of a subspace, 1 -> 1.1 (VP -> VP)
 *   2   first child across a field boundary, leaving a separator (IA -> IA)
 *   -1  step the subspace digit of a V-position (VP -> VP, makegappm())
 *   k from zero: a one-story displacement at level k (insertpm(),
 *       tumbler2spanset())
 * The target level must be in 0..NPLACES-1 and the digit must stay within
 * 0 .. XU_INT_MAX; otherwise xu_fail(XU_EOVERFLOW).  The kinds are the callers' to check (the new
 * addresses in findisatoinsertgr(), makegappm()'s shift -1).  Role: t's
 * (a displacement made from zero takes zero's, usually none: the callers
 * tag it); CHECK_TUMBLER asserts that c is of it.
 */
void tumblerincrement(register tumbler *aptr, INT rightshift, INT bint, register tumbler *cptr) {
    tdigit m[NPLACES];
    register INT idx, i;
    unsigned char role = aptr->role;

    if (iszerotumbler(aptr)) {
        /* Fixed: neither check of the non-zero case below was made here
           (found by -Wsign-conversion): a negative n was stored as a
           wrapped digit (0 + -1 gave the digit 2^32 - 1, an invalid
           tumbler, where 1.1 + -2 is an overflow), and a negative shift
           gave a positive exponent (also invalid).  Both now fail as in
           the non-zero case, as does a level beyond the last place.  And a
           count of 0 with a shift left the zero not normalized (0 at level
           2 gave @-2:0); it gives the zero. */
        if (rightshift < 0 || rightshift >= NPLACES)
            /* failure: any request */
            xu_fail(XU_EOVERFLOW, "tumbler overflow: level %" XU_PRId " beyond %d digits",
                    rightshift, NPLACES);
        if (bint < 0)
            /* failure: any request */
            xu_fail(XU_EOVERFLOW, "tumbler overflow: a digit beyond its range");
        m[0] = (tdigit)bint;                     /* >= 0: checked */
        storedigits(cptr, m, 1, -rightshift, 0); /* zero if bint is 0 */
        cptr->role = role;
        return;
    }
    idx = aptr->ndigits - 1; /* the last digit (aptr is not zero) */
    /* Fixed: only the upper bound was checked, so a negative rightshift
       larger than idx made idx + rightshift negative and the += below wrote
       before the start of the digits.  A negative rightshift is legitimate
       (e.g. makegappm() steps 1.5 to 2.5 with -1) as long as the place it
       names exists; one that would go above the first place is an error, like
       one beyond the last. */
    /* Fixed: this was a gerror(), which aborted the whole process, and it
       was reachable from client requests: allocating an address deeper than
       NPLACES digits (e.g. a version of a version of a document, or a
       sub-account, under the default account) killed the multi-user daemon
       instead of failing the one request.  It is an xu_fail(), and every
       request that allocates addresses does so in its read phase
       (createorglgr(), inserttextgr(), doopen()), so it is a failure reply
       with code 2. */
    if (idx + rightshift >= NPLACES || idx + rightshift < 0) {
#if DEBUG_TUMBLER
        dumptumbler(aptr);
        fprintf(stderr, " idx = %" XU_PRId "  rightshift = %" XU_PRId "\n", idx, rightshift);
#endif
        /* failure: any request */
        xu_fail(XU_EOVERFLOW, "tumbler overflow: level %" XU_PRId " beyond %d digits",
                idx + rightshift, NPLACES);
    }
    /* Fixed: the digit could wrap around (n is signed). */
    /* Fixed: only a digit that wrapped around the tdigit was refused, not
       one above XU_INT_MAX, which no valid tumbler may have (the kind
       validators refuse it, and tumblerfixedtoptr() cannot store it): the
       address allocations that step a digit by one (the next document,
       link or text atom: N + 1) would have made an invalid address after
       XU_INT_MAX of them in one place, stored without complaint and, with
       32-bit digits, refused only when written, in a checkpoint: an abort.
       The digit must stay within 0 .. XU_INT_MAX (TODO 42). */
    loaddigits(aptr, m);
    for (i = aptr->ndigits; i <= idx + rightshift; ++i)
        m[i] = 0;
    if (bint >= 0 ? m[idx + rightshift] > (tdigit)XU_INT_MAX - (tdigit)bint
                  : m[idx + rightshift] < (tdigit)-bint)
        /* failure: any request */
        xu_fail(XU_EOVERFLOW, "tumbler overflow: a digit beyond its range");
    m[idx + rightshift] += (tdigit)bint; /* modulo: a negative bint subtracts */
    /* a digit added past the last, or the last now 0; normalized */
    storedigits(cptr, m, rightshift > 0 ? idx + rightshift + 1 : aptr->ndigits, aptr->exp,
                aptr->sign);
    cptr->role = role;
#if CHECK_TUMBLER
    assertrole(cptr);
#endif
}

/*
 * tumblertruncate(t, n, c) -- keep the first n digit positions of t
 * (counting leading zeros) and zero the rest; zero if n <= the number of
 * leading zeros.  Kinds: IA -> IA (address allocation cuts a found address
 * back to hint length + depth).  Role: t's.
 */
void tumblertruncate(tumbler *aptr, INT bint, tumbler *cptr) {
    tdigit m[NPLACES];
    INT keep; /* the digits kept: n positions less the leading zeros */

    unsigned char role = aptr->role;

    keep = bint + aptr->exp;
    if (keep > aptr->ndigits)
        keep = aptr->ndigits;
    if (keep <= 0) {
        tumblerclear(cptr);
    }
    else {
        loaddigits(aptr, m);
        storedigits(cptr, m, keep, aptr->exp, aptr->sign);
    }
    cptr->role = role;
}

/*
 * prefixtumbler(t, n, c) -- c = n.t (prepend digit n).
 * Kinds: IA -> SK with n = the span type (1..4: LINKFROMSPAN, LINKTOSPAN,
 * LINKTHREESPAN, DOCISPAN); D -> D with n = 0 (the displacement one level
 * deeper, for widths in the SK dimension).  Zero t gives n.  Built by
 * adding n to t shifted down a level: a construction, not arithmetic.
 * Role: with n > 0 a span key (SK) if t is a point, otherwise the
 * span-key space of unknown kind (S); with n = 0 the span-key space with
 * t's kind (an I-displacement gives SD), none if t has none.
 * CHECK_TUMBLER asserts that t is of the I-space or unknown, and no
 * displacement when n > 0.
 */
void prefixtumbler(tumbler *aptr, INT bint, tumbler *cptr) {
    tumbler temp1, temp2;
    unsigned role;

#if CHECK_TUMBLER
    if ((rolespace(aptr->role) != 0 && rolespace(aptr->role) != ROLE_I) ||
        (bint != 0 && rolekind(aptr->role) == ROLE_DISP))
        rolesfailed("a prefix of a tumbler not an I-address (or, with 0, an I-displacement)", aptr,
                    aptr);
#endif
    if (bint != 0)
        role = rolekind(aptr->role) == ROLE_POINT ? ROLE_SK : ROLE_S;
    else
        role = aptr->role ? ROLE_S | rolekind(aptr->role) : ROLE_NONE;

    /* Fixed: n.t needs one digit more than t, and when t already had
       NPLACES digits the addition below silently dropped t's last digit:
       links 1.1.0.1.0.1.1.1.0.2.5 and ...0.2.6 (in a version of a version)
       both got the span key 1.1.1.0.1.0.1.1.1.0.2, so the spanfilade
       confused their endsets.  tumbleradd() now fails with XU_EOVERFLOW. */
    tumblerclear(&temp1);
    if (!tumblersetdigit(&temp1, 0, (tdigit)bint)) /* >= 0 (see above); one digit fits */
        assert(FALSE);
    movetumbler(aptr, &temp2);
    temp2.role = ROLE_NONE;
    if (!iszerotumbler(&temp2)) /* yuckh! */
        temp2.exp = justifiedexp(&temp2, 1);
    tumbleradd(&temp1, &temp2, cptr);
    cptr->role = (unsigned char)role; /* a role */
#if CHECK_TUMBLER
    assertrole(cptr);
#endif
}

/*
 * tumblerappend(a, b, c) -- c = a.b: a's digits followed by b's, b's
 * leading zeros included (they are digits here, not a level), so
 * 1.1.0.1 . 0.2 = 1.1.0.1.0.2 and 1.1.0.1.0.1 . 1 = 1.1.0.1.0.1.1.
 * Kinds: IA (not zero, exp 0), the digits of a relative address -> IA; a
 * zero b gives a.  Used for relative addresses (the session's base address,
 * task.c).  A construction, not arithmetic.  Returns FALSE, leaving c
 * alone, when the result would need more than NPLACES digits.  Role: a's.
 */
bool tumblerappend(tumbler *aptr, tumbler *bptr, tumbler *cptr) {
    tdigit m[NPLACES];
    INT alen, blen, i;
    bool wide;

    assert(aptr->exp == 0 && !aptr->sign && !iszerotumbler(aptr) && !bptr->sign);
    alen = tumblerlength(aptr); /* its digits: exp 0 */
    if (iszerotumbler(bptr)) {
        movetumbler(aptr, cptr);
        return (TRUE);
    }
    blen = tumblerlength(bptr);
    if (alen + blen > NPLACES)
        return (FALSE);
    loaddigits(aptr, m);
    for (i = 0; i < -bptr->exp; ++i)
        m[alen + i] = 0; /* b's leading zeros */
    for (i = 0; i < bptr->ndigits; ++i)
        m[alen - bptr->exp + i] = dig(bptr, i);
    if (!digitsfit(m, alen + blen, &wide))
        return (FALSE);
    storedigits(cptr, m, alen + blen, 0, 0);
    cptr->role = aptr->role; /* cptr is not aptr: m holds a's digits */
    return (TRUE);
}

/*
 * beheadtumbler(t, c) -- drop the first digit (or, if t has leading zeros,
 * one leading zero).  Kinds: SK -> IA (removes the span type); VP -> count
 * at level 0 (makegappm(): 1.5 -> 5); D -> D one level higher.  Role: of
 * a span-key role the I-space's with its kind (SK -> IA, SD -> ID, S ->
 * I), otherwise none; CHECK_TUMBLER asserts that c is of it.
 */
void beheadtumbler(tumbler *aptr, tumbler *bptr) {
    tdigit m[NPLACES];
    unsigned role = rolespace(aptr->role) == ROLE_S ? ROLE_I | rolekind(aptr->role) : ROLE_NONE;

    loaddigits(aptr, m);
    if (aptr->exp == 0 && aptr->ndigits > 0)
        m[0] = 0;
    storedigits(bptr, m, aptr->ndigits, aptr->exp + 1, aptr->sign); /* normalized */
    bptr->role = (unsigned char)role;                               /* a role */
#if CHECK_TUMBLER
    assertrole(bptr);
#endif
}

/*
 * docidandvstream2tumbler(doc, vp, c) -- c = doc.0.vp.
 * Kinds: IA, VP -> DK (correspond.c).  xu_fail(XU_EOVERFLOW) if doc.0.vp
 * needs more than NPLACES digits.  Role: DK; CHECK_TUMBLER asserts that
 * doc is of the I-space and vp of the V-space (or unknown), no
 * displacements.
 */
void docidandvstream2tumbler(tumbler *docid, tumbler *vstream, tumbler *tumbleptr) {
    tdigit m[NPLACES];
    INT i, n;

#if CHECK_TUMBLER
    if (!samespace(docid->role, ROLE_I) || rolekind(docid->role) == ROLE_DISP ||
        !samespace(vstream->role, ROLE_V) || rolekind(vstream->role) == ROLE_DISP)
        rolesfailed("a doc-V key not of an I-address and a V-position", docid, vstream);
#endif
    /* Fixed: the test was "i < NPLACES" but the store used ++i, so it wrote
       mantissa[NPLACES], one past the end of the tumbler, for every non-zero
       docid shorter than NPLACES digits. */
    /* Fixed: vstream digits that did not fit after doc.0 were silently
       dropped, so different V positions could give the same key. */
    n = docid->ndigits > 0 ? docid->ndigits + 1 : 0; /* doc.0 (nothing for a zero doc) */
    if (n + nstories(vstream) > NPLACES)
        /* failure: any request */
        xu_fail(XU_EOVERFLOW, "tumbler overflow: document.0.V-position of more than %d digits",
                NPLACES);
    loaddigits(docid, m);
    if (n > 0)
        m[n - 1] = 0; /* the separator */
    for (i = 0; i < vstream->ndigits; ++i)
        m[n + i] = dig(vstream, i);
    storedigits(tumbleptr, m, n + vstream->ndigits, docid->exp, docid->sign);
    tumbleptr->role = ROLE_DK;
}
