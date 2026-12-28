/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/*
 *      testenf.c -- a file of functions written to test
 *      Two dimensional enfilades
 *      created 79/11/12
 *      modified as intest.c to test
 *      2d, Span and Gran enfilades
 *      on 80/10/12
 */

#include <fcntl.h>
#include <unistd.h>
#include "xanadu.h"
#include "enf.h"
#include "coredisk.h"

void foo(char *msg) {
    if (debug)
        fputs(msg, stderr);
}

void foospan(char *msg, typespan *span) {
    if (debug) {
        fputs(msg, stderr);
        dumpspan(span);
    }
}

void foospanset(char *msg, typespan *spanset) {
    if (debug) {
        fputs(msg, stderr);
        if (!spanset) {
            fprintf(stderr, "null spanset\n");
        }
        else {
            for (; spanset; spanset = spanset->next) {
                dumpspan(spanset);
            }
        }
    }
}

void foocrum(char *msg, typecorecrum *crumptr) {
    if (debug) {
        fputs(msg, stderr);
        dump(crumptr);
    }
}

void foopointer(char *msg, const void *ptr) {
    if (debug)
        fprintf(stderr, "%s %p\n", msg, ptr);
}

void foodec(char *msg, INT num) {
    if (debug)
        fprintf(stderr, "%s %" XU_PRId "\n", msg, num);
}

void foocontext(char *msg, typecontext *context) {
    if (debug) {
        fputs(msg, stderr);
        dumpcontext(context);
    }
}

void foocontextlist(char *msg, typecontext *context) {
    if (debug) {
        fputs(msg, stderr);
        dumpcontextlist(context);
    }
}

void fooitemset(char *msg, typeitemset iptr) {
    if (debug) {
        fputs(msg, stderr);
        dumpitemset(iptr);
    }
}

void fooitem(char *msg, typeitem *iptr) {
    if (debug) {
        fputs(msg, stderr);
        dumpitem(iptr);
        fprintf(stderr, "\n");
    }
}

void footumbler(char *msg, tumbler *tptr) {
    if (debug) {
        fputs(msg, stderr);
        if (tptr)
            puttumbler(stderr, tptr);
        else
            fprintf(stderr, "NULL");
        fprintf(stderr, "\n");
    }
}

void foodsp(char *msg, typedsp *dptr, INT enftype) {
    if (debug) {
        fputs(msg, stderr);
        if (dptr)
            dumpdsp(dptr, enftype);
        else
            fprintf(stderr, "NULL");
        fprintf(stderr, "\n");
    }
}

/* pass this the fullcrum to dump the entire (incore) enfilade */
void dumpsubtree(typecuc *father) {
    typecorecrum *ptr;

    if (father->cenftype == POOM) {
        dumppoomwisps((typecorecrum *)father);
        return;
    }
    dump((typecorecrum *)father);
    if (father->height <= 0)
        return;
    for (ptr = father->leftson; ptr; ptr = ptr->rightbro)
        dumpsubtree((typecuc *)ptr);
}
void dumpwholesubtree(typecuc *father) {
    typecorecrum *ptr;
    fprintf(stderr, "dump whole subtree");

    if (father->cenftype == POOM) {
        dumppoomwisps((typecorecrum *)father);
        return;
    }
    dump((typecorecrum *)father);
    if (father->height <= 0)
        return;
    for (ptr = findleftson(father); ptr; ptr = findrightbro(ptr))
        dumpwholesubtree((typecuc *)ptr);
}

void assertspecisstring(typespecset specptr, char *string) {
    typetask taskfoo;
    typevstuffset vstuffset = NULL;
    INT savedebug;
    fprintf(stderr, "assertspecisstring entering \n");
    savedebug = debug;
    inittask(&taskfoo);
    doretrievev(&taskfoo, specptr, &vstuffset);
    /* Fixed: doretrievev()'s result was ignored and vstuffset could be
       uninitialized or NULL; the text is printed with an explicit length
       because typetext.string is not NUL-terminated. */
    if (vstuffset)
        fprintf(stderr, "in assertspecisstring string2 =%.*s %" XU_PRId "\n",
                (int)vstuffset->xxxtext.length, vstuffset->xxxtext.string,
                vstuffset->xxxtext.length);
    tfree(&taskfoo);
    debug = savedebug;
    fprintf(stderr, "assertspecisstring leaving \n");
}

/*
 * Consistency checks of the enfilades (CHECK_ENF call sites; docs/TODO.md
 * item 11).  They look only at what is in core (leftson / rightbro, never
 * findleftson(), which would read sons from disk and rejuvenate them), do
 * not change anything, and gerror() with a dump when something is wrong;
 * otherwise they return TRUE (asserttreeisok()) or 0 (check()).
 */

/* Fixed: this started with "return (TRUE);", so the whole check was off;
   it now checks the whole enfilade that ptr belongs to. */
bool asserttreeisok(typecorecrum *ptr) {
    if (!ptr)
        gerror("asserttreeisok: NULL\n");
    while (!isfullcrum(ptr))
        ptr = (typecorecrum *)findfather(ptr);
    assertsubtreeisok(ptr);
    return (TRUE);
}

