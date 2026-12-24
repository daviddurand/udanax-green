/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* insert.d - enfilade crum insertion routines */

#include "crum.h"

/* use with GRAN */

/* REVIEW(c17): the new bottom crum is adopted (and its father marked
   modified) before it has its info and widths: splitcrumupwards() runs
   first, and any allocation in it can run the grim reaper, which writes out
   a granfilade subtree that holds the half-made crum -- subtreewriterecurs()
   then aborts on its garbage infotype ("bad infotypein
   subtreewriterecursive", or "bad in dumpinfo" with DEBUG_DISK).  A large
   memory pool hides it (the reaper does not run during a split); with a
   small one (memory.pool_initial = 16 KB) a document of a few thousand
   characters aborts.  More generally the reaper must not write out
   structures a request is in the middle of changing (docs/TODO.md item 2).
   Found by tests/unit (xfail NEW-insert.c:reap-mid-insert). */
void insertseq(typecuc *fullcrumptr, tumbler *address, typegranbottomcruminfo *info) {
    typecrumcontext *context;
    typecorecrum *new;
    typecbc *ptr;
    typedsp offset, reach;
    tumbler nextaddress;
    bool splitsomething;

    movetumbler(address, &nextaddress);
    context = retrievecrums(fullcrumptr, address, WIDTH);
    ptr = context->corecrum;
    clear(&offset, sizeof(offset));
    movewisp(&context->totaloffset, &offset);
    crumcontextfree(context);

    if (/* crum can be extended */
        info->infotype == GRANTEXT && ptr->cinfo.infotype == GRANTEXT &&
        ptr->cinfo.granstuff.textstuff.textlength < GRANTEXTLENGTH) {
        if (!fillupcbcseq(ptr, &nextaddress, info)) {
            ivemodified((typecorecrum *)ptr);
            return;
        }
    }
    reserve((typecorecrum *)ptr);
    new = createcrum(0, (INT)ptr->cenftype);
    reserve(new);
    adopt(new, RIGHTBRO, (typecorecrum *)ptr);
    ivemodified(new);
    splitsomething = splitcrumupwards(findfather(new));
    if (info->infotype == GRANORGL) {
        info->granstuff.orglstuff.orglptr->leftbroorfather = new;
    }
    moveinfo(info, &((typecbc *)new)->cinfo);
    /*in GRAN */
    if (iszerotumbler(&ptr->cwid.dsas[WIDTH])) { /* last crum in granf */
        tumblerclear(&new->cwid.dsas[WIDTH]);
        tumblersub(&nextaddress, &offset.dsas[WIDTH], &ptr->cwid.dsas[WIDTH]);
    }
    else {
        dspadd(&offset, &ptr->cwid, &reach, GRAN);
        tumblersub(&reach.dsas[WIDTH], &nextaddress, &new->cwid.dsas[WIDTH]);
        tumblersub(&nextaddress, &offset.dsas[WIDTH], &ptr->cwid.dsas[WIDTH]);
    }
    ivemodified((typecorecrum *)ptr);
    setwispupwards(findfather((typecorecrum *)ptr), 0);
    setwispupwards(findfather((typecorecrum *)new), 1);
    splitsomething |= splitcrumupwards(findfather((typecorecrum *)ptr));
    rejuvinate((typecorecrum *)ptr);
    rejuvinate(new);
    if (splitsomething) {
        recombine(fullcrumptr);
    }
}

bool fillupcbcseq(typecbc *ptr, tumbler *crumboundary, typegranbottomcruminfo *info) {
    char temp[GRANTEXTLENGTH];
    INT i, j;

    /* Fixed: both tests used to run after copying a character, so the loop
       wrote textstring[GRANTEXTLENGTH] (one past the end) and read one past the
       end of the source text, then backed j off by one.  Testing first gives
       the same lengths and boundary without touching memory out of range. */
    for (j = 0, i = ptr->cinfo.granstuff.textstuff.textlength;;) {
        if (j >= (INT)info->granstuff.textstuff.textlength) {
            ptr->cinfo.granstuff.textstuff.textlength = (unsigned)i;
            return (FALSE); /* info text used up, crum not full */
        }
        if (i >= GRANTEXTLENGTH) {
            ptr->cinfo.granstuff.textstuff.textlength = GRANTEXTLENGTH;
            break; /* crum is full */
        }
        ptr->cinfo.granstuff.textstuff.textstring[i++] = info->granstuff.textstuff.textstring[j++];
        tumblerincrement(crumboundary, 0, 1, crumboundary);
    }
    info->granstuff.textstuff.textlength -= j;
    movmem(&info->granstuff.textstuff.textstring[j], temp, info->granstuff.textstuff.textlength);
    clear(info->granstuff.textstuff.textstring, GRANTEXTLENGTH);
    movmem(temp, info->granstuff.textstuff.textstring, info->granstuff.textstuff.textlength);
    return (TRUE);
}
