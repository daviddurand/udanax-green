/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* tumble.d -  tumbler arithmetic routines */

#include "xanadu.h"
/* EXTERNAL VARIABLE BEWARE!!*/
tumbler ZEROTUMBLERvar;

static INT abscmp(tumbler *aptr, tumbler *bptr);

/* ---------------- Routines to test tumblers -------------- */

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

/* Whether *ptr is well formed; if verbose (and not DISTRIBUTION), say on
   stderr what is wrong.  Never aborts. */
static bool tumblerwellformed(tumbler *ptr, bool verbose) {
    bool wrong;
    INT i;
    wrong = FALSE;
#ifdef DISTRIBUTION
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
bool tumblerisvalid(tumbler *ptr) {
    return (tumblerwellformed(ptr, FALSE));
}

bool tumblercheckptr(tumbler *ptr, INT *crumptr) {
    if (!tumblerwellformed(ptr, TRUE)) {
#ifndef DISTRIBUTION
        dumptumbler(ptr);
        if (crumptr) {
            dump((typecorecrum *)crumptr);
        }
        fprintf(stderr, "\n\n invalid tumbler \n\n");
        if (crumptr) {
            dumpwholetree((typecorecrum *)crumptr);
        }
        gerror("  invalid tumbler\n");
#else
        gerror("");
#endif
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

INT nstories(tumbler *tumblerptr) {
    INT i;

    /*  if (!tumblercheck (tumblerptr))
     qerror ();
     */
    for (i = NPLACES; i > 0 && tumblerptr->mantissa[--i] == 0;)
        ;
    return (i + 1);
}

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

INT lastdigitintumbler(tumbler *tumblerptr) {
    INT n, digit;

    n = nstories(tumblerptr);
    digit = tumblerptr->mantissa[n - 1];
    return (digit);
}

/* --------- Routines below set and change tumblers -------- */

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

void tumblermax(register tumbler *aptr, register tumbler *bptr, register tumbler *cptr) {
    if (tumblercmp(aptr, bptr) == GREATER)
        movetumbler(aptr, cptr);
    else
        movetumbler(bptr, cptr);
}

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
    for (i = 0; i < expdiff && i < NPLACES; ++i)
        answer.mantissa[i] = aptr->mantissa[i];
    if (i >= NPLACES) {
        movetumbler(&answer, cptr);
        return;
    }
    answer.mantissa[i] = aptr->mantissa[i] - bptr->mantissa[0];
    movetumbler(&answer, cptr);
}

INT tumblerintdiff(tumbler *aptr, tumbler *bptr) {
    tumbler c;

    tumblersub(aptr, bptr, &c);
    return (c.mantissa[0]);
}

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
    if (idx + rightshift >= NPLACES || idx + rightshift < 0) {
#ifndef DISTRIBUTION
        dumptumbler(aptr);
        fprintf(stderr, " idx = %" XU_PRId "  rightshift = %" XU_PRId "\n", idx, rightshift);
        gerror("tumblerincrement overflow\n");
#else
        gerror("");
#endif
    }
    cptr->mantissa[idx + rightshift] += bint;
    tumblerjustify(cptr);
}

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

void prefixtumbler(tumbler *aptr, INT bint, tumbler *cptr) {
    tumbler temp1, temp2;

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

void beheadtumbler(tumbler *aptr, tumbler *bptr) {
    tumbler temp;

    movetumbler(aptr, &temp);
    ++temp.exp;
    if (aptr->exp == 0)
        temp.mantissa[0] = 0;
    tumblerjustify(&temp);
    movetumbler(&temp, bptr);
}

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