/*
 * The kinds of an enfilade dimension's points (grasps and reaches) and
 * widths (docs/tumblers.md section 3): GRAN WIDTH: I-addresses; POOM I:
 * I-addresses, V: V-positions of at most two digits (subspace.position:
 * insertion points have two, vpositionarg()); SPAN ORGLRANGE: span keys,
 * SPANRANGE: I-addresses.  Widths are displacements of the same space, not
 * negative.
 */
static bool isvalidpointof(INT enftype, INT index, tumbler *t) {
    if (enftype == POOM && index == V)
        return (isvalidvposition(t) && tumblerlength(t) <= 2);
    if (enftype == SPAN && index == ORGLRANGE)
        return (isvalidspankey(t));
    return (isvalidiaddress(t));
}

static bool isvalidwidthof(INT enftype, INT index, tumbler *t) {
    if (t->sign)
        return (FALSE);
    if (enftype == POOM && index == V)
        return (isvalidvdisplacement(t));
    return (isvalididisplacement(t));
}

/*
 * assertpointsareok(ptr, offset) -- for ptr and its sons in core: its
 * widths, and its grasp (offset + cdsp; in the granfilade, whose dsps are
 * not stored, offset itself) and reach (grasp + cwid) in every dimension,
 * are of their dimension's kinds.  offset is the sum of the dsps above
 * ptr; zero for the full crum.  gerror() with a dump otherwise.
 */
static void assertpointsareok(typecorecrum *ptr, typedsp *offset) {
    typecorecrum *son;
    typedsp grasp, reach, sonoffset;
    INT i, n, dim = 0, enftype = ptr->cenftype;
    const char *wrong = NULL;
    tumbler *bad = NULL;

    n = widsize(enftype);
    if (enftype == GRAN)
        movewisp(offset, &grasp);
    else
        dspadd(offset, &ptr->cdsp, &grasp, enftype);
    for (i = 0; i < n && !bad; ++i) {
        dim = i;
        if (!isvalidwidthof(enftype, i, &ptr->cwid.dsas[i])) {
            wrong = "width";
            bad = &ptr->cwid.dsas[i];
            break;
        }
        tumbleradd(&grasp.dsas[i], &ptr->cwid.dsas[i], &reach.dsas[i]);
        if (!isvalidpointof(enftype, i, &grasp.dsas[i])) {
            wrong = "grasp";
            bad = &grasp.dsas[i];
        }
        else if (!isvalidpointof(enftype, i, &reach.dsas[i])) {
            wrong = "reach";
            bad = &reach.dsas[i];
        }
    }
    if (bad) {
#if DEBUG_ENF
        dump(ptr);
        dumpwholetree(ptr);
#endif
        fprintf(stderr, "a crum's %s in dimension %" XU_PRId " is not of its kind: ", wrong, dim);
        printtumbler(stderr, bad);
        fprintf(stderr, "\n");
        gerror("assertpointsareok: a point or width of the wrong kind\n");
    }
    if (ptr->height == 0)
        return;
    movewisp(&grasp, &sonoffset);
    for (son = ((typecuc *)ptr)->leftson; son; son = son->rightbro) {
        assertpointsareok(son, &sonoffset);
        if (enftype == GRAN)
            tumbleradd(&sonoffset.dsas[WIDTH], &son->cwid.dsas[WIDTH], &sonoffset.dsas[WIDTH]);
    }
}

void assertsubtreeisok(typecorecrum *ptr) {
    typecorecrum *son;
    typedsp zero;

    if (!ptr) {
        gerror("assertsubtreeok failed null ptr\n");
    }
    if (isfullcrum(ptr)) { /* points are absolute from the full crum down */
        clear(&zero, sizeof(zero));
        assertpointsareok(ptr, &zero);
    }
    assertwidsarepositive(ptr);
    if (!reservnumber) {
        if (ptr->reserved) {
            dump(ptr);
            gerror("incorrect reserved in assertsubtreeisok");
        }
    }
    if (ptr->height == 0) {
        /* POOM bottom crum: as many atoms as positions (docs/tumblers.md
           section 7: the last digits of its I- and V-widths are equal). */
        if (ptr->cenftype == POOM &&
            lastdigitintumbler(&ptr->cwid.dsas[I]) != lastdigitintumbler(&ptr->cwid.dsas[V])) {
            dump(ptr);
            gerror("POOM crum: I-width and V-width count differently\n");
        }
        return;
    }
    assertsonswispmatchesfather((typecuc *)ptr);
    for (son = ((typecuc *)ptr)->leftson /* findleftson//getleftson//(ptr)*/; son;
         son = son->rightbro) {
        assertsubtreeisok(son);
    }
}

/*
 * wispmatchessons(father) -- whether father's wid is what its sons in core
 * make it (and, for POOM and SPAN, whether the sons' dsps are normalized:
 * their minimum is zero), and whether numberofsons counts them.  Without
 * side effects (setwisp() computes the same but changes the crums).
 * Returns TRUE if the sons are not in core.
 */
