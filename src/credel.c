/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* credel.d -  enfilade creation and deletion routines */
#define NEWALLOC
#include "xanadu.h"
#include "settings.h"
#include "enf.h"
#include "reap.h"
#include "alloc.h"

static void grabmorecore(size_t minbytes);

typecorecrum *grimreaper;
INT ingrimreaper = FALSE;
static INT reaplevel = 0;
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

INT *ealloc(/* with tag*/
            unsigned nbytes) {
    char *ret;
    /*fprintf(stderr,"ealloc called with %d\n",nbytes);*/
    for (;;) {
        if (ret = allocfromqueue(nbytes + TAGSLOTSIZE)) {
            ret += TAGSLOTSIZE;
            return (INT *)ret;
        }
        ret = (char *)falloc(nbytes + TAGSLOTSIZE);

        if (ret) {
            *(tagtype *)ret = 0;
            return (INT *)(ret + TAGSLOTSIZE);
        }
        /* Fixed: when grimreaper was NULL this grabbed more core but still fell
           through to grimlyreap(), which calls gerror("nothing to reap!") and
           aborts.  With nothing to reap, more core is the only way out: grab
           at least enough for this request (an incrementalallocsize chunk
           could be smaller) and try again. */
        if (grimreaper == NULL) {
            grabmorecore((size_t)nbytes + TAGSLOTSIZE + 2 * sizeof(HEADER));
            continue;
        }
        grimlyreap();
    }
    return NULL;
}

void efree(/* with tag */
           char *ptr) {

    if (*(ptr - TAGSLOTSIZE) == CBCTAG || *(ptr - TAGSLOTSIZE) == CUCTAG) {
#ifdef NEWALLOC
        freetoqueue(ptr - TAGSLOTSIZE);
#else
        ffree(ptr - TAGSLOTSIZE);
#endif
    }
    else {
        free(ptr - TAGSLOTSIZE);
    }
}
void initgrimreaper(void) {
    grimreaper = NULL;
}

