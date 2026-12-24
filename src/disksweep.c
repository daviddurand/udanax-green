/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/*
 * disksweep.c -- walk every tree of enf.enf on disk (docs/storage.md).
 *
 * sweepdisk() starts at the granfilade and spanfilade roots, follows every
 * upper crum's sons and every orgl crum of the granfilade into its
 * document's POOM, and reports each loaf it reaches to the space accounting
 * (spacereach(), diskspace.c), which checks that the loaf is live, in a
 * block in use, of the right owner, and reached once.  The loaves it does
 * not reach are orphans.  It reads loaves as bytes (the format of
 * varpackloafinto(), corediskout.c) and builds no crums.
 *
 * The trees on disk are complete only right after writeenfilades(): call it
 * then (writecheckpoint() does, under CHECK_DISK).
 *
 * The owner sweep (sweepdirtyowners(), at each checkpoint) releases orphans:
 * loaves no tree reaches any more because editing freed an upper crum -- a
 * subtree deletend() removed, a brother recombine() emptied
 * (sweeporphaning() marks the crum's owner dirty).  It walks only each
 * dirty owner's tree, not descending into other owners' POOMs, and kills
 * the live loaves of that owner's blocks that the walk did not reach.
 */
#include "crum.h"
#include "coredisk.h"

static INT nreached;
static bool descendorgls; /* follow orgl crums into their POOMs */

/* Read a humber at *pp, before end; damaged enf.enf if it does not fit. */
static INT sweephumber(char **pp, const char *end) {
    UINT len;
    INT n;

    if (*pp >= end || (len = lengthof((humber)*pp)) > (UINT)(end - *pp) || len > MAXPACKEDHUMBER)
        gerror("sweep: a damaged loaf\n");
    n = (INT)intof((humber)*pp);
    *pp += len;
    return n;
}

/* Read a packed tumbler at *pp into t (t may be NULL: skip it). */
static void sweeptumbler(char **pp, const char *end, tumbler *t) {
    tumbler scratch;
    UINT len;

    if (*pp >= end || (len = intof((humber)*pp)) < 1 || len > (UINT)(end - *pp) ||
        len > MAXPACKEDTUMBLER)
        gerror("sweep: a damaged loaf (tumbler)\n");
    (void)tumblerptrtofixed((humber)*pp, t ? t : &scratch);
    *pp += len;
}

/*
 * Walk the loaf at p (wantapex: an apex loaf) of owner's tree; offset is
 * where the crum whose loaf it is starts in the granfilade (for the owners
 * of the POOMs below).  The granfilade is sequential: a son starts where
 * its left brothers end (their dsps are not kept).
 */
static void sweeploaf(typediskloafptr p, const typeblockowner *owner, const tumbler *offset,
                      bool wantapex) {
    typeuberrawdiskloaf block;
    char *lp, *end;
    INT size, isapex, height, enftype, nsons, i, k, nstreams, info;
    tumbler dsp, wid, here, pos;
    typediskloafptr son;
    typeblockowner docowner;

    spacereach(p, owner);
    ++nreached;
    actuallyreadrawloaffromhash(&block, p.diskblocknumber);
    if (!(lp = findinsideloaf((typeuberdiskloaf *)&block, p.insidediskblocknumber)))
        gerror("sweep: no such loaf\n");
    end = (char *)&block + sizeof(block);
    size = sweephumber(&lp, end);
    (void)size;
    isapex = sweephumber(&lp, end);
    height = sweephumber(&lp, end);
    enftype = sweephumber(&lp, end);
    nsons = sweephumber(&lp, end);
    if ((bool)isapex != wantapex || (enftype != GRAN && enftype != POOM && enftype != SPAN))
        gerror("sweep: a loaf of the wrong kind\n");
    nstreams = widsize(enftype);

    if (isapex) {
        sweeptumbler(&lp, end, &dsp); /* the apex's dsp ... */
        for (k = 1; k < nstreams; ++k)
            sweeptumbler(&lp, end, NULL);
        for (k = 0; k < nstreams; ++k) /* ... and wid */
            sweeptumbler(&lp, end, NULL);
        son.diskblocknumber = sweephumber(&lp, end);
        son.insidediskblocknumber = sweephumber(&lp, end);
        if (son.diskblocknumber != DISKPTRNULL)
            sweeploaf(son, owner, offset, FALSE);
        return;
    }
    pos = *offset; /* a sequential enfilade: sons follow one another */
    for (i = 0; i < nsons; ++i) {
        sweeptumbler(&lp, end, &dsp);
        for (k = 1; k < nstreams; ++k)
            sweeptumbler(&lp, end, NULL);
        sweeptumbler(&lp, end, &wid);
        for (k = 1; k < nstreams; ++k)
            sweeptumbler(&lp, end, NULL);
        here = pos; /* the granfilade address where this son starts */
        tumbleradd(&pos, &wid, &pos);
        if (height != 0) {
            son.diskblocknumber = sweephumber(&lp, end);
            son.insidediskblocknumber = sweephumber(&lp, end);
            sweeploaf(son, owner, &here, FALSE);
        }
        else if (enftype == GRAN) {
            info = sweephumber(&lp, end);
            if (info == GRANTEXT) {
                INT len = sweephumber(&lp, end);

                if (len < 0 || len > GRANTEXTLENGTH || len > end - lp)
                    gerror("sweep: a damaged text crum\n");
                lp += len;
            }
            else if (info == GRANORGL) {
                son.diskblocknumber = sweephumber(&lp, end);
                son.insidediskblocknumber = sweephumber(&lp, end);
                memset(&docowner, 0, sizeof(docowner));
                docowner.kind = OWNERDOCUMENT;
                docowner.doc = here;
                if (son.diskblocknumber != DISKPTRNULL && descendorgls)
                    sweeploaf(son, &docowner, &here, TRUE);
            }
            else if (info != GRANNULL) {
                gerror("sweep: a granfilade crum of a bad type\n");
            }
        }
        else {
            sweeptumbler(&lp, end, NULL); /* the homedoc */
        }
    }
}