static bool wispmatchessons(typecuc *father) {
    typecorecrum *son;
    typewid sum, reach;
    typedsp mindsp;
    INT n = 0, enftype = father->cenftype;

    if (!father->leftson)
        return (TRUE);
    clear(&sum, sizeof(sum));
    for (son = father->leftson; son; son = son->rightbro) {
        if (enftype == GRAN) {
            lockadd(sum.dsas, son->cwid.dsas, sum.dsas, (unsigned)widsize(GRAN));
        }
        else {
            if (n == 0)
                movewisp(&son->cdsp, &mindsp);
            else
                lockmin(mindsp.dsas, son->cdsp.dsas, mindsp.dsas, (unsigned)dspsize(enftype));
            lockadd(son->cdsp.dsas, son->cwid.dsas, reach.dsas, (unsigned)widsize(enftype));
            lockmax(sum.dsas, reach.dsas, sum.dsas, (unsigned)widsize(enftype));
        }
        ++n;
    }
    if (n != father->numberofsons) {
        fprintf(stderr, "numberofsons is %" XU_PRId " but %" XU_PRId " sons are in core\n",
                father->numberofsons, n);
        return (FALSE);
    }
    if (enftype != GRAN && !iszerolock(mindsp.dsas, (unsigned)dspsize(enftype))) {
        fprintf(stderr, "the sons' dsps are not normalized (minimum not zero)\n");
        return (FALSE);
    }
    if (!lockeq(sum.dsas, father->cwid.dsas, (unsigned)widsize(enftype))) {
        fprintf(stderr, "the father's wid is not what its sons make it\n");
        return (FALSE);
    }
    return (TRUE);
}

/* Fixed: this called setwisp(), which changes the father and its sons'
   dsps, so a check run "repaired" the tree it was checking (and a
   mismatch it found was already gone in the dump). */
void assertsonswispmatchesfather(typecuc *father) {
    if (father->numberofsons == 0) {
        if (father->sonorigin.diskblocknumber != DISKPTRNULL) {
            return;
        }
        fprintf(stderr, "zerosons in assert\n");
        return;
    }
    if (!wispmatchessons(father)) {
        fprintf(stderr, "assert wisp matched father failed \n");
        dump((typecorecrum *)father);
        dumpwholetree((typecorecrum *)father);
        gerror("father didn't match sons wid and disp\n");
    }
}
void assertwidsarepositive(typecorecrum *ptr) {
    INT nstreams, i;
    INT enftype;
    enftype = ptr->cenftype;

    if (enftype == GRAN)
        return;
    nstreams = widsize(enftype);
    for (i = 0; i < nstreams; ++i) {
        tumblercheckptr(&(ptr->cwid.dsas[i]), (INT *)ptr);
    }
    nstreams = dspsize(enftype);
    for (i = 0; i < nstreams; ++i) {
        tumblercheckptr(&(ptr->cdsp.dsas[i]), (INT *)ptr);
    }
}

void dumpwholetree(typecorecrum *ptr) {
    fprintf(stderr, "dump whole tree\n");
    for (; !isfullcrum(ptr); ptr = (typecorecrum *)findfather(ptr))
        ;
    dumpwholesubtree((typecuc *)ptr);
}

/* Fixed: this and check() started with "return (0);". */
int checkwholesubtree(typecuc *father) {
    typecorecrum *ptr;
    if (!father)
        return (0);
    if (check(father)) {
        fprintf(stderr, "found something bad in checkwholesubtree\n");
        dumpsubtree(father);

        return (1);
    }
    if (father->height <= 0)
        return (0);
    for (ptr = father->leftson; ptr; ptr = ptr->rightbro)
        if (checkwholesubtree((typecuc *)ptr))
            return (1);
    return (0);
}

/* check(ptr): a modified crum whose sons are neither in core nor on disk
   has lost them.  (Modified with its sons on disk is fine: e.g. its own
   wid changed after they were written out; the writer reads them back.) */
int check(typecuc *ptr) {
    if (ptr->height == 0) {
        return (0);
    }
    if (ptr->leftson == NULL && ptr->sonorigin.diskblocknumber == DISKPTRNULL && ptr->modified) {
        dump((typecorecrum *)ptr);
        gerror("in check\n");
    }
    else {
        return (0);
    }
    gerror("check: can't get ther\n");
    return (0);
}
/* dump a core crum */
void dump(typecorecrum *ptr) {
    fprintf(stderr, "\n");
    dumphedr(ptr);
    if (ptr->height) {
        fprintf(stderr, "sonorigin = %" XU_PRIx "  leftson = %p  #sons = %" XU_PRIx "\n",
                ((typecuc *)ptr)->sonorigin.diskblocknumber, ((typecuc *)ptr)->leftson,
                ((typecuc *)ptr)->numberofsons);
    }
    else {
        dumpinfo(&((typecbc *)ptr)->cinfo, ptr->cenftype);
    }
}

/* dump a corecrumhedr */
void dumphedr(typecorecrumhedr *ptr) {
    char *temp;
    char *full;

    switch (ptr->cenftype) {
        case GRAN:
            temp = "GRAN";
            break;
        case SPAN:
            temp = "SPAN";
            break;
        case POOM:
            temp = "POOM";
            break;
        default:
            temp = "bad enftype";
            fprintf(stderr, " %d ", ptr->cenftype);
            break;
    }
    full = (ptr->isapex ? "full" : "");
    fprintf(stderr, "%s %scrum core location = %p\n", temp, full, ptr);
    fprintf(stderr, "height = %x nextcrum = %p  modified = %x\n", ptr->height, ptr->nextcrum,
            ptr->modified);
    fprintf(stderr, "%s ", ptr->reserved ? " reserved" : "");
    fprintf(stderr, "isleftmost = %x leftbro = %p rightbro = %p\n", ptr->isleftmost,
            ptr->leftbroorfather, ptr->rightbro);
    dumpdsp(&ptr->cdsp, ptr->cenftype);
    dumpwid(&ptr->cwid, ptr->cenftype);
}

