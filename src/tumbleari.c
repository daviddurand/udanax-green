/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
#include "xanadu.h"

/*
 * Disk encoding of integers and tumblers (docs/tumblers.md).
 *
 * A humber encodes a count 0 <= n < 2^64: if n < 128 it is the single byte
 * n; otherwise its first byte is 128 + k, where k (2..MAXPACKEDHUMBER, 9)
 * is its total length, followed by the k - 1 bytes of n, most significant
 * first, as few as hold n.  (129 is also TUMBLERMINUS, a sign marker,
 * unused: negative tumblers are not stored.)  humber64put() and
 * humber64get() take the whole range; the engine's values are INTs, 0 ..
 * XU_INT_MAX, and go through humberput() and functionintof() (intof()),
 * which refuse anything larger.  So a value has the same encoding in every
 * build, and a store written by the ordinary build (XU_INT_MAX 2^63 - 1)
 * can hold values that the small one (2^31 - 1) cannot read -- the digit
 * width is recorded in the checkpoint slot (docs/storage.md 2.3).
 *
 * A vartumbler (a tumbler on disk) is a humber holding its total length
 * (counting that humber), a humber holding -exp, and one humber per
 * significant digit.
 */

/* --------- Routines below set and change tumblers -------- */

#define mlengthoflength(x) (UINT)((*(x)) < 128 ? 1 : lengthoflength(x))
#define mexponentof(x) (humber)((x) + mlengthoflength(x))

/*
 * The readers of packed data from enf.enf (docs/storage.md 2.4): each reads
 * at r->p and steps past what it read, never at or past r->end (the end of
 * the node's block, of an inline node or of a checkpoint slot).  Data that
 * does not parse, runs past the end or is out of range is a corrupt
 * enf.enf: gerror(), naming what (e.g. "node (son count)").
 */
/* Fixed: nothing on the read path knew where a node ended, and nothing read
   here was range-checked: a corrupt length -- below 1, above
   MAXPACKEDTUMBLER, or 2^31 or more, which was negative with 32-bit INT --
   moved the caller's read pointer anywhere, even backwards; humbers and
   digits were read past the end of the block buffer; a digit's humber
   could run past its tumbler's length.  Only the CHECK_DISK sweep
   (disksweep.c) bounded its reads. */

/* corrupt enf.enf: what, why */
_Noreturn void packedcorrupt(const char *what, const char *why) {
    static char message[200];

    snprintf(message, sizeof(message), "enf.enf: a corrupt %s: %s\n", what, why);
    gerror(message);
}

/* The bytes of the humber at p, of which avail can be read; corrupt if it
   is not one humberput() writes or does not fit. */
static UINT humberbytes(const unsigned char *p, ptrdiff_t avail, const char *what) {
    UINT n;

    if (avail < 1)
        packedcorrupt(what, "past the end");
    if (*p < 128)
        n = 1;
    else if (*p >= 128 + 2 && *p <= 128 + MAXPACKEDHUMBER)
        n = (UINT)(*p - 128);
    else
        packedcorrupt(what, "not a humber");
    if ((ptrdiff_t)n > avail)
        packedcorrupt(what, "past the end");
    return n;
}

/*
 * packedhumber(r, what) -- the humber at r->p: 0 .. XU_INT_MAX (a larger one
 * is corrupt, functionintof()).
 */
INT packedhumber(typepackreader *r, const char *what) {
    UINT n = humberbytes((const unsigned char *)r->p, r->end - r->p, what);
    INT v = intof((humber)r->p);

    r->p += n;
    return v;
}

/*
 * packedhumber64(r, what) -- the humber at r->p as a stream address: 0 ..
 * INT64_MAX in every build (a larger one is corrupt).
 */
int64_t packedhumber64(typepackreader *r, const char *what) {
    UINT n = humberbytes((const unsigned char *)r->p, r->end - r->p, what);
    uint64_t v = humber64get((humber)r->p);

    if (v > (uint64_t)INT64_MAX)
        packedcorrupt(what, "out of range");
    r->p += n;
    return (int64_t)v; /* at most INT64_MAX: checked */
}

/*
 * packedtumbler(r, t, what) -- decode the vartumbler at r->p into t (NULL:
 * skip it).  Any kind (the kind follows from where the tumbler was stored).
 * Its length must cover its length humber and exponent and fit before
 * r->end, every digit must lie within it, there must be at most NPLACES
 * digits and the exponent must fit in a short.
 */
