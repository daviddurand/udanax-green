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
 * tumbler it takes and returns, in the terms of docs/TUMBLERS.md:
 *   IA  I-address (point; single zero digits separate fields)
 *   ID  I-displacement (width or offset in I-space)
 *   VP  V-position (point; subspace.position, no zeros)
 *   VD  V-displacement (width or offset in V-space; leading zeros only)
 *   SK  span key (spantype.IA), DK doc-V key (IA.0.VP)
 *   P / D  any point / any displacement; X  any kind
 *   count  a plain integer
 * "Same space" means both I or both V.  These are the expectations that
 * validators and debug assertions (docs/TUMBLERS.md section 7) would check.
 */

#include "xanadu.h"
/* EXTERNAL VARIABLE BEWARE!!*/
tumbler ZEROTUMBLERvar;

static INT abscmp(tumbler *aptr, tumbler *bptr);

/* ---------------- Routines to test tumblers -------------- */

/*
 * tumblereq(a, b) -- exact equality.
 * Kinds: X, X -> bool, both of the same kind.  Both must be normalized (see
 * tumblerjustify); sign counts.
 */
bool tumblereq(tumbler *a, tumbler *b) {
    register char *aptr = (char *)a; /*char * for cheating in compare loop*/
    register char *bptr = (char *)b;
    //  register INT i;
    return (tumblercmp((tumbler *)aptr, (tumbler *)bptr) == EQUAL); // old safe & slow// */
    /* could speed up by doing comparison directly or stealing from abscmp*/
    //  i = (int)aptr+sizeof(tumbler);
    //  for (;((int)aptr)<i;){
    //      if(*aptr++ != *bptr++)
    //          return(FALSE);
    //  }
    //  return (TRUE);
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
#ifndef ExPeriMental
/*
 * abscmp(a, b) -- compare magnitudes, ignoring sign (internal).
 */
static INT abscmp(tumbler *aptr, tumbler *bptr) {
    register INT *a, *b;
    register INT i, cmp;

    if (aptr->exp != bptr->exp) {
        if (aptr->exp < bptr->exp) {
            return (LESS);
        }
        else {
            return (GREATER);
        }
    }
    else {
        a = (INT *)aptr->mantissa;
        b = (INT *)bptr->mantissa;
        for (i = NPLACES; i--;) {
            /* REVIEW(c17): unsigned tdigits are compared by signed subtraction
               through INT*.  If the digits differ by more than INT_MAX (e.g. a
               digit >= 2^31 with 32-bit INT) the subtraction overflows (UB) and
               in practice yields the wrong sign, so the order comes out wrong.
               Compare with < / > instead of subtracting. */
            if (!(cmp = *a++ - *b++)) {
            }
            else if (cmp < 0) {
                return (LESS); /* a < b */
            }
            else { /* if (cmp > 0) */
                return (GREATER);
            }
        }
    }
    return (EQUAL);
}
#else
static INT abscmp(tumbler *aptr, tumbler *bptr) {
    register INT *a, *b;
    register INT i, cmp;

    if (aptr->exp != bptr->exp) {
        if (aptr->exp < bptr->exp) {
            return (LESS);
        }
        else {
            return (GREATER);
        }
    }
    else {
        a = (INT *)aptr->mantissa;
        b = (INT *)bptr->mantissa;
        for (i = NPLACES; i--;) {
            cmp = *a - *b;
            if (cmp == 0) { /* this is an efficiency hack */
                a++;
                b++;
                continue;
            }
            else if (cmp < 0) {
                return (LESS); /* a < b */
            }
            else { /* if (cmp > 0) */
                return (GREATER);
            }
        }
    }
    return (EQUAL);
}

#endif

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

/*  bool
 iszerotumbler(tumblerptr)
 tumbler *tumblerptr;
 {
 return(!(tumblerptr -> mantissa[0]));
 } */

/* Whether *ptr is well formed; if verbose (and DEBUG_TUMBLER), say on
   stderr what is wrong.  Never aborts. */
/*
 * tumblerwellformed(t, verbose) -- structural validity, any kind.
 * Normalized (mantissa[0] != 0 unless zero), exp <= 0, no negative zero, no
 * digit that is negative as an INT.  Says nothing about the kind; the kind
 * validators of docs/TUMBLERS.md section 7 would build on this.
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
    return (!wrong);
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
bool tumblercheckptr(tumbler *ptr, INT *crumptr) {
    if (!tumblerwellformed(ptr, TRUE)) {
#if DEBUG_TUMBLER
        dumptumbler(ptr);
        if (crumptr) {
            dump((typecorecrum *)crumptr);
        }
        fprintf(stderr, "\n\n invalid tumbler \n\n");
        if (crumptr) {
            dumpwholetree((typecorecrum *)crumptr);
        }
#endif
        gerror("  invalid tumbler\n");
        return (FALSE);
    }
    return (TRUE);
}

bool tumblercheck(tumbler *ptr) {
    return (tumblercheckptr(ptr, (INT *)NULL));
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
    INT i;

    /*  if (!tumblercheck (tumblerptr))
     qerror ();
     */
    for (i = 1; i < NPLACES; i++)
        if (tumblerptr->mantissa[i] != 0)
            return (FALSE);
    return (TRUE);
}