void dumpwid(typewid *widptr, INT enftype) {
    INT i, nstreams;

    nstreams = widsize(enftype);
    fprintf(stderr, "wid = < ");
    for (i = 0; i < nstreams; ++i) {
        if (i > 0)
            fprintf(stderr, " , ");
        puttumbler(stderr, &widptr->dsas[i]);
    }
    fprintf(stderr, " >\n");
}

void dumpdsp(typewid *dspptr, INT enftype) {
    INT i, nstreams;

    nstreams = dspsize(enftype);
    fprintf(stderr, "dsp = < ");
    for (i = 0; i < nstreams; ++i) {
        if (i > 0)
            fprintf(stderr, " , ");
        puttumbler(stderr, &dspptr->dsas[i]);
    }
    fprintf(stderr, " >\n");
}

void dumpinfo(typegranbottomcruminfo *infoptr, INT enftype) {
    if (enftype == GRAN) {
        switch (infoptr->infotype) {
            case GRANTEXT:
                /* Fixed: textstring is length-counted (textlength), not
                   NUL-terminated, but was printed with %s, which over-read
                   (past the array when full). */
                fprintf(stderr, "text:  %.*s\n",
                        (int)min(infoptr->granstuff.textstuff.textlength, GRANTEXTLENGTH),
                        infoptr->granstuff.textstuff.textstring);
                break;
            case GRANORGL:
                /* Fixed: passed the whole typediskloafptr struct to %x. */
                fprintf(stderr, " apex sons in block %" XU_PRId ", ",
                        infoptr->granstuff.orglstuff.apex
                            ? infoptr->granstuff.orglstuff.apex->sonorigin.diskblocknumber
                            : (INT)DISKPTRNULL);
                fprintf(stderr, "orgl %p\n ", infoptr->granstuff.orglstuff.orglptr);
                break;
            case GRANNULL:
                fprintf(stderr, "GRANNULL info\n");
                break;
            default:
                fprintf(stderr, "empty infotype: %" XU_PRId "\n", infoptr->infotype);
                gerror("bad in dumpinfo \n");
                break;
        }
    }
    else {
        fprintf(stderr, "home document: ");
        puttumbler(stderr, &((type2dbottomcruminfo *)infoptr)->homedoc);
        fprintf(stderr, "\n");
    }
}

/*
 * printtumbler(f, t) -- write t to f in the notation of docs/tumblers.md
 * (sign, leading "0." per zero level, digits: "-0.3", "1.1.0.1"), for
 * debugging output.  puttumbler() writes the FEBE wire form, which has no
 * sign; a tumbler that is not normalized is shown raw as "<sign exp:digits>".
 */
void printtumbler(FILE *f, const tumbler *t) {
    INT i, last;

    for (last = NPLACES - 1; last > 0 && t->mantissa[last] == 0; --last)
        ;
    if (t->exp > 0 || (t->mantissa[0] == 0 && (last > 0 || t->exp != 0))) {
        fprintf(f, "<%s%d:", t->sign ? "-" : "", (int)t->exp);
        for (i = 0; i < NPLACES; ++i)
            fprintf(f, "%s%" XU_PRIu, i ? "." : "", (UINT)t->mantissa[i]);
        fprintf(f, ">");
        return;
    }
    if (t->sign)
        fprintf(f, "-");
    for (i = t->exp; i < 0; ++i)
        fprintf(f, "0.");
    for (i = 0; i <= last; ++i)
        fprintf(f, "%s%" XU_PRIu, i ? "." : "", (UINT)t->mantissa[i]);
}

void dumptumbler(tumbler *tumblerptr) {
    INT i;
    if (!tumblerptr) {
        fprintf(stderr, "NULL POINTER TO TUMBLER");
        return;
    }

    if (!debug)
        puttumbler(stderr, tumblerptr);
    else {
        fprintf(stderr, " %d | ", tumblerptr->sign);
        fprintf(stderr, "%d | ", tumblerptr->exp);
        for (i = 0; i < NPLACES; ++i)
            fprintf(stderr, "%" XU_PRId " ", tumblerptr->mantissa[i]);
        if (tumblerptr->exp > 0) {
            fprintf(stderr,
                    "in dumptumbler exponent positive i.e. negative number of leading zeros!\n");
            gerror("dumptumbler");
        }
    }
}

void displaycutspm(typeknives *knivesptr) {
    INT i;

    fprintf(stderr, "%" XU_PRIx " cuts:", knivesptr->nblades);
    for (i = 0; i < knivesptr->nblades; ++i) {
        fprintf(stderr, "\n       ");
        puttumbler(stderr, &knivesptr->blades[i]);
    }
    fprintf(stderr, "\n");
}

