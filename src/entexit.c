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
    if (initenffile()) {
        initkluge((typecuc **)&granf, (typecuc **)&spanf);
    }
    else {
        granf = (typegranf)createenf(GRAN);
        spanf = (typespanf)createenf(SPAN);
    }
}
