/* Copyright 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* genf.d - general enfilade manipulation routines */

#include "crum.h"

#ifndef RESERVED
#define RESERVED -1 /*in this file, this is used to flag calls from coredisk*/
#endif

bool is2dcrum(typecorecrum *ptr) {
    return (ptr->cenftype != GRAN);
}

typecorecrum *getleftson(typecuc *ptr) {
    rejuvinateifnotRESERVED((typecorecrum *)ptr);
    ptr = (typecuc *)ptr->leftson;
    if (ptr) {
        rejuvinateifnotRESERVED((typecorecrum *)ptr);
    }
    return ((typecorecrum *)ptr);
}

typecorecrum *routinegetrightbro(typecorecrum *ptr) {
    rejuvinateifnotRESERVED((typecorecrum *)ptr);
    ptr = ptr->rightbro;
    if (ptr) {
        rejuvinateifnotRESERVED((typecorecrum *)ptr);
    }
    return (ptr);
}

typecorecrum *getrightmostbro(typecorecrum *ptr) {
    typecorecrum *p;

    while (p = getrightbro(ptr))
        ptr = p;
    return (ptr);
}

typecorecrum *getleftbro(typecorecrum *ptr) {
    rejuvinateifnotRESERVED(ptr);
    if (ptr->isleftmost)
        return (NULL);
    ptr = ptr->leftbroorfather;
    if (ptr) {
        rejuvinateifnotRESERVED((typecorecrum *)ptr);
    }
    return (ptr);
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
    ptr = getleftmostbro(ptr)->leftbroorfather;
    if (ptr)
        rejuvinateifnotRESERVED(ptr);
    return ((typecuc *)ptr);
}

/*  bool
 isfullcrum(ptr)
 typecorecrum *ptr;
 {
 return (ptr->isapex);
 }
 */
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
    typecuc *ptr = weakfindfather(son);

    if (ptr)
        rejuvinateifnotRESERVED((typecorecrum *)ptr);
    return (ptr);
}

typecorecrum *findleftbro(typecorecrum *ptr) {
    if (ptr->isleftmost) {
        rejuvinateifnotRESERVED(ptr);
        return (NULL);
    }
    ptr = ptr->leftbroorfather;
    rejuvinateifnotRESERVED(ptr);
    return (/*checkenftypes(*/ ptr /*,"")*/);
}

typecorecrum *findleftmostbro(typecorecrum *ptr) {
    while (!ptr->isleftmost) {
        ptr = ptr->leftbroorfather;
        rejuvinateifnotRESERVED(ptr);
    }
    return (/*checkenftypes(*/ ptr /*,"")*/);
}

typecorecrum *weakfindleftmostbro(typecorecrum *ptr) {
    while (!ptr->isleftmost)
        ptr = ptr->leftbroorfather;
    return (ptr);
}

typecorecrum *funcfindrightbro(register typecorecrum *ptr) {
    if (!ptr->rightbro) {
        rejuvinateifnotRESERVED(ptr);
        return (NULL);
    }
    ptr = ptr->rightbro;
    rejuvinateifnotRESERVED(ptr);
    return (ptr);
}

typecorecrum *weakfindrightbro(typecorecrum *ptr) {
    if (!ptr->rightbro) {
        return (NULL);
    }
    ptr = ptr->rightbro;
    return (ptr);
}

typecorecrum *findrightmostbro(typecorecrum *leftbro) {
    typecorecrum *temp;

    for (; leftbro && (temp = findrightbro(leftbro)); leftbro = temp)
        ;
    /* Fixed: the loop tolerates leftbro == NULL (a father with no sons), but
       this macro then dereferenced it. */
    if (leftbro)
        rejuvinateifnotRESERVED(leftbro);
    return (/*checkenftypes(*/ leftbro /*,"")*/);
}

