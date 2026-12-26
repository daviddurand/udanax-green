/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* credel.d -  enfilade creation and deletion routines */
#include <assert.h>
#include "xanadu.h"
#include "settings.h"
#include "enf.h"
#include "reap.h"
#include "alloc.h"
#include "stats.h"

typecorecrum *grimreaper;
INT ingrimreaper = FALSE;
static INT timesaroundreaper = 0;
static INT crumnumber = 0;
static INT reapnumber = 0;
static INT nreapings = 0;

INT reservnumber = 0;

INT *eallocwithtag(unsigned nbytes, tagtype tag) {
    char *ret;
    if (tag == CBCTAG || tag == CUCTAG) {
        ret = (char *)ealloc(nbytes);
    }
    else {
        /* Fixed: the malloc() result was not checked (a NULL + TAGSLOTSIZE
           pointer was then written through). */
        ret = (char *)malloc(nbytes + TAGSLOTSIZE);
        if (ret == NULL)
            gerror("eallocwithtag: out of memory\n");
        ret += TAGSLOTSIZE;
    }
    *(ret - TAGSLOTSIZE) = tag;
    return ((INT *)ret);
}

/*
 * Crum memory: each crum is its own malloc() block, preceded by a HEADER
 * that records its size class (in HEADER units, header included); a freed
 * crum goes onto the queue of its size class and is reused for the next
 * crum of that size (small, common sizes; larger blocks are free()d).
 * crumbytesinuse counts the blocks in use (not the queued ones).  During a
 * request it only grows (up to memory.crum_max, beyond which the request
 * fails); after each request reaptobudget() frees crums down to
 * memory.crum_budget.
 * Fixed: crums came from arenas of our own (alloc.c), whose size was what
 * made the reaper run; the arenas hid crum memory from AddressSanitizer (a
 * crum used after it was freed went unnoticed) and limited pools to 32 bits.
 * Fixed: the queues hid it too -- a freed crum went onto a queue, not back
 * to malloc, so ASan could not see it used after it was freed.  Built with
 * AddressSanitizer (make sanitize), every crum is now malloc()ed and
 * free()d.
 */
#include "queues.h"
#if defined(__SANITIZE_ADDRESS__)
#define XU_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define XU_ASAN 1
#endif
#endif
#ifndef XU_ASAN
#define XU_ASAN 0
#endif
#define MAXALLOCQUEUEARRAY (XU_ASAN ? 0 : 500)
static struct queue allocqueuearray[500];
static size_t crumbytesinuse;
static size_t crumbytespeak; /* the most since crummemoryresetpeak() */

size_t crummemoryinuse(void) {
    return crumbytesinuse;
}

size_t crummemorypeak(void) {
    return crumbytespeak;
}

void crummemoryresetpeak(void) {
    crumbytespeak = crumbytesinuse;
}

INT *ealloc(/* with tag*/
            unsigned nbytes) {
    size_t units = 1 + (nbytes + TAGSLOTSIZE + sizeof(HEADER) - 1) / sizeof(HEADER);
    size_t need = units * sizeof(HEADER);
    HEADER *h;
    char *ret;

    /* No reaping here: a request may have modified crums, and writing them
       out mid-request is what TODO 2 removed (docs/storage.md).  Memory
       grows during a request; reaptobudget() trims it after the request's
       checkpoint, when reaping only frees.  (This reaped -- writing crums
       out -- whenever memory.crum_budget was exceeded.) */
    if (crummaxbytes > 0 && crumbytesinuse + need > (size_t)crummaxbytes)
        xu_fail(XU_ELIMIT, "crum memory limit (memory.crum_max = %lld bytes) reached",
                crummaxbytes);
    if (units - 1 < MAXALLOCQUEUEARRAY && (ret = (char *)qremove(&allocqueuearray[units - 1]))) {
        h = (HEADER *)ret - 1;
    }
    else {
        if (!(h = malloc(need)))
            gerror("ealloc: out of memory\n");
        h->s.ptr = NULL;
        h->s.size = units;
        ret = (char *)(h + 1);
    }
    crumbytesinuse += need;
    if (crumbytesinuse > crumbytespeak)
        crumbytespeak = crumbytesinuse;
    *(tagtype *)ret = 0;
    return (INT *)(ret + TAGSLOTSIZE);
}

