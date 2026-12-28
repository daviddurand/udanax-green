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
 * A humber encodes a count 0 <= n < 2^31: if n < 128 it is the single byte
 * n; otherwise its first byte is 128 + k, where k (2..5) is its total
 * length, followed by the k - 1 bytes of n, most significant first.  (129
 * is also TUMBLERMINUS, a sign marker, unused: negative tumblers are not
 * stored.)
 *
 * A vartumbler (a tumbler on disk) is a humber holding its total length
 * (counting that humber), a humber holding -exp, and one humber per
 * significant digit.  The format does not depend on XU_WORD_BITS; with
 * 64-bit INT, values >= 2^31 cannot be stored (see humberput).
 */
/* Various integers relating to humbers */
#define FIRSTCHAR 0x100
#define SECONDCHAR 0x10000
#define THIRDCHAR 0x1000000
#define FOURTHCHAR 0xffffffff

/* --------- Routines below set and change tumblers -------- */

#define mlengthoflength(x) (UINT)((*(x)) < 128 ? 1 : lengthoflength(x))
#define mexponentof(x) (humber)((x) + mlengthoflength(x))

/*
 * tumblerptrtofixed(p, t) -- decode the vartumbler at p into t; returns the
 * number of bytes it occupies.  Any kind (the kind follows from where the
 * tumbler was stored).
 */
/* REVIEW(c17): nothing read here is range-checked, and callers on the
   normal read path (hgetwiddsp(), hgetapex() in corediskin.c) do not check
   either: a corrupt length (below 1, above MAXPACKEDTUMBLER, or 2^31 or
   more, which is negative in temp with 32-bit INT) is returned and moves
   the caller's read pointer anywhere, even backwards; an exponent above
   32767 is truncated into the short exp; a digit of 2^31 or more, which
   humberput() never writes, is accepted, and only fails when the crum is
   next written (xu_fail(XU_ELIMIT) in humberput(), during a checkpoint, so
   an abort reported as a limit rather than as corruption). */
INT tumblerptrtofixed(humber p, tumbler *tptr) {
    INT i;
    INT temp;
    humber humberEnd;
    register humber mantissadigitptr;
    humber tempexp;
    tumblerclear(tptr);
    temp = lengthoftumbler(p);
    tempexp = mexponentof(p);
    if (*tempexp <= 127) {
        tptr->exp = -*tempexp;
    }
    else {
        /* Fixed: the exponent read from enf.enf was not range-checked before
           it was stored in a short (found by -Wconversion): a corrupt humber
           beyond SHRT_MAX was truncated into a different, possibly
           valid-looking, tumbler instead of being reported. */
        INT e = functionintof(mexponentof(p));

        if (e > SHRT_MAX)
            gerror("tumblerptrtofixed: an exponent of more than SHRT_MAX (corrupt enf.enf)\n");
        tptr->exp = (short)-e;
    }
    humberEnd = p + temp;
    p += mlengthoflength(p);
    if (*(p) < 128) { /* always the case */
        mantissadigitptr = p + 1;
    }
    else {
        mantissadigitptr = p + functionlengthof(p);
    }
    /* Fixed: a stored tumbler with more than NPLACES digits (written by a
       build with a larger NPLACES, or corrupt data) was silently read as its
       first NPLACES digits; it is now treated as corrupt (below). */
    for (i = 0; i < NPLACES && mantissadigitptr < humberEnd; i++) {
        if (mantissadigitptr[0] <= 127) { /* see intof*/
            tptr->mantissa[i] = mantissadigitptr[0];
            mantissadigitptr += 1;
        }
        else {
            tptr->mantissa[i] = (tdigit)functionintof(mantissadigitptr);
            mantissadigitptr += functionlengthof(mantissadigitptr);
        }
    }
    if (mantissadigitptr < humberEnd)
        gerror("tumblerptrtofixed: stored tumbler has more than NPLACES digits\n");
    return (temp);
}

