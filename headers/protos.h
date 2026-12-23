/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/*
 * protos.h -- prototypes for every externally visible function in the engine.
 *
 * Originally generated with cproto and then reconciled by hand.  Where
 * several programs supply alternative implementations of the same function
 * (be.c / bed.c / xumain.c, and the get1/get2/put "xumain" front end vs. the
 * get1fe/get2fe/putfe FEBE front end), only one declaration is listed and all
 * implementations must match it.
 *
 * Prototypes that need the types from alloc.h, players.h, queues.h or
 * coredisk.h live at the bottom of those headers instead.
 *
 * Included from the bottom of xanadu.h; do not include directly.
 */
#ifndef XU_PROTOS_H
#define XU_PROTOS_H

/* alloc.c */
void lookatalloc(void);
INT checkalloc(char *c);
void checkallocedptr(char *ptr, char *string);
INT validallocthinge(char *ptr);
INT *falloc(unsigned nbytes);
void ffree(char *ap);
INT statusofalloc(char *c);

/* allocdebug.c */
void analyzeanddebug(char *ptr);

/* be.c -- backend (be.c); alternates define the same functions */
void xanadu(typetask *taskptr);
bool establishprotocol(FILE *inp, FILE *outp);
void frontenddied(void);
void setmaximumsetupsize(typetask *taskptr);
void sourceunixcommand(typetask *taskptr);
bool decrementusers(void);
bool isthisusersdocument(tumbler *tp);

/* bed.c -- backend daemon (bed.c); alternates define the same functions */
void flagquitting(int sig);

/* bert.c */
int checkforopen(tumbler *tp, int type, int connection);
void logbertmodifiedforcrum(typecuc *crumptr, int connection);
void logbertmodified(tumbler *tp, int connection);
void incrementopen(tumbler *tp, int connection);
void addtoopen(tumbler *tp, int connection, int created, int type);
bool removefromopen(tumbler *tp, int connection);
void exitbert(int connection);
int hashoftumbler(tumbler *tp);
bool doopen(typetask *taskptr, tumbler *tp, tumbler *newtp, int type, int mode, int connection);
bool doclose(typetask *taskptr, tumbler *tp, int connection);
void dobertexit(int connection);
void deleteversion(tumbler *tp);

/* cashedisk.c */
void inithash(void);
void hashcasheclash(void);
INT blockisinhash(INT blocknumber);
INT hash(INT blocknumber);

/* context.c */
typecontext *createcontext(unsigned char type);
void contextfree(typecontext *context);
typecrumcontext *createcrumcontext(typecorecrum *crumptr, typedsp *offsetptr);
void crumcontextfree(typecrumcontext *context);
void incontextlistnd(typecontext **clistptr, typecontext *c, INT index);
void oncontextlistseq(typecontext **clistptr, typecontext *c);
INT whereoncontext(typecontext *ptr, tumbler *address, INT index);
typecontext *makecontextfromcbc(typecbc *crumptr, typewid *offsetptr);
void context2span(typecontext *context, typespan *restrictionspanptr, INT idx1,
                  typespan *foundspanptr, INT idx2);
void prologuecontextnd(typecontext *ptr, typedsp *grasp, typedsp *reach);
INT index2itemid(INT index, typecontext *context);
bool context2vstuff(typetask *taskptr, typecontext *context, typeispan *ispanptr,
                    typevstuffset *vstuffsetptr);
void context2vtext(typecontext *context, typeispan *ispanptr, typevstuffset vstuffset);

/* corediskin.c */
void initkluge(typecuc **granfptr, typecuc **spanfptr);
void inloaf(typecuc *father);
void inorgl(typecbc *granorglptr);
void hgetinfo(typecbc *ptr, char **loafptrptr);

/* corediskout.c */
void diskexit(void);
void diskflush(void);
void writeenfilades(void);
void hputinfo(typecbc *ptr, char **loafptrptr);
void orglwrite(typecbc *orglcbcptr);
void subtreewrite(typecuc *father);
void checkmodifiednotthere(typecuc *father, char *string);

/* correspond.c */
void restrictspecsetsaccordingtoispans(typetask *taskptr, typeispanset ispanset,
                                       typespecset *specset1, typespecset *specset2);
void restrictvspecsetovercommonispans(typetask *taskptr, typeispanset ispanset, typespecset specset,
                                      typespecset *newspecsetptr);
void removespansnotinoriginal(typetask *taskptr, typespecset original, typespecset *newptr);
bool intersectspansets(typetask *taskptr, typespanset set1, typespanset set2, typespanset *set3,
                       INT spantype);
bool comparespans(typetask *taskptr, typespan *span1, typespan *span2, typespan **span3,
                  INT spantype);
bool spanintersection(typespan *aptr, typespan *bptr, typespan *cptr);
void makespanpairset(typetask *taskptr, typeispanset ispanset, typespecset specset1,
                     typespecset specset2, typespanpairset *pairsetptr);
void makespanpairsforispan(typetask *taskptr, tumbler *iwidth, typespecset *specset1ptr,
                           typespecset *specset2ptr, typespanpairset *pairsetptr);
typespanpair *makespanpair(typetask *taskptr, tumbler *doc1, tumbler *start1, tumbler *doc2,
                           tumbler *start2, tumbler *width);
INT spansubtract(typespan *aptr, typespan *bptr, typespan *cptr);

