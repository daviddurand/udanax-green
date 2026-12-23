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

static INT numfoo = NUMDISKBLOCKSINLOAF;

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

void dumpspanset(typespan *spanset) {
    if (!spanset) {
        fprintf(stderr, "null spanset\n");
    }
    else {
        for (; spanset; spanset = spanset->next) {
            dumpspan(spanset);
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

void foohex(char *msg, INT num) {
    if (debug)
        fprintf(stderr, "%s %" XU_PRIx "\n", msg, num);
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

void foowid(char *msg, typewid *wptr, INT enftype) {
    if (debug) {
        fputs(msg, stderr);
        if (wptr)
            dumpwid(wptr, enftype);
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
    INT i;
    INT savedebug;
    fprintf(stderr, "assertspecisstring entering \n");
    savedebug = debug;
    /*debug = FALSE;*/
    inittask(&taskfoo);
    doretrievev(&taskfoo, specptr, &vstuffset);
    /*  for(i=0;(i<vstuffset->length)&&(string[i] == vstuffset->string[i]);i++)
     ;
     if(i != vstuffset->length){
     fprintf(stderr,"in assertspecisstring failedstring1 =%s string2 =%s %d\n",string,vstuffset->string,vstuffset->length);
     debug = TRUE;
     fooitem("spec is ",specptr);
     fooitem("\nvstuff is ",vstuffset);
     // crash bang boom //
     gerror("assertspecisstring asserton failed \n");
     }
     fprintf(stderr,"in assertspecisstring succeded %s \n",string);
     */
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

bool asserttreeisok(typecorecrum *ptr) {
    return (TRUE);
    /*fprintf(stderr,"entering asserttreeisok\n");*/
    /*        for(;!isfullcrum(ptr);ptr=(typecorecrum *)findfather(ptr))
     ;
     assertsubtreeisok(ptr);
     return(TRUE);
     */
}

void assertsubtreeisok(typecorecrum *ptr) {
    typecorecrum *son;

    if (!ptr) {
        gerror("assertsubtreeok failed null ptr\n");
    }
    assertwidsarepositive(ptr);
    if (!reservnumber) {
        if (ptr->age == RESERVED) {
            dump(ptr);
            gerror("incorrect reserved in assertsubtreeisok");
        }
    }
    if (ptr->height == 0) {
        return;
    }
    /*        if(toomanysons(ptr)){
     //      dump(ptr);
     fprintf(stderr,"fatherhas too many sons\n");//
     //gerror("foo");//
     }
     */
    assertsonswispmatchesfather((typecuc *)ptr);
    for (son = ((typecuc *)ptr)->leftson /* findleftson//getleftson//(ptr)*/; son;
         son = son->rightbro) {
        assertsubtreeisok(son);
    }
}

void assertsonswispmatchesfather(typecuc *father) {
    typecorecrum *son;
    if (father->numberofsons == 0) {
        if (father->sonorigin.diskblocknumber != DISKPTRNULL) {
            return;
        }
        fprintf(stderr, "zerosons in assert\n");
        return;
    }
    if (setwisp((typecorecrum *)father)) {
        fprintf(stderr, "assert wisp matched father failed \n");
        dump((typecorecrum *)father);
        dumpwholetree((typecorecrum *)father);
        /*fprintf(stderr,*/ gerror(
            /**/ "father didn't match sons wid and disp\n");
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

int checkwholesubtree(typecuc *father) {
    typecorecrum *ptr;
    return (0);
#ifdef UndEfIneD
    if (!father)
        return (0);
    if (check(father)) {
        fprintf(stderr, "found something bad in checkwholesubtree\n");
        dumpsubtree(father);
        /*gerror("in checkwholesubtree");*/

        return (1);
    }
    if (father->height <= 0)
        return (0);
    for (ptr = father->leftson; ptr; ptr = ptr->rightbro)
        if (checkwholesubtree(ptr))
            return (1);
    return (0);
#endif
}

int check(typecuc *ptr) {
    return (0);
#ifdef UnDeeFiNeD
    if (ptr->height == 0) {
        return (0);
    }
    if (ptr->leftson == NULL /*&&ptr->sonorigin.diskblocknumber==-1*/ && ptr->modified) {
        dump(ptr);
        gerror("in check\n");
    }
    else {
        return (0);
    }
    gerror("check: can't get ther\n");
    return (0);
#endif
}
/* dump a core crum */
void dump(typecorecrum *ptr) {
    fprintf(stderr, "\n");
    dumphedr(ptr);
    if (ptr->height) {
        fprintf(stderr,
                "sonorigin = %" XU_PRIx " insideloaf %" XU_PRIx "  leftson = %p  #sons = %" XU_PRIx
                "\n",
                ((typecuc *)ptr)->sonorigin.diskblocknumber,
                ((typecuc *)ptr)->sonorigin.insidediskblocknumber, ((typecuc *)ptr)->leftson,
                ((typecuc *)ptr)->numberofsons);
    }
    else {
        dumpinfo(&((typecbc *)ptr)->cinfo, ptr->cenftype);
    }
}

void yesdump(/* because dbx has a builtin dump   name conflict*/
             typecorecrum *ptr) {
    dump(ptr);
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
    fprintf(stderr, " age = %x ", ptr->age);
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

    /*if (enftype == GRAN)
     return; */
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
                fprintf(stderr, " diskorgl %" XU_PRId ".%" XU_PRId ", ",
                        infoptr->granstuff.orglstuff.diskorglptr.diskblocknumber,
                        infoptr->granstuff.orglstuff.diskorglptr.insidediskblocknumber);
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

void dumphint(typehint *hintptr) {
    fprintf(stderr, "\nHINT\n");
    fprintf(stderr, "  supertype: %" XU_PRId "\n", hintptr->supertype);
    fprintf(stderr, "  subtype:   %" XU_PRId "\n", hintptr->subtype);
    fprintf(stderr, "  atomtype:  %" XU_PRId "\n", hintptr->atomtype);
    fprintf(stderr, "  isa:       ");
    puttumbler(stderr, &hintptr->hintisa);
    fprintf(stderr, "\n");
}

void examine(typetask *taskptr) {
    char c;
    typeisa orglisa;
    typeorgl orgl;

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
            /*      prompt (taskptr, "orgl isa => ");
         if (!(
         gettumbler (taskptr, &orglisa)
         && findorgl (taskptr, granf, &orglisa, &orgl,READBERT))) {
         fprintf(stderr,taskptr->errp, "\nnot found\n");
         } else {
         showspanf (orgl);
         }*/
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
    INT temp;
    /*        temp = debug;
     debug = 5; */
    dumpwholesubtree((typecuc *)father);
    /*        debug = temp;*/
}

void showistream(typecuc *granfptr) {
    INT temp;
    /*        temp = debug;
     debug = 5; */
    dumpistreamgr(granfptr);
    /*        debug = temp;*/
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

void dumpmem(char *loc, unsigned count) {
    INT i;

    fprintf(stderr, " loc = %p\n", loc);
    for (i = 0; count--; ++loc, (i + 1 < 64 ? ++i : (i = 0))) {
        if ((*loc & 0x7f) < ' ')
            fprintf(stderr, "%c", '.');
        else
            fprintf(stderr, "%c", *loc);
        if (i == 63)
            fprintf(stderr, "\n");
    }
    fprintf(stderr, "\n");
}

void dumpgranfwids(typetask *taskptr) {
    tumbler subtreewid;
    INT fullheight;

    /*fullheight = ((typecorecrum *)granf)->height;*/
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
            fprintf(stderr, " diskorgl %" XU_PRId ".%" XU_PRId,
                    ((typecbc *)crum)->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber,
                    ((typecbc *)crum)->cinfo.granstuff.orglstuff.diskorglptr.insidediskblocknumber);
        movetumbler(&crum->cwid.dsas[WIDTH], retptr);
    }
    else
        movetumbler(&crum->cwid.dsas[WIDTH], retptr);
}

void dumppoomwisps(typecorecrum *orgl) {
    INT fullheight;

    /*fullheight = orgl->height;*/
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
    INT i;
    tumbler localoffset;
    /*        fprintf(stderr,"\n");
     dumpisagr (offsetptr);
     if (cbcptr->cinfo.infotype == GRANTEXT) {
     if (cbcptr->cinfo.textstring[0] == '\n')
     fprintf(stderr,"\\n");
     else if (cbcptr->cinfo.textstring[0] == '\t')
     fprintf(stderr,"\\t");
     else
     fprintf(stderr,"%c ",cbcptr->cinfo.textstring[0]);
     fprintf(stderr,"    | %x  ", cbcptr);
     dumpwid (&cbcptr->cwid, GRAN);
     movetumbler (offsetptr, &localoffset);
     for (i = 1; i < cbcptr->cinfo.textlength; ++i){
     tumblerincrement (&localoffset, 0, 1, &localoffset);
     dumpisagr (&localoffset);
     if (cbcptr->cinfo.textstring[i] == '\n')
     fprintf(stderr,"\\n");
     else if (cbcptr->cinfo.textstring[i] == '\t')
     fprintf(stderr,"\\t");
     else
     fprintf(stderr,"%c ",cbcptr->cinfo.textstring[i]);
     fprintf(stderr,"    |\n");
     }
     } else if (cbcptr->cinfo.infotype == GRANORGL) {
     fprintf(stderr,"%x",cbcptr->cinfo.orglptr);
     fprintf(stderr,"  | %x  ", cbcptr);
     dumpwid (&cbcptr->cwid, GRAN);
     } else {
     fprintf(stderr,"      | %x  ", cbcptr);
     dumpwid (&cbcptr->cwid, GRAN);
     }
     */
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
    typecorecrum *ptr;
    if (grimreaper == NULL)
        fprintf(stderr, "grimreaper tests null");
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
    if (grimreaper == NULL)
        fprintf(stderr, "grimreaper tests null");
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

void teststack(void) {
    INT testloc;

    /*      checkalloc ("");*/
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

typecorecrum *sonoriginok(typecorecrum *father) {
    return (father); /*
     if (!father)
     return (father);
     if (father->height == 0)
     return (father);
     if (father->sonorigin.diskblocknumber == -1)
     return (father);
     if (goodblock (father->sonorigin.diskblocknumber))
     return (father);
     dumpsubtree (father);
     fprintf(stderr,"enter y to procede\n");
     if(getchar() == 'y') {
     getchar();
     return(father);
     }
     gerror ("Bad Sonorigin.\n");
     return(NULL);// for lint//
     */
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

char *itemidstring(typeitem *item) {
    switch (((typeitemheader *)item)->itemid) {
        case TEXTID:
            return ("TEXTID");
        case ISPANID:
            return ("ISPANID");
        case VSPANID:
            return ("VSPANID");
        case VSPECID:
            return ("VSPECID");
        case NODEID:
            return ("NODEID");
        case ADDRESSID:
            return ("ADDRESSID");
        case SPORGLID:
            return ("SPORGLID");
    }
    return (NULL); /* for lint ?*/
}

void checkitem(char *msg, typeitem *ptr) {
    char buf[100];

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

void checkpointer(char *msg, char *ptr) {
    return; /*
     if (!ptr) {
     if (debug) {
     fprintf (stderr, msg);
     fprintf (stderr, "NULL pointer\n");
     }
     return;
     }
     if (((unsigned)ptr) & 1) {
     fprintf (stderr, msg);
     gerror ("Pointer non-aligned.\n");
     }
     if (ptr > (char *) 0x1bffff) {
     fprintf (stderr, msg);
     if (ptr < (char *) 0x1e0000)
     fprintf (stderr, "Pointer in framebuffer\n");
     gerror ("Pointer in high-mem\n");
     }
     if (ptr < (char *) 0x40000) {
     fprintf (stderr, msg);
     gerror ("Pointer to hardware protected low memory.\n");
     }
     if (ptr < &end//etext//) {
     fprintf (stderr, msg);
     gerror ("Pointer below end\n");
     }
     */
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
