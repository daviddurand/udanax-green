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
 * Every function here takes tumblers whose digit count (ndigits) is that
 * of their digits and returns them so (headers/common.h; docs/tumblers.md
 * section 1); code that writes digits itself calls tumblersetdigits().
 */

#include <assert.h>

#include "xanadu.h"
#include "stats.h"
/* EXTERNAL VARIABLE BEWARE!!*/
tumbler ZEROTUMBLERvar;

static INT abscmp(tumbler *aptr, tumbler *bptr);

/* ---------------- The digit count (TODO 69) -------------- */

/*
 * countdigits(t) -- the number of digits up to the last non-zero one,
 * found by looking at them (0 for zero): what t->ndigits must be.
 */
static unsigned char countdigits(const tumbler *t) {
    INT n;

    for (n = NPLACES; n > 0 && t->mantissa[n - 1] == 0; --n)
        ;
    return (unsigned char)n; /* at most NPLACES (<= 32, config.h) */
}

/*
 * tumblersetdigits(t) -- set t's digit count from its digits, after code
 * outside this file has written mantissa[] directly (a front end reading a
 * tumbler, a constant built in place).  Any kind, normalized or not.
 */
void tumblersetdigits(tumbler *t) {
    t->ndigits = countdigits(t);
}

/*
 * assertdigitcount(t) -- a CHECK_TUMBLER assertion: t's digit count is
 * that of its digits (an internal error if not: some code wrote digits
 * without tumblersetdigits()).
 */
void assertdigitcount(tumbler *t) {
    asserttumbler(t->ndigits == countdigits(t), t, "the digit count is that of the digits");
}

/* ---------------- Routines to test tumblers -------------- */

/*
 * tumblereq(a, b) -- exact equality.
 * Kinds: X, X -> bool, both of the same kind.  Both must be normalized (see
 * tumblerjustify); sign counts.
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
        if (aptr->mantissa[i] != bptr->mantissa[i]) {
            return (FALSE);
        }
        if (aptr->mantissa[i] == 0 && ++j == 2) {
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
 */
