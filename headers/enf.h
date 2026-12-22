/* Copyright � 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/* enf.h */
/* general enfilade header file - does not include common.h */


/* wid and dsp index for gr */
#define WIDTH  0

/* wid and dsp indexes for sp */
#define ORGLRANGE 0
#define SPANRANGE 1

/* wid and dsp indexes for pm */
#define I  0
#define V  1

#define DSPSIZEGR 1
#define WIDSIZEGR 1
#define DSPSIZESP 2
#define WIDSIZESP 2
#define DSPSIZEPM 2
#define WIDSIZEPM 2

/*
**        Note that dsp's of gr are not stored on crums
**          themselves, but are discovered thru tree walking
**
**                    wid             dsp
**         -----------------------------------------
**        |
**   gr:  |           WIDTH           WIDTH
**        |
**   sp:  |         ORGLRANGE         ORGLRANGE
**        |           SPANRANGE         SPANRANGE
**        |
**   pm:  |             I                     I
**        |               V                     V
**        |
*/



#define MAXLOXIZE 2

struct structwid {
        tumbler dsas[MAXLOXIZE];
};
typedef struct structwid typewid;
typedef typewid typedsp;
typedef typewid typewisp;

                        /*  wid & dsp */
#define movewisp(A,B) movmem((A),(B),sizeof(typewisp))
/*#define movewisp(A,B)  ((typewisp)(*(B))) = ((typewisp)(*(A)))*/
#define widsize(A) ((A)==GRAN?WIDSIZEGR:((A)==SPAN?WIDSIZESP:WIDSIZEPM))
#define dspsize(A) ((A)==GRAN?DSPSIZEGR:((A)==SPAN?DSPSIZESP:DSPSIZEPM))



/*#define moveinfo(A,B) ((typebottomcruminfo)(*(B))) = ((typebottomcruminfo)(*(A)))*/
/*#define move2dinfo(A,B) ((type2dbottomcruminfo)(*(B))) = ((type2dbottomcruminfo)(*(A)))*/

#define GRAN            1
#define POOM            2
#define SPAN            3

typedef INT typediskloafptrdigit; /*long  disk block number*/

typedef struct disktypeloafstruct{
	typediskloafptrdigit diskblocknumber;
	INT		insidediskblocknumber;
} typediskloafptr;

#define DISKPTRNULL -1  /* invalid disk pointer */

#define MAXUCINLOAF 6
#define MAXBCINLOAF    1        /* so text will fit *//* as you wish */
#define MAX2DBCINLOAF   4       /* for a start */

#define GRANNULL	0
#define GRANTEXT        1
#define GRANORGL        2
#define GRANCLEARLYILLEGALINFO 42


/* typegrantext */
typedef struct structgrantext {
        char textstring[GRANTEXTLENGTH];
        unsigned textlength;
} typegrantext;


struct structorgl {
        struct structcuc *orglptr;
        typediskloafptr diskorglptr;
} ;


/* typegranorgl */
typedef struct structgranorgl {
        struct structcuc *orglptr;
        typediskloafptr diskorglptr;
        bool orglincore;
} typegranorgl;

/* typegranstuff */
typedef union uniongranstuff {
        typegrantext textstuff;
        typegranorgl orglstuff;
}typegranstuff  ;

/* typegranbottomcruminfo */
typedef struct structgranbottomcruminfo {
        typegranstuff granstuff;
        INT infotype;
} typegranbottomcruminfo;

/* type2dbottomcruminfo */
typedef struct struct2dbottomcruminfo {
        tumbler homedoc;
}type2dbottomcruminfo ;
#define move2dinfo(A,B) movmem((A),(B),sizeof(type2dbottomcruminfo))

/* typebottomcruminfo */
typedef union unionbottomcruminfo {
        typegranbottomcruminfo granbottomcruminfo;
        type2dbottomcruminfo x2dbottomcruminfo;
} typebottomcruminfo;
#define moveinfo(A,B) movmem((A),(B),sizeof(typebottomcruminfo))