void examine(typetask *taskptr) {
    char c;

    prompt(taskptr, "\nspanf (s), orgl (o) or istream (i) ? ");
    c = getc(taskptr->inp);
    if (c != '\n')
        getc(taskptr->inp);
    fprintf(stderr, "\n");
    switch (c) {
        case 'i':
            showistream((typecuc *)granf);
            break;
        case 's':
            showspanf((typecuc *)spanf);
            break;

        case 'o':
            showorgl(taskptr);
            break;

        default:
            return;
    }
}

void showorgl(typetask *taskptr) {
    typeorgl orgl = NULL;
    typeisa orglisa;

    prompt(taskptr, "orgl isa => ");
    if (!(gettumbler(taskptr, &orglisa) && findorgl(taskptr, granf, &orglisa, &orgl, READBERT))) {
        fprintf(taskptr->errp, "\nnot found\n");
    }
    else {
        showsubtree((typecorecrum *)orgl);
    }
}

void showsubtree(typecorecrum *father) {
    dumpwholesubtree((typecuc *)father);
}

void showistream(typecuc *granfptr) {
    dumpistreamgr(granfptr);
}

void showspanf(typecuc *spanfptr) {
    typedsp offset;
    INT enfheight;

    clear(&offset, sizeof(typedsp));
    enfheight = spanfptr->height;
    fprintf(stderr, "\n");
    doshowspanf((typecorecrum *)spanfptr, &offset, enfheight);
}

void doshowspanf(typecorecrum *crumptr, typedsp *offsetptr, INT enfheight) {
    typecorecrum *ptr;
    typedsp loffset;
    showspanfcrum(crumptr, offsetptr, enfheight);
    if (crumptr->height <= 0)
        return;
    dspadd(offsetptr, &crumptr->cdsp, &loffset, crumptr->cenftype);
    for (ptr = findleftson((typecuc *)crumptr); ptr; ptr = ptr->rightbro)
        doshowspanf(ptr, &loffset, enfheight);
}

void showspanfcrum(typecorecrum *crumptr, typedsp *offsetptr, INT enfheight) {
    INT depth;
    typedsp lstream;

    for (depth = enfheight - crumptr->height; depth--;)
        fprintf(stderr, "  ");
    fprintf(stderr, "[");
    dspadd(offsetptr, &crumptr->cdsp, &lstream, crumptr->cenftype);
    puttumbler(stderr, &lstream.dsas[SPANRANGE]);
    fprintf(stderr, " , ");
    puttumbler(stderr, &crumptr->cwid.dsas[SPANRANGE]);
    fprintf(stderr, "]\n");
    for (depth = enfheight - crumptr->height; depth--;)
        fprintf(stderr, "  ");
    fprintf(stderr, "[");
    puttumbler(stderr, &lstream.dsas[ORGLRANGE]);
    fprintf(stderr, " , ");
    puttumbler(stderr, &crumptr->cwid.dsas[ORGLRANGE]);
    fprintf(stderr, "]   ");
    if (crumptr->height == 0)
        puttumbler(stderr, &((type2dcbc *)crumptr)->c2dinfo.homedoc);
    fprintf(stderr, "\n\n");
}

void dumpgranfwids(typetask *taskptr) {
    tumbler subtreewid;

    showgranwids((typecorecrum *)granf, 0, &subtreewid);
    if (!tumblereq(&subtreewid, &((typecorecrum *)granf)->cwid.dsas[WIDTH])) {
        fprintf(stderr, "Granfilade fullcrum wid and widded enfilade don\'t match.\n");
        fprintf(stderr, "gran fullcrum wid ");
        puttumbler(stderr, &((typecorecrum *)granf)->cwid.dsas[WIDTH]);
        fprintf(stderr, "\nreturned wid from subtree ");
        puttumbler(stderr, &subtreewid);
        fprintf(stderr, "\nHit \"<return>\" to continue, \"a<return>\" to abort ");
        if (getc(taskptr->inp) == 'a')
            abort();
    }
    fprintf(stderr, "\n");
    return;
}

void showgranwids(/* down is distance from top */
                  typecorecrum *crum, INT down, tumbler *retptr) {
    typecorecrum *ptr;
    tumbler subtreewid;
    INT i;

    fprintf(stderr, "\n");
    clear(retptr, sizeof(*retptr));
    for (i = 0; i < down; ++i)
        fprintf(stderr, "        ");
    fprintf(stderr, "%p (%d%c) < ", crum, crum->height, (crum->modified ? 'M' : '-'));
    puttumbler(stderr, &crum->cwid.dsas[WIDTH]);
    fprintf(stderr, " >");
    if (crum->height != 0) {
        if (((typecuc *)crum)->leftson) {
            for (ptr = ((typecuc *)crum)->leftson; ptr; ptr = ptr->rightbro) {
                tumbleradd(retptr, &ptr->cwid.dsas[WIDTH], retptr);
                showgranwids(ptr, down + 1, &subtreewid);
                if (!tumblereq(&subtreewid, &ptr->cwid.dsas[WIDTH])) {
                    fprintf(stderr, "\n%d level crum\'s wid and result from subtree don\'t match\n",
                            crum->height);
                    fprintf(stderr, "father wid ");
                    puttumbler(stderr, &ptr->cwid.dsas[WIDTH]);
                    fprintf(stderr, "\nreturned wid ");
                    puttumbler(stderr, &subtreewid);
                    fprintf(stderr, "\n");
                }
            }
        }
        else {
            fprintf(stderr, " disksonloaf = %" XU_PRIx " ",
                    ((typecuc *)crum)->sonorigin.diskblocknumber);
            movetumbler(&crum->cwid.dsas[WIDTH], retptr);
            /* so that lacking incore sons will not cause error */
        }
    }
    else if (((typecbc *)crum)->cinfo.infotype == GRANORGL) {
        if (((typecbc *)crum)->cinfo.granstuff.orglstuff.orglincore)
            fprintf(stderr, " orgl %p ", ((typecbc *)crum)->cinfo.granstuff.orglstuff.orglptr);
        else
            /* Fixed: passed the whole typediskloafptr struct to %x. */
            fprintf(
                stderr, " apex sons in block %" XU_PRId,
                ((typecbc *)crum)->cinfo.granstuff.orglstuff.apex
                    ? ((typecbc *)crum)->cinfo.granstuff.orglstuff.apex->sonorigin.diskblocknumber
                    : (INT)DISKPTRNULL);
        movetumbler(&crum->cwid.dsas[WIDTH], retptr);
    }
    else
        movetumbler(&crum->cwid.dsas[WIDTH], retptr);
}