/* credel.c */
INT *eallocwithtag(unsigned nbytes, tagtype tag);
INT *ealloc(unsigned nbytes);
void efree(char *ptr);
void initgrimreaper(void);
void grimlyreap(void);
bool isreapable(int *fuckinap, typecorecrum *localreaper);
void reap(typecorecrum *localreaper);
void testforrejuvinate(typecorecrum *ptr);
void funcrejuvinate(typecorecrum *ptr);
void reserve(typecorecrum *ptr);
void testforreservedness(char *msg);
void subtreefree(typecorecrum *ptr);
void freecrum(typecorecrum *ptr);
void loaffree(typecuc *father);
void orglfree(typecuc *ptr);
typecuc *createenf(INT enftype);
typecorecrum *createcrum(INT crumheight, INT enftype);
void initcrum(INT crumheight, INT enftype, typecorecrum *ptr);
typecorecrum *createcruminternal(INT crumheight, INT enftype, typecorecrum *allocated);
void initqueues(void);
void dumptable(void);
char *allocfromqueue(INT n);
void freetoqueue(char *ptr);
void xgrabmorecore(void);

/* disk.c */
INT findnumberofdamnsons(typediskloafptr diskptr);
INT changerefcount(typediskloafptr diskptr, INT delta);
bool initenffile(void);
void closediskfile(void);
void dieandclosefiles(void);
void warning(char *message);

/* diskalloc.c */
INT isalloced(INT n);
typediskloafptr diskalloc(void);
void diskfree(typediskloafptrdigit loafptr);
void diskset(typediskloafptrdigit loafptr);
bool readallocinfo(int fd);
void initheader(void);
void diskallocexit(int fd);
void writeallocinfo(int fd);
bool goodblock(typediskloafptrdigit diskptr);

/* do1.c */
bool dofinddocscontaining(typetask *taskptr, typespecset specset, typelinkset *addresssetptr);
bool doappend(typetask *taskptr, typeisa *docptr, typetextset textset);
bool dorearrange(typetask *taskptr, typeisa *docisaptr, typecutseq *cutseqptr);
bool docopy(typetask *taskptr, typeisa *docisaptr, tumbler *vsaptr, typespecset specset);
bool docopyinternal(typetask *taskptr, typeisa *docisaptr, tumbler *vsaptr, typespecset specset);
bool doinsert(typetask *taskptr, typeisa *docisaptr, tumbler *vsaptr, typetextset textset);
void checkspecandstringbefore(void);
void copyspecset(typetask *taskptr, typespec *specptr, typespec *newptr);
void copyspanset(typetask *taskptr, typespan *spanptr, typespan **newptrptr);
bool dodeletevspan(typetask *taskptr, typeisa *docisaptr, typevspan *vspanptr);
bool domakelink(typetask *taskptr, typeisa *docisaptr, typespecset fromspecset,
                typespecset tospecset, typeisa *linkisaptr);
bool docreatelink(typetask *taskptr, typeisa *docisaptr, typespecset fromspecset,
                  typespecset tospecset, typespecset threespecset, typeisa *linkisaptr);
bool dofollowlink(typetask *taskptr, typeisa *linkisaptr, typespecset *specsetptr, INT whichend);
bool docreatenewdocument(typetask *taskptr, typeisa *isaptr);
bool docreatenode_or_account(typetask *taskptr, typeisa *isaptr);
bool docreatenewversion(typetask *taskptr, typeisa *isaptr, typeisa *wheretoputit,
                        typeisa *newisaptr);
bool doretrievedocvspanfoo(typetask *taskptr, typeisa *docisaptr, typevspan *vspanptr);
bool doretrievedocvspan(typetask *taskptr, typeisa *docisaptr, typevspan *vspanptr);
bool doretrievedocvspanset(typetask *taskptr, typeisa *docisaptr, typevspanset *vspansetptr);
bool doretrievev(typetask *taskptr, typespecset specset, typevstuffset *vstuffsetptr);
bool dofindlinksfromtothree(typetask *taskptr, typespecset fromvspecset, typespecset tovspecset,
                            typespecset threevspecset, typeispan *orglrangeptr,
                            typelinkset *linksetptr);
bool dofindnumoflinksfromtothree(typetask *taskptr, typespecset *fromvspecset,
                                 typespecset *tovspecset, typespecset *threevspecset,
                                 typeispan *orglrangeptr, INT *numptr);
bool dofindnextnlinksfromtothree(typetask *taskptr, typevspec *fromvspecptr, typevspec *tovspecptr,
                                 typevspec *threevspecptr, typeispan *orglrangeptr,
                                 typeisa *lastlinkisaptr, typelinkset *nextlinksetptr, INT *nptr);
bool doretrieveendsets(typetask *taskptr, typespecset specset, typespecset *fromsetptr,
                       typespecset *tosetptr, typespecset *threesetptr);
bool doshowrelationof2versions(typetask *taskptr, typespecset version1, typespecset version2,
                               typespanpairset *relation);

/* do2.c */
bool specset2ispanset(typetask *taskptr, typespec *specset, typeispanset *ispansetptr, int type);
bool tumbler2spanset(typetask *taskptr, typeisa *tumblerptr, typespanset *spansetptr);
void makehint(INT typeabove, INT typebelow, INT typeofatom, typeisa *isaptr, typehint *hintptr);
void validhint(typehint *hintptr);
bool acceptablevsa(tumbler *vsaptr, INT *orglptr);
bool insertendsetsinspanf(typetask *taskptr, INT *spanfptr, typeisa *linkisaptr,
                          typesporglset fromsporglset, typesporglset tosporglset,
                          typesporglset threesporglset);
bool insertendsetsinorgl(typetask *taskptr, tumbler *linkisaptr, INT *link, tumbler *fromvsa,
                         typesporglset fromsporglset, tumbler *tovsa, typesporglset tosporglset,
                         tumbler *threevsa, typesporglset threesporglset);