void efree(/* with tag */
           char *ptr) {
    HEADER *h;

    if (*(ptr - TAGSLOTSIZE) == CBCTAG || *(ptr - TAGSLOTSIZE) == CUCTAG) {
        h = (HEADER *)(ptr - TAGSLOTSIZE) - 1;
        crumbytesinuse -= h->s.size * sizeof(HEADER);
        if (h->s.size - 1 < MAXALLOCQUEUEARRAY)
            qpush(&allocqueuearray[h->s.size - 1], (struct queue *)(ptr - TAGSLOTSIZE));
        else
            free(h);
    }
    else {
        free(ptr - TAGSLOTSIZE);
    }
}
void initgrimreaper(void) {
    grimreaper = NULL;
}

/* Reap one crum; FALSE if nothing could be reaped. */
bool grimlyreap(void) {
    typecorecrum *ptr;
    int eh;

    /* Fixed: a recursion counter here could never report a recursive call
       (it was tested after its post-increment) and was decremented only on
       the successful path, so it grew forever.  The reaper is never
       re-entered -- its only caller, ealloc(), does not call it while
       ingrimreaper is set -- so the counter is gone and that is asserted. */
    assert(!ingrimreaper);
    ingrimreaper = TRUE;
    if (!grimreaper) {
        ingrimreaper = FALSE;
        return (FALSE);
    }
    reapnumber = 0;
    timesaroundreaper = 0;
    for (ptr = grimreaper; grimreaper; grimreaper = (typecorecrum *)grimreaper->nextcrum) {
        if (grimreaper == ptr) {
            ++timesaroundreaper;
        }
        if (timesaroundreaper > 10) {
            ingrimreaper = FALSE;
            return (FALSE); /* nothing can be reaped now */
        }
        ++xustats.reapvisits;
        if (grimreaper->reserved) {
            continue;
        }
        if (isreapable(&eh, grimreaper)) {
            ++xustats.reaps;
            reap(grimreaper);
            reapnumber = 0;
            timesaroundreaper = 0;
            ingrimreaper = FALSE;
            return (TRUE);
        }
        else {
            if (eh) {
                /*dump(grimreaper);*/
            }
        }
        ++reapnumber;
        if (grimreaper->age < AGEMAX)
            grimreaper->age++;
    }
    ingrimreaper = FALSE;
    return (FALSE);
}

/*
 * Between requests: once crum memory exceeds memory.crum_budget, free crums
 * until it is within memory.crum_low_water percent of the budget or nothing
 * more can be reaped -- fewer, larger reaps, since the reaper's clock scan
 * costs time in proportion to the crums in memory.  It runs after the
 * request's checkpoint, so every crum is unmodified and reaping only frees
 * memory; a write to enf.enf here aborts (diskwritesforbidden).
 */
void reaptobudget(void) {
    bool forbidden = diskwritesforbidden;
    size_t lowwater = crumbudget / 100 * (size_t)crumlowwater;

    if (!crumbudget || crumbytesinuse <= crumbudget)
        return;
    diskwritesforbidden = TRUE;
    while (crumbytesinuse > lowwater && grimreaper && grimlyreap())
        ;
    diskwritesforbidden = forbidden;
}