void dumppoomwisps(typecorecrum *orgl) {

    showpoomwisps((typecuc *)orgl, 0);
    fprintf(stderr, "\n");
}

void showpoomwisps(/* down is distance from top */
                   typecuc *crum, INT down) {
    typecorecrum *ptr;
    INT i;

    fprintf(stderr, "\n");
    for (i = 0; i < down; ++i)
        fprintf(stderr, "   ");
    fprintf(stderr, "%p (%d%c) < ", crum, crum->height, (crum->modified ? 'M' : '-'));
    puttumbler(stderr, &crum->cdsp.dsas[I]);
    fprintf(stderr, ", ");
    puttumbler(stderr, &crum->cdsp.dsas[V]);
    fprintf(stderr, " > < ");
    puttumbler(stderr, &crum->cwid.dsas[I]);
    fprintf(stderr, ", ");
    puttumbler(stderr, &crum->cwid.dsas[V]);
    fprintf(stderr, " >");
    if (crum->height != 0) {
        if (crum->leftson) {
            for (ptr = findleftson(crum); ptr; ptr = ptr->rightbro) {
                showpoomwisps((typecuc *)ptr, down + 1);
            }
        }
        else {
            fprintf(stderr, " disksonloaf = %" XU_PRIx " ", crum->sonorigin.diskblocknumber);
        }
    }
}

#define TABSTOP 20

void dumpistreamgr(typecuc *crumptr) {
    tumbler offset;
    if (debug < 5)
        return;
    tumblerclear(&offset);
    dodumpistreamgr(crumptr, &offset);
}

void dodumpistreamgr(typecuc *crumptr, tumbler *offsetptr) {
    typecorecrum *ptr;
    if (crumptr->height == 0) {
        dumpmoleculegr(offsetptr, (typecbc *)crumptr);
        tumbleradd(offsetptr, &crumptr->cwid.dsas[WIDTH], offsetptr);
        return;
    }
    for (ptr = findleftson(crumptr); ptr; ptr = ptr->rightbro)
        dodumpistreamgr((typecuc *)ptr, offsetptr);
}

void dumpmoleculegr(tumbler *offsetptr, typecbc *cbcptr) {
}

void dumpisagr(tumbler *offsetptr) {
    INT i, j, k;
    tumbler offset;
    movetumbler(offsetptr, &offset);
    i = nstories(&offset) - offset.exp;
    i += i - 1;
    for (j = 0; j < NPLACES; ++j)
        for (k = offset.mantissa[j]; k /= 10; ++i)
            ;
    i = TABSTOP - i;
    if (i < 2) {
        fprintf(stderr, "too long");
        i = 8;
    }
    else
        puttumbler(stderr, &offset);
    while (i--)
        fprintf(stderr, " ");
}

typecorecrum *checkenftypes(typecuc *father, char *message) {
    if (allcrums == NULL)
        fprintf(stderr, "allcrums tests null");
    return ((typecorecrum *)father);
    /*        if (!father) {
     fputs(stderr,message);
     qerror ("ARGH!! null father ptr");
     }
     if (!father->height)
     return (father);
     if (father->cenftype == SPAN) {
     if (father->cwid.dsas[ORGLRANGE].exp == 0 && father->cwid.dsas[ORGLRANGE].mantissa[0] > 2) {
     dumpsubtree(father);
     fputs(stderr,message);
     qerror ("I think the wid is too big.");
     }
     }
     for (ptr = father->leftson; ptr; ptr = ptr->rightbro){
     if (ptr->cenftype != GRAN && ptr->cenftype != POOM && ptr->cenftype != SPAN) {
     fputs(stderr,message);
     qerror ("bad enftype");
     }
     if (ptr->cenftype != father->cenftype) {
     fputs(stderr,message);
     qerror ("enftype mismatch");
     }
     checkenftypes (ptr, message);
     }
     return (father);
     */
}

