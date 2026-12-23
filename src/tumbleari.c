/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
#include "xanadu.h"

/*
 * Disk encoding of integers and tumblers (docs/TUMBLERS.md).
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
INT tumblerptrtofixed(humber p, tumbler *tptr) {
    INT i;
    INT temp, temp2;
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
        tptr->exp = -functionintof(mexponentof(p));
    }
    humberEnd = p + temp;
    p += mlengthoflength(p);
    if (*(p) < 128) { /* always the case */
        mantissadigitptr = p + 1;
    }
    else {
        mantissadigitptr = p + functionlengthof(p);
    }
    /* REVIEW(c17): silent truncation: a stored tumbler with more than NPLACES
       digits (written by a build with a larger NPLACES, or corrupt data) is
       read as its first NPLACES digits, with no error. */
    for (i = 0; i < NPLACES && mantissadigitptr < humberEnd; i++) {
        if (mantissadigitptr[0] <= 127) { /* see intof*/
            tptr->mantissa[i] = mantissadigitptr[0];
            mantissadigitptr += 1;
        }
        else {
            tptr->mantissa[i] = functionintof(mantissadigitptr);
            mantissadigitptr += functionlengthof(mantissadigitptr);
        }
    }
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
    numberofsignificantdigits = nstories(ptr);
    for (i = 0; i < numberofsignificantdigits; i++) {
        humberput((INT)ptr->mantissa[i], p, &digitlength);
        p += digitlength;
        tumblerlength += digitlength;
    }
    totallength = calculatetotallength(tumblerlength);
    lengthlength = intlengthoflength(totallength);
    movmem(op, op + ptr->sign + lengthlength, tumblerlength);
    humberput((INT)totallength, op + ptr->sign, &lengthlength);
    return (totallength);
}

/*
humberfree(ptr)
  humber ptr;
{
        foofree(ptr);
}
*/
/*  humber
vartumbleralloc(size)
 UINT size;
{
        return(fooalloc(size));
}
*/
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
/* REVIEW(c17): the length-of-length thresholds disagree between the encoder
   and decoders: humberput() uses 1 byte for values < 128, intlengthoflength()
   switches to 2 bytes at 127, calculatetotallength() uses "< FIRSTCHAR - 1"
   while intlengthoflength() uses "< FIRSTCHAR", and lengthoflength() returns
   3 for a 130 prefix though humberput() writes a 2-byte value.  A vartumbler
   whose body length is 126 (or 254, or >= 128 when read back) is encoded with
   a gap byte or misparsed.  Latent today because a tumbler body is < ~60
   bytes, but any longer humber would be corrupted. */
UINT calculatetotallength(/* of tumbler ie adds length of exponent in length of body*/
                          UINT lengthofbody) {
    if (lengthofbody < 127) {
        return (lengthofbody + 1);
    }
    else if (lengthofbody < FIRSTCHAR - 1) {
        return (lengthofbody + 2);
    }
    else if (lengthofbody < SECONDCHAR - 1 /*?*/) {
        return (lengthofbody + 3);
    }
    else if (lengthofbody < THIRDCHAR - 1) {
        return (lengthofbody + 4);
    }
    else if (lengthofbody < FOURTHCHAR /* - 1*/) {
        return (lengthofbody + 5);
    }
    else
        gerror("difficultly large length");
    return (333333);
}
/*
 * humberput(n, p, len) -- encode count n (>= 0, < 2^31) as a humber at p;
 * *len = bytes used (1 to 5); returns p.
 */
