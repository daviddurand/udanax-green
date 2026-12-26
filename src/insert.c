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
            /* A granfilade leaf holds as many bottom crums as fit (TODO
               36a), so the longer text can overflow it. */
            if (splitcrumupwards(findfather((typecorecrum *)ptr)))
                recombine(fullcrumptr);
            return;
        }
    }
    reserve((typecorecrum *)ptr);
    new = createcrum(0, (INT)ptr->cenftype);
    reserve(new);
    if (info->infotype == GRANORGL) {
        info->granstuff.orglstuff.orglptr->leftbroorfather = new;
    }
    ((typecbc *)new)->cinfo = *info;
    if (info->infotype == GRANTEXT) {
        /* info's text is borrowed (from the request): the crum gets its own
           copy (crumtextset(), credel.c) */
        ((typecbc *)new)->cinfo.granstuff.textstuff.textstring = NULL;
        ((typecbc *)new)->cinfo.granstuff.textstuff.textlength = 0;
        crumtextset((typecbc *)new, info->granstuff.textstuff.textstring,
                    info->granstuff.textstuff.textlength);
    }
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

/* Append as much of info's text to the text crum ptr as fits it
   (GRANTEXTLENGTH), advancing *crumboundary past what was added; what is
   left stays in info.  FALSE if all of info's text went in (the crum is
   not full then), TRUE if the crum is full and text is left. */
/* Fixed: the copying loop wrote textstring[GRANTEXTLENGTH] (one past the
   end) and read one past the end of the source text before backing off. */
bool fillupcbcseq(typecbc *ptr, tumbler *crumboundary, typegranbottomcruminfo *info) {
    typegrantext *t = &info->granstuff.textstuff;
    unsigned have = ptr->cinfo.granstuff.textstuff.textlength;
    unsigned n = t->textlength;

    if (have > GRANTEXTLENGTH)
        gerror("fillupcbcseq: text crum too long\n");
    if (n > GRANTEXTLENGTH - have)
        n = GRANTEXTLENGTH - have;
    crumtextappend(ptr, t->textstring, n);
    tumblerincrement(crumboundary, 0, (INT)n, crumboundary);
    t->textstring += n;
    t->textlength -= n;
    return (t->textlength > 0);
}