/* enf stuff */

/* typecorecrumhedr */
struct  structcorecrumhedr {
        bool isapex BIT; /* TRUE if this is the fullcrum */
        SINT height;       /* 0 => this is bottom crum */
        SINT cenftype;    /* GRAN, SPAN, or POOM */
        bool modified BIT;
        bool isleftmost BIT; /* whether I'm leftmost sibling */
        struct structcorecrumhedr *nextcrum,
                     *prevcrum;
                        /* doubly linked circular list of */
                        /*   all corecrums for grim reaping */
        /*SINT*/unsigned char age;         /* for deciding to grimly reap */
        struct structcorecrumhedr *leftbroorfather;
                /* if it is NULL then this is fullcrum */
                /* father if leftmost, else leftbro */
        struct structcorecrumhedr *rightbro;
                /* if none, this == NULL */
        typewid cwid;
        typedsp cdsp;
} ;
typedef struct structcorecrumhedr typecorecrumhedr;
typedef typecorecrumhedr typecorecrum;

/* typecuc */   /* core upper crum */
struct structcuc {
/*        typecorecrumhedr        xcorecrumhedr;*/
        bool isapex BIT; /* TRUE if this is the fullcrum */
        SINT height;       /* 0 => this is bottom crum */
        SINT cenftype;    /* GRAN, SPAN, or POOM */
        bool modified BIT;
        bool isleftmost BIT; /* whether I'm leftmost sibling */
        typecorecrum *nextcrum,
                     *prevcrum;
                        /* doubly linked circular list of */
                        /*   all corecrums for grim reaping */
        /*SINT*/unsigned char age;         /* for deciding to grimly reap */
        typecorecrum *leftbroorfather;
                /* if it is NULL then this is fullcrum */
                /* father if leftmost, else leftbro */
        typecorecrum *rightbro;
                /* if none, this == NULL */
        typewid cwid;
        typedsp cdsp;

/*bottom of hedr*/
        typediskloafptr sonorigin;
                /* if son didn't come from disk, this should */
                /* be DISKPTRNULL */
        typecorecrum            *leftson;
                /* if no sons in core this == NULL */
        INT                      numberofsons;
} ;
typedef struct structcuc  typecuc;

/* typecbc */   /* core bottom crum */
struct structcbc {
/*        typecorecrumhedr        xcorecrumhedr;*/
        bool isapex BIT; /* TRUE if this is the fullcrum */
        SINT height;       /* 0 => this is bottom crum */
        SINT cenftype;    /* GRAN, SPAN, or POOM */
        bool modified BIT;
        bool isleftmost BIT; /* whether I'm leftmost sibling */
        typecorecrum *nextcrum,
                     *prevcrum;
                        /* doubly linked circular list of */
                        /*   all corecrums for grim reaping */
        /*SINT*/unsigned char age;         /* for deciding to grimly reap */
        typecorecrum *leftbroorfather;
                /* if it is NULL then this is fullcrum */
                /* father if leftmost, else leftbro */
        typecorecrum *rightbro;
                /* if none, this == NULL */
        typewid cwid;
        typedsp cdsp;
/*bottom of hedr*/
        typegranbottomcruminfo      cinfo;
};
typedef struct structcbc typecbc;
/* type2dcbc */   /* 2d core bottom crum */
struct struct2dcbc {
/*        typecorecrumhedr        xcorecrumhedr;*/
        bool isapex BIT; /* TRUE if this is the fullcrum */
        SINT height;       /* 0 => this is bottom crum */
        SINT cenftype;    /* GRAN, SPAN, or POOM */
        bool modified BIT;
        bool isleftmost BIT; /* whether I'm leftmost sibling */
        typecorecrum *nextcrum,
                     *prevcrum;
                        /* doubly linked circular list of */
                        /*   all corecrums for grim reaping */
        /*SINT*/unsigned char age;         /* for deciding to grimly reap */
        typecorecrum *leftbroorfather;
                /* if it is NULL then this is fullcrum */
                /* father if leftmost, else leftbro */
        typecorecrum *rightbro;
                /* if none, this == NULL */
        typewid cwid;
        typedsp cdsp;
/*bottom of hedr*/
        type2dbottomcruminfo      c2dinfo;
};
typedef struct struct2dcbc type2dcbc;