void grimlyreap(void) {
    typecorecrum *ptr;
    int eh;

    ingrimreaper = TRUE;
    /* REVIEW(c17): several problems with this block.  (1) After the
       post-increment reaplevel is >= 2 whenever the outer test is true, so the
       "Recursive grimreaper call" message can never print.  (2) reaplevel
       is decremented only on the successful reap path, so every other exit
       leaks a level and it grows forever.
       Fixed: without the debug output (formerly a DISTRIBUTION build) the
       inner if disappeared and "if (!grimreaper)" below became the body of
       "if (reaplevel++)"; the outer if now has braces. */
    if (reaplevel++) {
#if DEBUG_ALLOC
        if (reaplevel == 1) {
            fprintf(stderr, "Recursive grimreaper call.\n");
        }
#endif
    }
    if (!grimreaper)
        gerror("nothing to reap!\n");
    reapnumber = 0;
    timesaroundreaper = 0;
    for (ptr = grimreaper; grimreaper; grimreaper = (typecorecrum *)grimreaper->nextcrum) {
        if (grimreaper == ptr) {
            ++timesaroundreaper;
        }
        if (timesaroundreaper > 10) {
            fprintf(stderr, "urk in grimlyreap\n");
            /*lookatalloc();*/
            xgrabmorecore();
            break;
        }
        if (grimreaper->reserved) {
            continue;
        }
        if (isreapable(&eh, grimreaper)) {
            reap(grimreaper);
            reapnumber = 0;
            timesaroundreaper = 0;
            --reaplevel;
            break;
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
#include "queues.h"
#include "alloc.h"
#define MAXALLOCQUEUEARRAY 500
static struct queue allocqueuearray[MAXALLOCQUEUEARRAY];

void initqueues(void) {
    INT i;
    INT num;
    INT j;
    for (i = 0; i < MAXALLOCQUEUEARRAY; i++) {
        qinit(&allocqueuearray[i]);
    }
#ifdef NEWALLOC
    num = allocsize / 3;
#else
    num = 0;
#endif
    for (j = 0; j < num;
         j += sizeof(typecuc) + sizeof(typecbc) + sizeof(type2dcbc) + 3 * TAGSLOTSIZE) {
        qpush(
            &allocqueuearray[(sizeof(typecuc) + TAGSLOTSIZE + sizeof(HEADER) - 1) / sizeof(HEADER)],
            (struct queue *)(falloc(sizeof(typecuc) + TAGSLOTSIZE)));
        qpush(
            &allocqueuearray[(sizeof(typecbc) + TAGSLOTSIZE + sizeof(HEADER) - 1) / sizeof(HEADER)],
            (struct queue *)(falloc(sizeof(typecbc) + TAGSLOTSIZE)));
        qpush(&allocqueuearray[(sizeof(type2dcbc) + TAGSLOTSIZE + sizeof(HEADER) - 1) /
                               sizeof(HEADER)],
              (struct queue *)(falloc(sizeof(type2dcbc) + TAGSLOTSIZE)));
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
char *allocfromqueue(INT n) {
    /*fprintf(stderr,"allocfromqueue called with %x %d\n",n,((n+sizeof(HEADER) -1)/sizeof(HEADER)));*/
    return ((char *)qremove(&allocqueuearray[((n + sizeof(HEADER) - 1) / sizeof(HEADER))]));
}

void freetoqueue(char *ptr) {
    INT n;
    /* back before the tag is the sizeof the block in align uints includint the
     header  */
    /*dumptable();*/
    n = ((HEADER *)(ptr - sizeof(HEADER)))->s.size - 1;
    /*fprintf(stderr,"freetoqueue called with %x n = %d\n",ptr,n);*/
    qpush(&allocqueuearray[n], (struct queue *)ptr);

    /*dumptable();*/
}

void xgrabmorecore(void) {
    grabmorecore(4 * sizeof(HEADER) + sizeof(type2dcbc));
}

/* Add a chunk of at least minbytes (and of incrementalallocsize if that is
   more) to falloc()'s free list. */
static void grabmorecore(size_t minbytes) {
    char *tmp;
    size_t nunits;

    size_t want = minbytes, room;

    if (incrementalallocsize > 0 && (size_t)incrementalallocsize > want)
        want = (size_t)incrementalallocsize;
    /* memory.pool_max (settings.c): grow by less if that is all the room
       left, and fail the request (XU_ELIMIT) if not even minbytes fit. */
    if (poolmaxbytes > 0) {
        room = (size_t)poolmaxbytes > arenabytes() ? (size_t)poolmaxbytes - arenabytes() : 0;
        if (room < minbytes + sizeof(HEADER))
            xu_fail(XU_ELIMIT, "memory pool limit (memory.pool_max = %lld bytes) reached",
                    poolmaxbytes);
        if (want > room - sizeof(HEADER))
            want = room - sizeof(HEADER);
    }
    minbytes = want;
    /* Fixed: the size was rounded UP to whole HEADER units, so if
       incrementalallocsize (settable from the rc file) was not a multiple of
       sizeof(HEADER) the free list claimed up to sizeof(HEADER)-1 bytes past
       the end of the malloc'd block (heap overrun).  The chunk is now a whole
       number of units, all of them allocated.
       Fixed: these extra chunks lay outside zzallocbot..zzalloctop, so
       checkalloc() never saw them; they are now registered as arenas
       (alloc.c), which checkalloc() and ffree()'s check use. */
    nunits = (minbytes + sizeof(HEADER) - 1) / sizeof(HEADER);
    if (nunits < 2)
        nunits = 2;
    tmp = (char *)malloc(nunits * sizeof(HEADER));
    if (!tmp) {
        gerror("no more memory in xgrabmorecore\n");
    }
    ((HEADER *)tmp)->s.size = (unsigned)nunits;
    registerarena(tmp, nunits * sizeof(HEADER));
    ffree(tmp + sizeof(HEADER));
    fprintf(stderr, "xgrabmorecore got another %zu\n", nunits * sizeof(HEADER));
}