bool isreapable(int *fuckinap, typecorecrum *localreaper) {
    register typecorecrum *p;
    typecuc *father;

    *fuckinap = 0;
    if (!localreaper)
        gerror("localreaper NULL\n");
    if (localreaper->age < OLD || localreaper->reserved) {
        *fuckinap = 1;
        return (FALSE);
    }
    /* Nothing in an enfilade whose apex is reserved (an orgl a request is
       using, pinorgl()). */
    for (p = localreaper; p && !p->isapex; p = (typecorecrum *)weakfindfather(p))
        ;
    if (p && p->reserved)
        return (FALSE);

    if (localreaper->isapex) {
        if (localreaper->cenftype != POOM) {
            return (FALSE);
        }
        /* Fixed: an orgl whose granfilade crum is reserved (by a request
           working next to it, e.g. insertseq()) was reaped anyway, and
           orglwritepart2()'s reserve() of that crum aborted ("reserve
           already reserved"; seen with small memory pools). */
        if (localreaper->leftbroorfather && localreaper->leftbroorfather->reserved) {
            return (FALSE);
        }
        if (localreaper->modified) {
            if (!((typecuc *)localreaper)->leftson) {
#if DEBUG_ALLOC
                dump(localreaper);
                fprintf(stderr, "in isreapable modified and no son in apex");
#endif
                return (FALSE);
            }
            for (p = ((typecuc *)localreaper)->leftson; p; p = p->rightbro) {
                if (p->modified) {
                    return (FALSE);
                }

                if (p->age < OLD || p->reserved) {
                    return (FALSE);
                }
                if (p->height > 0 && ((typecuc *)p)->leftson) {
                    return (FALSE);
                }
                if (p->height == 0 && p->cenftype == GRAN &&
                    ((typecbc *)p)->cinfo.infotype == GRANORGL &&
                    ((typecbc *)p)->cinfo.granstuff.orglstuff.orglincore) {
                    return (FALSE);
                }
            }
            return (TRUE);
        }
        else {
            for (p = ((typecuc *)localreaper)->leftson; p; p = p->rightbro) {
                if (p->modified) {
                    return (FALSE);
                }
                if (p->age < OLD || p->reserved) {
                    return (FALSE);
                }
                if (p->height > 0 && ((typecuc *)p)->leftson) {
                    return (FALSE);
                }
                if (p->height == 0 && p->cenftype == GRAN &&
                    ((typecbc *)p)->cinfo.infotype == GRANORGL &&
                    ((typecbc *)p)->cinfo.granstuff.orglstuff.orglincore) {
                    return (FALSE);
                }
            }
            return (TRUE);
        }
    }
    if (!localreaper) {
        gerror("in isreapable localreaper is NULL\n");
    }
    father = weakfindfather(localreaper);
    if (!father) {
#if DEBUG_ALLOC
        fprintf(stderr, "in isreapable no father !! \n");
#endif
        return (FALSE);
    }
    /* Fixed: the sons of a reserved father were reaped (reap() writes and
       frees the whole family, loaffree(father)).  findleftson() reserves a
       father while inloaf() reads its sons, and every son varunpackloaf()
       creates can run the reaper, which ages the sons already read until
       they are OLD and then freed them: the father kept only the sons read
       afterwards.  With a small crum budget the granfilade lost text crums
       (and a later change of the father wrote the loss to disk).  Nothing
       under a reserved father is reaped now. */
    if (father->reserved) {
        return (FALSE);
    }
    if (localreaper->height == 0) {
        if (localreaper->cenftype == GRAN) {
            if (((typecbc *)localreaper)->cinfo.infotype == GRANORGL) {
                if (((typecbc *)localreaper)->cinfo.granstuff.orglstuff.orglincore) {
                    return (FALSE);
                }
            }
        }
        for (p = weakfindleftmostbro(localreaper); p; p = p->rightbro) {
            if (p->age < OLD || p->reserved) {
                return (FALSE);
            }
            if (p->height == 0 && p->cenftype == GRAN &&
                ((typecbc *)p)->cinfo.infotype == GRANORGL &&
                ((typecbc *)p)->cinfo.granstuff.orglstuff.orglincore) {
                return (FALSE);
            }
        }
        return (TRUE);
    }
    else { /* != 0*/
        if (father->modified) {
            for (p = weakfindleftmostbro(localreaper); p; p = p->rightbro) {
                if (p->modified) {
                    return (FALSE);
                }
                if (p->age < OLD || p->reserved) {
                    return (FALSE);
                }
                if (p->height > 0 && ((typecuc *)p)->leftson) {
                    return (FALSE);
                }
            }
            return (TRUE);
        }
        else /* if (!father->modified) */ {
            for (p = weakfindleftmostbro(localreaper); p; p = p->rightbro) {
                if (p->modified) {
                    return (FALSE);
                }
                if (p->age < OLD || p->reserved) {
                    return (FALSE);
                }
                if (p->height > 0 && ((typecuc *)p)->leftson) {
                    return (FALSE);
                }
            }
            return (TRUE);
        }
    }
}

void reap(typecorecrum *localreaper) {
    typecuc *temp;

    if (!localreaper)
        gerror("localreaper NULL0\n");
    ++nreapings;
    if (localreaper->isapex) {
        temp = (typecuc *)localreaper->leftbroorfather;
        grimreaper = grimreaper->nextcrum;
        if (!temp) {
            return;
        }
        orglwrite((typecbc *)temp);
        if (!localreaper)
            gerror("localreaper NULL2\n");
        return;
    }
    temp = weakfindfather(localreaper);
    if (!temp)
        gerror("localreaper doesn't have a father\n");
    if (!temp->leftson) {
        grimreaper = grimreaper->nextcrum;
        return;
    }
    subtreewrite(temp);
}

