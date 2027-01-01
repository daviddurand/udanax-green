/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* spanf1.d - Xanadu spanfilade calls */

#include <assert.h>

#include "xanadu.h"
#include "enf.h"
#include "engine.h"
bool insertspanf(typetask *taskptr, typespanf spanfptr, typeisa *isaptr, typesporglset sporglset,
                 INT spantype) {
    typedsp crumorigin;
    typewid crumwidth;
    tumbler lstream, lwidth;
    type2dbottomcruminfo linfo; /*zzz 2dinfo ? fix ? 5/27/84 -----*/
    bool bother = FALSE;

    /* Fixed: the spanfilade key is spantype.isa, one digit longer than the
       document's address, so a document of NPLACES digits could hold no
       content: prefixtumbler() called xu_fail(XU_EOVERFLOW), always in a
       change phase, and the backend aborted -- in CREATENEWVERSION of a
       document of NPLACES - 1 digits, after the version's orgl was
       inserted, while its content was copied, or in a COPY into an empty
       such version.  A document with fewer than 3 places left for its
       content is refused when it is allocated (createorglgr(), granf2.c),
       so isa has at most NPLACES - 3 digits here. */
    /* REVIEW(c17): only when isa is a document (DOCISPAN).  For a link's
       endsets (insertendsetsinspanf(), do2.c) isa is the link's address,
       doc.0.2.N, three digits longer than its home document: in a document
       of NPLACES - 3 digits -- which createorglgr() allows -- the link has
       NPLACES digits and its key NPLACES + 1, so prefixtumbler() fails with
       XU_EOVERFLOW in CREATELINK's change phase, after the link's orgl was
       inserted: an internal error (the engine restarts, code 7, or the
       process aborts) where the request should be refused (code 2) before
       anything changes. */
    prefixtumbler(isaptr, spantype, &crumorigin.dsas[ORGLRANGE]);
    tumblerclear(&crumwidth.dsas[ORGLRANGE]);
    clear(&linfo, sizeof(linfo));
    for (; sporglset; sporglset = (typesporglset)((typeitemheader *)sporglset)->next) {
        if (((typeitemheader *)sporglset)->itemid == ISPANID) {
            movetumbler(&((typeispan *)sporglset)->stream, &lstream);
            movetumbler(&((typeispan *)sporglset)->width, &lwidth);
            movetumbler(isaptr, &linfo.homedoc);
        }
        else if (((typeitemheader *)sporglset)->itemid == SPORGLID) {
            movetumbler(&((typesporgl *)sporglset)->sporglorigin, &lstream);
            movetumbler(&((typesporgl *)sporglset)->sporglwidth, &lwidth);
            movetumbler(&((typesporgl *)sporglset)->sporgladdress, &linfo.homedoc);
        }
        else if (((typeitemheader *)sporglset)->itemid == TEXTID) {
            movetumbler(isaptr, &lstream);

            /*create lwidth out of sporglset->length*/
            tumblerclear(&lwidth);
            /* 0.length: two digits fit in either width */
            if (!tumblersetdigit(&lwidth, 1, (tdigit)((typetext *)sporglset)->length))
                assert(FALSE);
            tumblerjustify(&lwidth);

            movetumbler(isaptr, &linfo.homedoc);
        }
        else
            gerror("insertspanf - bad itemid\n");
        movetumbler(&lstream, &crumorigin.dsas[SPANRANGE]);
        movetumbler(&lwidth, &crumwidth.dsas[SPANRANGE]);
        if (insertnd(taskptr, (typecuc *)spanfptr, &crumorigin, &crumwidth, &linfo, SPANRANGE))
            bother = TRUE;
    }
    if (bother) /* once for all the pieces (insertnd()) */
        recombine((typecuc *)spanfptr);
    return (TRUE);
}