/* relatives  used as parameters to adopt*/
#define LEFTMOSTSON     0
#define RIGHTMOSTSON    1
#define SON             LEFTMOSTSON
#define LEFTBRO         2
#define RIGHTBRO        3



typedef struct structcontext {
        struct structcontext *nextcontext;
        INT contexttype;
        typedsp totaloffset;
        typewid contextwid;
        typebottomcruminfo contextinfo;
} typecontext;

typedef struct struct2dcontext {
        /*typecontext*/struct struct2dcontext *nextcontext;
        INT contexttype;
        typedsp totaloffset;
        typewid contextwid;
        type2dbottomcruminfo context2dinfo;
} type2dcontext;

typedef struct structcrumcontext {
        struct structcrumcontext *nextcrumcontext;
        typecbc *corecrum;
        typedsp totaloffset;
} typecrumcontext;

/* this is nd internal version of cutseq */
typedef struct structknives {
        INT nblades;
        tumbler blades[MAXCUTS];
        INT dimension;  /* always V, assigned by rearrange2d */
}typeknives;


/* src/genf.c */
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
typecorecrum *funcfindrightbro(register typecorecrum *ptr);
typecorecrum *weakfindrightbro(typecorecrum *ptr);
typecorecrum *findrightmostbro(typecorecrum *leftbro);
typecorecrum *findleftson(register typecuc *ptr);
typecorecrum *findrightmostson(typecuc *ptr);
bool toomanysons(typecuc *ptr);
bool roomformoresons(typecuc *ptr);
int levelpush(typecuc *fullcrumptr);
int transferloaf(typecuc *from, typecuc *to);
int levelpull(typecuc *fullcrumptr);
int disown(typecorecrum *crumptr);
int disownnomodify(typecorecrum *crumptr);
int adopt(typecorecrum *new, int relative, typecorecrum *old);
int ivemodified(typecorecrum *ptr);
int qerror(char *message);
int nferror(char *message);
#define isfullcrum(x) ((bool)((typecorecrum *)(x))->isapex)

/* credel.c */
/* These next two are macros right now.
	extern void          rejuvinate();
	extern void          rejuvinateifnotRESERVED();
*/
/* src/credel.c */
int *eallocwithtag(unsigned nbytes, tagtype tag);
int *ealloc(unsigned nbytes);
void efree(char *ptr);
void initgrimreaper(void);
int grimlyreap(void);
bool isreapable(int *fuckinap, typecorecrum *localreaper);
int reap(typecorecrum *localreaper);
int testforrejuvinate(register typecorecrum *ptr);
int funcrejuvinate(register typecorecrum *ptr);
void reserve(typecorecrum *ptr);
void testforreservedness(char *msg);
void subtreefree(typecorecrum *ptr);
void freecrum(typecorecrum *ptr);
void loaffree(typecuc *father);
void orglfree(typecuc *ptr);
typecuc *createenf(int enftype);
typecorecrum *createcrum(int crumheight, int enftype);
void initcrum(int crumheight, int enftype, typecorecrum *ptr);
typecorecrum *createcruminternal(int crumheight, int enftype, typecorecrum *allocated);
int initqueues(void);
int dumptable(void);
char *allocfromqueue(int n);
void freetoqueue(char *ptr);
int xgrabmorecore(void);

