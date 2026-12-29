/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* insert.d - enfilade crum insertion routines */

#include "crum.h"
#include "segment.h"

/* use with GRAN */

/* The text crum ptr, whose I-addresses start at offset, ends where the
   text info (an extent) starts, both in I-space (address) and in the
   stream: info can widen it. */
static bool textcontinues(typecbc *ptr, typedsp *offset, tumbler *address,
                          typegranbottomcruminfo *info) {
    typegrantext *t = &ptr->cinfo.granstuff.textstuff;
    tumbler end;

    if (!segcontinues(t->streamaddr + t->textlength, info->granstuff.textstuff.streamaddr))
        return FALSE;
    tumblerincrement(&offset->dsas[WIDTH], 0, t->textlength, &end);
    return tumblereq(&end, address);
}

/* Fixed: the new bottom crum was adopted (and its father marked modified)
   before it had its info and widths: splitcrumupwards() ran first, and any
   allocation in it can run the grim reaper, which wrote out a granfilade
   subtree holding the half-made crum (garbage infotype: abort).  With a
   small memory pool a document of a few thousand characters aborted.  The
   crum is now complete before the split. */
void insertseq(typecuc *fullcrumptr, tumbler *address, typegranbottomcruminfo *info) {
    typecrumcontext *context;
    typecorecrum *new;
    typecbc *ptr;
    typedsp offset, reach;
    tumbler nextaddress;
    bool splitsomething;

    movetumbler(address, &nextaddress);
    context = retrievecrums(fullcrumptr, address);
    ptr = context->corecrum;
    clear(&offset, sizeof(offset));
    movewisp(&context->totaloffset, &offset);
    crumcontextfree(context);

    if (info->infotype == GRANTEXT && ptr->cinfo.infotype == GRANTEXT &&
        textcontinues(ptr, &offset, address, info)) {
        /* the text continues ptr's extent: widen it (TODO 43; text crums
           used to fill up to GRANTEXTLENGTH bytes) */
        ptr->cinfo.granstuff.textstuff.textlength += info->granstuff.textstuff.textlength;
        ivemodified((typecorecrum *)ptr);
        /* A granfilade leaf holds as many bottom crums as fit (TODO 36a), and
           the longer length can take a byte more. */
        if (splitcrumupwards(findfather((typecorecrum *)ptr)))
            recombine(fullcrumptr);
        return;
    }
    reserve((typecorecrum *)ptr);
    new = createcrum(0, (INT)ptr->cenftype);
    reserve(new);
    if (info->infotype == GRANORGL) {
        info->granstuff.orglstuff.orglptr->leftbroorfather = new;
    }
    ((typecbc *)new)->cinfo = *info; /* a text crum's extent, or an orgl */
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
    adopt(new, RIGHTBRO, (typecorecrum *)ptr);
    ivemodified(new);
    ivemodified((typecorecrum *)ptr);
    /* The widths first: with MAXBCINLOAF = 1 every new bottom crum split
       its father, and the split fixed them; now a leaf takes it as long as
       it fits (TODO 36a), and splitcrumupwards() checks the tree. */
    setwispupwards(findfather((typecorecrum *)ptr), 1);
    splitsomething = splitcrumupwards(findfather(new));
    splitsomething |= splitcrumupwards(findfather((typecorecrum *)ptr));
    unreserve((typecorecrum *)ptr);
    unreserve(new);
    if (splitsomething) {
        recombine(fullcrumptr);
    }
}