/*
 * tumblerfixedtoptr(t, p) -- encode t as a vartumbler at p; returns its
 * length.  Any non-negative kind (a negative t is a gerror()).  Every digit
 * must be < 2^31 (see humberput).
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
    numberofsignificantdigits = (UINT)nstories(ptr); /* 0 .. NPLACES */
    for (i = 0; i < numberofsignificantdigits; i++) {
        humberput((INT)ptr->mantissa[i], p, &digitlength);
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
 * packedsonsize() in genf.c).  Any non-negative kind.  A digit of 2^31 or
 * more, which tumblerfixedtoptr() refuses, counts as the longest humber
 * (MAXPACKEDHUMBER bytes), so this never fails on a tumbler that packing
 * would refuse.
 */
UINT tumblerpackedsize(tumbler *ptr) {
    UINT body, i, n;

    body = intlengthoflength((UINT)-ptr->exp);
    n = (UINT)nstories(ptr); /* 0 .. NPLACES */
    for (i = 0; i < n; i++)
        body += ptr->mantissa[i] > INT32_MAX ? MAXPACKEDHUMBER
                                             : intlengthoflength((UINT)ptr->mantissa[i]);
    return (calculatetotallength(body));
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
    for (n = 1; n <= 5; ++n) {
        if (lengthofbody <= FOURTHCHAR - 1 - n && intlengthoflength(lengthofbody + n) == n)
            return (lengthofbody + n);
    }
    gerror("difficultly large length");
}
humber humberput(
    /*unsigned*/
    INT i, humber humberfoo, UINT *lengthofhumberptr) {
    /* Fixed: the checks cast i to int, which with XU_WORD_BITS=64 truncated
       it: values >= 2^32 could pass (2^32+5 was stored as 5).  Humbers hold
       0 .. 2^31-1 (README); a larger value -- e.g. a tumbler digit a client
       sent -- is refused instead of being stored wrongly. */
    if (i < 0) {
        fprintf(stderr, "humberput of %" XU_PRId "\n", i);
        gerror("humberput of negative number\n");
    }
    /* REVIEW(c17): with WORD_BITS=64 a client can make the backend store a
       digit of 2^31 or more -- FEBE numbers go up to 2^63 - 1, and the
       read-phase checks bound digits by XU_INT_MAX, not by what a humber
       holds: a COPY of an I-span 2^31 wide makes a POOM crum that wide --
       and this xu_fail() then aborts the backend in the checkpoint, after
       the request has changed state.  TODO 42 makes humbers 64-bit. */
    if (i > INT32_MAX)
        /* failure: any request */
        xu_fail(XU_ELIMIT, "limit exceeded: %" XU_PRId " does not fit in a humber", i);
    /* each (unsigned char) below takes one byte of i, 0 .. 2^31-1 */
    if (i < 128) {
        *lengthofhumberptr = 1;
        *humberfoo = (unsigned char)i;
    }
    else /*if(i<256*256*256*256) impossible for a 32 bit int */ {
        /* NOTE zzz check to see that compiler does the 256*256 at compile time */
        /*and fix these damn shifts sometime to be efficient*/
        if (i < FIRSTCHAR) {
            *lengthofhumberptr = 2;
            *(humberfoo) = 128 + 2;
            *(humberfoo + 1) = (unsigned char)i;
        }
        else if (i < SECONDCHAR) {
            *lengthofhumberptr = 3;
            *(humberfoo) = 128 + 3;
            *(humberfoo + 1) = (unsigned char)(i >> 8);
            *(humberfoo + 2) = (unsigned char)(i & 0xff);
        }
        else if (i < THIRDCHAR) {
            *lengthofhumberptr = 4;
            *(humberfoo) = 128 + 4;
            *(humberfoo + 1) = (unsigned char)(i >> 16);
            *(humberfoo + 2) = (unsigned char)(i >> 8 & 0xff);
            *(humberfoo + 3) = (unsigned char)(i & 0xff);
        }
        else {
            *lengthofhumberptr = 5;
            *(humberfoo) = 128 + 5;
            *(humberfoo + 1) = (unsigned char)(i >> 24);
            *(humberfoo + 2) = (unsigned char)(i >> 16 & 0xff);
            *(humberfoo + 3) = (unsigned char)(i >> 8 & 0xff);
            *(humberfoo + 4) = (unsigned char)(i & 0xff);
        }
    }
    /*fprintf(stderr,"humberput puts %d\n",i);*/
    return (humberfoo);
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
    if (i < SECONDCHAR) {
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
 * functionintof(h) -- decode the humber at h (the intof() macro inlines the
 * one-byte case): 0 .. 2^31-1, what humberput() writes, so it fits an INT
 * with either word size.
 */
INT functionintof(humber h) {
    INT k;
    INT i;
    if (((unsigned)h[0]) <= 127) {
        return (h[0]);
    }
    else {
        k = h[0] - 128;
        switch (k) {
            case 0: /* reserved for chge or wierd stuff */
                fprintf(stderr, "case %" XU_PRId " in intof first 6 bytes: ", k);
                for (i = 0; i < 6; i++)
                    fprintf(stderr, "%x ", h[i]);
                gerror("weird length 0 in intof \n");
                break;
            case 2:
                /*fprintf(stderr,"%x ",h[1]);*/
                return (h[1]);
            case 3:
                /*fprintf(stderr,"%x %x ",h[1],h[2]);*/
                return ((h[1] << 8) + h[2]);
            case 4:
                /*fprintf(stderr,"%x %x %x ",h[1],h[2],h[3]);*/
                return ((((h[1] << 8) + h[2]) << 8) + h[3]);
            case 5:
                /*fprintf(stderr,"%x %x %x %x ",h[1],h[2],h[3],h[4]);*/
                /* Fixed: h[] was promoted to (signed) int, so for h[1] >= 0x80
                   the last << 8 overflowed int (undefined behaviour).  Now
                   assembled in uint32_t; same result where it was defined. */
                {
                    uint32_t v = ((uint32_t)h[1] << 24) | ((uint32_t)h[2] << 16) |
                                 ((uint32_t)h[3] << 8) | (uint32_t)h[4];
                    /* Fixed: values up to 2^32-2 were returned (only 2^32-1
                       was refused), though humberput() never writes more
                       than 2^31-1; with 32-bit words a corrupt one became a
                       negative INT where the callers store it (a son count
                       that passed varunpackloaf()'s MAXSONSINLOAF check, so
                       the read ran far past the block). */
                    if (v > INT32_MAX) {
                        gerror("intof: a humber above 2^31-1 (corrupt enf.enf)\n");
                    }
                    return ((INT)v);
                }
            default:
                fprintf(stderr, "case %" XU_PRId " in intof close by bytes: ", k);
                for (i = -8; i < 0; i++)
                    fprintf(stderr, "%x ", h[i]);
                fprintf(stderr, ": ");
                for (i = 0; i < 6; i++)
                    fprintf(stderr, "%x ", h[i]);
                fprintf(stderr, "\n");
                for (i = -8; i < 0; i++)
                    fprintf(stderr, "%d ", h[i]);
                fprintf(stderr, ": ");
                for (i = 0; i < 6; i++)
                    fprintf(stderr, "%d ", h[i]);
                fprintf(stderr, "\n");
                gerror("\nin intof default case\n");
                return (33333);
        }
    }
    return 0; /* for lint */
}

/*
 * intlengthoflength(n) -- bytes humberput() would use for n.
 */
UINT intlengthoflength(UINT i) {
    if (i < 128) {
        return (1);
    }
    else if (i < FIRSTCHAR) {
        return (2);
    }
    else if (i < SECONDCHAR) {
        return (3);
    }
    else if (i < THIRDCHAR) {
        return (4);
    }
    else if (i < FOURTHCHAR) {
        return (5);
    }
    gerror("impossible  in intlengthof\n");
    return (0);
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
        case 130:
            return (2);
        case 131:
            return (3);
        case 132:
            return (4);
        case 133:
            return (5);
        default:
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
 * lengthofexp(t) -- bytes of the exponent humber of t's in-memory vartumbler
 * (t->xvartumbler).
 */
UINT lengthofexp(tumbler *ptr) {
    return (lengthof(mexponentof(ptr->xvartumbler))); /* ZZZ ECH 8-26-88 */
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

        case 133:
            return (5);
        case 132:
            return (4);
        case 131:
            return (3);
        case 130:
            return (2);

        default:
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