bool findlinksfromtothreesp(typetask *taskptr, typespanf spanfptr, typespecset fromvspecset,
                            typespecset tovspecset, typespecset threevspecset, typeispan *orglrange,
                            typelinkset *linksetptr) {
    /* Initialized only to silence a false positive: each is read only when
       the matching specset is non-NULL, which is when it was set. */
    typesporglset fromsporglset = NULL;
    typesporglset tosporglset = NULL;
    typesporglset threesporglset = NULL;
    typelinkset fromlinkset;
    typelinkset tolinkset;
    typelinkset threelinkset;
    INT olddebug = debug;
#if DEBUG_SPANF
    if (debug) {
        fprintf(stderr, "findlinksfromtothreesp fromset = %p, toset = %p, threeset = %p\n",
                fromvspecset, tovspecset, threevspecset);
    }
#endif
    fromlinkset = tolinkset = threelinkset = NULL;
    if (fromvspecset)
        specset2sporglset(taskptr, fromvspecset, &fromsporglset, NOBERTREQUIRED);
    if (tovspecset)
        specset2sporglset(taskptr, tovspecset, &tosporglset, NOBERTREQUIRED);
    if (threevspecset)
        specset2sporglset(taskptr, threevspecset, &threesporglset, NOBERTREQUIRED);
    if (fromvspecset) {
        sporglset2linkset(taskptr, (typecuc *)spanfptr, fromsporglset, &fromlinkset, orglrange,
                          LINKFROMSPAN);
        if (!fromlinkset) {
            *linksetptr = NULL;
            debug = olddebug;
            return (TRUE);
        }
    }
    if (tovspecset) {
        sporglset2linkset(taskptr, (typecuc *)spanfptr, tosporglset, &tolinkset, orglrange,
                          LINKTOSPAN);
        if (!tolinkset) {
            *linksetptr = NULL;
            debug = olddebug;
            return (TRUE);
        }
    }
    if (threevspecset) {
        sporglset2linkset(taskptr, (typecuc *)spanfptr, threesporglset, &threelinkset, orglrange,
                          LINKTHREESPAN);
        if (!threelinkset) {
            *linksetptr = NULL;
            debug = olddebug;
            return (TRUE);
        }
    }
    intersectlinksets(taskptr, fromlinkset, tolinkset, threelinkset, linksetptr);
    debug = olddebug;
    return (TRUE);
}

bool findnumoflinksfromtothreesp(typetask *taskptr, typespanf spanfptr, typespecset fromvspecset,
                                 typespecset tovspecset, typespecset threevspecset,
                                 typeispan *orglrange, INT *numptr) {
    typelinkset linkset;
    INT n;

    if (!findlinksfromtothreesp(taskptr, spanfptr, fromvspecset, tovspecset, threevspecset,
                                orglrange, &linkset))
        return (FALSE);
    for (n = 0; linkset; linkset = linkset->next, ++n)
        ;
    *numptr = n;
    return (TRUE);
}

/* The first *nptr links of FINDLINKSFROMTOTHREE's (sorted) result whose
   address is greater than *lastlinkisaptr (all if it is zero); *nptr is
   set to how many.
   Fixed: the count was tested only after the first link was taken, so
   asking for N <= 0 links returned one; and a last link that was not in
   the result gave nothing.  Now N <= 0 gives none, and paging goes by
   address, so it continues past a last link that is no longer in the
   result (behaviour changes). */
bool findnextnlinksfromtothreesp(typetask *taskptr, typespecset fromvspecset,
                                 typespecset tovspecset, typespecset threevspecset,
                                 typeispan *orglrangeptr, typeisa *lastlinkisaptr,
                                 typelinkset *nextlinksetptr, INT *nptr) {
    INT n;
    typelinkset linkset;

    *nextlinksetptr = NULL;
    if (!findlinksfromtothreesp(taskptr, xu.enf.spanf, fromvspecset, tovspecset, threevspecset,
                                orglrangeptr, &linkset))
        return (FALSE);
    if (!iszerotumbler(lastlinkisaptr)) {
        while (linkset && tumblercmp(&linkset->address, lastlinkisaptr) != GREATER)
            linkset = linkset->next;
    }
    n = 0;
    if (*nptr > 0) {
        *nextlinksetptr = linkset;
        for (; linkset; linkset = linkset->next) {
            if (++n >= *nptr) {
                linkset->next = NULL;
                break;
            }
        }
    }
    *nptr = n;
    return (TRUE);
}