bool findnextlinkvsa(typetask *taskptr, typeisa *docisaptr, tumbler *vsaptr);
bool setlinkvsas(tumbler *fromvsaptr, tumbler *tovsaptr, tumbler *threevsaptr);
bool ispansetandspecsets2spanpairset(typetask *taskptr, typeispanset ispanset, typespecset specset1,
                                     typespecset specset2, typespanpairset *pairsetptr);

/* edit.c */
void deleteseq(typecuc *fullcrumptr, tumbler *address, INT index);
void deletend(typecuc *fullcrumptr, tumbler *origin, tumbler *width, INT index);
void rearrangend(typecuc *fullcrumptr, typecutseq *cutseqptr, INT index);
void makeoffsetsfor3or4cuts(typeknives *knives, tumbler diff[]);
INT rearrangecutsectionnd(typecorecrum *ptr, typewid *offset, typeknives *knives);
INT insertcutsectionnd(typecorecrum *ptr, typewid *offset, typeknives *knives);
INT deletecutsectionnd(typecorecrum *ptr, typewid *offset, typeknives *knives);
void sortknives(typeknives *knifeptr);

/* entexit.c */
void initmagicktricks(void);

/* fns.c */
void finddocscontaining(typetask *taskptr);
void copy(typetask *taskptr);
void insert(typetask *taskptr);
void createlink(typetask *taskptr);
void followlink(typetask *taskptr);
void retrievedocvspanset(typetask *taskptr);
void rearrange(typetask *taskptr);
void retrievev(typetask *taskptr);
void findlinksfromtothree(typetask *taskptr);
void findnumoflinksfromtothree(typetask *taskptr);
void findnextnlinksfromtothree(typetask *taskptr);
void navigateonht(typetask *taskptr);
void showrelationof2versions(typetask *taskptr);
void createnewdocument(typetask *taskptr);
void createnewversion(typetask *taskptr);
void retrievedocvspan(typetask *taskptr);
void deletevspan(typetask *taskptr);
void retrieveendsets(typetask *taskptr);
void xaccount(typetask *taskptr);
void createnode_or_account(typetask *taskptr);
void myopen(typetask *taskptr);
void myclose(typetask *taskptr);
void quitxanadu(typetask *taskptr);

/* genf.c */
bool is2dcrum(typecorecrum *ptr);
typecorecrum *getleftson(typecuc *ptr);
typecorecrum *routinegetrightbro(typecorecrum *ptr);
typecorecrum *getrightmostbro(typecorecrum *ptr);
typecorecrum *getleftbro(typecorecrum *ptr);
typecorecrum *getleftmostbro(typecorecrum *ptr);
typecuc *getfather(typecorecrum *ptr);
typecuc *findfullcrum(typecorecrum *descendant);
bool isemptyenfilade(typecuc *ptr);
typecuc *functionweakfindfather(typecorecrum *ptr);
typecuc *findfather(typecorecrum *son);
typecorecrum *findleftbro(typecorecrum *ptr);
typecorecrum *findleftmostbro(typecorecrum *ptr);
typecorecrum *weakfindleftmostbro(typecorecrum *ptr);
typecorecrum *funcfindrightbro(typecorecrum *ptr);
typecorecrum *weakfindrightbro(typecorecrum *ptr);
typecorecrum *findrightmostbro(typecorecrum *leftbro);
typecorecrum *findleftson(typecuc *ptr);
typecorecrum *findrightmostson(typecuc *ptr);
bool toomanysons(typecuc *ptr);
bool roomformoresons(typecuc *ptr);
void levelpush(typecuc *fullcrumptr);
void transferloaf(typecuc *from, typecuc *to);
void levelpull(typecuc *fullcrumptr);
void disown(typecorecrum *crumptr);
void disownnomodify(typecorecrum *crumptr);
void adopt(typecorecrum *new, INT relative, typecorecrum *old);
void ivemodified(typecorecrum *ptr);
_Noreturn void qerror(char *message);
void nferror(char *message);

/* get1.c -- xumain front end; alternates define the same functions */
bool getfinddocscontaining(typetask *taskptr, typespecset *specsetptr);
bool getcopy(typetask *taskptr, typeisa *docisaptr, typeisa *vsaptr, typespecset *localspecsetptr);
bool getinsert(typetask *taskptr, tumbler *docisaptr, tumbler *vsaptr, typetextset *textsetptr);
bool getcreatelink(typetask *taskptr, typeisa *docisaptr, typespecset *fromspecsetptr,
                   typespecset *tospecsetptr, typespecset *threespecsetptr);
bool getfollowlink(typetask *taskptr, typeisa *linkisaptr, INT *whichendptr);
bool getcreatenewversion(typetask *taskptr, typeisa *docisaptr);
bool getretrievedocvspanset(typetask *taskptr, typeisa *docisaptr);
bool getretrievedocvspan(typetask *taskptr, typeisa *docisaptr);
bool getrearrange(typetask *taskptr, typeisa *docisaptr, typecutseq *cutseqptr);
bool getretrievev(typetask *taskptr, typespecset *specsetptr);
bool getfindlinksfromtothree(typetask *taskptr, typespecset *fromvspecsetptr,
                             typespecset *tovspecsetptr, typespecset *threevspecsetptr,
                             typeispanset *homesetptr);
bool getfindnumoflinksfromtothree(typetask *taskptr, typespecset *fromvspecsetptr,
                                  typespecset *tovspecsetptr, typespecset *threevspecsetptr,
                                  typeispanset *homesetptr);