void packedtumbler(typepackreader *r, tumbler *t, const char *what) {
    tumbler scratch;
    typepackreader in;
    INT length, e, i;

    if (!t)
        t = &scratch;
    in.p = r->p;
    in.end = r->end;
    length = packedhumber(&in, what);
    if (length > MAXPACKEDTUMBLER || length > r->end - r->p)
        packedcorrupt(what,
                      length > MAXPACKEDTUMBLER ? "tumbler length out of range" : "past the end");
    in.end = r->p + length; /* the tumbler's own bytes */
    if (in.p >= in.end)
        packedcorrupt(what, "tumbler length out of range");
    tumblerclear(t);
    /* Fixed: the exponent read from enf.enf was not range-checked before
       it was stored in a short (found by -Wconversion): a corrupt humber
       beyond SHRT_MAX was truncated into a different, possibly
       valid-looking, tumbler instead of being reported. */
    if ((e = packedhumber(&in, what)) > SHRT_MAX)
        packedcorrupt(what, "exponent out of range");
    t->exp = (short)-e;
    /* Fixed: a stored tumbler with more than NPLACES digits (written by a
       build with a larger NPLACES, or corrupt data) was silently read as
       its first NPLACES digits. */
    for (i = 0; in.p < in.end; i++) {
        if (i >= NPLACES)
            packedcorrupt(what, "more than NPLACES digits");
        /* 0 .. XU_INT_MAX; zero is stored as the digit 0 (no digits) */
        if (!tumblersetdigit(t, i, (tdigit)packedhumber(&in, what)))
            packedcorrupt(what, "more than NWIDEPLACES digits with one of 2^32 or more");
    }
    r->p += length;
}

/*
 * tumblerfixedtoptr(t, p) -- encode t as a vartumbler at p; returns its
 * length.  Any non-negative kind (a negative t is a gerror()).  Every digit
 * must be at most XU_INT_MAX, as in every valid tumbler (a larger one is a
 * gerror()).
 */
INT tumblerfixedtoptr(tumbler *ptr, humber p) {
    UINT tumblerlength;
    UINT lengthofexponent;
    UINT i;
    UINT digitlength;
    UINT totallength;
    UINT lengthlength;
    UINT numberofsignificantdigits;
    humber op;
    if (ptr->sign)
        gerror("negative tumbler in tumblerfixedtoptr\n");
    op = p;
    /*dumptumbler(ptr);*/
    tumblerlength = 0;
    humberput(-ptr->exp, p, &lengthofexponent);
    p += lengthofexponent;
    tumblerlength += lengthofexponent;
    numberofsignificantdigits = (UINT)nstories(ptr); /* 1 .. NPLACES: zero has the digit 0 */
    for (i = 0; i < numberofsignificantdigits; i++) {
        tdigit d = tumblerdigit(ptr, (INT)i); /* i < NPLACES */

        if (d > (tdigit)XU_INT_MAX)
            gerror("tumblerfixedtoptr: a digit above XU_INT_MAX\n");
        humberput((INT)d, p, &digitlength); /* fits: checked above */
        p += digitlength;
        tumblerlength += digitlength;
    }
    totallength = calculatetotallength(tumblerlength);
    lengthlength = intlengthoflength(totallength);
    movmem(op, op + ptr->sign + lengthlength, tumblerlength);
    humberput((INT)totallength, op + ptr->sign, &lengthlength);
    return ((INT)totallength); /* a few bytes */
}

/*
 * tumblerpackedsize(t) -- the length tumblerfixedtoptr() would give t,
 * without encoding it: what t takes in a loaf (the fan-out by bytes,
 * packedsonsize() in genf.c).  Any non-negative kind.  A digit above
 * XU_INT_MAX, which tumblerfixedtoptr() refuses, counts as the humber it
 * would take, so this never fails on a tumbler that packing would refuse.
 */
UINT tumblerpackedsize(tumbler *ptr) {
    UINT body, i, n;

    body = intlengthoflength((UINT)-ptr->exp);
    n = ptr->ndigits;
    if (n == 0) {
        body += 1; /* zero is packed with the digit 0 */
    }
    else if (!ptr->wide) { /* the common case (TODO 9): 32-bit digits */
        for (i = 0; i < n; i++) {
            uint32_t d = ptr->d.n[i];

            body += d < 0x80 ? 1 : d < 0x100 ? 2 : d < 0x10000 ? 3 : d < 0x1000000 ? 4 : 5;
        }
    }
    else {
        for (i = 0; i < n; i++)
            body += intlengthoflength((UINT)tumblerdigit(ptr, (INT)i)); /* i < NPLACES */
    }
    /* calculatetotallength(): a body below 127 bytes takes a 1-byte length */
    return (body < 127 ? body + 1 : calculatetotallength(body));
}

/*
 * fooalloc(size) / foofree(p) -- allocate / free storage for humbers
 * (tagged HUMBERTAG).
 */
humber fooalloc(UINT size) {
    return ((humber)eallocwithtag((unsigned)size, HUMBERTAG));
}

