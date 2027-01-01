/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/

#include <assert.h>
#include "xanadu.h"
#include "reqlog.h"
#include "enf.h"
#include "coredisk.h"
#include "backup.h"
#include "engine.h"
#include "segment.h"

/* Was a tentative definition in coredisk.h. */
int varcrums;

/* The engine's state (engine.h), with its initial values. */
struct xuengine xu = {
    .context.livecontexts = {{&xu.context.livecontexts, &xu.context.livecontexts}},
    .genf.requeststamp = 1, /* 0: crums read from disk (corediskin.c) */
    .alloc.granfroot = {.enftype = GRAN, .sonorigin = {DISKPTRNULL}},
    .alloc.spanfroot = {.enftype = SPAN, .sonorigin = {DISKPTRNULL}},
    .alloc.highwater = FIRSTDATABLOCK,
    .alloc.lowestfree = FIRSTDATABLOCK,
    .alloc.sonptrbytesnow = 5,
    .space.leafspan = SPACEMAXLEAFSPAN,
    .space.fanout = SPACEMAXFANOUT,
    .seg.segshift = SEGSHIFT,
    .import.importfd = -1,
    .log.logfd = -1,
    .backup.srcfd = -1,
    .backup.dstfd = -1,
    .backup.enffd = -1,
};

/* The store's default account, NODE.0.1 under the store's node (chosen
   when the store was made: store.node, diskstorenode()): the account of
   backend's session, of backend -i and of xumain, and the one the
   handshake's answer names to a client (puthandshake(), putfe.c). */
void defaultaccount(tumbler *account) {
    INT n;

    *account = *diskstorenode();
    n = nstories(account); /* at most NODEMAXDIGITS: isvalidnode() */
    assert(n + 2 <= NPLACES);
    if (!tumblersetdigit(account, n + 1, 1)) /* .0.1 (fits: above; a node's digits are narrow) */
        assert(FALSE);
}

/* A new enf.enf gets the granfilade entry of the default account, as
   CREATENODE_OR_ACCOUNT would make it, so that documents are allocated
   under it (NODE.0.1.0.1, ...).
   Fixed: without it the first document of a fresh enf.enf got the
   account's own address 1.1.0.1 (klugefindisatoinsertnonmolecule() in
   granf2.c gives a hint address that has no entry to the new orgl), and
   createnewversion of that document aborted. */
static void createdefaultaccount(void) {
    typetask task;
    tumbler account;

    inittask(&task);
    defaultaccount(&account);
    if (!docreatenode_or_account(&task, &account) ||
        !isaexistsgr((typecuc *)xu.enf.granf, &account))
        gerror("cannot create the default account in a new enf.enf\n");
    tfree(&task);
}

void initmagicktricks(void) {

    /* for debugging with adb or dbx*/
    varcrums = TRUE;
    initgrimreaper();
    inithash();
    clear(&ZEROTUMBLERvar, sizeof(tumbler));
    /* An existing enf.enf whose first checkpoint has no roots yet (the
       process that made it ended before writing any) is like a new one. */
    if (initenffile() && xu.alloc.granfroot.sonorigin.diskblocknumber != DISKPTRNULL) {
        initkluge((typecuc **)&xu.enf.granf, (typecuc **)&xu.enf.spanf);
    }
    else {
        xu.enf.granf = (typegranf)createenf(GRAN);
        xu.enf.spanf = (typespanf)createenf(SPAN);
        createdefaultaccount();
        /* Commit the new store at once, so that between requests nothing is
           ever modified (docs/storage.md, TODO 2). */
        checkpointenfilades();
    }
    reqlogopen(); /* replay what the last checkpoint does not include */
}

/*
 * enginerestart() -- after an internal error in a request (dorequest(),
 * xuerror.c): discard the engine's state in memory and read the store
 * again, as a new process would after a crash -- the last checkpoint, the
 * segments cut to their committed lengths, the request log replayed -- but
 * in this process, keeping its connections: their sessions (account,
 * base, the request being read, an upload arriving) and their opens in
 * bert are not the engine's trees, and outlive it.  Nothing in memory is
 * trusted: the trees may be half changed, so the crums are freed by the
 * ring of all crums (crumfreeall()), not by walking the trees.  Nothing is
 * written before the reopening, which writes only what opening writes
 * (the checkpoint after a replay).  An error from here on is not caught:
 * the store cannot be opened, and the process ends (abort()) as before.
 * Returns the sequence number of the checkpoint it reopened.
 */
uint64_t enginerestart(void) {
    uint64_t slotsequence;

    xu_resetrequest();                     /* (disk writes allowed again) */
    backupabandon("the engine restarted"); /* its pin is gone with the engine */
    importdone();                          /* an import's file closed, its bytes taken back */
    contextfreeall();
    crumfreeall();
    xu.enf.granf = NULL;
    xu.enf.spanf = NULL;
    inithash(); /* the cached blocks, and the unwritten ones dropped */
    reqlogdiscard();
    segclose();
    reopenenffile();
    slotsequence = xu.alloc.checkpointsequence; /* (before the replay's checkpoint) */
    if (xu.alloc.granfroot.sonorigin.diskblocknumber == DISKPTRNULL)
        gerror("enginerestart: the last checkpoint has no roots\n"); /* (opening made them) */
    initkluge((typecuc **)&xu.enf.granf, (typecuc **)&xu.enf.spanf);
    reqlogopen(); /* replay what the last checkpoint does not include */
    return slotsequence;
}
