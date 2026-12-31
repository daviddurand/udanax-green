/* Copyright 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* genf.d - general enfilade manipulation routines */

#include <assert.h>

#include "crum.h"
#include "settings.h"
#include "engine.h"
#include "stats.h"

bool is2dcrum(typecorecrum *ptr) {
    return (ptr->cenftype != GRAN);
}

typecorecrum *getleftson(typecuc *ptr) {
    ptr->referenced = TRUE; /* the reaper's clock (credel.c) */
    return (ptr->leftson);
}

typecorecrum *routinegetrightbro(typecorecrum *ptr) {
    return (ptr->rightbro);
}

typecorecrum *getrightmostbro(typecorecrum *ptr) {
    typecorecrum *p;

    while (p = getrightbro(ptr))
        ptr = p;
    return (ptr);
}

typecorecrum *getleftbro(typecorecrum *ptr) {
    if (ptr->isleftmost)
        return (NULL);
    return (ptr->leftbroorfather);
}

typecorecrum *getleftmostbro(typecorecrum *ptr) {
    typecorecrum *p = getleftbro(ptr);

    while (p) {
        ptr = p;
        p = getleftbro(ptr);
    }
    return (ptr);
}

typecuc *getfather(typecorecrum *ptr) {
    return ((typecuc *)getleftmostbro(ptr)->leftbroorfather);
}

typecuc *findfullcrum(typecorecrum *descendant) {
    typecuc *ptr;

    for (ptr = (typecuc *)descendant; !isfullcrum((typecorecrum *)ptr);
         ptr = findfather((typecorecrum *)ptr))
        ;
    return (ptr);
}

bool isemptyenfilade(typecuc *ptr) {
    if (!isfullcrum((typecorecrum *)ptr))
        return (FALSE);
    switch (ptr->cenftype) {
        case GRAN:
            return (iszerolock(ptr->cwid.dsas, (unsigned)widsize(ptr->cenftype)));
        case SPAN:
        case POOM:
            return (iszerolock(ptr->cwid.dsas, (unsigned)widsize(ptr->cenftype)) &&
                    iszerolock(ptr->cdsp.dsas, (unsigned)dspsize(ptr->cenftype)));
        default:
            gerror("isempytenfilade - bad enftype");
    }
}

/* Just does pointer following */
typecuc *functionweakfindfather(typecorecrum *ptr) {
    if (!ptr) {
        gerror("weakfindfater called with NULL\n");
    }
    if (isfullcrum(ptr)) /* what about spanf*/
        return (NULL);
    for (; ptr && !ptr->isleftmost; ptr = ptr->leftbroorfather)
        ;
    if (ptr) {
        return ((typecuc *)ptr->leftbroorfather);
    }
    else {
        return (NULL);
    }
}
typecuc *findfather(typecorecrum *son) {
    return (weakfindfather(son));
}

typecorecrum *findleftbro(typecorecrum *ptr) {
    if (ptr->isleftmost)
        return (NULL);
    return (/*checkenftypes(*/ ptr->leftbroorfather /*,"")*/);
}

typecorecrum *findleftmostbro(typecorecrum *ptr) {
    while (!ptr->isleftmost)
        ptr = ptr->leftbroorfather;
    return (/*checkenftypes(*/ ptr /*,"")*/);
}

typecorecrum *weakfindleftmostbro(typecorecrum *ptr) {
    while (!ptr->isleftmost)
        ptr = ptr->leftbroorfather;
    return (ptr);
}

typecorecrum *funcfindrightbro(register typecorecrum *ptr) {
    return (ptr->rightbro);
}

typecorecrum *findrightmostbro(typecorecrum *leftbro) {
    typecorecrum *temp;

    /* Fixed: the loop tolerates leftbro == NULL (a father with no sons), but
       the code after it dereferenced it. */
    for (; leftbro && (temp = findrightbro(leftbro)); leftbro = temp)
        ;
    return (/*checkenftypes(*/ leftbro /*,"")*/);
}