bool getfindnextnlinksfromtothree(typetask *taskptr, typespecset *fromvspecsetptr,
                                  typespecset *tovspecsetptr, typespecset *threevspecsetptr,
                                  typeispanset *homesetptr, typeisa *lastlinkptr, INT *nptr);
bool getshowrelationof2versions(typetask *taskptr, typespecset *version1ptr,
                                typespecset *version2ptr);
void getcreatenewdocument(void);
bool getdeletevspan(typetask *taskptr, typeisa *docisaptr, typevspan *vspanptr);
void setdebug(typetask *taskptr);
void playwithalloc(typetask *taskptr);
bool getretrieveendsets(typetask *taskptr, typespecset *specsetptr);
bool getxaccount(typetask *taskptr, typeisa *accountptr);
bool getcreatenode_or_account(typetask *taskptr, tumbler *tp);
int getopen(typetask *taskptr, tumbler *tp, INT *typep, INT *modep);
int getclose(typetask *taskptr, tumbler *tp);

/* get1fe.c -- FEBE front end; alternates define the same functions */
bool kluge(void);
void logaccount(tumbler *tp);

/* get2.c -- xumain front end; alternates define the same functions */
bool getnum(typetask *taskptr, INT *numptr);
bool eatchar(typetask *taskptr, int c);
bool needchar(typetask *taskptr, int c);
bool getnumber(typetask *taskptr, INT *numptr);
bool gettumbler(typetask *taskptr, tumbler *tumblerptr);
bool getbool(typetask *taskptr, bool *boolptr);
bool getisa(typetask *taskptr, typeisa *isaptr);
bool getvsa(typetask *taskptr, tumbler *vsaptr);
bool getrequest(typetask *taskptr, INT *requestptr);
bool validrequest(typetask *taskptr, INT request);
bool validaccount(typetask *taskptr, typeisa *accountptr);
bool getspecset(typetask *taskptr, typespecset *specsetptr);
bool getvspec(typetask *taskptr, typevspec *vspecptr);
bool getspanset(typetask *taskptr, typespanset *spansetptr, int id);
bool getspan(typetask *taskptr, typespan *spanptr, int id);
bool gettextset(typetask *taskptr, typetextset *textsetptr);
bool gettext(typetask *taskptr, typetext *textptr);
bool getcutseq(typetask *taskptr, typecutseq *cutseqptr);
bool getboolset(typetask *taskptr, typeboolsetnode **boolsetptr);

/* get2fe.c -- FEBE front end; alternates define the same functions */
void pushc(typetask *taskptr, int c);
char pullc(typetask *taskptr);
bool gettdigit(typetask *taskptr, INT *valueptr);

/* granf1.c */
bool findorgl(typetask *taskptr, INT *granfptr, typeisa *isaptr, INT **orglptr, int type);
bool inserttextingranf(typetask *taskptr, INT *granfptr, typehint *hintptr, typetextset textset,
                       typeispanset *ispansetptr);
bool createorglingranf(typetask *taskptr, INT *granfptr, typehint *hintptr, typeisa *isaptr);
bool ispanset2vstuffset(typetask *taskptr, INT *granfptr, typeispanset ispanset,
                        typevstuffset *vstuffsetptr);

/* granf2.c */
INT *fetchorglgr(typetask *taskptr, INT *fullcrumptr, typeisa *address);
bool inserttextgr(typetask *taskptr, INT *fullcrumptr, typehint *hintptr, typetextset textset,
                  typeispanset *ispansetptr);
bool createorglgr(typetask *taskptr, INT *fullcrumptr, typehint *hintptr, typeisa *isaptr);
bool findisatoinsertgr(typecuc *fullcrumptr, typehint *hintptr, typeisa *isaptr);
bool isaexistsgr(typecuc *crumptr, typeisa *isaptr);
void findpreviousisagr(typecorecrum *crumptr, typeisa *upperbound, typeisa *offset);
void findlastisaincbcgr(typecbc *ptr, typeisa *offset);
typevstuffset *ispan2vstuffset(typetask *taskptr, INT *fullcrumptr, typeispan *ispanptr,
                               typevstuffset *vstuffsetptr);

/* init.c */
void nullfun(typetask *taskptr);
void init(bool safe);
FILE *openfebelog(const char *path);

/* xuerror.c */
void dorequest(typetask *taskptr, typerequest request);

/* insert.c */
void insertseq(typecuc *fullcrumptr, tumbler *address, typegranbottomcruminfo *info);
bool fillupcbcseq(typecbc *ptr, tumbler *crumboundary, typegranbottomcruminfo *info);

/* insertnd.c */
void insertnd(typetask *taskptr, typecuc *fullcrumptr, typewid *origin, typewid *width,
              type2dbottomcruminfo *infoptr, INT index);
void makegappm(typetask *taskptr, typecuc *fullcrumptr, typewid *origin, typewid *width);
void findaddressofsecondcutforinsert(tumbler *position, tumbler *secondcut);
INT doinsertnd(typecuc *father, typewid *origin, typewid *width, type2dbottomcruminfo *infoptr,
               INT index);
void firstinsertionnd(typecuc *father, typewid *origin, typewid *width,
                      type2dbottomcruminfo *infoptr);
INT insertmorend(typecuc *father, typedsp *offset, typewid *origin, typewid *width,
                 type2dbottomcruminfo *infoptr, INT index);
INT insertcbcnd(typecuc *father, typedsp *grasp, typewid *origin, typewid *width,
                type2dbottomcruminfo *infoptr);
typecorecrum *findsontoinsertundernd(typecuc *father, typedsp *grasp, typewid *origin,
                                     typewid *width, INT index);
