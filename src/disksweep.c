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
#include "segment.h"

static INT nreached;
static bool descendorgls;             /* follow orgl crums into their POOMs */
static INT ninlinepooms, nblockpooms; /* POOM apex nodes inline / in blocks */

/* Read the block at p; a reader of its node (after its owner), up to the
   end of the block. */
static typepackreader sweepblock(typeuberrawdiskloaf *block, typediskloafptr p) {
    typepackreader r;
    INT offset;

    actuallyreadrawloaffromhash(block, p.diskblocknumber);
    if (!(offset = blocknodeoffset(block)))
        gerror("sweep: a block with a corrupt owner\n");
    r.p = block->rawdiskloaf + offset;
    r.end = block->rawdiskloaf + sizeof(block->rawdiskloaf);
    return r;
}

/* Read the apex record of a POOM at r (hgetapex()): its son block -- or,
   for an inline node (TODO 41), DISKPTRINLINE, with *node a reader of the
   node. */
static typediskloafptr sweepapex(typepackreader *r, typepackreader *node) {
    typeapexrecord apex;

    memset(&apex, 0, sizeof(apex));
    apex.enftype = POOM;
    hgetapex(r, &apex);
    if (apex.sonorigin.diskblocknumber == DISKPTRINLINE) {
        node->p = apex.inlinenode;
        node->end = apex.inlinenode + apex.inlinebytes;
    }
    return apex.sonorigin;
}

static void sweepnode(typepackreader r, const typeblockowner *owner, const tumbler *offset);

/*
 * Walk the node at p of owner's tree; offset is where the crum whose node
 * it is starts in the granfilade (for the owners of the POOMs below).  The
 * granfilade is sequential: a son starts where its left brothers end
 * (their dsps are not kept).
 */
static void sweeploaf(typediskloafptr p, const typeblockowner *owner, const tumbler *offset) {
    typeuberrawdiskloaf block;

    spacereach(p, owner);
    ++nreached;
    sweepnode(sweepblock(&block, p), owner, offset);
}

/* Walk the node r reads: in a block (sweeploaf()), or a POOM apex's node
   inline in its orgl crum's apex record (TODO 41), which has no block to
   reach. */
static void sweepnode(typepackreader r, const typeblockowner *owner, const tumbler *offset) {
    INT height, enftype, nsons, i, k, nstreams, info;
    tumbler dsp, wid, here, pos;
    typediskloafptr son;
    typeblockowner docowner;
    typepackreader node;

    height = packedhumber(&r, "node (height)");
    enftype = packedhumber(&r, "node (enftype)");
    nsons = packedhumber(&r, "node (son count)");
    if (enftype != GRAN && enftype != POOM && enftype != SPAN)
        packedcorrupt("node (enftype)", "out of range");
    nstreams = widsize(enftype);
    pos = *offset; /* a sequential enfilade: sons follow one another */
    for (i = 0; i < nsons; ++i) {
        packedtumbler(&r, &dsp, "node (dsp)");
        for (k = 1; k < nstreams; ++k)
            packedtumbler(&r, NULL, "node (dsp)");
        packedtumbler(&r, &wid, "node (wid)");
        for (k = 1; k < nstreams; ++k)
            packedtumbler(&r, NULL, "node (wid)");
        here = pos; /* the granfilade address where this son starts */
        tumbleradd(&pos, &wid, &pos);
        if (height != 0) {
            son.diskblocknumber = packedhumber(&r, "node (son block)");
            sweeploaf(son, owner, &here);
        }
        else if (enftype == GRAN) {
            info = packedhumber(&r, "node (infotype)");
            if (info == GRANTEXT) { /* an extent (TODO 43) */
                int64_t a = packedhumber64(&r, "node (stream address)");
                INT len = packedhumber(&r, "node (text length)");

                if (!segextentvalid(a, len))
                    packedcorrupt("node (text extent)", "beyond what the segments hold");
            }
            else if (info == GRANORGL) {
                son = sweepapex(&r, &node); /* its POOM's apex */
                memset(&docowner, 0, sizeof(docowner));
                docowner.kind = OWNERDOCUMENT;
                docowner.doc = here;
                if (son.diskblocknumber == DISKPTRINLINE)
                    ++ninlinepooms;
                else
                    ++nblockpooms;
                if (descendorgls && son.diskblocknumber == DISKPTRINLINE)
                    sweepnode(node, &docowner, &here);
                else if (descendorgls)
                    sweeploaf(son, &docowner, &here);
            }
            else if (info != GRANNULL) {
                packedcorrupt("node (infotype)", "out of range");
            }
        }
        else {
            packedtumbler(&r, NULL, "node (home document)");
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
    ninlinepooms = nblockpooms = 0;
    descendorgls = TRUE;
    spacesweepstart();
    tumblerclear(&zero);
    memset(&owner, 0, sizeof(owner));
    if (granfroot.sonorigin.diskblocknumber != DISKPTRNULL) {
        owner.kind = OWNERGRANF;
        sweeploaf(granfroot.sonorigin, &owner, &zero);
    }
    if (spanfroot.sonorigin.diskblocknumber != DISKPTRNULL) {
        owner.kind = OWNERSPANF;
        sweeploaf(spanfroot.sonorigin, &owner, &zero);
    }
    *unreached = spacesweepunreached();
    return nreached;
}

/* The POOMs the last sweepdisk() met whose apex node is inline in its
   orgl crum (TODO 41), and those whose apex node is in a block. */
void sweeppooms(INT *inlinepooms, INT *blockpooms) {
    *inlinepooms = ninlinepooms;
    *blockpooms = nblockpooms;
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
    typepackreader r;
    INT height, enftype, nsons, i, k, nstreams;
    typediskloafptr son;

    if (p.diskblocknumber == DISKPTRNULL)
        return;
    r = sweepblock(&block, p);
    height = packedhumber(&r, "node (height)");
    enftype = packedhumber(&r, "node (enftype)");
    nsons = packedhumber(&r, "node (son count)");
    if (enftype != POOM && enftype != SPAN)
        gerror("releaseorphans: a node of the wrong kind\n");
    nstreams = widsize(enftype);
    for (i = 0; i < nsons; ++i) {
        for (k = 0; k < 2 * nstreams; ++k) /* dsp and wid */
            packedtumbler(&r, NULL, "node (dsp or wid)");
        if (height != 0) {
            son.diskblocknumber = packedhumber(&r, "node (son block)");
            killdisktree(son);
        }
        else {
            packedtumbler(&r, NULL, "node (home document)");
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
