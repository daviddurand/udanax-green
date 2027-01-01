/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
#include <assert.h>
#include "xanadu.h"
#include "enf.h"
#include "reqlog.h"
#include "engine.h"

typedef struct {
    uint32_t connection;
    tumbler documentid;
    char created, modified;
    int type;
    int count;
} bertentry;

typedef struct conscell {
    struct conscell *next;
    bertentry *stuff;
} conscell;

/* Fixed: hashoftumbler() indexes primes[] by digit position up to NPLACES,
   and nothing checked that the table (20 entries) was that long; it now has
   32 (the largest NPLACES, headers/config.h) and a static check. */
static int primes[] = {3,   7,   11,  17,  37,  41,  59,  71,  97,  103, 113,
                       131, 151, 137, 277, 421, 433, 567, 643, 743, 751, 757,
                       761, 769, 773, 787, 797, 809, 811, 821, 823, 827};
_Static_assert(sizeof(primes) / sizeof(primes[0]) >= NPLACES, "primes[] needs NPLACES entries");

#if DEBUG_BERT
static char *bertTypeNames[] = {"NOBERT", "READBERT", "WRITEBERT"};
#endif

/*  checkforopen
    Returns:  >0 for sufficiently open
            integer indicates type of open
          0 if open required
         -1 if new version should be made

    Open state -->
    type            Not Open    #   Open READ   #  Open WRITE
      |     !owned  | owned #conn== |conn!= #conn== |conn!=
      v     --------+-------#-------+-------#-------+-------
    READ           0    |   0   #  READ |   0   # WRITE | -1
    ------------------------+-------#-------+-------#-------+-------
    WRITE         -1    |   0   #  -1   |  -1   # WRITE | -1

*/
int checkforopen(tumbler *tp, int type, uint32_t connection) {
    conscell *p;
    bertentry *bert;
    int foundnonread = FALSE;

    if (type == NOBERTREQUIRED) {
        return 1; /* Random > 0 */
    }
    if (xu.log.reqlogreplaying) /* no bert: the request was permitted when it ran */
        return WRITEBERT;

    for (p = xu.bert.berttable[hashoftumbler(tp)]; p && p->stuff; p = p->next) {
        bert = p->stuff;
        if (tumblereq(tp, &bert->documentid)) {
            if (connection == bert->connection) {
                switch (bert->type) {
                    case READBERT:
                        return (type == READBERT) ? READBERT : /* WRITE */ -1;
                    case WRITEBERT:
                        return WRITEBERT;
                }
            }
            else {
                if (bert->type != READBERT) {
                    foundnonread = TRUE;
                }
            }
        }
    }

    if (!foundnonread && (type == READBERT || isthisusersdocument(tp))) {
        return 0;
    }
    else {
        return -1;
    }
}

void logbertmodifiedforcrum(void) {
}

void logbertmodified(tumbler *tp, uint32_t connection) {
    conscell *p;
    bertentry *bert;
    /*fprintf(stderr,"logbertmodified user= %d  bert= ", connection);dumptumbler(tp);fprintf(stderr,"\n");*/
    for (p = xu.bert.berttable[hashoftumbler(tp)]; p && p->stuff; p = p->next) {
        bert = (bertentry *)p->stuff;
        if (bert->connection == connection && tumblereq(tp, &bert->documentid)) {
            bert->modified = TRUE;
            return;
        }
    }
}

void incrementopen(tumbler *tp, uint32_t connection) {
    conscell *p;
    bertentry *bert;
#if DEBUG_BERT
    fprintf(stderr, "incrementopen:  connection = %" PRIu32 "  tp = ", connection);
    dumptumbler(tp);
    fprintf(stderr, "\n");
#endif
    for (p = xu.bert.berttable[hashoftumbler(tp)]; p && p->stuff; p = p->next) {
        bert = (bertentry *)p->stuff;
        if (bert->connection == connection && tumblereq(tp, &bert->documentid)) {
            bert->count += 1;
        }
    }
}

void addtoopen(tumbler *tp, uint32_t connection, int created, int type) {
    int hash;
    conscell *consp;
    bertentry *ptr;
#if DEBUG_BERT
    /* Fixed: 'type' (client-supplied) indexed bertTypeNames[] unchecked;
       doopen() now validates it, and this is a backstop. */
    fprintf(stderr,
            "addtoopen:  connection = %" PRIu32 "  type = %s  created = %d  tp = ", connection,
            (type >= NOBERTREQUIRED && type <= WRITEBERT) ? bertTypeNames[type] : "?", created);
    dumptumbler(tp);
    fprintf(stderr, "\n");
#endif
    hash = hashoftumbler(tp);
    /* these eallocwithtags changed to malloc by hill zzzz*/
    if ((ptr = (bertentry *)eallocwithtag(sizeof(bertentry), BERTTAG)) == NULL)
        gerror("out of memory\n");
    tumblercopy(tp, &ptr->documentid);
    ptr->connection = connection;
    ptr->count = 1;
    ptr->created = (char)created; /* TRUE or FALSE */
    ptr->modified = 0;
    ptr->type = type;
    if ((consp = (conscell *)eallocwithtag(sizeof(conscell), BERTCONSCELLTAG)) == NULL)
        gerror("out of memory\n");
    consp->stuff = ptr;
    consp->next = xu.bert.berttable[hash];
    xu.bert.berttable[hash] = consp;
}