typecorecrum *findleftson(register typecuc *ptr) {
    bool oldreserved;
    if (ptr == NULL)
        return (NULL);
    oldreserved = ptr->reserved;
    if (ptr->leftson == NULL) {
        if (ptr->sonorigin.diskblocknumber == DISKPTRNULL) {
            return (NULL);
        }
        /* Fixed: reserve() calls gerror() if the crum is already RESERVED, yet
           the "!oldreserved" test below shows that case was expected: a
           RESERVED father whose sons were still on disk aborted here instead
           of being loaded.  An already reserved crum is already protected
           from the grim reaper while its sons are read, and stays reserved
           for whoever reserved it. */
        if (!oldreserved)
            reserve((typecorecrum *)ptr);
        if (ptr->sonorigin.diskblocknumber == 0) {
#if DEBUG_ENF
            dump((typecorecrum *)ptr);
#endif
            gerror("trying to read 0 block\n");
        }
        inloaf(ptr);
        if (!oldreserved)
            unreserve(ptr);
    }
    ptr->referenced = TRUE; /* the reaper's clock (credel.c) */
    return (ptr->leftson);
}

typecorecrum *findrightmostson(typecuc *ptr) {
    return (findrightmostbro(findleftson(ptr)));
}

/*
 * The fan-out is by bytes (docs/storage.md 2.4, TODO 36a): a crum may have
 * as many sons as fit in one loaf.  sonsbytes() is the packed size of a
 * crum's sons (packedsonsize(), corediskout.c, each disk pointer counted at
 * its longest), computed when asked and, for a 2D crum, kept until it may
 * have changed (below).  The balancing code splits and merges by it, and
 * before a checkpoint writes a crum, fitsubtree() (split.c) splits any
 * modified crum that has grown too big without gaining a son, so every
 * loaf fits.
 */
static INT countsonsbytes(typecorecrum *son) {
    INT bytes = 0;

    ++xustats.work[W_SIZEWALK];
    for (; son; son = son->rightbro, ++xustats.work[W_SIZESTEP])
        bytes += packedsonsize(son, FALSE);
    return (bytes);
}

/*
 * A 2D crum keeps its sonsbytes() (TODO 69): the balancing asks for it
 * many times per edit -- recombinepm() for every changed pair of
 * brothers, toomanysons() after each insert and cut, roomforson() for
 * every nephew taken over -- and each answer was a walk over all the sons,
 * packing four or five tumblers each.  A son's size changes only with its
 * tumblers, and every change to a son is recorded in its father's node,
 * so it marks the father modified (ivemodified(), which forgets the kept
 * size of every crum it marks); a son added or removed (adopt(),
 * disownnomodify()) also forgets it.  The size counts each disk pointer
 * at sonptrbytes(), which grows with the file: a size kept with another
 * value is recomputed.  The granfilade keeps nothing: an orgl crum's size
 * depends on its POOM.  Before a crum is written, fitsubtree() (split.c)
 * recomputes its size (sonsbytesnow()), so what is written never depends
 * on a kept size; CHECK_ENF compares every kept size used with a
 * recomputation.
 */
INT sonsbytes(typecuc *father) {
    typecorecrum *son = findleftson(father); /* reads the sons in if need be */

    if (father->cenftype == GRAN)
        return (countsonsbytes(son));
    if (father->keptsonsbytes >= 0 && father->keptptrbytes == sonptrbytes()) {
#if CHECK_ENF
        if (countsonsbytes(son) != father->keptsonsbytes) {
#if DEBUG_ENF
            dump((typecorecrum *)father);
#endif
            gerror("sonsbytes: the kept size of the sons is stale (a change without "
                   "ivemodified())\n");
        }
#endif
        return (father->keptsonsbytes);
    }
    father->keptsonsbytes = countsonsbytes(son);
    father->keptptrbytes = sonptrbytes();
    return (father->keptsonsbytes);
}

/* sonsbytes() computed afresh (and kept), for the decisions on what is
   written (fitsubtree()). */
INT sonsbytesnow(typecuc *father) {
    sonschanged(father);
    return (sonsbytes(father));
}

/* father's sons, or what they take, may have changed: forget its kept
   sonsbytes(). */