bool isanextensionnd(typecbc *ptr, typedsp *offsetptr, typedsp *originptr,
                     type2dbottomcruminfo *infoptr);

/* makeroom.c */
void makeroomonleftnd(typecuc *father, typedsp *offset, typewid *origin, typedsp *grasp);
void expandcrumleftward(typecorecrum *crumptr, tumbler *newdsp, tumbler *base, INT index);

/* multiloaf.c */
void dumpincoretables(void);
void dumpfdhashtable(void);
void dumpfdorderedtable(void);
void initincorealloctables(void);
void savepartialdiskalloctabletodisk(void);
void readpartialdiskalloctablefromdisk(void);
void addallocatedloaftopartialallocedtables(typediskloafptr dp, INT size);
INT fdhash(INT diskblocknumber);
typediskloafptr partialdiskalloc(INT size, INT *newloafp);

/* ndcuts.c */
void makecutsnd(typecuc *fullcrumptr, typeknives *knives);
void makecutsdownnd(typecuc *fullcrumptr, typewid *offset, typeknives *knives);
void makecutsbackuptohere(typecuc *ptr, typewid *offset, typeknives *knives);
void cutsons(typecuc *ptr, typewid *offset, typeknives *knives);
void makeithcutonson(typecorecrum *ptr, typewid *offset, typecorecrum *son, typewid *grasp,
                     typeknives *knives, INT i);
void peelsoncorrectly(typecorecrum *ptr, typewid *offset, typecorecrum *son, typewid *grasp,
                      typeknives *knives, INT i);
bool crumleftofithcut(typecorecrum *ptr, typewid *offset, typeknives *knives, INT i);
int peeloffcorrectson(typecorecrum *ptr, typeknives *knives);
void newpeelcrumoffnd(typecorecrum *ptr, typecorecrum *newuncle);
bool crumiscut(typecuc *ptr, typewid *offset, typeknives *knives);
bool crumiscutbyithknife(typecuc *ptr, typewid *offset, typeknives *knives, INT i);
bool sonsarecut(typecuc *ptr, typewid *offset, typeknives *knives);
void slicecbcpm(typecorecrum *ptr, typewid *offset, typecorecrum *new, tumbler *cut, INT index);

/* ndinters.c */
void newfindintersectionnd(typecuc *fullcrumptr, typeknives *knives, typecuc **ptrptr,
                           typewid *offset);
bool cutinthiscrumnd(typecorecrum *ptr, typewid *offset, typeknives *knives);
bool allcutswiththiscrumnd(typecorecrum *ptr, typewid *offset, typeknives *knives);

/* orglinks.c */
bool appendpm(typetask *taskptr, typeisa *docisaptr, typetextset textset);
void findvsatoappend(typecorecrum *ptr, tumbler *vsaptr);
void findnextaddressinvspace(typecorecrum *crumptr, typewid *offsetptr, tumbler *nextvspacestartptr,
                             tumbler *vsaptr);
bool insertpm(typetask *taskptr, tumbler *orglisa, INT *orgl, tumbler *vsaptr,
              typesporglset sporglset);
bool rearrangepm(typetask *taskptr, tumbler *docisaptr, INT *docorgl, typecutseq *cutseqptr);
bool deletevspanpm(typetask *taskptr, tumbler *docisaptr, INT *docorgl, typevspan *vspanptr);
bool retrievedocumentpartofvspanpm(typetask *taskptr, INT *orgl, typevspan *vspanptr);
bool retrievevspanpm(typetask *taskptr, INT *orgl, typevspan *vspanptr);
bool retrievevspansetpm(typetask *taskptr, INT *orgl, typevspanset *vspansetptr);
void walkorglonvpm(typetask *taskptr, typecorecrum *crumptr, tumbler *voffset,
                   typevspanset *vspansetptr);
typevspan *makevspan(typetask *taskptr, typevspan *spanptr, typevspan *nextspan);
void cleanupvspanlist(typetask *taskptr, typevspanset *vspansetptr);
void putvspaninlist(typetask *taskptr, typevspan *spanptr, typevspanset *spansetptr);
typevspanset *ispan2vspanset(typetask *taskptr, INT *orgl, typeispan *ispanptr,
                             typevspanset *vspansetptr);
typeispanset *vspanset2ispanset(typetask *taskptr, INT *orgl, typevspanset vspanptr,
                                typeispanset *ispansetptr);
typespanset *permute(typetask *taskptr, INT *orgl, typespanset restrictionspanset,
                     INT restrictionindex, typespanset *targspansetptr, INT targindex);
typespanset *span2spanset(typetask *taskptr, INT *orgl, typespanset restrictionspanptr,
                          INT restrictionindex, typespanset *targspansetptr, INT targindex);
typeitem *onitemlist(typetask *taskptr, typeitem *itemptr, typeitemset *itemsetptr);
bool isemptyorgl(INT *fullcrumptr);