bool removefromopen(tumbler *tp, uint32_t connection) {
    int hash;
    conscell *p, *oldptr;
    conscell *temp;
    bertentry *bert;
    int status;
#if DEBUG_BERT
    fprintf(stderr, "removefromopen:  connection = %" PRIu32 "  tp = ", connection);
    dumptumbler(tp);
    fprintf(stderr, "\n");
#endif
    hash = hashoftumbler(tp);
    oldptr = NULL;
    for (p = xu.bert.berttable[hash]; p && p->stuff; p = p->next) {
        bert = p->stuff;
        if (bert->connection == connection && tumblereq(tp, &bert->documentid)) {
            if (--bert->count) {
                return TRUE;
            }
            status = bert->created && !bert->modified;
            if (status) {
                deleteversion(tp);
            }
            efree((char *)p->stuff);
            if (oldptr == NULL) {
                temp = xu.bert.berttable[hash];
                xu.bert.berttable[hash] = xu.bert.berttable[hash]->next;
                efree((char *)temp);
                return TRUE;
            }
            else {
                temp = oldptr->next;
                oldptr->next = p->next;
                efree((char *)temp);
                return TRUE;
            }
        }
        oldptr = p;
    }
    return FALSE;
}

void exitbert(uint32_t connection) {
    conscell *p, *oldptr, *next;
    bertentry *bert;
    int i;
#if DEBUG_BERT
    fprintf(stderr, "exitbert:  connection = %" PRIu32 "\n", connection);
#endif
    /* Fixed: oldptr was reset only once (not per bucket), so a match at the
       head of a bucket was unlinked through a cell from an earlier bucket,
       corrupting the table; and it returned after the first match, leaving
       the user's other opens behind under a connection number that is later
       reused.  Every entry for the connection is now removed. */
    for (i = 0; i < NUMBEROFBERTTABLE; i++) {
        oldptr = NULL;
        for (p = xu.bert.berttable[i]; p && p->stuff; p = next) {
            next = p->next;
            bert = p->stuff;
            if (bert->connection != connection) {
                oldptr = p;
                continue;
            }
            /* Fixed: the test was "modified && created", the inverse of
               removefromopen(); a version made by an open that was never
               modified is the one to discard.  (deleteversion() is a stub.) */
            if (bert->created && !bert->modified) {
                deleteversion(&bert->documentid);
            }
            if (oldptr == NULL)
                xu.bert.berttable[i] = next;
            else
                oldptr->next = next;
            efree((char *)p->stuff);
            efree((char *)p);
        }
    }
}

int hashoftumbler(tumbler *tp) {
    unsigned ret;
    int i;

    /* Fixed: computed in int, which goes negative (exp is <= 0 and
       client-controlled, and digit sums overflow), and a negative % gave a
       negative berttable[] index.  Unsigned arithmetic wraps harmlessly. */
    ret = (unsigned)tp->exp;
    for (i = 0; i < tp->ndigits; i++) { /* the digits from ndigits on are 0 */
        ret += (unsigned)tumblerdigit(tp, i) * (unsigned)primes[i];
    }
    return (int)(ret % NUMBEROFBERTTABLE);
}

