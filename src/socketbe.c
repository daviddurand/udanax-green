/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include "xanadu.h"
#include "players.h"
#include "port.h"
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/time.h>
#include <stdio.h>
#include <netdb.h>
#include <string.h>

#define ERROR -1
#define typerequest INT
#define MAX_PLAYERS 25 /* max # concurrent players     */

/* portname is a setting (daemon.port, settings.c) */

int fdtoplayer[FD_SETSIZE];

PLAYER player[MAX_PLAYERS]; /* player information   */
INT n_players = 0;
fd_set inputfds; /* FD_ZERO()ed by open_sock() */
int nfds = 0;

int main_socket = ERROR;

/* The only device a client may ask the daemon to talk over instead of its
   socket (backenddaemon -d DEVICE); NULL if none was configured. */
char *alloweddevice = NULL; /* socket to accept connections on */

/* Close a connection that is being refused or has ended.  Both FILEs; for a
   socket they share one descriptor, so the second fclose() only frees its
   FILE.  outp first, so that any pending output is flushed. */
static void dropconnection(PLAYER *p) {
    if (p->outp)
        fclose(p->outp);
    if (p->inp && p->inp != p->outp)
        fclose(p->inp);
    p->inp = p->outp = NULL;
}

void new_players(PLAYER players[], /* array of player info structures      */
                 INT *n_playersp,  /* number of players (incl comp)        */
                 INT block,        /* if nobody wants to join, wait on socket
 until somebody does. */
                 typetask *taskptr) {
    fd_set readfds;      /* for select() call    */
    int s;               /* temp holder for new socket   */
    jmp_buf loginfailed; /* EOF while reading the login */
    PLAYER *p;
    INT rc;                           /* # ready selected sockets */
    struct sockaddr_in from;          /* connection acceptor */
    socklen_t fromlen = sizeof(from); /* was INT; accept() wants socklen_t */
    struct timeval t;                 /* don't let select() run forever */
    FILE *temp;
    char devicename[100];
    int len;
    typerequest requestinstance;
    /* to open main socket */

    if (main_socket == ERROR) {
        main_socket = open_sock();
    }
    /* set up 0 second timeout for use on  select() calls */
    t.tv_sec = 0L;
    t.tv_usec = 0L;
    for (;;) {
        /* Fixed: the fd set was kept as a bitmask in an integer and passed to
           select() as an fd_set *, which only worked for descriptors below the
           integer's width and relied on fd_set's internal layout. */
        FD_ZERO(&readfds);
        FD_SET(main_socket, &readfds);
        if ((rc = select(main_socket + 1, &readfds, 0, 0, &t)) == -1) {
            perror("select");
            fflush(stdout);
            break;
        }
        if (rc > 0 || block) {
            if ((s = accept(main_socket, (struct sockaddr *)&from, &fromlen)) < 0) {
                perror("accept");
                fflush(stdout);
                break;
            }
            if (*n_playersp >= MAX_PLAYERS) {
                fprintf(stderr, "TOOMANY frontends: won't log another one\n");
                close(s);
            }
            else if (s >= FD_SETSIZE) {
                /* Fixed: s was not checked, so fdtoplayer[s] and the fd-set
                   bitmask (1 << s) overflowed for descriptors >= 32. */
                fprintf(stderr, "descriptor %d too large for select(): refusing connection\n", s);
                close(s);
            }
            else {
#if DEBUG_FEBE
                fprintf(stderr, "accepted connection from %d ", s);
#endif

                /* Fixed: the 'break' error paths below leaked the accepted
                   socket and the FILEs already fdopen'd for it; they now close
                   the connection (dropconnection()). */
                p = &players[*n_playersp];
                p->socket = s;
                p->inp = p->outp = NULL;
                if ((p->inp = fdopen(s, "r")) == NULL) {
                    perror("fdopen(r)");
                    close(s);
                    break;
                }
                if ((temp = p->outp = fdopen(s, "w")) == NULL) {
                    perror("fdopen(w)");
                    dropconnection(p);
                    break;
                }
                /* Fixed: EOF while reading the login (a client that connects
                   and closes) calls frontenddied(), which longjmp()ed to
                   bed.c's jmp_buf -- set only inside xanadu(), so here it was
                   stale or unset (a crash).  It now comes back here and the
                   connection is dropped. */
                if (setjmp(loginfailed)) {
                    frontendeofjmp = NULL;
                    fprintf(stderr, "new connection closed during login\n");
                    dropconnection(p);
                    break;
                }
                frontendeofjmp = &loginfailed;
                /* REVIEW(c17): blocking read from an unauthenticated new
                   connection inside the single-threaded server; a client that
                   connects and sends nothing hangs every other user.  (Needs
                   non-blocking input or a timeout; see bed.c.) */
                if (fgets(devicename, 100, p->inp) == NULL) {
                    perror("fgets(devicename)");
                    frontendeofjmp = NULL;
                    dropconnection(p);
                    break;
                }
                taskptr->inp = p->inp;
                taskptr->outp = stderr; /* to get account from intx or ints */

                /* REVIEW(c17): getrequest()'s result is ignored (the request
                   need not be XACCOUNT). */
                getrequest(taskptr, &requestinstance);
                /* not the previous request's connection's base ("+" in
                   the login's account is refused) */
                tumblerclear(&taskptr->base);
                taskptr->hasbase = FALSE;
                /* Fixed: a login whose account does not parse is now refused
                   (handled like the other connection errors above). */
                if (!getxaccount(taskptr, &(p->account))) {
                    fprintf(stderr, "bad account from new connection\n");
                    frontendeofjmp = NULL;
                    dropconnection(p);
                    break;
                }
                p->base = taskptr->base; /* the account (getxaccount()) */
                p->hasbase = taskptr->hasbase;
                logaccount(&(players[*n_playersp].account));

                taskptr->outp = temp; /* Now make output go to right place */

#if DEBUG_FEBE
                /* Fixed: printed a tumbler * with %s (garbage output). */
                puttumbler(stderr, &(players[*n_playersp].account));
                fprintf(stderr, "\n");
#endif

                if ((len = (int)strlen(devicename)) && devicename[len - 1] == '\n')
                    devicename[len - 1] = '\0';

                /* Fixed: the client's first line used to be passed straight to
                   fopen() for reading and writing, so any network client could
                   make the server open (and truncate) any file it can access.
                   A client may now ask only for "SOCKET" or for the one device
                   given on the command line (backenddaemon -d DEVICE), and the
                   path opened is always the configured one. */
                if (strcmp(devicename, "SOCKET")) {
                    FILE *devin, *devout;

                    frontendeofjmp = NULL;
                    if (alloweddevice == NULL || strcmp(devicename, alloweddevice)) {
                        fprintf(stderr, "refusing device \"%s\" from new connection\n", devicename);
                        dropconnection(p);
                        break;
                    }
                    if ((devin = fopen(alloweddevice, "r")) == NULL) {
                        perror("fopen(alloweddevice, r)");
                        dropconnection(p);
                        break;
                    }
                    if ((devout = fopen(alloweddevice, "w")) == NULL) {
                        perror("fopen(alloweddevice, w)");
                        fclose(devin);
                        dropconnection(p);
                        break;
                    }
                    if (fileno(devin) >= FD_SETSIZE) {
                        fprintf(stderr, "device descriptor too large for select()\n");
                        fclose(devin);
                        fclose(devout);
                        dropconnection(p);
                        break;
                    }
                    /* Fixed: only the socket's fd used to be closed, leaking
                       the two FILEs fdopen()ed on it. */
                    dropconnection(p);
                    taskptr->inp = p->inp = devin;
                    taskptr->outp = p->outp = devout;
                    p->socket = fileno(devin);
                }
                frontendeofjmp = NULL;
                /* Fixed: a failed handshake left the connection open. */
                if (!establishprotocol(taskptr->inp, taskptr->outp)) {
                    fprintf(stderr, "handshake failed on new connection\n");
                    dropconnection(p);
                    break;
                }
                p->wantsout = FALSE;

                /* p->socket < FD_SETSIZE, checked above.  (Not s, which a
                   longjmp() to loginfailed could clobber if it changed after
                   the setjmp().) */
                fdtoplayer[p->socket] = (int)*n_playersp; /* a player index */
                FD_SET(p->socket, &inputfds);
                nfds = max(p->socket, nfds);
                (*n_playersp)++;
                break;
            }
        }
        else
            break;
    }
}

