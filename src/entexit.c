/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/

#include "xanadu.h"
#include "reqlog.h"
#include "enf.h"
#include "coredisk.h"
#include "engine.h"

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
};

tumbler defaultaccount = {NULL, 0, 0, 0, {1, 1, 0, 1}}; /* 1.1.0.1 */

/* A new enf.enf gets the granfilade entry of the default account, as
   CREATENODE_OR_ACCOUNT would make it, so that documents are allocated
   under it (1.1.0.1.0.1, ...).
   Fixed: without it the first document of a fresh enf.enf got the
   account's own address 1.1.0.1 (klugefindisatoinsertnonmolecule() in
   granf2.c gives a hint address that has no entry to the new orgl), and
   createnewversion of that document aborted. */
static void createdefaultaccount(void) {
    typetask task;

    inittask(&task);
    if (!docreatenode_or_account(&task, &defaultaccount) ||
        !isaexistsgr((typecuc *)xu.enf.granf, &defaultaccount))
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