/*
    Open state -->
    type & mode      Not Open   #   Open READ   #   Open WRITE
      |     !owned  | owned #conn== |conn!= #conn== |conn!=
      v     ========+=======#=======+=======#=======+=======
        read       0    |   0   #   0   |   0   #  -1   |   -1
    COPYIF  ----------------+-------#-------+-------#-------+-------
        write     -1    |   0   #  -1   |  -1   #  -1   |   -1
        ================+=======#=======+=======#=======+=======
        read       0    |   0   #   0   |   0   #   X   |    X
    ONLY    ----------------+-------#-------+-------#-------+-------
        write      X    |   0   #   X   |   X   #   X   |    X
        ================+=======#=======+=======#=======+=======
        read      -1    |  -1   #  -1   |  -1   #  -1   |   -1
    COPY    ----------------+-------#-------+-------#-------+-------
        write     -1    |  -1   #  -1   |  -1   #  -1   |   -1

*/
bool doopen(typetask *taskptr, tumbler *tp, tumbler *newtp, int type, int mode,
            uint32_t connection) {
    INT openState;

    /* Fixed: type and mode are client-supplied and were not validated; a bad
       type indexed past bertTypeNames[] and a bad mode reached gerror(),
       aborting the whole daemon.  The front ends check them (openarg()). */
    assert(type >= NOBERTREQUIRED && type <= WRITEBERT);
    assert(mode >= BERTMODEONLY && mode <= BERTMODECOPY);

    /* Fixed: returned success without setting *newtp, so myopen() sent an
       uninitialized tumbler back.  With no access check the document opened
       is the one asked for. */
    /* The changes (a bert entry, a new version) come after every check, so
       an OPEN that fails changes nothing: docreatenewversion() enters the
       change phase once the version's address is known (createorglgr()),
       and xu_changephase() is called before each bert change. */
    if (type == NOBERTREQUIRED) {
        tumblercopy(tp, newtp);
        return 1;
    }
    /* Replayed (reqlog.c), an OPEN is in the log because it made a new
       version (nothing else it does is persistent), which its record's flag
       confirms; bert, which decided that, is not replayed. */
    if (xu.log.reqlogreplaying) {
        if (mode == BERTMODEONLY || !(reqlogreplayflags() & LOGOPENVERSION))
            gerror("replaying an OPEN that made no version\n");
        docreatenewversion(taskptr, tp, &taskptr->account, newtp);
        return 1;
    }

    if (mode == BERTMODECOPY) {
        docreatenewversion(taskptr, tp, &taskptr->account, newtp);
        reqlogflag(LOGOPENVERSION);
        addtoopen(newtp, connection, TRUE, type);
        return 1;
    }

    /* Fixed: nothing checked that the document exists; myopen() now
       refuses an address with no orgl (code 4) before it gets here. */
    openState = checkforopen(tp, type, connection);

    if (openState == 0) {
        (void)xu_changephase();
        addtoopen(tp, connection, FALSE, type);
        tumblercopy(tp, newtp);
        return 1;
    }

    switch (mode) {
        case BERTMODECOPYIF:
            if (openState == -1) {
                docreatenewversion(taskptr, tp, &taskptr->account, newtp);
                reqlogflag(LOGOPENVERSION);
                addtoopen(newtp, connection, TRUE, type);
            }
            else if (type != WRITEBERT && openState != WRITEBERT) {
                (void)xu_changephase();
                incrementopen(tp, connection);
                tumblercopy(tp, newtp);
            }
            else {
                docreatenewversion(taskptr, tp, &taskptr->account, newtp);
                reqlogflag(LOGOPENVERSION);
                addtoopen(newtp, connection, TRUE, type);
            }
            return 1;
        case BERTMODEONLY:
            /* Fixed: the refusal returned 0, answered with code 7 ("failed,
               not classified"); it is not permitted, and nothing has changed
               yet. */
            if (openState == -1 || type == WRITEBERT || openState == WRITEBERT)
                xu_fail(XU_EDENIED,
                        "not permitted: document %s cannot be opened so without a new "
                        "version, which BERTMODEONLY does not make",
                        tumblerstring(tp));
            else {
                (void)xu_changephase();
                incrementopen(tp, connection);
                tumblercopy(tp, newtp);
                return 1;
            }
        default: /* unreachable: mode is validated above */
            gerror("DEFAULT CASE IN DOOPEN");
            return -999;
    }
}

/* Whether the connection has tp open (a bert entry of its own). */
static bool isopenby(tumbler *tp, uint32_t connection) {
    conscell *p;

    for (p = xu.bert.berttable[hashoftumbler(tp)]; p && p->stuff; p = p->next) {
        if (p->stuff->connection == connection && tumblereq(tp, &p->stuff->documentid))
            return (TRUE);
    }
    return (FALSE);
}

bool doclose(tumbler *tp, uint32_t connection) {
#if DEBUG_BERT
    fprintf(stderr, "doclose: connection = %" PRIu32 "  tp = ", connection);
    dumptumbler(tp);
    fprintf(stderr, "\n");
#endif
    /* Fixed: a CLOSE of a document this connection did not have open
       succeeded ("36~"), so a client that closed the wrong document, or one
       twice, was not told.  It fails as not permitted (code 5), before
       anything changes. */
    if (xu.log.reqlogreplaying) /* no bert in a replay (doopen()) */
        return TRUE;
    if (!isopenby(tp, connection))
        xu_fail(XU_EDENIED, "not permitted: document %s not open", tumblerstring(tp));
    (void)xu_changephase();
    if (!removefromopen(tp, connection))
        gerror("doclose: the bert entry went away\n");
    return TRUE;
}

void dobertexit(uint32_t connection) {
#if DEBUG_BERT
    fprintf(stderr, "dobertexit: connection = %" PRIu32 "\n", connection);
#endif
    exitbert(connection);
}

void deleteversion(tumbler *tp) {
    (void)tp;
#if DEBUG_BERT
    fprintf(stderr, "deleteversion: tp = ");
    dumptumbler(tp);
    fprintf(stderr, "\n");
#endif
}