/*
 * sweepdisk(&unreached, &unreachedblocks) -- walk every tree on disk;
 * returns the number of loaves reached, and gives the number of live
 * loaves nothing reaches (orphans) and of blocks holding them.  Aborts
 * (gerror) if a reachable loaf is dead, free, shared or in another owner's
 * block.
 */
INT sweepdisk(INT *unreached, INT *unreachedblocks) {
    typeblockowner owner;
    tumbler zero;

    nreached = 0;
    descendorgls = TRUE;
    spacesweepstart();
    tumblerclear(&zero);
    memset(&owner, 0, sizeof(owner));
    if (granfroot.diskblocknumber != DISKPTRNULL) {
        owner.kind = OWNERGRANF;
        sweeploaf(granfroot, &owner, &zero, TRUE);
    }
    if (spanfroot.diskblocknumber != DISKPTRNULL) {
        owner.kind = OWNERSPANF;
        sweeploaf(spanfroot, &owner, &zero, TRUE);
    }
    *unreached = spacesweepunreached(unreachedblocks);
    return nreached;
}

/* ------------------------------------------------------- the owner sweep */

typedef struct {
    typeblockowner owner;
    typediskloafptr root; /* a document's orgl loaf, once written */
    bool hasroot;
} dirtyowner;

static dirtyowner *dirty;
static INT ndirty;

static dirtyowner *finddirty(const typeblockowner *owner) {
    INT i;

    for (i = 0; i < ndirty; ++i)
        if (ownerequal(&dirty[i].owner, owner))
            return &dirty[i];
    return NULL;
}

/* An editing operation is freeing crum (deletend(), recombine()): if it is
   an upper crum, the loaves below it may be orphans; mark its owner for
   the next owner sweep.  The crum must still be in its tree. */
void sweeporphaning(typecorecrum *crum) {
    typeblockowner owner;

    if (crum->height == 0)
        return; /* a bottom crum lives in its father's loaf, rewritten */
    crumowner(crum, &owner);
    if (finddirty(&owner))
        return;
    if (!(dirty = realloc(dirty, (size_t)(ndirty + 1) * sizeof(*dirty))))
        gerror("sweeporphaning: out of memory\n");
    memset(&dirty[ndirty], 0, sizeof(dirty[ndirty]));
    dirty[ndirty++].owner = owner;
}

/* owner's tree now has its apex loaf at root (orglwritepart2()). */
void sweepnoteroot(const typeblockowner *owner, typediskloafptr root) {
    dirtyowner *d = finddirty(owner);

    if (d) {
        d->root = root;
        d->hasroot = TRUE;
    }
}

/*
 * sweepdirtyowners() -- the owner sweep, at a checkpoint after
 * writeenfilades(): for each dirty owner, walk its tree and kill the
 * orphans in its blocks.  A document whose new root is not known yet
 * stays dirty for the next checkpoint.
 */
void sweepdirtyowners(void) {
    INT i, kept = 0;
    tumbler zero;
    typediskloafptr root;

    tumblerclear(&zero);
    for (i = 0; i < ndirty; ++i) {
        dirtyowner *d = &dirty[i];

        switch (d->owner.kind) {
            case OWNERGRANF:
                root = granfroot;
                break;
            case OWNERSPANF:
                root = spanfroot;
                break;
            default:
                if (!d->hasroot) {
                    dirty[kept++] = *d;
                    continue;
                }
                root = d->root;
        }
        nreached = 0;
        descendorgls = FALSE;
        spacesweepstart();
        if (root.diskblocknumber != DISKPTRNULL)
            sweeploaf(root, &d->owner, d->owner.kind == OWNERDOCUMENT ? &d->owner.doc : &zero,
                      TRUE);
        (void)spacekillunreached(&d->owner);
    }
    ndirty = kept;
}