void sonschanged(typecuc *father) {
    if (father->height > 0)
        father->keptsonsbytes = -1;
}

/* Fixed (TODO 36a): these compared the number of sons with MAXUCINLOAF (6),
   MAXBCINLOAF (1) or MAX2DBCINLOAF (4), so a loaf could still be too big for
   its block with long tumblers (TODO 17), and was mostly small: the fan-out
   was 4 to 6 where a block holds 25 to 45 typical sons. */
bool toomanysons(typecuc *ptr) {
    if (ptr->height == 0)
        return (FALSE);
    if (testmaxsons && (findleftson(ptr), ptr->numberofsons > testmaxsons))
        return (TRUE);
    return (sonsbytes(ptr) > SONSPAYLOAD);
}

/* Would father's sons, with son added, take at most limit bytes
   (SONSPAYLOAD, or MERGEPAYLOAD when merging)?  An estimate for a 2D
   enfilade, where son's displacement is re-expressed for its new father. */
bool roomforson(typecuc *father, typecorecrum *son, INT limit) {
    if (testmaxsons && (findleftson(father), father->numberofsons + 1 > testmaxsons))
        return (FALSE);
    return (sonsbytes(father) + packedsonsize(son, FALSE) <= limit);
}

/* Do sons of nsons crums, taking bytes, fit within the fill target for a
   merge (MERGEPAYLOAD)?  With the setting test.max_sons, which makes
   small documents build deep trees for the tests, at most that many sons
   too. */
bool mergefits(INT bytes, INT nsons) {
    return (bytes <= MERGEPAYLOAD && (!testmaxsons || nsons <= testmaxsons));
}

void levelpush(typecuc *fullcrumptr) {
    typecuc *new;
    typediskloafptr temploafptr;

#if DEBUG_ENF
    fprintf(stderr, "in levelpush");
    /*checkwholesubtree(fullcrumptr);*/
#endif
    if (!isfullcrum((typecorecrum *)fullcrumptr))
        gerror("Levelpush not called with fullcrum.");
    new = (typecuc *)createcrum((INT)fullcrumptr->height, (INT)fullcrumptr->cenftype);
    new->isleftmost = TRUE;

    transferloaf(fullcrumptr, new);
    temploafptr = fullcrumptr->sonorigin;
    fullcrumptr->sonorigin.diskblocknumber = DISKPTRNULL;
    fullcrumptr->height++;
    adopt((typecorecrum *)new, SON, (typecorecrum *)fullcrumptr); /* adopt new under fullcurm*/
    /* An inline apex node (TODO 41) is in the apex record, not in a block
       new could name: new's sons are in memory, and it is written as a
       node of its own at the next checkpoint. */
    if (temploafptr.diskblocknumber == DISKPTRINLINE)
        temploafptr.diskblocknumber = DISKPTRNULL;
    new->sonorigin = temploafptr;
    setwispupwards(new, 1);
    ivemodified((typecorecrum *)new);
    ivemodified((typecorecrum *)fullcrumptr); /* is this redundant*/
#if DEBUG_ENF
    fprintf(stderr, "leaving levelpush");
#endif
}

void transferloaf(typecuc *from, typecuc *to) {
    typecuc *ptr;
    INT nsons;

    if (from->height == 0) /* bottom crums */
        return;
    if (from->cenftype == SPAN || from->cenftype == POOM) {
        /*the sucker dosen't know what it is yet anywow*/
    }
    ptr = (typecuc *)findleftson(from);
    nsons = from->numberofsons;
    from->numberofsons = 0;
    to->numberofsons = nsons;
    /* Fixed: findleftson() returns NULL when "from" has no sons, which was
       then dereferenced (e.g. levelpush() on an empty fullcrum). */
    if (ptr)
        ptr->leftbroorfather = (typecorecrum *)to;
    to->leftson = (typecorecrum *)ptr;
    from->leftson = NULL;
    /* The reaper's counts go with the sons (credel.c). */
    to->busysons = from->busysons;
    from->busysons = 0;
    if (ptr) {
        nodesonschanged(from, FALSE);
        nodesonschanged(to, TRUE);
    }
/*  to->sonorigin = from->sonorigin;
     from->sonorigin = DISKPTRNULL;
     */}