/* put.c -- xumain front end; alternates define the same functions */
void prompt(typetask *taskptr, char *string);
void error(typetask *taskptr, char *string);
void puttumbler(FILE *outfile, tumbler *tumblerptr);
void putnum(FILE *outfile, INT num);
void putisa(typetask *taskptr, typeisa *isaptr);
void putitemset(typetask *taskptr, typeitemset itemset);
void putitem(typetask *taskptr, typeitem *itemptr);
void putspan(typetask *taskptr, typespan *spanptr);
void puttext(typetask *taskptr, typetext *textptr);
void putspanpairset(typetask *taskptr, typespanpairset spanpairset);
void putspanpair(typetask *taskptr, typespanpair *spanpair);
void putcreatelink(typetask *taskptr, typeisa *istreamptr);
void putfollowlink(typetask *taskptr, typespecset specset);
void putretrievedocvspanset(typetask *taskptr, typespanset *spansetptr);
void putretrievedocvspan(typetask *taskptr, typespan *vspanptr);
void putretrievev(typetask *taskptr, typevstuffset *vstuffsetptr);
void putfindlinksfromtothree(typetask *taskptr, typelinkset linkset);
void putfindnumoflinksfromtothree(typetask *taskptr, INT num);
void putfindnextnlinksfromtothree(typetask *taskptr, INT n, typelinkset nextlinkset);
void putshowrelationof2versions(typetask *taskptr, typespanpairset relation);
void putcreatenewdocument(typetask *taskptr, typeisa *newdocisaptr);
void putcreatenewversion(typetask *taskptr, typeisa *newdocisaptr);
void putfinddocscontaining(typetask *taskptr, typeitemset addressset);
void putretrieveendsets(typetask *taskptr, typespecset fromset, typespecset toset,
                        typespecset threeset);
void putinsert(typetask *taskptr);
void putcopy(typetask *taskptr);
void putdeletevspan(typetask *taskptr);
void putrearrange(typetask *taskptr);
void putrequestfailed(typetask *taskptr);
void putxaccount(typetask *taskptr);
void putcreatenode_or_account(typetask *taskptr, tumbler *tp);
void putopen(typetask *taskptr, tumbler *tp);
void putclose(typetask *taskptr);
void putquitxanadu(typetask *taskptr);

/* putfe.c -- FEBE front end; alternates define the same functions */
void xuputc(int c, FILE *fd);
void xuputstring(char *string, FILE *fd);
void sendresultoutput(typetask *taskptr);
void putnumber(FILE *outfile, INT num);
void puttextset(typetask *taskptr, typetext **textptrptr);

/* rcfile.c */
void processrcfile(void);

/* recombine.c */
void recombine(typecuc *father);
void recombineseq(typecuc *father);
void takeovernephewsseq(typecorecrum *me);
void eatbrossubtreeseq(typecuc *me);
void recombinend(typecuc *father);
bool randomness(double probability);
bool ishouldbother(typecuc *dest, typecuc *src);
int takeovernephewsnd(typecuc **meptr, typecuc **broptr);
void eatbrossubtreend(typecuc *me, typecuc *bro);
void takenephewnd(typecuc *me, typecuc *nephew);
void fixdspsofbroschildren(typecuc *me, typecuc *bro);
void getorderedsons(typecuc *father, typecorecrum *sons[], INT maxsons);
void shellsort(typecorecrum *v[], INT n);
INT comparecrumsdiagonally(typecorecrum *a, typecorecrum *b);
void fixincoresubtreewids(typecuc *ptr);

/* retrie.c */
typecrumcontext *retrievecrums(typecuc *fullcrumptr, tumbler *address, INT index);
typecontext *retrieve(typecuc *fullcrumptr, tumbler *address, INT index);
typecontext *retrieverestricted(typecuc *fullcrumptr, typespan *span1ptr, INT index1,
                                typespan *span2ptr, INT index2, typeisa *docisaptr);
typecontext *retrieveinarea(typecuc *fullcrumptr, tumbler *span1start, tumbler *span1end,
                            INT index1, tumbler *span2start, tumbler *span2end, INT index2,
                            typebottomcruminfo *infoptr);
typecontext *retrieveinspan(typecuc *fullcrumptr, tumbler *spanstart, tumbler *spanend, INT index);
typecontext *findlastcbcseq(typecorecrum *fullcrumptr);
typecrumcontext *findcbcseqcrum(typecorecrum *ptr, typedsp *offsetptr, tumbler *address);
typecontext *findcbcseq(typecorecrum *ptr, typedsp *offsetptr, tumbler *address);
typecontext *findcbcnd(typecorecrum *father, typewid *offsetptr, tumbler *address, INT index);
void findcbcinarea2d(typecorecrum *crumptr, typedsp *offsetptr, tumbler *span1start,
                     tumbler *span1end, INT index1, tumbler *span2start, tumbler *span2end,
                     INT index2, typecontext **headptr, typebottomcruminfo *infoptr);
bool crumqualifies2d(typecorecrum *crumptr, typedsp *offset, tumbler *span1start, tumbler *span1end,
                     INT index1, tumbler *span2start, tumbler *span2end, INT index2,
                     type2dbottomcruminfo *infoptr);
void findcbcinspanseq(typecorecrum *crumptr, typewid *offsetptr, tumbler *spanstart,
                      tumbler *spanend, typecontext **headptr);
void prologuend(typecorecrum *ptr, typedsp *offset, typedsp *grasp, typedsp *reach);
INT whereoncrum(typecorecrum *ptr, typewid *offset, tumbler *address, INT index);
bool crumintersectsspanseq(typecorecrum *crumptr, tumbler *offsetptr, tumbler *spanstart,
                           tumbler *spanend);

/* socketbe.c */
int open_sock(void);
void crash(int sig);

/* spanf1.c */
bool insertspanf(typetask *taskptr, INT *spanfptr, typeisa *isaptr, typesporglset sporglset,
                 INT spantype);
bool findlinksfromtothreesp(typetask *taskptr, INT *spanfptr, typespecset fromvspecset,
                            typespecset tovspecset, typespecset threevspecset, typeispan *orglrange,
                            typelinkset *linksetptr);
bool findnumoflinksfromtothreesp(typetask *taskptr, INT *spanfptr, typespecset fromvspecset,
                                 typespecset tovspecset, typespecset threevspecset,
                                 typeispan *orglrange, INT *numptr);