/* src/test.c */
int foo(char *msg);
int foocrum(char *msg, typecorecrum *crumptr);
int foohex(char *msg, int num);
int foodec(char *msg, int num);
int foocontext(char *msg, typecontext *context);
int foocontextlist(char *msg, typecontext *context);
int footumbler(char *msg, tumbler *tptr);
int foodsp(char *msg, typedsp *dptr, int enftype);
int foowid(char *msg, typewid *wptr, int enftype);
int dumpsubtree(typecuc *father);
int dumpwholesubtree(typecuc *father);
bool asserttreeisok(typecorecrum *ptr);
int assertsubtreeisok(typecorecrum *ptr);
int assertsonswispmatchesfather(typecuc *father);
int assertwidsarepositive(typecorecrum *ptr);
int dumpwholetree(typecorecrum *ptr);
int checkwholesubtree(typecuc *father);
int check(typecuc *ptr);
int dump(typecorecrum *ptr);
int yesdump(typecorecrum *ptr);
int dumphedr(typecorecrumhedr *ptr);
int dumpwid(typewid *widptr, int enftype);
int dumpdsp(typewid *dspptr, int enftype);
int dumpinfo(typegranbottomcruminfo *infoptr, int enftype);
int dumptumbler(tumbler *tumblerptr);
int displaycutspm(typeknives *knivesptr);
int examine(typetask *taskptr);
int showorgl(typetask *taskptr);
int showsubtree(typecorecrum *father);
int showistream(typecuc *granfptr);
int showspanf(typecuc *spanfptr);
int doshowspanf(typecorecrum *crumptr, typedsp *offsetptr, int enfheight);
int showspanfcrum(typecorecrum *crumptr, typedsp *offsetptr, int enfheight);
int dumpmem(char *loc, unsigned count);
bool dumpgranfwids(typetask *taskptr);
int showgranwids(typecorecrum *crum, int down, tumbler *retptr);
int dumppoomwisps(typecorecrum *orgl);
int showpoomwisps(typecuc *crum, int down);
int dumpistreamgr(typecuc *crumptr);
int dodumpistreamgr(typecuc *crumptr, tumbler *offsetptr);
int dumpmoleculegr(tumbler *offsetptr, typecbc *cbcptr);
int dumpisagr(tumbler *offsetptr);
typecorecrum *checkenftypes(typecuc *father, char *message);
typecorecrum *checkthebleedingcrum(typecorecrum *crumptr);
int teststack(void);
char *enftypestring(int type);
typecorecrum *sonoriginok(typecorecrum *father);
int dumpcontextlist(typecontext *context);
int dumpcontext(typecontext *context);
bool ioinfo(typetask *taskptr);
bool showenfilades(typetask *taskptr);
int checkpointer(char *msg, char *ptr);
int dumphexstuff(char *ptr);
int checknumofsons(typecuc *ptr);
int nchecknumofsons(typecuc *ptr);

/* src/wisp.c */
int dspadd(typedsp *a, typewisp *b, typedsp *c, int enftype);
int dspsub(typedsp *a, typewisp *b, typedsp *c, int enftype);
int setwispupwards(typecuc *ptr, int testflag);
int setwispsofsons(typecuc *ptr);
bool setwisp(typecorecrum *ptr);
bool setwidseq(typecuc *father);
bool setwispnd(typecuc *father);
int didntchangewisps(void);
int setwidnd(typecuc *father);
bool iszerolock(tumbler *lock, unsigned loxize);
bool lockeq(tumbler *lock1, tumbler *lock2, register unsigned loxize);
int lockadd(register tumbler *lock1, register tumbler *lock2, register tumbler *lock3, register unsigned loxize);
int locksubtract(tumbler *lock1, tumbler *lock2, tumbler *lock3, unsigned loxize);
int lockmin(tumbler *lock1, tumbler *lock2, tumbler *lock3, unsigned loxize);
int lockmax(tumbler *lock1, tumbler *lock2, tumbler *lock3, unsigned loxize);
bool lockis1story(tumbler *lock, unsigned loxize);