void levelpull(void) {
    /*  typecuc *ptr; */
    return;
}

/*
 ** Remove crum from its father and siblings.
 ** It keeps any kids it has
 */

void disown(typecorecrum *crumptr) {
    typecuc *father;

    if (isfullcrum(crumptr)) {
#if DEBUG_ENF
        dump(crumptr);
#endif
        gerror("can't disownnomodify fullcrum\n");
    }
    if (!(father = weakfindfather(crumptr))) {
#if DEBUG_ENF
        dump(crumptr);
#endif
        gerror("disownnomodify called without a father.\n");
    }
    disownnomodify(crumptr);
    ivemodified((typecorecrum *)father);
}

void disownnomodify(typecorecrum *crumptr) {
    typecuc *father;
    typecorecrum *left, *right;

    if (isfullcrum(crumptr)) {
#if DEBUG_ENF
        dump(crumptr);
#endif
        gerror("can't disownnomodify fullcrum\n");
    }
    if (!(father = weakfindfather((typecorecrum *)crumptr))) {
#if DEBUG_ENF
        dump((typecorecrum *)crumptr);
#endif
        gerror("disownnomodify called without a father.\n");
    }
    right = findrightbro(crumptr);
    father->numberofsons -= 1;
    sonschanged(father);
    if (crumhasnode(crumptr))
        --father->busysons; /* the reaper's count (credel.c) */

    if (crumptr->isleftmost) {
        father->leftson = right;
        if (right) {
            right->leftbroorfather = (typecorecrum *)father;
            right->isleftmost = TRUE;
        }
    }
    else { /* has left brother */
        left = findleftbro(crumptr);
        left->rightbro = right;
        if (right) {
            right->leftbroorfather = left;
        }
    }
    crumptr->leftbroorfather = crumptr->rightbro = NULL;
    if (father->leftson)
        nodeupdate(father);
    else
        nodesonschanged(father, FALSE);
    /*  ivemodified(father) ; */ /*for now till we remove this*/
}

/*
 ** Adopt "new" crum (and his kids) into a family of which "old"
 **  is a member.
 */
void adopt(typecorecrum *new, INT relative, typecorecrum *old) {
    typecuc *father;
    typecorecrum *left, *right;
    bool hadsons;

    if (!new || !old)
        qerror("adopt with NULL\n");
    if (new == old)
        qerror("adopt with both crums same.\n");
    new->cenftype = old->cenftype; /* make crum know what kind it is */
    switch (relative) {
        case LEFTMOSTSON:
            father = (typecuc *)old;
            left = NULL;
            right = findleftson(father);
            break;
        case RIGHTMOSTSON:
            father = (typecuc *)old;
            if (father->leftson)
                left = findrightmostson(father);
            else
                left = NULL;
            right = NULL;
            break;
        case RIGHTBRO:
            if (new->height != old->height)
                qerror("adopt 1\n");
            left = old;
            father = findfather(left);
            right = findrightbro(left);
            break;
        case LEFTBRO:
            if (new->height != old->height)
                qerror("adopt 2\n");
            right = old;
            father = findfather(right);
            left = findleftbro(right);
            break;
        default:
            qerror("bad relative\n");
    }

    if (!father)
        qerror("adopt without a father!\n");
    if (father->height != new->height + 1) {
#if DEBUG_ENF
        fprintf(stderr, "father =\n");
        dump((typecorecrum *)father);
        fprintf(stderr, "\nnew =\n");
        dump(new);
        fprintf(stderr, "\nold =\n");
        dump(old);
        fprintf(stderr, "relative = %" XU_PRId "\n", relative);
#endif
        qerror("height mismatch in adopt\n");
    }
    hadsons = father->leftson != NULL;
    if (left) {
        left->rightbro = new;
        new->leftbroorfather = left;
        new->isleftmost = FALSE;
    }
    else {
        father->leftson = new;
        new->leftbroorfather = (typecorecrum *)father;
        new->isleftmost = TRUE;
    }

    new->rightbro = right;
    if (right) {
        right->leftbroorfather = new;
        right->isleftmost = FALSE;
    }

    ++father->numberofsons;
    sonschanged(father);
    /* The reaper's counts (credel.c). */
    if (crumhasnode(new))
        ++father->busysons;
    if (hadsons)
        nodeupdate(father);
    else
        nodesonschanged(father, TRUE);
}

