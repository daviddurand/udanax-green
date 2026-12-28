/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
#ifndef XU_PLAYERS_H
#define XU_PLAYERS_H

#include <setjmp.h>
#include <sys/select.h>
#include "xanadu.h"

/*
** A structure is maintained with information on each player.
*/

typedef struct _player {
    char *name;   /* Player's name        */
    INT userid;   /* player's user id number      */
    INT wantsout; /* Quit after this hand?        */
    int socket;   /* To communicate with player on*/
    FILE *inp;
    FILE *outp;
    tumbler account; /* xanadu host and account tumbler */
    tumbler base;    /* the connection's base address (typetask.base) */
    bool hasbase;
    bool loggedin; /* its XACCOUNT has succeeded (typetask.loginrequired) */
} PLAYER;

extern PLAYER player[];

extern INT n_players; /* current number of players (including computer) */

/* backenddaemon (socketbe.c, bed.c): the players' descriptors, as an fd_set
   for select() (was an INT bitmask, which only worked for fds below 31 and
   relied on fd_set's layout), and the player index for each descriptor. */
extern int fdtoplayer[FD_SETSIZE];
extern fd_set inputfds;
extern int nfds;
extern int user;
/* Where frontenddied() longjmp()s to (EOF from the front end), or NULL. */
extern jmp_buf *frontendeofjmp;

/* socketbe.c */
void new_players(PLAYER players[], INT *n_playersp, INT block);
void leave(PLAYER players[], INT *xn_players);

#endif /* XU_PLAYERS_H */