void leave(PLAYER players[], INT *xn_players) {
    register INT i;

    for (i = 0; i < *xn_players; i++)
        if (players[i].wantsout) {
            FD_CLR(players[i].socket, &inputfds);
            /* Fixed: only the fd was closed; the two FILEs from fdopen() (or
               fopen() for the devicename case, whose output fd was never
               closed at all) were never fclose'd, leaking memory and fds on
               every disconnect. */
            dropconnection(&players[i]);
            /* Fixed: the last player was moved into slot i without updating
               fdtoplayer[] for its descriptor, which stayed mapped to the old
               (now free) index; requests were then read from / run as the
               wrong player.  REVIEW(c17): bert open-state is keyed by the
               player index (connection = user) and is not moved, so a moved
               player's open documents are misattributed. */
            if (*xn_players > 1) {
                players[i] = players[*xn_players - 1];
                fdtoplayer[players[i].socket] = (int)i;
            }
            (*xn_players)--;
            --i; /* since this entry is new, test again */
        }
}

int open_sock(void) /* Open the main socket. */
{
    int s;
    struct sockaddr_in sockaddr;

    if ((s = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        perror("socket()");
        exit(1);
    }
    /* REVIEW(c17): the daemon listens on every interface (INADDR_ANY) and
       has no authentication: the account a client names in its login
       (XACCOUNT, new_players()) is taken as is, so anyone who can reach
       the port can act as any account -- open, edit and create documents
       in it. */
    sockaddr.sin_family = AF_INET;
    sockaddr.sin_port = htons((uint16_t)portname); /* 1 .. 65535 (settings.c) */
    sockaddr.sin_addr.s_addr = /*inetaddr*/ INADDR_ANY;

    FD_ZERO(&inputfds);
    fprintf(stderr, "calling bind s = %d \n", s);

    if (bind(s, (const struct sockaddr *)&sockaddr, sizeof(sockaddr)) < 0) {
        perror("bind()");
        exit(1);
    }
    if (listen(s, 0) < 0) {
        perror("listen()");
        exit(1);
    }
    /* clients may connect from here on (tests/smoke.sh waits for this) */
    fprintf(stderr, "listening on port %d\n", portname);
    fflush(stderr);
    return (s);
}

void crash(int sig) { /* signal handler */
    int i;

    (void)sig;
    /* REVIEW(c17): fprintf, close and exit are not async-signal-safe; this
       handler should only use _exit() and write(). */

    fprintf(stderr, "CRASH while dealing with user %d\n", user);
    for (i = 0; i < 32; i++)
        close(i); /* BOO HISS: too many closes */
    exit(9);
}

bool isthisusersdocument(tumbler *tp) {
    /* was &(player[n_players].account)  !!!!!! GRRRR ECH */
    return tumbleraccounteq(tp, &(player[user].account));
}