typecorecrum *checkthebleedingcrum(typecorecrum *crumptr) {
    if (allcrums == NULL)
        fprintf(stderr, "allcrums tests null");
    return (crumptr);
    /*        if(!crumptr){
     qerror("checkbleeding NULL crum");
     }
     if (crumptr->cenftype != GRAN && crumptr->cenftype != SPAN && crumptr->cenftype != POOM){
     fprintf(stderr,"Bad enftype in check the bleeding crum\n\n\n");
     dump(crumptr);
     qerror ("Bad enftype\n");
     }
     if (!crumptr->isapex&&crumptr->leftbroorfather..disowned.. && crumptr->cenftype != crumptr->leftbroorfather->cenftype){
     dump(crumptr);
     fprintf(stderr,"\n\n\n  and here comes the spanf \n");
     dumpsubtree(spanf);
     dump(crumptr);
     qerror ("Enftype mismatch.\n");
     }
     if(crumptr->cenftype !=GRAN){
     if(!tumblercheck(&crumptr->cdsp.dsas[V])){
     qerror("cleckbleeding disp V");
     }
     if(!tumblercheck(&crumptr->cdsp.dsas[I])){
     qerror("cleckbleeding disp I");
     }
     }
     return (crumptr);
     */
}

char *enftypestring(INT type) {
    static char errbuf[160];
    /*  char * sprintf();  -- already defined in stdio.h 1998/04/29 ADP */

    switch (type) {
        case GRAN:
            return ("GRAN");
        case POOM:
            return ("POOM");
        case SPAN:
            return ("SPAN");
        default:
            sprintf(errbuf, "bad enftype %" XU_PRId, type);
            return ((char *)errbuf);
    }
    /* Fixed: with DISTRIBUTION defined this function (and likewise
       checkwholesubtree, checkenftypes, checkthebleedingcrum) had an empty
       body and fell off the end without a return value; these functions
       are now always compiled. */
}

void dumpcontextlist(typecontext *context) {
    fprintf(stderr, "contextlist :\n");
    if (!context) {
        fprintf(stderr, "  contextlist NULL\n");
        return;
    }
    for (; context; context = context->nextcontext) {
        dumpcontext(context);
    }
}

void dumpcontext(typecontext *context) {

    fprintf(stderr, "  context %p:\n", context);
    if (context == NULL) {
        fprintf(stderr, "NULL context\n");
        return;
    }
    fprintf(stderr, "    contexttype %s\n", enftypestring(context->contexttype));
    fprintf(stderr, "    totaloffset ");
    dumpdsp(&context->totaloffset, context->contexttype);
    fprintf(stderr, "    contextwid ");
    dumpwid(&context->contextwid, context->contexttype);
    if (debug > 1) {
        fprintf(stderr, "    contextinfo ");
        dumpinfo((typegranbottomcruminfo *)&context->contextinfo, context->contexttype);
    }
}

void dumpitemset(typeitemset itemset) {
    if (itemset == NULL)
        fprintf(stderr, "  \nitemset empty\n");
    for (; itemset; itemset = (typeitemset)((typeitemheader *)itemset)->next) {
        dumpitem(itemset);
        if (!(((typeitemheader *)itemset)->next && ((typeitemheader *)itemset)->itemid == TEXTID &&
              ((typeitemheader *)itemset)->next->itemid == TEXTID))
            putc('\n', stderr);
    }
}

void dumpitem(typeitem *itemptr) {
    INT bugger = debug;

    debug = 0;
    /*checkitem ("dumpitem: ", itemptr);*/
    fprintf(stderr, "%p ->%p:", itemptr, ((typeitemheader *)itemptr)->next);
    switch (((typeitemheader *)itemptr)->itemid) {
        case ISPANID:
            fprintf(stderr, "  ispan\n");
            dumpspan((typespan *)itemptr);
            break;
        case VSPANID:
            fprintf(stderr, "  vspan\n");
            dumpspan((typespan *)itemptr);
            break;
        case VSPECID:
            fprintf(stderr, "document: ");
            puttumbler(stderr, &((typevspec *)itemptr)->docisa);
            fprintf(stderr, "\nspans");
            dumpitemset((typeitemset)(((typevspec *)itemptr)->vspanset));
            break;
        case TEXTID:
            dumptext((typetext *)itemptr);
            break;
        case LINKID:
            puttumbler(stderr, &((typelink *)itemptr)->address);
            break;
        case SPORGLID:
            fprintf(stderr, "sporgl address: ");
            puttumbler(stderr, &((typesporgl *)itemptr)->sporgladdress);
            fprintf(stderr, "\n   sporgl origin: ");
            puttumbler(stderr, &((typesporgl *)itemptr)->sporglorigin);
            fprintf(stderr, "\n   sporgl width: ");
            puttumbler(stderr, &((typesporgl *)itemptr)->sporglwidth);
            fprintf(stderr, "\n");
            break;

        default:
            fprintf(stderr, "illegal item id for dumpitem ");
            fprintf(stderr, "%p  %d\nd", itemptr, ((typeitemheader *)itemptr)->itemid);
            gerror("Illegal item in dumpitem!\n");
            break;
    }
    debug = bugger;
}

void dumpspan(typespan *spanptr) {
    if (!spanptr) {
        fprintf(stderr, "null span ptr\n");
        return;
    }

    fprintf(stderr, "   span address: ");
    puttumbler(stderr, &spanptr->stream);
    fprintf(stderr, "   span width: ");
    puttumbler(stderr, &spanptr->width);
    fprintf(stderr, "\n");
}

