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
 * document's POOM, and reports each block it reaches to the space
 * accounting (spacereach(), diskspace.c), which checks that the block holds
 * a node of the checkpoint, of the right owner, and is reached once.  The
 * node blocks it does not reach are orphans.  It reads nodes as bytes (the
 * format of packnode(), corediskout.c) and builds no crums.
 *
 * The trees on disk are complete only right after writeenfilades(): call it
 * then (writecheckpoint() does, under CHECK_DISK).
 *
 * releaseorphans() releases the blocks an edit orphans -- a subtree
 * deletend() removed, a brother recombine() emptied -- when it happens; the
 * full sweep checks under CHECK_DISK that it missed none.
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
        gerror("sweep: a damaged node\n");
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
        gerror("sweep: a damaged node (tumbler)\n");
    (void)tumblerptrtofixed((humber)*pp, t ? t : &scratch);
    *pp += len;
}

/* Read the block at p; where its node starts, and *end the end of the
   block. */
static char *sweepblock(typeuberrawdiskloaf *block, typediskloafptr p, char **end) {
    INT offset;

    actuallyreadrawloaffromhash(block, p.diskblocknumber);
    if (!(offset = blocknodeoffset(block)))
        gerror("sweep: a block with a corrupt owner\n");
    *end = block->rawdiskloaf + sizeof(*block);
    return block->rawdiskloaf + offset;
}

/*
 * Walk the node at p (wantapex: an apex block) of owner's tree; offset is
 * where the crum whose node it is starts in the granfilade (for the owners
 * of the POOMs below).  The granfilade is sequential: a son starts where
 * its left brothers end (their dsps are not kept).
 */
static void sweeploaf(typediskloafptr p, const typeblockowner *owner, const tumbler *offset,
                      bool wantapex) {
    typeuberrawdiskloaf block;
    char *lp, *end;
    INT isapex, height, enftype, nsons, i, k, nstreams, info;
    tumbler dsp, wid, here, pos;
    typediskloafptr son;
    typeblockowner docowner;

    spacereach(p, owner);
    ++nreached;
    lp = sweepblock(&block, p, &end);
    isapex = sweephumber(&lp, end);
    height = sweephumber(&lp, end);
    enftype = sweephumber(&lp, end);
    nsons = sweephumber(&lp, end);
    if ((bool)isapex != wantapex || (enftype != GRAN && enftype != POOM && enftype != SPAN))
        gerror("sweep: a node of the wrong kind\n");
    nstreams = widsize(enftype);

    if (isapex) {
        sweeptumbler(&lp, end, &dsp); /* the apex's dsp ... */
        for (k = 1; k < nstreams; ++k)
            sweeptumbler(&lp, end, NULL);
        for (k = 0; k < nstreams; ++k) /* ... and wid */
            sweeptumbler(&lp, end, NULL);
        son.diskblocknumber = sweephumber(&lp, end);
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
 * sweepdisk(&unreached) -- walk every tree on disk; returns the number of
 * blocks reached, and gives the number of node blocks nothing reaches
 * (orphans).  Aborts (gerror) if a reachable node's block is free, dead,
 * shared or another owner's.
 */
INT sweepdisk(INT *unreached) {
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
    *unreached = spacesweepunreached();
    return nreached;
}

/* ------------------------------------------------- releasing orphans */

/*
 * Kill the node at p and every node below it on disk (the sons' blocks named
 * in it, recursively): a subtree that an edit deleted, whose sons were not
 * in memory.  The nodes are parsed as sweeploaf() does; no crums are built.
 * Only POOMs and the spanfilade are edited this way, so no orgl crum is met.
 */
static void killdisktree(typediskloafptr p) {
    typeuberrawdiskloaf block;
    char *lp, *end;
    INT isapex, height, enftype, nsons, i, k, nstreams;
    typediskloafptr son;

    if (p.diskblocknumber == DISKPTRNULL)
        return;
    lp = sweepblock(&block, p, &end);
    isapex = sweephumber(&lp, end);
    height = sweephumber(&lp, end);
    enftype = sweephumber(&lp, end);
    nsons = sweephumber(&lp, end);
    if (isapex || (enftype != POOM && enftype != SPAN))
        gerror("releaseorphans: a node of the wrong kind\n");
    nstreams = widsize(enftype);
    for (i = 0; i < nsons; ++i) {
        for (k = 0; k < 2 * nstreams; ++k) /* dsp and wid */
            sweeptumbler(&lp, end, NULL);
        if (height != 0) {
            son.diskblocknumber = sweephumber(&lp, end);
            killdisktree(son);
        }
        else {
            sweeptumbler(&lp, end, NULL); /* the homedoc */
        }
    }
    spacekillblock(p);
}

/* crum and everything below it are deleted: kill their blocks. */
static void killsubtree(typecuc *crum) {
    typecorecrum *son;

    if (crum->leftson) {
        /* The sons in memory are the truth: a son rewritten since crum's
           node was written had its old block killed then. */
        for (son = crum->leftson; son; son = son->rightbro)
            if (son->height > 0)
                killsubtree((typecuc *)son);
        spacekillblock(crum->sonorigin);
    }
    else {
        killdisktree(crum->sonorigin);
    }
}

/*
 * releaseorphans(crum, subtree) -- an editing operation is freeing the
 * upper crum crum, whose node's block (and, for a deleted subtree, the
 * blocks below it) nothing will reach any more: mark them dead now
 * (spacekillblock(): freed at once if fresh, after the next durable
 * checkpoint otherwise).  subtree: deletend() deletes crum with everything
 * below it; otherwise (recombine) crum's sons have moved to another father,
 * and only crum's own block -- the old copy of its sons -- dies.  A bottom
 * crum lives in its father's node, which is rewritten anyway.  The cost is
 * the size of what is deleted.
 * (This replaced the owner sweep, which at every checkpoint walked the
 * whole tree of each owner an edit had touched and killed the loaves it
 * did not reach: a cost per request of the size of the document.  Under
 * CHECK_DISK every checkpoint checks that no node block is unreached.)
 */
void releaseorphans(typecorecrum *crum, bool subtree) {
    if (crum->height == 0)
        return;
    if (subtree)
        killsubtree((typecuc *)crum);
    else
        spacekillblock(((typecuc *)crum)->sonorigin);
}
