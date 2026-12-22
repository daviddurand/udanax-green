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

    for (j = 0, i = ptr->cinfo.granstuff.textstuff.textlength;;) {
        /* REVIEW(c17): off-by-one on both arrays.  The "crum full" test happens after the
         * store, so the last iteration writes textstring[GRANTEXTLENGTH] (one past the end,
         * into the following textlength field/padding).  Likewise the "info used up" test
         * runs after the copy, so source textstring[textlength] is read -- one past the end
         * when the source text is exactly GRANTEXTLENGTH long. */
        ptr->cinfo.granstuff.textstuff.textstring[i++] = info->granstuff.textstuff.textstring[j++];
        if (j > (INT)info->granstuff.textstuff.textlength) {
            ptr->cinfo.granstuff.textstuff.textlength = (unsigned)(i - 1);
            return (FALSE); /* info text used up, crum not full */
        }
        if (i <= GRANTEXTLENGTH) {
            tumblerincrement(crumboundary, 0, 1, crumboundary);
        }
        else {
            ptr->cinfo.granstuff.textstuff.textlength = GRANTEXTLENGTH;
            break; /* crum is full */
        }
    }
    info->granstuff.textstuff.textlength -= --j;
    movmem(&info->granstuff.textstuff.textstring[j], temp, info->granstuff.textstuff.textlength);
    clear(info->granstuff.textstuff.textstring, GRANTEXTLENGTH);
    movmem(temp, info->granstuff.textstuff.textstring, info->granstuff.textstuff.textlength);
    return (TRUE);
}
