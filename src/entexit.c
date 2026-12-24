/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/

#include "xanadu.h"
#include "enf.h"
#include "coredisk.h"

/* Was a tentative definition in coredisk.h. */
int varcrums;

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
        !isaexistsgr((typecuc *)granf, &defaultaccount))
        gerror("cannot create the default account in a new enf.enf\n");
    tfree(&task);
}

static INT maxthingies;
static INT numbytesinloaf;
static INT numdiskblocksinloaf;
static INT numdiskloafsinheader;

void initmagicktricks(void) {

    /* for debugging with adb or dbx*/
    varcrums = TRUE;
    numbytesinloaf = NUMBYTESINLOAF;
    numdiskblocksinloaf = NUMDISKBLOCKSINLOAF;
    maxthingies = MAXTHINGIESINLOAF;
    numdiskloafsinheader = NUMDISKLOAFSINHEADER;
    initgrimreaper();
    inithash();
    initqueues();
    clear(&ZEROTUMBLERvar, sizeof(tumbler));
    /* An existing enf.enf whose first checkpoint has no roots yet (the
       process that made it ended before writing any) is like a new one. */
    if (initenffile() && granfroot.diskblocknumber != DISKPTRNULL) {
        initkluge((typecuc **)&granf, (typecuc **)&spanf);
    }
    else {
        granf = (typegranf)createenf(GRAN);
        spanf = (typespanf)createenf(SPAN);
        createdefaultaccount();
    }
}