void foofree(humber ptr) {
    efree((char *)ptr);
}

/*
 * calculatetotallength(body) -- length of a vartumbler whose body (exponent
 * and digits) is body bytes, including the humber that holds this total.
 */
/* Fixed: the length-of-length thresholds disagreed between the encoder and
   the decoders (humberput() uses 1 byte for values < 128, intlengthoflength()
   switched to 2 bytes at 127, this function used "< FIRSTCHAR - 1" etc., and
   lengthoflength() returned one too many for multi-byte fields), so a
   vartumbler whose body length was 126, 254, ... was encoded with a gap byte
   or misparsed.  All of them now follow humberput(). */
UINT calculatetotallength(/* of tumbler ie adds length of exponent in length of body*/
                          UINT lengthofbody) {
    UINT n;

    /* the smallest n such that the total, lengthofbody + n, fits in n bytes */
    for (n = 1; n <= MAXPACKEDHUMBER; ++n) {
        if (intlengthoflength(lengthofbody + n) == n)
            return (lengthofbody + n);
    }
    gerror("difficultly large length");
}
/*
 * humber64length(n) -- the bytes humber64put() takes for n: 1 to
 * MAXPACKEDHUMBER.
 */
UINT humber64length(uint64_t n) {
    UINT k;

    if (n < 128)
        return 1;
    for (k = 1; n; n >>= 8)
        ++k; /* the tag byte and one byte per significant byte of n */
    return k;
}

/*
 * humber64put(n, p, len) -- encode n (any 64-bit value) at p; *len gets its
 * length.  Returns p.
 */
humber humber64put(uint64_t n, humber humberfoo, UINT *lengthofhumberptr) {
    UINT k = humber64length(n), j;

    *lengthofhumberptr = k;
    if (k == 1) {
        *humberfoo = (unsigned char)n; /* n < 128 */
        return humberfoo;
    }
    humberfoo[0] = (unsigned char)(128 + k); /* k <= MAXPACKEDHUMBER */
    for (j = k - 1; j >= 1; --j, n >>= 8)
        humberfoo[j] = (unsigned char)(n & 0xff);
    return humberfoo;
}

/*
 * humberput(i, p, len) -- encode i, 0 .. XU_INT_MAX, at p (humber64put()).
 * A negative i is a gerror(): every caller passes a count, a length or a
 * digit, which the engine keeps within that range (the FEBE readers and the
 * read-phase checks bound what a client sends by XU_INT_MAX).
 */
/* Fixed: humbers held 0 .. 2^31 - 1 while the engine's values went up to
   XU_INT_MAX, 2^63 - 1 with 64-bit INT: a client could make the backend
   keep a larger digit (a COPY of an I-span 2^31 wide made a POOM crum that
   wide), and humberput() then refused it with xu_fail(XU_ELIMIT) in the
   checkpoint, after the request had changed state -- an abort.  Humbers
   hold 64 bits (TODO 42), so every INT the engine may keep can be
   written.  (Earlier still, the checks cast i to int, which truncated it:
   2^32 + 5 was stored as 5.) */
humber humberput(INT i, humber humberfoo, UINT *lengthofhumberptr) {
    if (i < 0) {
        fprintf(stderr, "humberput of %" XU_PRId "\n", i);
        gerror("humberput of negative number\n");
    }
    return humber64put((uint64_t)i, humberfoo, lengthofhumberptr);
}

/*
 * humber3put(n, p, len) -- encode n (< 65536) as a humber that always takes
 * 3 bytes, so a length written before the data it measures can be patched
 * in place (the size at the start of a packed loaf).
 */
humber humber3put(
    /*unsigned*/
    INT i, humber humberfoo, UINT *lengthofhumberptr) {
    if (i < 0) {
        fprintf(stderr, "humber3put of %" XU_PRId "\n", i);
        gerror("humber3put of negative number\n");
    }
    if (i < 0x10000) {
        *lengthofhumberptr = 3;
        *(humberfoo) = 128 + 3;
        *(humberfoo + 1) = (unsigned char)(i >> 8);
        *(humberfoo + 2) = (unsigned char)(i & 0xff);
    }
    else {
        fprintf(stderr, "in humber3put i = %" XU_PRId "\n", i);
        gerror("humber3put called with too larg a value\n");
    }
    /*fprintf(stderr,"humberput puts %d\n",i);*/
    return (humberfoo);
}

/*
 * humber64get(h) -- decode the humber at h: any 64-bit value.  A tag that
 * humber64put() never writes (128, 129, or a length above MAXPACKEDHUMBER)
 * is a gerror() -- the callers that read enf.enf check it first
 * (humberbytes()).  (A longer encoding than needed, e.g. 82 05 for 5, is
 * accepted.)
 */