bool findnextnlinksfromtothreesp(typetask *taskptr, typespecset fromvspecset,
                                 typespecset tovspecset, typespecset threevspecset,
                                 typeispan *orglrangeptr, typeisa *lastlinkisaptr,
                                 typelinkset *nextlinksetptr, INT *nptr);
bool finddocscontainingsp(typetask *taskptr, typespanset ispanset, typelinkset *addresssetptr);
bool retrieveendsetsfromspanf(typetask *taskptr, typespecset specset, typespecset *fromsetptr,
                              typespecset *tosetptr, typespecset *threesetptr);
bool retrievesporglsetinrange(typetask *taskptr, typesporglset sporglptr, typespan *whichspace,
                              typesporglset *sporglsetptr);

/* spanf2.c */
bool isinlinklist(typelinkset linkset, typeisa *linkisaptr);
void onlinklist(typetask *taskptr, typelinkset *linksetptr, typeisa *linkisaptr);
void intersectlinksets(typetask *taskptr, typelinkset linkset1, typelinkset linkset2,
                       typelinkset linkset3, typelinkset *linkset4ptr);
typelink *makelinkitem(typetask *taskptr, typeisa *linkisa);

/* split.c */
bool splitcrumupwards(typecuc *father);
void splitcrum(typecuc *father);
void splitcrumseq(typecuc *father);
void splitcrumsp(typecuc *father);
void splitcrumpminthiscrum(typecuc *father);
void splitcrumpm(typecuc *father);
void peelcrumoffnd(typecorecrum *ptr);

/* sporgl.c */
bool specset2sporglset(typetask *taskptr, typespecset specset, typesporglset *sporglsetptr,
                       int type);
typesporglset *vspanset2sporglset(typetask *taskptr, typeisa *docisa, typevspanset vspanset,
                                  typesporglset *sporglsetptr, int type);
bool link2sporglset(typetask *taskptr, typeisa *linkisa, typesporglset *sporglsetptr, INT whichend,
                    int type);
bool linksporglset2specset(typetask *taskptr, typeisa *homedoc, typesporglset sporglset,
                           typespecset *specsetptr, int type);
void linksporglset2vspec(typetask *taskptr, typeisa *homedoc, typesporglset *sporglsetptr,
                         typevspec *specptr, int type);
void sporglset2vspanset(typetask *taskptr, typeisa *homedoc, typesporglset *sporglsetptr,
                        typevspanset *vspansetptr, int type);
void unpacksporgl(typesporglset sporglptr, tumbler *streamptr, tumbler *widthptr,
                  type2dbottomcruminfo *infoptr);
void contextintosporgl(type2dcontext *context, tumbler *linkid, typesporgl *sporglptr, INT index);
void sporglset2linkset(typetask *taskptr, typecuc *spanfptr, typesporglset sporglset,
                       typelinkset *linksetptr, typeispan *homeset, INT spantype);
void sporglset2linksetinrange(typetask *taskptr, typecuc *spanfptr, typesporglset sporglset,
                              typelinkset *linksetptr, typeispan *orglrange, INT spantype);

/* task.c */
void inittask(typetask *taskptr);
bool getaccount(typetask *taskptr, typeisa *accountptr);
INT *taskalloc(typetask *taskptr, INT nbytes);
INT *talloc(typetask *taskptr, INT nbytes);
void tfree(typetask *taskptr);
void tfreeexplicit(typetask *taskptr, char *ptr);
void tfreeitemset(typetask *taskptr, typeitemset itemset);

/* test.c */
void foo(char *msg);
void foospan(char *msg, typespan *span);
void foospanset(char *msg, typespan *spanset);
void dumpspanset(typespan *spanset);
void foocrum(char *msg, typecorecrum *crumptr);
void foohex(char *msg, INT num);
void foopointer(char *msg, const void *ptr);
void foodec(char *msg, INT num);
void foocontext(char *msg, typecontext *context);
void foocontextlist(char *msg, typecontext *context);
void fooitemset(char *msg, typeitemset iptr);
void fooitem(char *msg, typeitem *iptr);
void footumbler(char *msg, tumbler *tptr);
void foodsp(char *msg, typedsp *dptr, INT enftype);
void foowid(char *msg, typewid *wptr, INT enftype);
void dumpsubtree(typecuc *father);
void dumpwholesubtree(typecuc *father);
void assertspecisstring(typespecset specptr, char *string);
bool asserttreeisok(typecorecrum *ptr);
void assertsubtreeisok(typecorecrum *ptr);
void assertsonswispmatchesfather(typecuc *father);
void assertwidsarepositive(typecorecrum *ptr);
void dumpwholetree(typecorecrum *ptr);
int checkwholesubtree(typecuc *father);
int check(typecuc *ptr);
void dump(typecorecrum *ptr);
void yesdump(typecorecrum *ptr);
void dumphedr(typecorecrumhedr *ptr);
void dumpwid(typewid *widptr, INT enftype);
void dumpdsp(typewid *dspptr, INT enftype);
void dumpinfo(typegranbottomcruminfo *infoptr, INT enftype);
void dumptumbler(tumbler *tumblerptr);
void displaycutspm(typeknives *knivesptr);
void dumphint(typehint *hintptr);
void examine(typetask *taskptr);
void showorgl(typetask *taskptr);
void showsubtree(typecorecrum *father);
void showistream(typecuc *granfptr);
void showspanf(typecuc *spanfptr);
void doshowspanf(typecorecrum *crumptr, typedsp *offsetptr, INT enfheight);
void showspanfcrum(typecorecrum *crumptr, typedsp *offsetptr, INT enfheight);
void dumpmem(char *loc, unsigned count);
void dumpgranfwids(typetask *taskptr);
void showgranwids(typecorecrum *crum, INT down, tumbler *retptr);
void dumppoomwisps(typecorecrum *orgl);
void showpoomwisps(typecuc *crum, INT down);
void dumpistreamgr(typecuc *crumptr);
void dodumpistreamgr(typecuc *crumptr, tumbler *offsetptr);
void dumpmoleculegr(tumbler *offsetptr, typecbc *cbcptr);
void dumpisagr(tumbler *offsetptr);
typecorecrum *checkenftypes(typecuc *father, char *message);
typecorecrum *checkthebleedingcrum(typecorecrum *crumptr);
void teststack(void);
char *enftypestring(INT type);
typecorecrum *sonoriginok(typecorecrum *father);
void dumpcontextlist(typecontext *context);
void dumpcontext(typecontext *context);
void dumpitemset(typeitemset itemset);
void dumpitem(typeitem *itemptr);
void dumpspan(typespan *spanptr);
void dumptext(typetext *textptr);
void ioinfo(typetask *taskptr);
void showenfilades(typetask *taskptr);
char *itemidstring(typeitem *item);
void checkitem(char *msg, typeitem *ptr);
void checkpointer(char *msg, char *ptr);
void dumpspanpairset(typespanpairset spanpairset);
void dumpspanpair(typespanpair *spanpair);
void dumphexstuff(char *ptr);
void checknumofsons(typecuc *ptr);
void nchecknumofsons(typecuc *ptr);