INT tumblercmp(register tumbler *aptr, register tumbler *bptr) {
#if XU_MEASURE
    measuretumblerop(0, aptr, bptr);
#endif
#if CHECK_TUMBLER
    assertdigitcount(aptr);
    assertdigitcount(bptr);
#endif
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
    for (i = 0; i < n; ++i) {
        if (aptr->mantissa[i] < bptr->mantissa[i]) {
            return (LESS);
        }
        if (aptr->mantissa[i] > bptr->mantissa[i]) {
            return (GREATER);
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

/* Whether *ptr is well formed; if verbose (and DEBUG_TUMBLER), say on
   stderr what is wrong.  Never aborts. */
/*
 * tumblerwellformed(t, verbose) -- structural validity, any kind.
 * Normalized (mantissa[0] != 0 unless zero), exp <= 0, no negative zero, no
 * digit that is negative as an INT, and the digit count that of the digits
 * (TODO 69).  Says nothing about the kind; the kind
 * validators (isvalidiaddress() and the others, below) build on this.
 */
static bool tumblerwellformed(tumbler *ptr, bool verbose) {
    bool wrong;
    INT i;
    wrong = FALSE;
#if !DEBUG_TUMBLER
    verbose = FALSE;
#endif
    if (ptr->exp > 0) {
        if (verbose)
            fprintf(stderr, "bad exp ");
        wrong = TRUE;
    }
    if (ptr->sign && ptr->mantissa[0] == 0) {
        if (verbose)
            fprintf(stderr, " negative zero ");
        wrong = TRUE;
    }
    if (ptr->exp && ptr->mantissa[0] == 0) {
        if (verbose)
            fprintf(stderr, "fucked up non-normalized");
        wrong = TRUE;
    }
    if (ptr->mantissa[0] == 0) {
        for (i = 1; i < NPLACES; ++i) {
            if (ptr->mantissa[i] != 0) {
                if (verbose)
                    fprintf(stderr, "nonzerozerotumbler");
                wrong = TRUE;
            }
        }
    }
    for (i = 0; i < NPLACES; ++i) {
        if ((INT)(ptr->mantissa[i]) < 0) {
            if (verbose)
                fprintf(stderr, "negative digit");
            wrong = TRUE;
        }
    }
    if (ptr->ndigits != countdigits(ptr)) {
        if (verbose)
            fprintf(stderr, "digit count %d, digits %d", ptr->ndigits, countdigits(ptr));
        wrong = TRUE;
    }
    return (!wrong);
}

/* ------- Kind validators (docs/tumblers.md sections 2 and 7) ------- */

/*
 * zerodigits(t, adjacent) -- the number of zero digits among t's
 * significant digits (from mantissa[0] to the last non-zero one; leading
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
        if (t->mantissa[i] == 0) {
            ++zeros;
            if (t->mantissa[i - 1] == 0)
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
 * with 1 to NODEMAXDIGITS digits.  Unlike the other validators it refuses
 * zero: a store has a node.  The limit leaves 9 places under the node for
 * an atom of a version of a version of a document of its default account
 * (node.0.1.0.D.V.W.0.1.N, docs/tumblers.md section 2.1).
 */
bool isvalidnode(tumbler *t) {
    bool adjacent;

    if (!tumblerwellformed(t, FALSE) || iszerotumbler(t))
        return (FALSE);
    return (!t->sign && t->exp == 0 && zerodigits(t, &adjacent) == 0 &&
            nstories(t) <= NODEMAXDIGITS);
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
bool isvalidspankey(tumbler *t) {
    tumbler rest;

    if (!tumblerwellformed(t, FALSE))
        return (FALSE);
    if (iszerotumbler(t))
        return (TRUE);
    if (t->sign || t->exp != 0 || t->mantissa[0] < LINKFROMSPAN || t->mantissa[0] > DOCISPAN)
        return (FALSE);
    if (nstories(t) == 1)
        return (TRUE);
    if (t->mantissa[1] == 0)
        return (FALSE); /* a separator after the span type */
    beheadtumbler(t, &rest);
    return (isvalidiaddress(&rest));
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
 * level (docs/tumblers.md section 4) and the digit sum fits in a tdigit.
 * Kinds: P, D (or D, D), neither negative.  For checking client spans
 * before anything is computed with them (spanarg(), task.c).
 */
bool tumbleraddfits(tumbler *aptr, tumbler *dptr) {
    INT i, temp;

    assert(!aptr->sign && !dptr->sign);
    if (iszerotumbler(aptr) || iszerotumbler(dptr) || aptr->exp < dptr->exp)
        return (TRUE);            /* the result is one of them */
    temp = aptr->exp - dptr->exp; /* d's first digit adds to a's digit temp */
    if (temp >= NPLACES)
        return (FALSE);
    for (i = NPLACES - temp; i < NPLACES; ++i) {
        if (dptr->mantissa[i] != 0)
            return (FALSE);
    }
    return (aptr->mantissa[temp] <= (tdigit)-1 - dptr->mantissa[0]);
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

/* says whether there is no more than a single non-zero
 **  digit in mantissa
 */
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
    digit = (INT)tumblerptr->mantissa[n - 1]; /* at most XU_INT_MAX in a valid tumbler */
    return (digit);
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
 * operation that can leave mantissa[0] == 0 must call it.  t's digit count
 * must be that of its digits (tumblersetdigits() after writing them).
 */
void tumblerjustify(register tumbler *tumblerptr) {
    if (tumblerptr->mantissa[0] != 0) {
        return;
    }
    partialtumblerjustify(tumblerptr);
}

/*
 * partialtumblerjustify(t) -- tumblerjustify() for a caller that has already
 * found mantissa[0] == 0.
 */
void partialtumblerjustify(register tumbler *tumblerptr) {
    INT i, shift, n;
    tdigit *mantissaptr;

    mantissaptr = tumblerptr->mantissa;
    n = tumblerptr->ndigits; /* the digits from n on are 0 already */
    for (shift = 0; shift < n && mantissaptr[shift] == 0; ++shift)
        ;
    if (shift >= n) {
        tumblerptr->exp = 0;
        tumblerptr->sign = 0;
        tumblerptr->ndigits = 0;
        return;
    }
    for (i = 0; i + shift < n; ++i)
        mantissaptr[i] = mantissaptr[i + shift];
    while (i < n)
        mantissaptr[i++] = 0;
    /* Fixed: exp is a short and nothing bounded it from below (found by
       -Wconversion): a client may send exponents down to -SHRT_MAX
       (gettumbler()), and justifying a result with leading zeros near
       there (@-32767:0.0.5) shifted exp below SHRT_MIN, where it wrapped
       to a large positive exponent (an invalid tumbler).  The same in
       prefixtumbler(). */
    tumblerptr->exp = justifiedexp(tumblerptr, shift);
    tumblerptr->ndigits = (unsigned char)(n - shift); /* less than before */
}

/*
 * tumblercopy(from, to) -- *to = *from (same as movetumbler).  Any kind.
 */
void tumblercopy(tumbler *fromptr, tumbler *toptr) {
    movetumbler(fromptr, toptr);
}

/*
 * tumblermax(a, b, c) / tumblermin(a, b, c) -- c = the larger / smaller of
 * a and b (b if equal).  Kinds: X, X -> X, same kind.  c may alias a or b;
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
 * that does not fit is xu_fail(XU_EOVERFLOW).
 */
void functiontumbleradd(/* tumbler add is ~50% of cpu so has been */
                        /*tightened somewhat */
                        register tumbler *aptr, register tumbler *bptr, register tumbler *cptr) {
    char asign, bsign;

#if XU_MEASURE
    measuretumblerop(1, aptr, bptr);
#endif
#if CHECK_TUMBLER
    assertdigitcount(aptr);
    assertdigitcount(bptr);
#endif
    if (iszerotumbler(bptr)) {
        movetumbler(aptr, cptr);
        return;
    }
    else if (iszerotumbler(aptr)) {
        movetumbler(bptr, cptr);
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
        weaksub(aptr, bptr, cptr);
        cptr->sign = asign;
        if (cptr->mantissa[0] == 0) {
            partialtumblerjustify(cptr);
        }
    }
    else {
        weaksub(bptr, aptr, cptr);
        cptr->sign = bsign;
        if (cptr->mantissa[0] == 0) {
            partialtumblerjustify(cptr);
        }
    }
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
 * wherever it holds.  c may alias a or b.  Result normalized.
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
    for (i = 0; i < NPLACES && aptr->mantissa[i] == bptr->mantissa[i]; ++i)
        ;
    for (++i; i < NPLACES; ++i) {
        if (aptr->mantissa[i] != 0)
            return (FALSE);
    }
    return (TRUE);
}

void tumblersub(register tumbler *aptr, register tumbler *bptr, register tumbler *cptr) {
    char asign = aptr->sign;
#if CHECK_TUMBLER
    tumbler a = *aptr, b = *bptr, back; /* cptr may alias either */
#endif

#if XU_MEASURE
    measuretumblerop(2, aptr, bptr);
#endif
#if CHECK_TUMBLER
    assertdigitcount(aptr);
    assertdigitcount(bptr);
#endif

    if (iszerotumbler(bptr))
        movetumbler(aptr, cptr);
    else if (tumblereq(aptr, bptr))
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
#if CHECK_TUMBLER
    /* the round trip b + (a - b) == a, where it holds */
    if (subinverts(&a, &b)) {
        tumbleradd(&b, cptr, &back);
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
 * normalized.  A result that needs more than NPLACES digits, or a digit
 * that does not fit, is xu_fail(XU_EOVERFLOW).
 */
void absadd(tumbler *aptr, tumbler *bptr, tumbler *cptr) {
    INT temp, n, oldn, bn, i;
    short exp;
    tdigit sum;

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
       c may alias a or b. */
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
    sum = digitsum(aptr->mantissa[temp], bptr->mantissa[0]);
    exp = aptr->exp;
    n = temp + bn; /* b's last digit is the answer's last (the sum is not 0) */
    oldn = cptr == aptr || cptr == bptr ? cptr->ndigits : NPLACES; /* c's digits to clear */
    /* a's digits above temp, the sum, b's digits after its first; b's are
       moved first, back to front, as they are under a's when c is b.  Loops,
       not memmove() and friends: a call costs more than the digit or two
       there usually are. */
    for (i = bn - 1; i >= 1; --i)
        cptr->mantissa[temp + i] = bptr->mantissa[i];
    cptr->mantissa[temp] = sum;
    if (cptr != aptr) {
        for (i = 0; i < temp; ++i)
            cptr->mantissa[i] = aptr->mantissa[i];
    }
    for (i = n; i < oldn; ++i)
        cptr->mantissa[i] = 0;
    cptr->ndigits = (unsigned char)n; /* at most NPLACES: checked */
    cptr->exp = exp;
    cptr->sign = 0;
}

/*
 * strongsub(a, b, c) -- |a| - |b| for |a| >= |b|, the displacement d with
 * |b| + d = |a| (internal; used by tumblersub()).  If b is at a lower level than a's first
 * digit the result is a (b + a = a).  Otherwise the common leading digits
 * are skipped (each makes the result one level lower), the first differing
 * digit is subtracted, and a's remaining digits follow.  Result positive.
 */
void strongsub(register tumbler *aptr, register tumbler *bptr, tumbler *cptr) {
    tumbler answer;
    register INT i, j;

    tumblerclear(&answer);
    if (tumblereq(aptr, bptr)) {
        movetumbler(&answer, cptr);
        return;
    }
    if (bptr->exp < aptr->exp) {
        movetumbler(aptr, cptr);
        return;
    }
    answer.exp = aptr->exp;
    /* Fixed: the bound test "i >= NPLACES" was inside the body, after
       mantissa[i] had already been read in the loop condition, so mantissas
       that match in all NPLACES digits (different sign, or bptr->exp >
       aptr->exp) read mantissa[NPLACES] out of bounds.  The digits are now
       compared only up to NPLACES; if all match the result is zero. */
    for (i = 0; i < NPLACES && aptr->mantissa[i] == bptr->mantissa[i]; ++i)
        --answer.exp;
    if (i >= NPLACES) {
        tumblerclear(cptr);
        return;
    }
    answer.mantissa[0] = aptr->mantissa[i] - bptr->mantissa[i];
    /* |a| > |b|, so a's digit i is the larger, not 0, and a's digits i to
       its last are the answer's */
    answer.ndigits = (unsigned char)(aptr->ndigits - i);
    if (++i >= NPLACES) {
        movetumbler(&answer, cptr);
        return;
    }
    for (j = 1; j < NPLACES && i < NPLACES;)
        answer.mantissa[j++] = aptr->mantissa[i++];
    movetumbler(&answer, cptr);
    return;
}

/*
 * weaksub(a, d, c) -- |a| moved back by |d|, for |a| > |d| (internal; used
 * by tumbleradd() for mixed signs): the shortest x with x + |d| = |a|.  With
 * L the level of d's first digit, a's digits above L are kept, d's first
 * digit is subtracted from a's digit at L, and a's digits below L -- which
 * x + d takes from d -- must equal d's and are dropped: 1.5 - 0.3 -> 1.2,
 * 2.1 - 1.1 -> 1, 0.13 - 0.2 -> 0.11.  If there is no such x (a's lower
 * digits differ from d's, or a's digit at L is smaller than d's) it is
 * xu_fail(XU_EINPUT).  Result positive, not justified.
 */
/* Fixed: weaksub() subtracted d's first digit and silently dropped a's and
   d's lower digits whatever they were, and a digit that went below zero
   wrapped around; it is now the exact inverse of addition or fails.  (It
   also cannot need more than NPLACES digits, the old truncation note.) */
void weaksub(register tumbler *aptr, register tumbler *bptr, tumbler *cptr) {
    tumbler answer;
    register INT i;
    INT expdiff;

    tumblerclear(&answer);
    if (tumblereq(aptr, bptr)) {
        movetumbler(&answer, cptr);
        return;
    }
    answer.exp = aptr->exp;
    expdiff = aptr->exp - bptr->exp; /* d's first digit is a's digit expdiff */
    if (expdiff < 0 || expdiff >= NPLACES || aptr->mantissa[expdiff] < bptr->mantissa[0])
        /* failure: any request */
        xu_fail(XU_EINPUT, "bad argument: moving back by a displacement leaves no tumbler "
                           "(a digit would be negative)");
    for (i = 1; i < NPLACES; ++i) {
        if ((expdiff + i < NPLACES ? aptr->mantissa[expdiff + i] : 0) != bptr->mantissa[i])
            /* failure: any request */
            xu_fail(XU_EINPUT, "bad argument: moving back by a displacement leaves no tumbler "
                               "(lower digits differ)");
    }
    for (i = 0; i < expdiff; ++i)
        answer.mantissa[i] = aptr->mantissa[i];
    answer.mantissa[expdiff] = aptr->mantissa[expdiff] - bptr->mantissa[0];
    tumblersetdigits(&answer); /* the last digit can be 0 (not justified) */
    movetumbler(&answer, cptr);
}

/*
 * tumblerintdiff(a, b) -- the count of units between a and b: the first
 * significant digit of a - b, its level ignored.
 * Kinds: P, P -> count (or D, D).  Meaningful only when a - b is one-story,
 * i.e. a and b differ at a single level (two positions in one text span,
 * or I-width minus zero); otherwise the lower digits would be lost, and
 * CHECK_TUMBLER asserts it.
 */
INT tumblerintdiff(tumbler *aptr, tumbler *bptr) {
    tumbler c;

    tumblersub(aptr, bptr, &c);
#if CHECK_TUMBLER
    asserttumbler(is1story(&c), &c, "a one-story difference (tumblerintdiff)");
#endif
    return ((INT)c.mantissa[0]); /* at most XU_INT_MAX in a valid tumbler */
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
 * addresses in findisatoinsertgr(), makegappm()'s shift -1).
 */
void tumblerincrement(register tumbler *aptr, INT rightshift, INT bint, register tumbler *cptr) {
    register INT idx;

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
        tumblerclear(cptr);
        if (bint == 0)
            return;
        cptr->exp = (short)-rightshift;
        cptr->mantissa[0] = (tdigit)bint;
        cptr->ndigits = 1;
        return;
    }
    if (aptr != cptr)
        movetumbler(aptr, cptr);
    idx = aptr->ndigits - 1; /* the last digit (aptr is not zero) */
    /* Fixed: only the upper bound was checked, so a negative rightshift
       larger than idx made idx + rightshift negative and the += below wrote
       before the start of cptr->mantissa.  A negative rightshift is legitimate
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
    if (bint >= 0 ? cptr->mantissa[idx + rightshift] > (tdigit)XU_INT_MAX - (tdigit)bint
                  : cptr->mantissa[idx + rightshift] < (tdigit)-bint)
        /* failure: any request */
        xu_fail(XU_EOVERFLOW, "tumbler overflow: a digit beyond its range");
    cptr->mantissa[idx + rightshift] += (tdigit)bint; /* modulo: a negative bint subtracts */
    tumblersetdigits(cptr); /* a digit added past the last, or the last now 0 */
    tumblerjustify(cptr);
}

/*
 * tumblertruncate(t, n, c) -- keep the first n digit positions of t
 * (counting leading zeros) and zero the rest; zero if n <= the number of
 * leading zeros.  Kinds: IA -> IA (address allocation cuts a found address
 * back to hint length + depth).
 */
void tumblertruncate(tumbler *aptr, INT bint, tumbler *cptr) {
    tumbler answer;
    INT i;

    movetumbler(aptr, &answer);
    for (i = answer.exp; i < 0 && bint > 0; ++i, --bint)
        ;
    if (bint <= 0)
        tumblerclear(&answer);
    else
        for (; bint < NPLACES; ++bint)
            answer.mantissa[bint] = 0;
    tumblersetdigits(&answer);
    tumblerjustify(&answer);
    movetumbler(&answer, cptr);
}

/*
 * prefixtumbler(t, n, c) -- c = n.t (prepend digit n).
 * Kinds: IA -> SK with n = the span type (1..4: LINKFROMSPAN, LINKTOSPAN,
 * LINKTHREESPAN, DOCISPAN); D -> D with n = 0 (the displacement one level
 * deeper, for widths in the SK dimension).  Zero t gives n.  Built by
 * adding n to t shifted down a level: a construction, not arithmetic.
 */
void prefixtumbler(tumbler *aptr, INT bint, tumbler *cptr) {
    tumbler temp1, temp2;

    /* Fixed: n.t needs one digit more than t, and when t already had
       NPLACES digits the addition below silently dropped t's last digit:
       links 1.1.0.1.0.1.1.1.0.2.5 and ...0.2.6 (in a version of a version)
       both got the span key 1.1.1.0.1.0.1.1.1.0.2, so the spanfilade
       confused their endsets.  tumbleradd() now fails with XU_EOVERFLOW. */
    tumblerclear(&temp1);
    temp1.mantissa[0] = (tdigit)bint; /* >= 0 (see above) */
    tumblersetdigits(&temp1);
    movetumbler(aptr, &temp2);
    if (!iszerotumbler(&temp2)) /* yuckh! */
        temp2.exp = justifiedexp(&temp2, 1);
    tumbleradd(&temp1, &temp2, cptr);
}

/*
 * tumblerappend(a, b, c) -- c = a.b: a's digits followed by b's, b's
 * leading zeros included (they are digits here, not a level), so
 * 1.1.0.1 . 0.2 = 1.1.0.1.0.2 and 1.1.0.1.0.1 . 1 = 1.1.0.1.0.1.1.
 * Kinds: IA (not zero, exp 0), the digits of a relative address -> IA; a
 * zero b gives a.  Used for relative addresses (the session's base address,
 * task.c).  A construction, not arithmetic.  Returns FALSE, leaving c
 * alone, when the result would need more than NPLACES digits.
 */
bool tumblerappend(tumbler *aptr, tumbler *bptr, tumbler *cptr) {
    tumbler answer;
    INT alen, blen, i;

    assert(aptr->exp == 0 && !aptr->sign && !iszerotumbler(aptr) && !bptr->sign);
    alen = tumblerlength(aptr);
    if (iszerotumbler(bptr)) {
        movetumbler(aptr, cptr);
        return (TRUE);
    }
    blen = tumblerlength(bptr);
    if (alen + blen > NPLACES)
        return (FALSE);
    movetumbler(aptr, &answer);
    /* b's -exp leading zeros are already 0 in answer */
    for (i = 0; i < blen + bptr->exp; ++i)
        answer.mantissa[alen - bptr->exp + i] = bptr->mantissa[i];
    tumblersetdigits(&answer);
    movetumbler(&answer, cptr);
    return (TRUE);
}

/*
 * beheadtumbler(t, c) -- drop the first digit (or, if t has leading zeros,
 * one leading zero).  Kinds: SK -> IA (removes the span type); VP -> count
 * at level 0 (makegappm(): 1.5 -> 5); D -> D one level higher.
 */
void beheadtumbler(tumbler *aptr, tumbler *bptr) {
    tumbler temp;

    movetumbler(aptr, &temp);
    ++temp.exp;
    if (aptr->exp == 0)
        temp.mantissa[0] = 0;
    tumblersetdigits(&temp);
    tumblerjustify(&temp);
    movetumbler(&temp, bptr);
}

/*
 * docidandvstream2tumbler(doc, vp, c) -- c = doc.0.vp.
 * Kinds: IA, VP -> DK (correspond.c).  xu_fail(XU_EOVERFLOW) if doc.0.vp
 * needs more than NPLACES digits.
 */
void docidandvstream2tumbler(tumbler *docid, tumbler *vstream, tumbler *tumbleptr) {
    INT i, j;

    movetumbler(docid, tumbleptr);
    for (i = NPLACES - 1; i >= 0; i--) {
        if (tumbleptr->mantissa[i]) {
            ++i;
            break;
        }
    }
    /* Fixed: the test was "i < NPLACES" but the store uses ++i, so it wrote
       mantissa[NPLACES], one past the end of the tumbler, for every non-zero
       docid shorter than NPLACES digits.  (mantissa[i] stays 0 as the
       separator between the docid and the vstream.) */
    /* Fixed: vstream digits that did not fit after doc.0 were silently
       dropped, so different V positions could give the same key. */
    if (i + 1 + nstories(vstream) > NPLACES)
        /* failure: any request */
        xu_fail(XU_EOVERFLOW, "tumbler overflow: document.0.V-position of more than %d digits",
                NPLACES);
    for (j = 0; i + 1 < NPLACES && j < NPLACES;) {
        tumbleptr->mantissa[++i] = vstream->mantissa[j++];
    }
    tumblersetdigits(tumbleptr);
}
