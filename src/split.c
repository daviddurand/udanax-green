/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* split.d - routines to split overfull loaves */

#include "crum.h"

/* Should be called whenever a crum may have too many sons
 **  if it does, it is split, and its father is checked, etc...
 */
bool splitcrumupwards(typecuc *father) {
    bool splitsomething;

    splitsomething = FALSE;
    if (father->height <= 0)
        gerror("splitcrumupwards on bottom crum\n");
    for (; toomanysons(father); father = (typecuc *)findfather((typecorecrum *)father)) {
        if (isfullcrum((typecorecrum *)father)) {
            levelpush(father);
            while (toomanysons((typecuc *)findleftson(father)))
                splitcrum((typecuc *)findleftson(father));
#if DEBUG_ENF
            fprintf(stderr, "splitcrumupwards split something\n");
#endif
#if CHECK_ENF
            asserttreeisok((typecorecrum *)father);
#endif
            return (TRUE);
        }
        /* Fixed: for SPAN and POOM, splitcrum() peels off only one son, yet
         * it was called once, so a crum more than one son over the limit
         * stayed overfull (and overfull crums can overrun fixed-size sons[]
         * arrays, see recombine.c).  It is now split until it fits, here
         * and below the new full crum above.  (Each caller adds one son, so
         * no request is known to have reached this.) */
        while (toomanysons(father))
            splitcrum(father);
        splitsomething = TRUE;
    }
#if CHECK_ENF
    asserttreeisok((typecorecrum *)father);
#endif
    return (splitsomething);
}

/* splits an individual crum */
void splitcrum(typecuc *father) {
    switch (father->cenftype) {
        case GRAN:
            splitcrumseq(father);
            break;
        case POOM:
            splitcrumpm(father);
            break;
        case SPAN:
            splitcrumsp(father);
            break;
        default:
            gerror("splitcrum: bad enftype\n");
    }
    setwispupwards(father, 0);
}

/* splits a crum for sequential enfilades */
void splitcrumseq(typecuc *father) {
    typecorecrum *new, *ptr, *next;
    INT i, halfsons;

    ivemodified((typecorecrum *)father);
    new = createcrum((INT)father->height, (INT)father->cenftype);
    reserve(new);
    adopt(new, RIGHTBRO, (typecorecrum *)father);
    rejuvinate(new);
    ivemodified(new);
    halfsons = father->numberofsons / 2;
    for (i = 0, ptr = findrightmostson(father); i < halfsons && ptr; ++i, ptr = next) {
        next = findleftbro(ptr);
        disown(ptr);
        adopt(ptr, LEFTMOSTSON, new);
        rejuvinate(ptr);
        ivemodified(ptr); /*  zzz */
    }

    setwispupwards(father, 0);
    setwispupwards((typecuc *)new, 0);
}

void splitcrumsp(typecuc *father) {
    typecorecrum *ptr, *correctone;

    for (correctone = ptr = findleftson(father); ptr; ptr = findrightbro(ptr)) {
        if (comparecrumsdiagonally(ptr, correctone) == GREATER)
            correctone = ptr;
    }
    peelcrumoffnd(correctone);
}

void splitcrumpminthiscrum(typecuc *father) {
    for (; father; father = (typecuc *)findrightbro((typecorecrum *)father)) {
        while (toomanysons(father)) {
            splitcrumpm(father);
        }
    }
}

void splitcrumpm(typecuc *father) {
    typecorecrum *ptr, *correctone;

    for (correctone = ptr = findleftson(father); ptr; ptr = findrightbro(ptr)) {
        if (tumblercmp(&ptr->cdsp.dsas[SPANRANGE], &correctone->cdsp.dsas[SPANRANGE]) == GREATER)
            correctone = ptr;
    }
    peelcrumoffnd(correctone);
}

void peelcrumoffnd(typecorecrum *ptr) {
    typecuc *father;
    typecorecrum *new;
    bool ofatherreserved, optrreserved;
    /* fprintf(stderr,"peelcrumoffnd\n");       */
    if (isfullcrum(ptr)) {
        gerror("peeloffcurmnd called with fullcrum");
    }
    father = findfather(ptr);
    ofatherreserved = father->reserved;
    optrreserved = ptr->reserved;
    father->reserved = FALSE;
    ptr->reserved = FALSE;
    father->age = NEW;
    ptr->age = NEW;
    reserve((typecorecrum *)father);
    father->modified = TRUE; /*an uncle will get ivemodified shortly in 10 lines */
    reserve(ptr);
    disown(ptr);
    new = createcrum((INT)father->height, (INT)father->cenftype);
    adopt(new, RIGHTBRO, (typecorecrum *)father);
    movewisp(&father->cdsp, &new->cdsp);
    adopt(ptr, LEFTMOSTSON, new);
    rejuvinate(new);
    rejuvinate(ptr);
    rejuvinate((typecorecrum *)father);
    if (ofatherreserved) {
        father->reserved = TRUE;
    }
    if (optrreserved) {
        ptr->reserved = TRUE;
    }
    ivemodified(ptr);
    setwispupwards(father, 0);
    setwispupwards((typecuc *)new, 0);
    setwispupwards((typecuc *)ptr, 1);
}