void testforrejuvinate(register typecorecrum *ptr) {
    if (ptr->reserved) {
        if (!reservnumber)
            gerror("There shouldn't be any more reserved.\n");
        --reservnumber;
    }
}

void funcrejuvinate(/* inner if is testing very useful test */
                    register typecorecrum *ptr) {
    if (ptr->reserved) {
        if (!reservnumber) {
#if DEBUG_ALLOC
            dump(ptr);
#endif
            gerror("There shouldn't be any more reserved.\n");
        }
        --reservnumber;
    }
    ptr->reserved = FALSE;
    ptr->age = NEW;
}

/* protect a crum and its ancestors from being grimly reaped */
void reserve(typecorecrum *ptr) {
#if DEBUG_ALLOC
    foopointer("reserve\n", ptr);
#endif
    if (!ptr->reserved) {
        ++reservnumber;
    }
    else {
        gerror("reserve already reserved \n");
    }
    ptr->reserved = TRUE;
}

void testforreservedness(char *msg) {
    typecorecrum *ptr;
    INT numreserved = 0;
    bool first;

    for (ptr = grimreaper, first = TRUE; ptr && (first ? TRUE : ptr != grimreaper);
         ptr = ptr->nextcrum, first = FALSE)
        if (ptr->reserved) {
            ++numreserved;
            if (TRUE || debug)
                dump(ptr);
        }

    if (numreserved) {
#if DEBUG_ALLOC
        fprintf(stderr,
                "numreserved = %s:  There are %" XU_PRId
                " reserved crums. (reservnumber = %" XU_PRId ")\n",
                msg, numreserved, reservnumber);
#endif
        gerror("This isn't supposed to be the case.\n");
    }
    if (reservnumber) {
#if DEBUG_ALLOC
        fprintf(stderr, "reservnumber = %" XU_PRId "\n", reservnumber);
#endif
        gerror("reservnumber is incorrect.\n");
    }
}

/* assumes crum is disowned */
void subtreefree(typecorecrum *ptr) {
    typecorecrum *p, *right;

    if (!ptr)
        gerror("boom in subtreefree called with ptr == NULL");
    if (ptr->height > 0) {
        for (p = ((typecuc *)ptr)->leftson; p; p = right) {
            right = p->rightbro;
            disown(p);
            subtreefree(p);
        }
    }
    else if (ptr->cenftype == GRAN && ((typecbc *)ptr)->cinfo.infotype == GRANORGL &&
             ((typecbc *)ptr)->cinfo.granstuff.orglstuff.orglincore)
        orglfree(((typecbc *)ptr)->cinfo.granstuff.orglstuff.orglptr);
    freecrum(ptr);
}

void freecrum(typecorecrum *ptr) {
    if (ptr->reserved)
        gerror("freecrum called with RESERVED crum.\n");
    if (grimreaper == ptr) {
        grimreaper = grimreaper->nextcrum;
    }
    if (grimreaper == ptr) {
        grimreaper = NULL;
    }
    ptr->nextcrum->prevcrum = ptr->prevcrum;
    ptr->prevcrum->nextcrum = ptr->nextcrum;
    /*zzz should it decrement usecount here sometimes?*/
    --crumnumber;
    efree((char *)ptr);
}

void loaffree(typecuc *father) {
    typecorecrum *ptr, *next;

    if (father->height <= 0 /* || !father->leftson*/) {
        gerror("bad call\n");
    }
    for (ptr = father->leftson; ptr; ptr = next) {
        next = ptr->rightbro;
        disownnomodify(ptr);
        subtreefree(ptr);
    }
    father->modified = FALSE;
}

/* Fixed: freeing an orgl marked the granfilade modified.  subtreefree()
   disown()s the apex's sons, and disown() calls ivemodified(apex); the apex
   still pointed to its orgl crum in the granfilade (leftbroorfather), so the
   mark climbed from there to the granfilade apex: when the reaper freed an
   unmodified POOM, the granfilade crums above it were rewritten at the next
   checkpoint for nothing and could not be reaped until then.  The apex is
   now detached from its orgl crum first. */
