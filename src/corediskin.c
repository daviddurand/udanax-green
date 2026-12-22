/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,

 which contains precisely the terms of the X11 License.  The full text of

 The Udanax Open-Source License can be found in the distribution in the file

 license.html.  If this file is absent, a copy can be found at

 http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html

 */
#include "crum.h"
#include "coredisk.h"
static void varunpackloaf(INT insidediskblocknumber, typediskloaf *uloafptr, typecuc *father);
static void hgetwiddsp(typecuc *ptr, char **loafptrptr);

/* Initialize thing from old enf.enf */
void initkluge(typecuc **granfptr, typecuc **spanfptr) {
    typecbc *tempcbc;

    /*kluge up a bottum crum, use it to read in granf, similarly for spanf*/
    tempcbc = (typecbc *)createcrum(0, GRAN);
    tempcbc->cinfo.infotype = GRANORGL;
    tempcbc->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber = GRANFDISKLOCATION;
    tempcbc->cinfo.granstuff.orglstuff.diskorglptr.insidediskblocknumber = 0 /*1*/;
    inorgl(tempcbc);
    tempcbc->cinfo.granstuff.orglstuff.orglptr->leftbroorfather = NULL;
    *granfptr = tempcbc->cinfo.granstuff.orglstuff.orglptr;
    (*granfptr)->numberofsons = 0; /* hack to make number of sons in granf be correct*/

    /* this is a hack to read in the spanf like an orgl! */
    tempcbc->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber = SPANFDISKLOCATION;
    tempcbc->cinfo.granstuff.orglstuff.diskorglptr.insidediskblocknumber = 0 /*1*/;
    inorgl(tempcbc);
    tempcbc->cinfo.granstuff.orglstuff.orglptr->leftbroorfather = NULL;
    *spanfptr = tempcbc->cinfo.granstuff.orglstuff.orglptr;
    (*spanfptr)->numberofsons = 0;

    freecrum((typecorecrum *)tempcbc);
}

typediskloaf *lookinsideloaffor(INT insidenumber, typediskloaf *uloafptr) {
    return (uloafptr);
}

static void unpackloaf(INT insidediskblocknumber, typediskloaf *uloafptr, typecuc *father) {
    varunpackloaf(insidediskblocknumber, uloafptr, father);
    return;
}
/*#define hgetfromloaf(ip,lp) (*(ip)=intof(lp),fprintf(stderr,"hgetfromloaf gets %d\n",*(ip)),(lp)=((char*)lp)+lengthof(lp))*/

static void varunpackloaf(INT insidediskblocknumber, typediskloaf *uloafptr, typecuc *father) {
    typediskloaf *xloafptr;
    typecuc *ptr;
    char *loafp;
    INT numberofsonstoread;
    INT height, enftype;
    INT isapex, refcount;
    INT size;

    if (!uloafptr || !father || father->height <= 0) {
#ifndef DISTRIBUTION
        gerror("bad varunpackloaf call\n");
#else
        gerror("");
#endif
    }
    xloafptr = lookinsideloaffor(insidediskblocknumber, uloafptr);
    loafp = (char *)xloafptr;
    /*loafp += 3;*/
    hgetfromloaf(&size, loafp);
    hgetfromloaf(&isapex, loafp);
    /*fprintf(stderr,"isapex = %d\n",isapex);*/
    if (isapex /*ISAPEX*/) {
#ifndef DISTRIBUTION
        dumphexstuff((char *)uloafptr);
        dumphexstuff((char *)xloafptr);
        gerror("attempt to read apex in varumpackloaf\n");
#else
        gerror("");
#endif
    }
    hgetfromloaf(&height, loafp);

    if (height != father->height - 1) {
#ifndef DISTRIBUTION
        dump((typecorecrum *)father);
        dumphexstuff((char *)uloafptr);
        fprintf(stderr, "next thing = %" XU_PRId "\n", intof((humber)loafp));
        fprintf(stderr, "father height = %d %" XU_PRId "\n", father->height, height);
        gerror("height mismatch in varunpackloaf\n");
#else
        gerror("");
#endif
    }
#ifdef glurg
    father->modified = FALSE;
#endif
    hgetfromloaf(&enftype, loafp);

    if (enftype != father->cenftype) {
#ifndef DISTRIBUTION
        gerror("enftype mismatch in varunpackloaf\n");
#else
        gerror("");
#endif
    }
    hgetfromloaf(&numberofsonstoread, loafp);
    hgetfromloaf(&refcount, loafp);
    father->numberofsons = 0;
    while (numberofsonstoread--) {
        ptr = (typecuc *)createcrum(height, enftype);
        adopt((typecorecrum *)ptr, RIGHTMOSTSON, (typecorecrum *)father);
        hgetwiddsp(ptr, &loafp);
        if (height != 0) {
            ptr->isapex = isapex;
            hgetfromloaf(&ptr->sonorigin.diskblocknumber, loafp);
            hgetfromloaf(&ptr->sonorigin.insidediskblocknumber, loafp);

            if (ptr->sonorigin.diskblocknumber == 0) {
#ifndef DISTRIBUTION
                dumphexstuff(loafp);
                dump((typecorecrum *)ptr);
                dumphexstuff((char *)uloafptr);
                gerror("trying to read 0 block\n");
#else
                gerror("");
#endif
            }
            if (ptr->sonorigin.diskblocknumber == DISKPTRNULL) {
#ifndef DISTRIBUTION
                dump((typecorecrum *)ptr);
                gerror("trying to read DISKPTRNULL block\n");
#else
                gerror("");
#endif
            }
        }
        else {
            ptr->isapex = FALSE;
            hgetinfo((typecbc *)ptr, &loafp);
        }
        ptr->modified = FALSE;
    }
}