uint64_t humber64get(humber h) {
    uint64_t v = 0;
    UINT k, j;

    if (h[0] <= 127)
        return h[0];
    k = (UINT)(h[0] - 128);
    if (k < 2 || k > MAXPACKEDHUMBER) {
        fprintf(stderr, "humber tag %u\n", (unsigned)h[0]);
        gerror("intof: not a humber\n");
    }
    for (j = 1; j < k; ++j)
        v = v << 8 | h[j];
    return v;
}

/*
 * functionintof(h) -- decode the humber at h (the intof() macro inlines the
 * one-byte case): 0 .. XU_INT_MAX, what humberput() writes; anything larger
 * is a gerror() (a corrupt enf.enf, or one written by the ordinary build
 * read by the small one, which the slot's digit width prevents).
 */
/* Fixed: values up to 2^32 - 2 were returned (only 2^32 - 1 was refused),
   though humberput() wrote at most 2^31 - 1; with 32-bit words a corrupt
   one became a negative INT where the callers store it (a son count that
   passed varunpackloaf()'s MAXSONSINLOAF check, so the read ran far past
   the block).  And the five-byte case assembled the value in (signed) int,
   which overflowed for a first byte of 0x80 or more. */
INT functionintof(humber h) {
    uint64_t v = humber64get(h);

    if (v > (uint64_t)XU_INT_MAX)
        gerror("intof: a humber above XU_INT_MAX (corrupt enf.enf)\n");
    return (INT)v; /* at most XU_INT_MAX */
}

/*
 * intlengthoflength(n) -- bytes humberput() would use for n (any UINT).
 */
UINT intlengthoflength(UINT i) {
    return humber64length((uint64_t)i);
}

/*
 * lengthoflength(h) -- bytes of the length humber at the start of the
 * vartumbler at h.
 */
UINT lengthoflength(humber ptr) { /* YUCK */
    int i;
    if (*ptr < 128)
        return 1;
    switch (*ptr) {
        case 128: /* break to ultraINT and specialcases*/
            gerror("ultraINTs not defined yet");
            return (12134);
        case 129:
            return (1 + lengthoflength(ptr + 1));
        default:
            if (*ptr >= 128 + 2 && *ptr <= 128 + MAXPACKEDHUMBER)
                return (UINT)(*ptr - 128);
            fprintf(stderr, "case %d in lengthoflength close by bytes:\n\t", ptr[-1]);
            for (i = -6; i < 0; i++)
                fprintf(stderr, "%x ", ptr[i - 1]);
            fprintf(stderr, ": ");
            for (i = 0; i < 6; i++)
                fprintf(stderr, "%x ", ptr[i - 1]);
            fprintf(stderr, "\n");
            gerror("Bad lengthoflength\n");
            return (1);
    }
}

/*
 * exponentof(h) -- pointer to the exponent humber of the vartumbler at h.
 */
humber exponentof(humber ptr) {
    return (ptr + mlengthoflength(ptr));
}

/*
 * functionlengthof(h) -- total bytes of the humber or vartumbler at h (the
 * lengthof() macro inlines the one-byte case).
 */
UINT functionlengthof(/* length of humber or vartumbler */
                      humber ptr) {
    int i;
    if (*ptr < 128)
        return 1;
    switch (*ptr++) {
        case 128: /* break to ultralong and specialcases*/
            gerror("ultralongs not defined yet");
            return (12134);

        case 129:                           /* negative */
            return (1 + lengthof(ptr + 1)); /* is this right if we use 1 in the length of length*/

        default:
            if (ptr[-1] >= 128 + 2 && ptr[-1] <= 128 + MAXPACKEDHUMBER)
                return (UINT)(ptr[-1] - 128);
            fprintf(stderr, "case %d in lengthof close by bytes:\n\t", ptr[-1]);
            for (i = -6; i < 0; i++)
                fprintf(stderr, "%x ", ptr[i - 1]);
            fprintf(stderr, ": ");
            for (i = 0; i < 6; i++)
                fprintf(stderr, "%x ", ptr[i - 1]);
            fprintf(stderr, "\n");
            gerror("Bad length in functionlengthof\n");
            return (1);
    }
}
humber
mantissaof(/* returns a ptr to the first humber in the mantissa of the vartumbler of the tumbler*/
           humber ptr) {
    humber temp;
    /* this is correct but expensive
        temp =ptr+lengthoflength(ptr)+lengthofexp(ptr);
*/
    ptr = ptr + mlengthoflength(ptr); /*thus ptr points at expenent*/
    if (*ptr < 128) {
        temp = ptr + 1;
    }
    else {
        temp = ptr + lengthof(ptr); /* and add the length of the exponent */
    }
    return (temp);
}