void dumptext(typetext *textptr) {
    write(2, textptr->string, textptr->length);
}

void ioinfo(typetask *taskptr) {
    fprintf(stderr, "Total reads = %" XU_PRId ",  total writes = %" XU_PRId "\n", nolread,
            nolwrote); /* Fixed: printed 'nowread', which was never incremented */
    return;
}

void showenfilades(typetask *taskptr) {
    char c;

    prompt(taskptr, "\ngranf (g), spanf (s) or orgl (o) ? ");
    c = getc(taskptr->inp);
    if (c != '\n')
        getc(taskptr->inp);
    fprintf(stderr /*taskptr->outps*/, "\n");
    switch (c) {
        case 'o':
            showorgl(taskptr);
            break;
        case 'g':
            showsubtree((typecorecrum *)granf);
            break;
        case 's':
            showsubtree((typecorecrum *)spanf);
            break;
        default:
            break;
    }
}

void checkitem(char *msg, typeitem *ptr) {

    checkpointer(msg, (char *)ptr);
    if (!ptr)
        return;
    if (debug) {
        fputs(msg, stderr);
        dumpitem(ptr);
    }
    if (((typeitemheader *)ptr)->itemid < TEXTID || ((typeitemheader *)ptr)->itemid > SPORGLID) {
        fputs(msg, stderr);
        gerror("Bad itemtype\n");
    }
    /*checkpointer (sprintf (buf, "%s ptr->next: ", msg), ((typeitemheader *)ptr)->next);*/
    if (((typeitemheader *)ptr)->itemid == VSPANID) {
        if (((typevspan *)ptr)->stream.mantissa[0] != 1 &&
            ((typevspan *)ptr)->stream.mantissa[0] != 2) {
            fputs(msg, stderr);
            puttumbler(stderr, &((typevspan *)ptr)->stream);
            fprintf(stderr, "  ");
            gerror("Bad span stream address.\n");
        }
    }
    if (((typeitemheader *)ptr)->itemid == VSPECID) {
        checkitem(msg, (typeitem *)(((typevspec *)ptr)->vspanset));
        /* Fixed: dereferenced a NULL (empty) vspanset. */
        if (((typevspec *)ptr)->vspanset && ((typevspec *)ptr)->vspanset->itemid != VSPANID)
            gerror("vspanset doesn't have proper itemid.\n");
    }
}

/* Fixed: this started with "return;"; its body tested addresses of a
   1980s machine (frame buffer, high and low memory, below &end).  What
   remains portable is kept: NULL is reported (when debugging), and a
   pointer that is not aligned for a pointer is an error. */
void checkpointer(char *msg, char *ptr) {
    if (!ptr) {
        if (debug) {
            fputs(msg, stderr);
            fprintf(stderr, "NULL pointer\n");
        }
        return;
    }
    if ((xu_uintptr)ptr % _Alignof(void *) != 0) {
        fputs(msg, stderr);
        gerror("Pointer non-aligned.\n");
    }
}

void dumpspanpairset(typespanpairset spanpairset) {
    for (; spanpairset; spanpairset = spanpairset->nextspanpair)
        dumpspanpair(spanpairset);
}

void dumpspanpair(typespanpair *spanpair) {
    fprintf(stderr, "stream1:  ");
    dumptumbler(&spanpair->stream1);
    fprintf(stderr, "\nstream2:  ");
    dumptumbler(&spanpair->stream2);
    fprintf(stderr, "\nwidth:  ");
    dumptumbler(&spanpair->widthofspan);
    fprintf(stderr, "\n");
}
void dumphexstuff(char *ptr) {
    int i;
    fprintf(stderr, "\n");

    for (i = 0; i < 120; i++) {

        fprintf(stderr, "%x ", *(ptr + i) & 0xff);
    }
    fprintf(stderr, "\n");
}

void checknumofsons(typecuc *ptr) {
    int i;
    typecuc *np;
    i = 0;
    if (!ptr || !ptr->height)
        return;
    for (np = (typecuc *)ptr->leftson; np; np = (typecuc *)np->rightbro, i++)
        ;
    if (i != ptr->numberofsons) {
        dumpsubtree(ptr);
        fprintf(stderr, "i = %d numberofsons = %" XU_PRId "\n", i, ptr->numberofsons);
        for (np = (typecuc *)ptr->leftson; np; np = (typecuc *)np->rightbro, i++) {
            /*  dump(np)*/;
        }
        /*  gerror(*/ fprintf(stderr, "numberofson mismach in checknumofsons\n");
    }
}

void nchecknumofsons(typecuc *ptr) {
    int i;
    typecuc *np;
    i = 0;
    if (!ptr || !ptr->height)
        return;
    for (np = (typecuc *)ptr->leftson; np; np = (typecuc *)np->rightbro, i++)
        ;
    if (i != ptr->numberofsons) {
        dumpsubtree(ptr);
        fprintf(stderr, "i = %d numberofsons = %" XU_PRId "\n", i, ptr->numberofsons);
        for (np = (typecuc *)ptr->leftson; np; np = (typecuc *)np->rightbro, i++) {
            /*  dump(np)*/;
        }
        /*gerror(*/ fprintf(stderr, "numberofson mismach in nchecknumofsons\n");
    }
}