humber humberput(
    /*unsigned*/
    INT i, humber humberfoo, UINT *lengthofhumberptr) {
    /* REVIEW(c17): with XU_WORD_BITS=64 these (int) casts truncate i, so
       values >= 2^31 can be rejected as negative and values >= 2^32 can pass
       (e.g. 2^32+5 -> 5); the 5-byte encoding below then silently stores only
       the low 32 bits.  Large INTs (disk block numbers, tumbler digits) are
       corrupted on disk without any error. */
    if ((int)i == -1) {
        gerror("humberput of -1\n");
    }
    if ((int)i < 0) {
        fprintf(stderr, "humberput of %d\n", (int)i);
        gerror("humberput of negative number\n");
    }
    if (i < 128) {
        *lengthofhumberptr = 1;
        *humberfoo = i;
    }
    else /*if(i<256*256*256*256) impossible for a 32 bit int */ {
        /* NOTE zzz check to see that compiler does the 256*256 at compile time */
        /*and fix these damn shifts sometime to be efficient*/
        if (i < FIRSTCHAR) {
            *lengthofhumberptr = 2;
            *(humberfoo) = 128 + 2;
            *(humberfoo + 1) = i;
        }
        else if (i < SECONDCHAR) {
            *lengthofhumberptr = 3;
            *(humberfoo) = 128 + 3;
            *(humberfoo + 1) = i >> 8;
            *(humberfoo + 2) = i & 0xff;
        }
        else if (i < THIRDCHAR) {
            *lengthofhumberptr = 4;
            *(humberfoo) = 128 + 4;
            *(humberfoo + 1) = i >> 16;
            *(humberfoo + 2) = i >> 8 & 0xff;
            *(humberfoo + 3) = i & 0xff;
        }
        else {
            *lengthofhumberptr = 5;
            *(humberfoo) = 128 + 5;
            *(humberfoo + 1) = i >> 24;
            *(humberfoo + 2) = i >> 16 & 0xff;
            *(humberfoo + 3) = i >> 8 & 0xff;
            *(humberfoo + 4) = i & 0xff;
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
    if ((int)i == -1) {
        gerror("humber3put of -1\n");
    }
    if ((int)i < 0) {
        fprintf(stderr, "humberput of %d\n", (int)i);
        gerror("humber3put of negative number\n");
    }
    if (i < SECONDCHAR) {
        *lengthofhumberptr = 3;
        *(humberfoo) = 128 + 3;
        *(humberfoo + 1) = i >> 8;
        *(humberfoo + 2) = i & 0xff;
    }
    else {
        fprintf(stderr, "in humber3put i = %" XU_PRId "\n", i);
        gerror("humber3put called with too larg a value\n");
    }
    /*
                }else if (i<THIRDCHAR){
                        *lengthofhumberptr = 4;
                        *(humberfoo  )   = 128 +4;
                        *(humberfoo + 1) = i>>16 ;
                        *(humberfoo + 2) = i>>8 &0xff;
                        *(humberfoo + 3) = i & 0xff;
                }else {
                        *lengthofhumberptr = 5;
                        *(humberfoo  )   = 128 +5;
                        *(humberfoo + 1) = i>>24 ;
                        *(humberfoo + 2) = i>>16 &0xff;
                        *(humberfoo + 3) = i>>8 &0xff;
                        *(humberfoo + 4) = i & 0xff;
                }
        }
*/
    /*fprintf(stderr,"humberput puts %d\n",i);*/
    return (humberfoo);
}

/*
 * functionintof(h) -- decode the humber at h (the intof() macro inlines the
 * one-byte case).
 */
UINT functionintof(humber h) {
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
                    if (v == UINT32_MAX) {
                        gerror("-1 in intof \n");
                    }
                    return (v);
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
 * intlengthoflength(n) -- bytes humberput() would use for n (see the REVIEW
 * note above calculatetotallength about the thresholds).
 */
UINT intlengthoflength(UINT i) {
    if (i < 127) {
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
            return (3);
        case 131:
            return (4);
        case 132:
            return (5);
        case 133:
            return (6);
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
    /*typedef union{char charlongchar[sizeof(INT)];INT charlonglong;} typecharlong;

  typecharlong temp;
        temp.charlonglong = 0;
*/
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