/* Move the sons of from for which moveit(son, arg) is true to to, as its
   leftmost sons (in their order), in one pass over from's sons; from's
   sons must be in memory.  Like disown() and adopt() for each, with the
   reaper's counts following (credel.c), but each of those walks the
   brothers to find the father, which made moving many sons quadratic
   (TODO 39).  The sons' displacements are not touched: the caller sees
   that they stay valid in to.  Marks both modified when anything moved;
   returns the number of sons moved. */
INT transfersons(typecuc *from, typecuc *to, bool (*moveit)(typecorecrum *, void *), void *arg) {
    typecorecrum *son, *next, *kepthead, *kepttail, *movedhead, *movedtail, *old;
    INT moved;
    bool tohadsons;

    if (from == to || from->height != to->height)
        gerror("transfersons: bad crums\n");
    kepthead = kepttail = movedhead = movedtail = NULL;
    moved = 0;
    for (son = findleftson(from); son; son = next) {
        next = son->rightbro;
        if (moveit(son, arg)) {
            if (movedtail) {
                movedtail->rightbro = son;
                son->leftbroorfather = movedtail;
                son->isleftmost = FALSE;
            }
            else {
                movedhead = son;
            }
            movedtail = son;
            ++moved;
            if (crumhasnode(son)) {
                --from->busysons;
                ++to->busysons;
            }
        }
        else {
            if (kepttail) {
                kepttail->rightbro = son;
                son->leftbroorfather = kepttail;
                son->isleftmost = FALSE;
            }
            else {
                kepthead = son;
                son->leftbroorfather = (typecorecrum *)from;
                son->isleftmost = TRUE;
            }
            kepttail = son;
        }
    }
    if (!moved)
        return 0;
    if (kepttail)
        kepttail->rightbro = NULL;
    from->leftson = kepthead;
    from->numberofsons -= moved;

    tohadsons = to->leftson != NULL;
    old = tohadsons ? findleftson(to) : NULL;
    movedhead->leftbroorfather = (typecorecrum *)to;
    movedhead->isleftmost = TRUE;
    movedtail->rightbro = old;
    if (old) {
        old->leftbroorfather = movedtail;
        old->isleftmost = FALSE;
    }
    to->leftson = movedhead;
    to->numberofsons += moved;

    assert(from->busysons >= 0 && from->busysons <= from->numberofsons);
    assert(to->busysons >= 0 && to->busysons <= to->numberofsons);
    if (from->leftson)
        nodeupdate(from);
    else
        nodesonschanged(from, FALSE);
    if (tohadsons)
        nodeupdate(to);
    else
        nodesonschanged(to, TRUE);
    ivemodified((typecorecrum *)from);
    ivemodified((typecorecrum *)to);
    return moved;
}

void ivemodified(typecorecrum *ptr) {
    bool fatherflag;

    if (!ptr)
        return;
    ++xu.genf.enfmodifications;
    xu_testchange();

    fatherflag = TRUE; /* not really, but the incoming ptr wants to get
     modified */
    while (ptr) {
        if (fatherflag) {
            /*if (ptr->modified)
             return;*//* this optimization commented out because createcrum sets flag TRUE to fix this makesure that all created crums get ivemodified then change createcrum then fix here*/
            ptr->modified = TRUE;
            ptr->changedin = xu.genf.requeststamp;
            sonschanged((typecuc *)ptr); /* (only an upper crum keeps a size) */
        }
        fatherflag = ptr->isleftmost;
        ptr = ptr->leftbroorfather;
    }
}

_Noreturn void qerror(char *message) {
    fprintf(stderr, "Error: %s\n", message);
    xu_internalerror(message); /* a restart, or abort() */
}