typecorecrum *findleftson(register typecuc *ptr) {
    INT oldage;
    if (ptr == NULL)
        return (NULL);
    oldage = ptr->age;
    if (ptr->leftson == NULL) {
        if (ptr->sonorigin.diskblocknumber == DISKPTRNULL) {
            return (NULL);
        }
        /* Fixed: reserve() calls gerror() if the crum is already RESERVED, yet
           the "oldage != RESERVED" test below shows that case was expected: a
           RESERVED father whose sons were still on disk aborted here instead
           of being loaded.  An already reserved crum is already protected
           from the grim reaper while its sons are read, and stays reserved
           for whoever reserved it. */
        if (oldage != RESERVED)
            reserve((typecorecrum *)ptr);
        if (ptr->sonorigin.diskblocknumber == 0) {
#if DEBUG_ENF
            dump((typecorecrum *)ptr);
#endif
            gerror("trying to read 0 block\n");
        }
        inloaf(ptr);
        /* THIS IS A REAL REJUVINATE FOR A RESERVE*/
        if (oldage != RESERVED) /* zzz experimental zz */
            rejuvinate((typecorecrum *)ptr);
    }
    rejuvinateifnotRESERVED(ptr->leftson);
    return (ptr->leftson);
}

typecorecrum *findrightmostson(typecuc *ptr) {
    return (findrightmostbro(findleftson(ptr)));
}

bool toomanysons(typecuc *ptr) {
    if (ptr->height) {
        findleftson(ptr);
    }
    return (ptr->numberofsons >
            (ptr->height > 1 ? MAXUCINLOAF
                             : (is2dcrum((typecorecrum *)ptr) ? MAX2DBCINLOAF : MAXBCINLOAF)));
}

bool roomformoresons(typecuc *ptr) {
    if (ptr->height) {
        findleftson(ptr);
    }
    return (ptr->numberofsons <
            (ptr->height > 1 ? MAXUCINLOAF
                             : (is2dcrum((typecorecrum *)ptr) ? MAX2DBCINLOAF : MAXBCINLOAF)));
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
/*  to->sonorigin = from->sonorigin;
     from->sonorigin = DISKPTRNULL;
     */}

void levelpull(typecuc *fullcrumptr) {
    /*  typecuc *ptr; */
    return;
    /*
     if (!isfullcrum (fullcrumptr))
     gerror ("Levelpull not called with fullcrum.");
     if (fullcrumptr->numberofsons > 1)
     return;
     if (fullcrumptr->height <= 1)
     return;
     ptr = (typecuc *) findleftson (fullcrumptr);
     dspadd (&fullcrumptr->cdsp, &ptr->cdsp, &fullcrumptr->cdsp, fullcrumptr->cenftype);

     disown (ptr);
     fullcrumptr->height--;
     transferloaf (ptr, fullcrumptr);
     setwispupwards (fullcrumptr,1);
     freecrum (ptr);
     */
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
    /*  ivemodified(father) ; */ /*for now till we remove this*/
}

/*
 ** Adopt "new" crum (and his kids) into a family of which "old"
 **  is a member.
 */
void adopt(typecorecrum *new, INT relative, typecorecrum *old) {
    typecuc *father;
    typecorecrum *left, *right;

    if (!new || !old)
        qerror("adopt with NULL\n");
    if (new == old)
        qerror("adopt with both crums same.\n");
    /*  if (isfullcrum(new))
     qerror ("adopt called with fullcrum\n");
     */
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
}

void ivemodified(typecorecrum *ptr) {
    bool fatherflag;

    if (!ptr)
        return;
    rejuvinateifnotRESERVED(ptr);

    fatherflag = TRUE; /* not really, but the incoming ptr wants to get
     modified */
    while (ptr) {
        /*      if (ptr->height == 0)*/ /* 10-2-84 what was this for bug*/

        rejuvinateifnotRESERVED(ptr);
        if (fatherflag) {
            /*if (ptr->modified)
             return;*//* this optimization commented out because createcrum sets flag TRUE to fix this makesure that all created crums get ivemodified then change createcrum then fix here*/
            ptr->modified = TRUE;
        }
        fatherflag = ptr->isleftmost;
        ptr = ptr->leftbroorfather;
    }
}

_Noreturn void qerror(char *message) {
    fprintf(stderr, "Error: %s\n", message);
    abort();
}
void nferror(char *message) {
    fprintf(stderr, " Non Fatal Error %s\n", message);
}