void orglfree(typecuc *ptr) {
    if (!ptr)
        qerror("orglfree called with no orglptr.\n");
    if (!ptr->isapex)
        gerror("Orglfree called with non-fullcrum.\n");
    if (((typecbc *)ptr->leftbroorfather)->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber ==
        DISKPTRNULL)
        qerror("orglfree called with unwritten-out orgl.\n");
    ((typecbc *)ptr->leftbroorfather)->cinfo.granstuff.orglstuff.orglincore = FALSE;
    ((typecbc *)ptr->leftbroorfather)->cinfo.granstuff.orglstuff.orglptr = NULL;
    ptr->leftbroorfather = NULL;
    subtreefree((typecorecrum *)ptr);
}

typecuc *createenf(INT enftype) {
    typecuc *fullcrumptr;
    typecorecrum *ptr;

    fullcrumptr = (typecuc *)createcrum(1, enftype);
    fullcrumptr->cenftype = enftype;
    fullcrumptr->isapex = TRUE;
    fullcrumptr->isleftmost = TRUE;
    adopt(ptr = createcrum(0, enftype), SON, (typecorecrum *)fullcrumptr);
    if (enftype == GRAN) {
        ((typecbc *)ptr)->cinfo.infotype = GRANNULL; /*KLUGE will this work?? */
    }
    ivemodified(ptr);
    return (fullcrumptr);
}

typecorecrum *createcrum(INT crumheight, INT enftype) {
    typecorecrum *ptr;

    ptr = createcruminternal(crumheight, enftype, (typecorecrum *)NULL);
    if (grimreaper) {
        ptr->nextcrum = grimreaper;
        ptr->prevcrum = grimreaper->prevcrum;
        grimreaper->prevcrum->nextcrum = ptr;
        grimreaper->prevcrum = ptr;
    }
    else {
        grimreaper = ptr->nextcrum = ptr->prevcrum = ptr;
    }
    return (ptr);
}

void initcrum(INT crumheight, INT enftype, typecorecrum *ptr) {

    createcruminternal(crumheight, enftype, ptr);
}

typecorecrum *createcruminternal(INT crumheight, INT enftype, typecorecrum *allocated) {
    typecorecrum *ptr;
    unsigned crumsize;

    if (crumheight == 0) {
        switch (enftype) {
            case GRAN:
                crumsize = sizeof(typecbc);
                break;
            case SPAN:
            case POOM:
                crumsize = sizeof(/*typecbc*/ type2dcbc);
                break;
            default:
#if DEBUG_ALLOC
                fprintf(stderr, " enftype = %" XU_PRId "\n", enftype);
#endif
                gerror("createcrum illegal enftype");
                break;
        }
    }
    else {
        crumsize = sizeof(typecuc);
    }
    if (!allocated) {
        ptr = (typecorecrum *)eallocwithtag(crumsize, (tagtype)(crumheight > 0 ? CUCTAG : CBCTAG));
    }
    else {
        ptr = allocated;
    }
    ptr->height = crumheight;
    ptr->isapex = FALSE;
    ptr->cenftype = enftype;
    ptr->modified = TRUE /*FALSE*/;
    ptr->isleftmost = FALSE;
    ptr->age = NEW;
    ptr->reserved = FALSE;
    ptr->leftbroorfather = NULL;
    ptr->rightbro = NULL;
    clear(&ptr->cdsp, sizeof(ptr->cdsp));
    clear(&ptr->cwid, sizeof(ptr->cwid));
    if (crumheight > 0) {
        ((typecuc *)ptr)->numberofsons = 0;
        ((typecuc *)ptr)->leftson = NULL;
        ((typecuc *)ptr)->sonorigin.diskblocknumber = DISKPTRNULL;
    }
    else {
        if (enftype == GRAN) {
            clear(&((typecbc *)ptr)->cinfo, sizeof(((typecbc *)ptr)->cinfo));
            ((typecbc *)ptr)->cinfo.infotype = GRANCLEARLYILLEGALINFO;
        }
        else {
            clear(&((type2dcbc *)ptr)->c2dinfo, sizeof(((type2dcbc *)ptr)->c2dinfo));
        }
    }
    ++crumnumber;
    return (ptr);
}
void initqueues(void) {
    INT i;

    for (i = 0; i < MAXALLOCQUEUEARRAY; i++) {
        qinit(&allocqueuearray[i]);
    }
}
void dumptable(void) {
    INT i;
    INT tmp;
    fprintf(stderr, "dumptable\n");
    for (i = 0; i < MAXALLOCQUEUEARRAY; i++) {
        if (tmp = qlength(&allocqueuearray[i])) {
            fprintf(stderr, "len of %" XU_PRId " = %" XU_PRId "\n", i, tmp);
        }
    }
}