bool finddocscontainingsp(typetask *taskptr, typespanset ispanset, typelinkset *addresssetptr) {
    tumbler docid;
    typecontext *context, *c;
    typelinkset *headptr;
    typelink document;
    typespan docspace;
#if DEBUG_SPANF
    if (debug) {
        fprintf(stderr, "\nFINDDOCSCONTAININGsp\n");
        fooitemset("", (typeitemset)ispanset);
    }
#endif

    headptr = addresssetptr;
    *addresssetptr = NULL;
    clear(&docspace, sizeof(typespan));
    tumblerincrement(&docspace.stream, 0, DOCISPAN, &docspace.stream);
    tumblerincrement(&docspace.width, 0, 1, &docspace.width);
    tumblertag(&docspace.stream, ROLE_SK); /* all of DOCISPAN (TODO 7) */
    tumblertag(&docspace.width, ROLE_SD);
    for (; ispanset; ispanset = ispanset->next) {
        context = retrieverestricted((typecuc *)xu.enf.spanf, &docspace, ORGLRANGE, ispanset,
                                     SPANRANGE, (typeisa *)NULL);
        for (c = context; c; c = c->nextcontext) {
            movetumbler(&c->totaloffset.dsas[ORGLRANGE], &docid);
            beheadtumbler(&docid, &document.address);
            if (isinlinklist(*headptr, &document.address))
                continue;
            document.itemid = LINKID;
            document.next = NULL;
            addresssetptr = (typelinkset *)onitemlist(taskptr, (typeitem *)&document,
                                                      (typeitemset *)addresssetptr);
        }
        contextfree(context);
    }
#if DEBUG_SPANF
    if (debug)
        fooitemset("", (typeitemset)(*headptr));
#endif

    return (TRUE);
}

/* A copy of *span with item id `itemid`, alone. */
static typespan *copyspan(typetask *taskptr, typespan *span, INT itemid) {
    typespan *new;

    new = (typespan *)taskalloc(taskptr, sizeof(typespan));
    movetumbler(&span->stream, &new->stream);
    movetumbler(&span->width, &new->width);
    new->itemid = (typeitemid)itemid;
    new->next = NULL;
    return (new);
}

/* Add a copy of *span to a span set kept sorted by start, in which spans
   that overlap or touch are merged. */
void addtospanset(typetask *taskptr, typespanset *setptr, typespan *span, INT itemid) {
    typespanset *p;
    typespan *new, *a, *b;
    tumbler aend, bend;

    for (p = setptr; *p && tumblercmp(&(*p)->stream, &span->stream) != GREATER; p = &(*p)->next)
        ;
    new = copyspan(taskptr, span, itemid);
    new->next = *p;
    *p = new;
    for (a = *setptr; a && (b = a->next);) {
        tumbleradd(&a->stream, &a->width, &aend);
        if (tumblercmp(&b->stream, &aend) == GREATER) {
            a = b;
            continue;
        }
        tumbleradd(&b->stream, &b->width, &bend);
        tumblermax(&aend, &bend, &aend);
        tumblersub(&aend, &a->stream, &a->width);
        a->next = b->next;
    }
}

/* The parts of the I-span *q that are in an end of type `spantype` of some
   link: each spanfilade entry of that type overlapping *q, clipped to it. */
static typespanset endhits(typetask *taskptr, typespan *q, INT spantype) {
    typespan space, hit, part;
    typecontext *context, *c;
    typespanset hits = NULL, *tail = &hits;

    clear(&space, sizeof(typespan));
    if (!tumblersetdigit(&space.stream, 0, (tdigit)spantype) || /* 1 .. 4 */
        !tumblersetdigit(&space.width, 0, 1))
        assert(FALSE);
    context = retrieverestricted((typecuc *)xu.enf.spanf, q, SPANRANGE, &space, ORGLRANGE,
                                 (typeisa *)NULL);
    for (c = context; c; c = c->nextcontext) {
        movetumbler(&c->totaloffset.dsas[SPANRANGE], &hit.stream);
        movetumbler(&c->contextwid.dsas[SPANRANGE], &hit.width);
        if (spanintersection(q, &hit, &part)) {
            *tail = copyspan(taskptr, &part, ISPANID);
            tail = &(*tail)->next;
        }
    }
    contextfree(context);
    return (hits);
}