/*
 * nstories(t) -- number of significant digits (index of the last non-zero
 * digit + 1); 1 for zero.  Any kind.
 */
INT nstories(tumbler *tumblerptr) {
    INT i;

    /*  if (!tumblercheck (tumblerptr))
     qerror ();
     */
    for (i = NPLACES; i > 0 && tumblerptr->mantissa[--i] == 0;)
        ;
    return (i + 1);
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

/*  INT
 nzeroesintumbler (tumblerptr)
 tumbler *tumblerptr;
 {
 INT n, i, count;

 n = nstories (tumblerptr);
 for (count = i = 0; i < n; ++i)
 if (tumblerptr->mantissa[i] == 0)
 ++count;
 count -= tumblerptr->exp;
 return (count);
 }*/

/*
 * lastdigitintumbler(t) -- the last significant digit.  Any kind; for a
 * one-story D it is the count (widdiffs() checks the POOM invariant that a
 * bottom crum's I and V widths have the same count).
 */
INT lastdigitintumbler(tumbler *tumblerptr) {
    INT n, digit;

    n = nstories(tumblerptr);
    digit = tumblerptr->mantissa[n - 1];
    return (digit);
}

/* --------- Routines below set and change tumblers -------- */

/*
 * tumblerjustify(t) -- normalize in place: leading zero digits move into exp;
 * zero becomes the canonical zero (exp 0, sign 0).  Any kind.  Every
 * operation that can leave mantissa[0] == 0 must call it.
 */
void tumblerjustify(register tumbler *tumblerptr) {
    register INT i, j;
    INT shift;
    tdigit *mantissaptr;

    mantissaptr = tumblerptr->mantissa;
    if (mantissaptr[0] != 0) {
        return;
    }
    for (shift = 0; mantissaptr[shift] == 0; ++shift) {
        if (shift == NPLACES - 1) {
            tumblerptr->exp = 0;
            tumblerptr->sign = 0;
            return;
        }
    }
    for (i = 0, j = shift; j < NPLACES;)
        mantissaptr[i++] = mantissaptr[j++];
    while (i < NPLACES)
        mantissaptr[i++] = 0;
    tumblerptr->exp -= shift;
/*  if (!tumblercheck (tumblerptr))
     qerror ();
     */}

/*
 * partialtumblerjustify(t) -- tumblerjustify() for a caller that has already
 * found mantissa[0] == 0.
 */
void partialtumblerjustify(register tumbler *tumblerptr) {
    register INT i, j;
    INT shift;
    tdigit *mantissaptr;

    mantissaptr = tumblerptr->mantissa;
    /* test commented out because is done before this routine is called for efficiency */
    /*  if (mantissaptr[0] != 0) {
     return;
     }*/
    for (shift = 0; mantissaptr[shift] == 0; ++shift) {
        if (shift == NPLACES - 1) {
            tumblerptr->exp = 0;
            tumblerptr->sign = 0;
            return;
        }
    }
    for (i = 0, j = shift; j < NPLACES;)
        mantissaptr[i++] = mantissaptr[j++];
    while (i < NPLACES)
        mantissaptr[i++] = 0;
    tumblerptr->exp -= shift;
/*  if (!tumblercheck (tumblerptr))
     qerror ();
     */}

/*
 * tumblercopy(from, to) -- *to = *from (same as movetumbler).  Any kind.
 */
void tumblercopy(tumbler *fromptr, tumbler *toptr) {
    /*movmem (fromptr, toptr, sizeof(tumbler));  */
    movetumbler(fromptr, toptr);
}

/*tumblermin (aptr, bptr, cptr)
 register  tumbler *aptr, *bptr, *cptr;
 {
 if (tumblercmp (aptr, bptr) == LESS)
 movetumbler (aptr, cptr);
 else
 movetumbler (bptr, cptr);
 }*/

/*
 * tumblermax(a, b, c) -- c = the larger of a and b (b if equal).
 * Kinds: X, X -> X, same kind.  c may alias a or b.
 */
void tumblermax(register tumbler *aptr, register tumbler *bptr, register tumbler *cptr) {
    if (tumblercmp(aptr, bptr) == GREATER)
        movetumbler(aptr, cptr);
    else
        movetumbler(bptr, cptr);
}

/*
 * functiontumbleradd(a, d, c), normally called as tumbleradd() --
 * c = a moved by displacement d (docs/TUMBLERS.md section 4).
 * Kinds: P + D -> P, or D + D -> D, within one space.  With L the level of
 * d's first significant digit: a's digits above L are kept, d's first digit
 * is added at L, and the digits below L come from d (a's lower digits are
 * dropped).  Not commutative: 1.1 + 0.13 = 1.14, 1.5 + 1.1 = 2.1,
 * 1.5 + 1 = 2.  Zero is the identity on either side.  Signed: mixed signs go
 * to strongsub()/weaksub().  c may alias a or d (but see the REVIEW note on
 * aliasing below).  Result normalized; digits beyond NPLACES are dropped.
 */
void functiontumbleradd(/* tumbler add is ~50% of cpu so has been */
                        /*tightened somewhat */
                        register tumbler *aptr, register tumbler *bptr, register tumbler *cptr) {
    if (iszerotumbler(bptr)) {
        movetumbler(aptr, cptr);
        return;
    }
    else if (iszerotumbler(aptr)) {
        movetumbler(bptr, cptr);
        return;
    }
    else if (aptr->sign == bptr->sign) {
        /* REVIEW(c17): when cptr == aptr (an in-place add), absadd()/strongsub()
           have already overwritten *aptr, so the "cptr->sign = aptr->sign" that
           follows them copies the new sign, not the original: the sign of a
           negative first operand is lost (e.g. -1.1 + -0.1 gives 1.2).  Found by
           tests/unit (xfail NEW-tumble.c:functiontumbleradd-alias). */
        absadd(aptr, bptr, cptr);
        cptr->sign = aptr->sign;
        /*absadd returns justified result so no need to justify*/
        /* I'm not so sure of the subtracts, they aren't used much*/
        /*
     if(cptr->mantissa[0] == 0){
     partialtumblerjustify (cptr);
     }
     */
    }
    else if (abscmp(aptr, bptr) == GREATER) {
        strongsub(aptr, bptr, cptr);
        cptr->sign = aptr->sign;
        if (cptr->mantissa[0] == 0) {
            partialtumblerjustify(cptr);
        }
    }
    else {
        weaksub(bptr, aptr, cptr);
        cptr->sign = bptr->sign;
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
 * 1.5), 1.2 - 1.5 = -0.3.  Computed as a + (-b).  Invariant callers rely on:
 * tumbleradd(b, c) == a (currently broken by the weaksub() bug).  c may
 * alias a or b.  Result normalized.
 */
void tumblersub(register tumbler *aptr, register tumbler *bptr, register tumbler *cptr) {
    tumbler temp;
    /*
     if(aptr->sign || bptr->sign) {
     fprintf(stderr,"TUMBLERSUB NEG IN \n");
     dumptumbler(aptr);
     fprintf(stderr,"   ");
     dumptumbler(bptr);
     fprintf(stderr,"\n");
     }
     */
    if (iszerotumbler(bptr))
        movetumbler(aptr, cptr);
    else if (tumblereq(aptr, bptr))
        tumblerclear(cptr);
    else if (iszerotumbler(aptr)) {
        movetumbler(bptr, cptr);
        cptr->sign = !cptr->sign;
    }
    else {
        movetumbler(bptr, &temp);
        temp.sign = !temp.sign;
        tumbleradd(aptr, &temp, cptr);
    }
    tumblerjustify(cptr);
    /*  tumblercheck (cptr);*/
    /*
     if (cptr->sign) {
     fprintf(stderr,"TUMBLERSUB NEGATIVE OUTPUT\n");
     dumptumbler(cptr);
     fprintf(stderr,"\n");
     }
     */
}
#ifndef ExPeRiMENATL
#endif

/*
 * absadd(a, d, c) -- |a| moved by |d| (internal; the unsigned core of
 * tumbleradd).  Same digit rule as tumbleradd; result positive and
 * normalized; digits beyond NPLACES are dropped.
 */
void absadd(tumbler *aptr, tumbler *bptr, tumbler *cptr) {
    register INT i, j;
    INT place;
    INT temp;
    register tdigit *ansmant;
    register tdigit *bmant, *amant;
    tumbler answer;

    i = j = 0;
    amant = aptr->mantissa;
    bmant = bptr->mantissa;
    answer.xvartumbler = 0;
    answer.varandnotfixed = 0;
    answer.sign = 0;
    ansmant = answer.mantissa;
    /* Fixed: none of the branches bounded the exponent difference "temp" by
       NPLACES, so with |aptr->exp - bptr->exp| >= NPLACES (exp is a short and
       can be e.g. -rightshift from tumblerincrement) the copy loops indexed
       amant/bmant/ansmant past mantissa[NPLACES-1] (out-of-bounds reads and a
       stack overflow of "answer").  Now: if b's first digit lies beyond the
       last place of a, b is dropped (the result is a), just as b's trailing
       digits that do not fit are dropped below; if b is at a higher level
       than a, the result is b (the old loop copied b's digits 0..temp, then
       the rest of b). */
    if (aptr->exp == bptr->exp) {
        answer.exp = aptr->exp;
        ansmant[0] = amant[0] + bmant[0];
        i = j = 1;
    }
    else if (aptr->exp > bptr->exp) {
        answer.exp = aptr->exp;
        temp = aptr->exp - bptr->exp;
        /* REVIEW(c17): silent truncation.  A result that needs more than
           NPLACES digits (b's first digit at or beyond a's last place, or b's
           lower digits running past it below) is cut to NPLACES digits with no
           error, so two different results can compare equal.  Overflow should
           be detected and the operation fail (see docs/TUMBLERS.md and the
           xfail cases "NEW-tumble.c:overflow" in tests/unit/data/tumbler.txt).
           Same in weaksub(), prefixtumbler(), docidandvstream2tumbler() and
           tumblerptrtofixed(). */
        if (temp >= NPLACES) {
            for (j = 0; j < NPLACES; ++j)
                ansmant[j] = amant[j];
            movetumbler(&answer, cptr);
            return;
        }
        while (i < temp) {
            ansmant[j++] = amant[i++];
        }
        ansmant[j++] = amant[i++] + bmant[0];
        i = 1;
    }
    else {
        answer.exp = bptr->exp;
    }

    while (j <= NPLACES - 1) {
        ansmant[j++] = bmant[i++];
    }
    movetumbler(&answer, cptr);
    return;
}

#ifdef OlDVeRsIon
int absadd(tumbler *aptr, tumbler *bptr, tumbler *cptr) {
    register INT i, j;
    INT place;
    INT temp;
    register tdigit *ansmant;
    register tdigit *bmant, *amant;
    tumbler answer;

    i = j = 0;
    amant = aptr->mantissa;
    bmant = bptr->mantissa;
    tumblerclear(&answer);
    ansmant = answer.mantissa;
    if (aptr->exp == bptr->exp) {
        answer.exp = aptr->exp;
        ansmant[0] = amant[0] + bmant[0];
        i = j = 1;
    }
    else if (aptr->exp > bptr->exp) {
        answer.exp = aptr->exp;
        temp = aptr->exp - bptr->exp;
        while (i < temp) {
            ansmant[j++] = amant[i++];
        }
        ansmant[j++] = amant[i++] + bmant[0];
        i = 1;
    }
    else {
        answer.exp = bptr->exp;
        temp = bptr->exp - aptr->exp;
        while (i <= temp) {
            ansmant[j++] = bmant[i++];
        }
    }

    while (j <= NPLACES - 1) {
        ansmant[j++] = bmant[i++];
    }
    movetumbler(&answer, cptr);
    return;
}

#endif

/*
 * strongsub(a, b, c) -- |a| - |b| for |a| > |b| (internal; used by
 * tumbleradd for mixed signs).  If b is at a lower level than a's first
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
 * weaksub(x, y, c) -- |x| - |y| for |x| >= |y| (internal).  tumbleradd()
 * uses it for mixed signs when the first operand of the addition is the
 * smaller one (strongsub() when it is the larger).  It should give the same
 * digit rule as strongsub(); see the REVIEW note below for what it does.
 */
/* REVIEW(c17): weaksub() subtracts only b's first digit and drops the rest,
   so functiontumbleradd()'s |a| <= |b| mixed-sign case is wrong: 1.2 + -1.5
   gives 0 (while -1.5 + 1.2 correctly gives -0.3), and -1.2 - -1.5 gives 0
   instead of 0.3.  Found by tests/unit (xfail NEW-tumble.c:weaksub). */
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
    expdiff = aptr->exp - bptr->exp;
    /* Fixed: the "i >= NPLACES" check came after the write, so expdiff >=
       NPLACES wrote answer.mantissa[NPLACES] and beyond (stack overflow).
       If b's first digit lies beyond a's last place, it is dropped and the
       result is a (as absadd() does). */
    /* REVIEW(c17): silent truncation when the result needs more than NPLACES
       digits, as in absadd(). */
    for (i = 0; i < expdiff && i < NPLACES; ++i)
        answer.mantissa[i] = aptr->mantissa[i];
    if (i >= NPLACES) {
        movetumbler(&answer, cptr);
        return;
    }
    answer.mantissa[i] = aptr->mantissa[i] - bptr->mantissa[0];
    movetumbler(&answer, cptr);
}

/*
 * tumblerintdiff(a, b) -- the count of units between a and b: the first
 * significant digit of a - b, its level ignored.
 * Kinds: P, P -> count (or D, D).  Meaningful only when a - b is one-story,
 * i.e. a and b differ at a single level (two positions in one text span,
 * or I-width minus zero); otherwise the lower digits are silently lost.
 */
INT tumblerintdiff(tumbler *aptr, tumbler *bptr) {
    tumbler c;

    tumblersub(aptr, bptr, &c);
    return (c.mantissa[0]);
}

/*
 * tumblerincrement(t, shift, n, c) -- c = t with count n added at level
 * lastlevel(t) + shift (lastlevel = tumblerlength(t) - 1).  If t is zero, c
 * is n at level shift (count -> one-story D).  n may be negative.  Distinct
 * uses, by shift:
 *   0   advance a point by n at its last level (P -> P)
 *   1   first child in the same field: a version, a sub-node (IA -> IA)
 *   2   first child across a field boundary, leaving a separator (IA -> IA)
 *   -1  step the subspace digit of a V-position (VP -> VP, makegappm())
 *   k from zero: a one-story displacement at level k (insertpm(),
 *       tumbler2spanset())
 * The target level must be in 0..NPLACES-1; otherwise
 * xu_fail(XU_EOVERFLOW).
 */
void tumblerincrement(register tumbler *aptr, INT rightshift, INT bint, register tumbler *cptr) {
    register INT idx;

    if (iszerotumbler(aptr)) {
        tumblerclear(cptr);
        cptr->exp = -rightshift;
        cptr->mantissa[0] = bint;
        return;
    }
    if (aptr != cptr)
        movetumbler(aptr, cptr);
    for (idx = NPLACES; aptr->mantissa[--idx] == 0 && idx > 0;)
        ;
    /* Fixed: only the upper bound was checked, so a negative rightshift
       larger than idx made idx + rightshift negative and the += below wrote
       before the start of cptr->mantissa.  A negative rightshift is legitimate
       (e.g. makegappm() steps 1.5 to 2.5 with -1) as long as the place it
       names exists; one that would go above the first place is an error, like
       one beyond the last. */
    /* REVIEW(c17): this gerror() aborts the whole process, and it is reachable
       from client requests: allocating an address deeper than NPLACES digits
       (e.g. a version of a version of a document, or a sub-account, under the
       default account) kills the multi-user daemon instead of failing the one
       request.  It is now an xu_fail(), which reaches the dispatcher only if
       the request is in its read phase (headers/xuerror.h); the dispatcher
       still aborts for now. */
    if (idx + rightshift >= NPLACES || idx + rightshift < 0) {
#if DEBUG_TUMBLER
        dumptumbler(aptr);
        fprintf(stderr, " idx = %" XU_PRId "  rightshift = %" XU_PRId "\n", idx, rightshift);
#endif
        xu_fail(XU_EOVERFLOW, "tumblerincrement: level %" XU_PRId " beyond %d digits",
                idx + rightshift, NPLACES);
    }
    cptr->mantissa[idx + rightshift] += bint;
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

    /* REVIEW(c17): silent truncation.  n.t needs one digit more than t, and
       when t already has NPLACES digits the addition below drops t's last
       digit: links 1.1.0.1.0.1.1.1.0.2.5 and ...0.2.6 (in a version of a
       version) both get the span key 1.1.1.0.1.0.1.1.1.0.2, so the
       spanfilade confuses their endsets.  Should fail on overflow (xfail
       NEW-tumble.c:prefixtumbler-overflow in tests/unit/data/tumbler.txt). */
    tumblerclear(&temp1);
    temp1.mantissa[0] = bint;
    movetumbler(aptr, &temp2);
    if (!iszerotumbler(&temp2)) /* yuckh! */
        temp2.exp -= 1;
    tumbleradd(&temp1, &temp2, cptr);
}

/*
 beheadtumbler (aptr, bptr)
 tumbler *aptr, *bptr;
 {
 tumbler temp;
 INT i;

 movetumbler (aptr, &temp);
 if (temp.exp < 0)
 ++temp.exp;
 else {
 for (i = 0; i < NPLACES-1; ++i)
 temp.mantissa[i] = temp.mantissa[i+1];
 temp.mantissa[NPLACES-1] = 0;
 }
 tumblerjustify (&temp);
 movetumbler (&temp, bptr);
 }
 */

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
    tumblerjustify(&temp);
    movetumbler(&temp, bptr);
}

/*
 * docidandvstream2tumbler(doc, vp, c) -- c = doc.0.vp.
 * Kinds: IA, VP -> DK (correspond.c).  Digits of vp that do not fit in
 * NPLACES are dropped.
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
    /* REVIEW(c17): silent truncation: vstream digits that do not fit after
       doc.0 are dropped, so different V positions can give the same key
       (xfail NEW-tumble.c:overflow in tests/unit/data/tumbler.txt). */
    for (j = 0; i + 1 < NPLACES && j < NPLACES;) {
        tumbleptr->mantissa[++i] = vstream->mantissa[j++];
    }
}

/*
 tumblerclear(tumblerptr)
 tumbler *tumblerptr;
 {
 static tumbler tumblerzero = 0;
 *tumblerptr = tumblerzero;// uses struct assignment in some compilers//
 if (!iszerotumbler(tumblerptr))
 gerror("settumblertozero don't work\n");
 }
 */
/*
 tumblerclear (tumblerptr)
 tumbler *tumblerptr;
 {
 // setmem (tumblerptr, sizeof (tumbler), 0);//
 clear (tumblerptr, sizeof (tumbler));
 }
 */