void inloaf(typecuc *father) {
    typediskloaf loaf;
    if (father->height == 0)
#ifndef DISTRIBUTION
        gerror("inloaf on bottom crum\n");
#else
        gerror("");
#endif
    if (father->leftson)
#ifndef DISTRIBUTION
        gerror("Its already got sons, and we aren't going to use pseudo-crums!\n");
#else
        gerror("");
#endif
    readloaf(&loaf, father->sonorigin);
    unpackloaf(father->sonorigin.insidediskblocknumber, &loaf, father);
    /*nchecknumofsons(father);*/
}
void inorgl(typecbc *granorglptr) {
    inorglinternal(granorglptr, (typeuberrawdiskloaf *)NULL);
}
void inorglinternal(typecbc *granorglptr, typeuberrawdiskloaf *crumptr) {
    typediskloaf loaf;
    typecuc *ptr;
    UINT temp, temp2;
    char *loafp;
    int size;

    readloaf(&loaf, granorglptr->cinfo.granstuff.orglstuff.diskorglptr);
    loafp = (char *)&loaf;
    hgetfromloaf(&size, loafp);
    hgetfromloaf(&temp, loafp);
    /*isapex*/
    hgetfromloaf(&temp, loafp);
    hgetfromloaf(&temp2, loafp);
    if (/*FALSE&&*/ crumptr) {
        /* REVIEW(c17): possible bug: crumptr is raw, uninitialized stack storage
           (crum2 in deletefullcrumandgarbageddescendents), not a crum from
           createcrum().  Fields not set below (age, leftson, ...) are garbage, yet
           rejuvinate() at the end reads ->age: if it happens to equal RESERVED,
           reservnumber is decremented or testforrejuvinate() runs on it. */
        ptr = (typecuc *)crumptr; /* ECH I DON'T LIKE THIS!!! */
    }
    else {
        ptr = (typecuc *)createcrum((INT)temp, (INT)temp2);
    }
    ptr->cenftype = temp2;
    ptr->isapex = TRUE;
    ptr->isleftmost = TRUE;
    hgetfromloaf(&temp, loafp);
    ptr->numberofsons = temp;
    hgetfromloaf(&temp, loafp);
    /*ptr->refcount = temp;*/

    hgetwiddsp(ptr, &loafp);
    hgetfromloaf(&temp, loafp);
    ptr->sonorigin.diskblocknumber = temp;
    if (ptr->sonorigin.diskblocknumber == 0) {
#ifndef DISTRIBUTION
        dump((typecorecrum *)ptr);
        gerror("trying to write 0 block\n");
#else
        gerror("");
#endif
    }
    if (ptr->sonorigin.diskblocknumber == DISKPTRNULL) {
#ifndef DISTRIBUTION
        dump((typecorecrum *)ptr);
        gerror("trying to write DSKPTRNULL block\n");
#else
        gerror("");
#endif
    }
    hgetfromloaf(&temp, loafp);
    ptr->sonorigin.insidediskblocknumber = temp;
    ptr->modified = FALSE;
    ptr->leftbroorfather = (typecorecrum *)granorglptr;
    granorglptr->cinfo.granstuff.orglstuff.orglptr = (typecuc *)ptr;
    granorglptr->cinfo.granstuff.orglstuff.orglincore = TRUE;
    rejuvinate((typecorecrum *)ptr);

    /*checknumofsons(ptr);*/
    /*dump(ptr);*/
}

static void hgetwiddsp(typecuc *ptr, char **loafptrptr) {
    int i, nstreams;
    UINT temp;
    typewid *wptr;
    nstreams = widsize(ptr->cenftype);
    wptr = &ptr->cdsp;
    for (i = 0; i < nstreams; ++i) {
        temp = tumblerptrtofixed((humber)*loafptrptr, &wptr->dsas[i]);
        *loafptrptr += temp;
    }
    wptr = &ptr->cwid;
    for (i = 0; i < nstreams; ++i) {
        temp = tumblerptrtofixed((humber)*loafptrptr, &wptr->dsas[i]);
        *loafptrptr += temp;
    }
}