/* The end set of type `spantype` of the content of `specset`: the parts of
   that content that are in such an end of some link.  Each part is clipped
   to the I-spans asked about; for a V-spec it is given as V-spans of its
   document, within the V-spans asked about (the content may be at other
   places in the document too), and for an I-span item as I-spans.  One
   V-spec per document, in the order the documents first appear, then the
   I-spans; spans sorted and merged. */
static bool endsetofspecset(typetask *taskptr, typespecset specset, INT spantype,
                            typespecset *resultptr) {
    typevspec *vspecs = NULL, *spec, **specptr;
    typespanset ispans = NULL;
    typespanset qs, hits, ws;
    typespan *v, *q, *h, *w, vone, qone, hone, part;
    typeorgl orgl;

    for (; specset; specset = (typespecset)((typeitemheader *)specset)->next) {
        if (((typeitemheader *)specset)->itemid == ISPANID) {
            qone = *(typespan *)specset;
            qone.next = NULL;
            for (h = endhits(taskptr, &qone, spantype); h; h = h->next)
                addtospanset(taskptr, &ispans, h, ISPANID);
            continue;
        }
        if (((typeitemheader *)specset)->itemid != VSPECID)
            continue;
        orgl = requireorgl(taskptr, &((typevspec *)specset)->docisa, NOBERTREQUIRED, "document");
        for (specptr = &vspecs; *specptr; specptr = &(*specptr)->next) {
            if (tumblereq(&(*specptr)->docisa, &((typevspec *)specset)->docisa))
                break;
        }
        if (!*specptr) {
            spec = (typevspec *)taskalloc(taskptr, sizeof(typevspec));
            spec->itemid = VSPECID;
            spec->next = NULL;
            movetumbler(&((typevspec *)specset)->docisa, &spec->docisa);
            spec->vspanset = NULL;
            *specptr = spec;
        }
        spec = *specptr;
        /* One span at a time: the conversions follow ->next. */
        for (v = ((typevspec *)specset)->vspanset; v; v = v->next) {
            vone = *v;
            vone.next = NULL;
            qs = NULL;
            (void)vspanset2ispanset(taskptr, orgl, &vone, &qs);
            for (q = qs; q; q = q->next) {
                qone = *q;
                qone.next = NULL;
                hits = endhits(taskptr, &qone, spantype);
                for (h = hits; h; h = h->next) {
                    hone = *h;
                    hone.next = NULL;
                    ws = NULL;
                    (void)ispan2vspanset(taskptr, orgl, &hone, &ws);
                    for (w = ws; w; w = w->next) {
                        if (spanintersection(w, &vone, &part))
                            addtospanset(taskptr, &spec->vspanset, &part, VSPANID);
                    }
                }
            }
        }
    }
    for (specptr = &vspecs; *specptr;) { /* drop documents with no part */
        if ((*specptr)->vspanset)
            specptr = &(*specptr)->next;
        else
            *specptr = (*specptr)->next;
    }
    *specptr = (typevspec *)ispans;
    *resultptr = (typespecset)vspecs;
    return (TRUE);
}

/* RETRIEVEENDSETS: the from-, to- and three-sets of the content of
   `specset` (endsetofspecset()).
   Fixed: every result was converted through, and labelled with, the FIRST
   spec's document (and an I-span item's stream was read as that document
   through the union), so the parts in other documents came out empty or
   in the wrong document; the parts were the whole spanfilade entries, so
   one per link, repeated and not clipped to what was asked about.  Now
   each part is clipped to the content asked about and reported in the
   query's own documents, one V-spec per document (behaviour change). */
bool retrieveendsetsfromspanf(typetask *taskptr, typespecset specset, typespecset *fromsetptr,
                              typespecset *tosetptr, typespecset *threesetptr) {
#if DEBUG_SPANF
    if (debug) {
        fprintf(stderr, "retrieveendsetsfromspanf\n");
        fooitemset("", (typeitemset)specset);
    }
#endif
    return (endsetofspecset(taskptr, specset, LINKFROMSPAN, fromsetptr) &&
            endsetofspecset(taskptr, specset, LINKTOSPAN, tosetptr) &&
            (!threesetptr || endsetofspecset(taskptr, specset, LINKTHREESPAN, threesetptr)));
}