/* tumble.c */
bool tumblereq(tumbler *a, tumbler *b);
bool tumbleraccounteq(tumbler *aptr, tumbler *bptr);
INT tumblercmp(tumbler *aptr, tumbler *bptr);
INT intervalcmp(tumbler *left, tumbler *right, tumbler *address);
bool tumblercheckptr(tumbler *ptr, INT *crumptr);
bool tumblercheck(tumbler *ptr);
bool tumblerisvalid(tumbler *ptr);
bool is1story(tumbler *tumblerptr);
INT nstories(tumbler *tumblerptr);
INT tumblerlength(tumbler *tumblerptr);
INT lastdigitintumbler(tumbler *tumblerptr);
void tumblerjustify(tumbler *tumblerptr);
void partialtumblerjustify(tumbler *tumblerptr);
void tumblercopy(tumbler *fromptr, tumbler *toptr);
void tumblermax(tumbler *aptr, tumbler *bptr, tumbler *cptr);
void functiontumbleradd(tumbler *aptr, tumbler *bptr, tumbler *cptr);
void tumblersub(tumbler *aptr, tumbler *bptr, tumbler *cptr);
void absadd(tumbler *aptr, tumbler *bptr, tumbler *cptr);
void strongsub(tumbler *aptr, tumbler *bptr, tumbler *cptr);
void weaksub(tumbler *aptr, tumbler *bptr, tumbler *cptr);
INT tumblerintdiff(tumbler *aptr, tumbler *bptr);
void tumblerincrement(tumbler *aptr, INT rightshift, INT bint, tumbler *cptr);
void tumblertruncate(tumbler *aptr, INT bint, tumbler *cptr);
void prefixtumbler(tumbler *aptr, INT bint, tumbler *cptr);
void beheadtumbler(tumbler *aptr, tumbler *bptr);
void docidandvstream2tumbler(tumbler *docid, tumbler *vstream, tumbler *tumbleptr);

/* tumbleari.c */
INT tumblerptrtofixed(humber p, tumbler *tptr);
INT tumblerfixedtoptr(tumbler *ptr, humber p);
humber fooalloc(UINT size);
void foofree(humber ptr);
UINT calculatetotallength(UINT lengthofbody);
humber humberput(INT i, humber humberfoo, UINT *lengthofhumberptr);
humber humber3put(INT i, humber humberfoo, UINT *lengthofhumberptr);
UINT functionintof(humber h);
UINT intlengthoflength(UINT i);
UINT lengthoflength(humber ptr);
humber exponentof(humber ptr);
UINT lengthofexp(tumbler *ptr);
UINT functionlengthof(humber ptr);
humber mantissaof(humber ptr);

/* usefull.c */
void setmem(char *addr, unsigned count, int byte);
void mymovmem(char *source, char *dest, unsigned count);

/* wisp.c */
void dspadd(typedsp *a, typewisp *b, typedsp *c, INT enftype);
void dspsub(typedsp *a, typewisp *b, typedsp *c, INT enftype);
int setwispupwards(typecuc *ptr, INT testflag);
void setwispsofsons(typecuc *ptr);
bool setwisp(typecorecrum *ptr);
bool setwidseq(typecuc *father);
bool setwispnd(typecuc *father);
void didntchangewisps(void);
void setwidnd(typecuc *father);
bool iszerolock(tumbler *lock, unsigned loxize);
bool lockeq(tumbler *lock1, tumbler *lock2, unsigned loxize);
void lockadd(tumbler *lock1, tumbler *lock2, tumbler *lock3, unsigned loxize);
void locksubtract(tumbler *lock1, tumbler *lock2, tumbler *lock3, unsigned loxize);
void lockmin(tumbler *lock1, tumbler *lock2, tumbler *lock3, unsigned loxize);
void lockmax(tumbler *lock1, tumbler *lock2, tumbler *lock3, unsigned loxize);
bool lockis1story(tumbler *lock, unsigned loxize);

/* xumain.c -- xumain (xumain.c); alternates define the same functions */
bool getmuchtext(typetask *taskptr, typetext *textptr);

#endif /* XU_PROTOS_H */