void hgetinfo(/*this assumes ptr crum is ok except for info*/
              typecbc *ptr, char **loafptrptr) {
    UINT temp;
    if (!is2dcrum((typecorecrum *)ptr)) {
        hgetfromloaf(&ptr->cinfo.infotype, *loafptrptr);
        /*  dump(ptr);*/
        if (ptr->cinfo.infotype == GRANTEXT) {
            ptr->cinfo.granstuff.textstuff.textlength = intof((humber)*loafptrptr);
            (*loafptrptr) += lengthof((humber)*loafptrptr);
            /* REVIEW(c17): textlength comes from disk and is not checked against
               GRANTEXTLENGTH (950); a corrupt length overflows textstring. */
            movmem((*loafptrptr), ptr->cinfo.granstuff.textstuff.textstring,
                   ptr->cinfo.granstuff.textstuff.textlength);
            (*loafptrptr) += ptr->cinfo.granstuff.textstuff.textlength;
            return;
        }
        else if (ptr->cinfo.infotype == GRANORGL) {
            /* REVIEW(c17): likely bug: the comment that starts below was meant to end
               after the gerror() block, but its "*" + "/" terminator has been lost (the
               line now reads just "/"), so it swallows the real code.  Compared with
               hputinfo() in corediskout.c, which writes diskblocknumber AND
               insidediskblocknumber for GRANORGL and the homedoc tumbler for 2-D
               bottom crums:
                 - GRANORGL: *loafptrptr is never advanced and insidediskblocknumber is
                   never read, so every following son in the loaf is decoded from the
                   wrong offset;
                 - the "else" below now applies to non-2-D GRANNULL crums and decodes a
                   2-D homedoc tumbler they never wrote;
                 - 2-D bottom crums (is2dcrum true) read nothing, so homedoc is lost.
               Any granf/spanf/POOM loaf containing these crums is misread when it is
               paged back in from disk. */
            ptr->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber = intof((humber)*loafptrptr);
            /*          if(temp == 0 || temp == -1){

             fprintf(stderr,"bad diskblocknumber = %d \n",temp);

             gerror("boo in hgetinfo");

             }

             /
             (*loafptrptr) += lengthof((humber)*loafptrptr);
             ptr->cinfo.granstuff.orglstuff.diskorglptr.insidediskblocknumber = intof((humber)*loafptrptr);
             (*loafptrptr) += lengthof((humber)*loafptrptr);
             return;
             } else {
             return;
             }
             } else {
             if(ptr ->height) {
             -- looks like we got this all*/
        }
        else {

            temp = tumblerptrtofixed((humber)*loafptrptr, &((type2dcbc *)ptr)->c2dinfo.homedoc);
            (*loafptrptr) += temp;
        }
    }
}

/*finmoveinfo(fromptr,toptr)

 typecbc *fromptr,*toptr;
 {

 /  moveinfo(fromptr,toptr);

 eturn;//

 toptr->cinfo.infotype = fromptr->cinfo.infotype;

 if(toptr->cinfo.infotype == GRANTEXT){

 //moveinfo(fromptr,toptr);

 return;//

 toptr->cinfo.granstuff.textstuff.textlength  = fromptr->cinfo.granstuff.textstuff.textlength ;

 movmem(fromptr->cinfo.granstuff.textstuff.textstring,toptr->cinfo.granstuff.textstuff.textstring,toptr->cinfo.granstuff.textstuff.textlength);

 return;

 }else if(toptr->cinfo.infotype == GRANORGL){

 //moveinfo(fromptr,toptr);

 return;//

 toptr->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber  = fromptr->cinfo.granstuff.orglstuff.diskorglptr.diskblocknumber ;

 toptr->cinfo.granstuff.orglstuff.diskorglptr.insidediskblocknumber  = fromptr->cinfo.granstuff.orglstuff.diskorglptr.insidediskblocknumber ;

 return;

 }else if(toptr->cinfo.infotype == GRANNULL){

 return;

 }else{

 fprintf(stderr,"in finmoveinfo bad case  = %d\n",toptr->cinfo.infotype);

 ifndef DISTRIBUTION

 gerror("in finmoveinfo bad case  ");

 else

 gerror("");

 endif

 return;

 }

 //return;

 moveinfo(fromptr,toptr);//
 }

 */
/*

 inmove2dinfo(fromptr,toptr)

 type2dcbc *fromptr,*toptr;
 {

 if(fromptr->height){

 }else{

 toptr->c2dinfo.homedoc = fromptr->c2dinfo.homedoc;

 }

 return;

 //move2dinfo(fromptr,toptr);//
 }

 */
