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

/* These two are set in rcfile.c, possibly from the .backendrc file */

int fdtoplayer[32];
static tumbler defaultaccount = {NULL, 0, 0, 0, {1, 1, 0, 14}}; /* 1.1.0.14 */

PLAYER player[MAX_PLAYERS]; /* player information   */
INT n_players = 0;
INT inputfds = 0;
int nfds = 0;

int main_socket = ERROR;

/* The only device a client may ask the daemon to talk over instead of its
   socket (backenddaemon -d DEVICE); NULL if none was configured. */
char *alloweddevice = NULL; /* socket to accept connections on */

void new_players(PLAYER players[], /* array of player info structures      */
                 INT *n_playersp,  /* number of players (incl comp)        */
                 INT block,        /* if nobody wants to join, wait on socket
 until somebody does. */
                 typetask *taskptr) {
    INT readfds;                      /* for select() call    */
    int s;                            /* temp holder for new socket   */
    INT rc;                           /* # ready selected sockets */
    struct sockaddr_in from;          /* connection acceptor */
    socklen_t fromlen = sizeof(from); /* was INT; accept() wants socklen_t */
    struct timeval t;                 /* don't let select() run forever */
    INT i;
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
        /* REVIEW(c17): the fd set is kept as a bitmask in an integer and passed
           to select() as an fd_set *.  This only works for descriptors below
           the integer's width and relies on fd_set's internal layout; it
           should use fd_set with FD_ZERO/FD_SET/FD_ISSET.  Same pattern in
           bed.c's main loop (inputfds). */
        readfds = 1 << main_socket;
        if ((rc = select(32, (fd_set *)&readfds, 0, 0, &t)) == -1) {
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
            else {
                block = FALSE;
#ifndef DISTRIBUTION
                fprintf(stderr, "accepted connection from %d ", s);
#endif
                /*read ttyname and open socket for it;*/

                /* REVIEW(c17): every 'break' error path below leaks the
                   accepted socket and any FILEs already fdopen'd for it. */
                players[*n_playersp].socket = s;
                if ((players[*n_playersp].inp = fdopen(s, "r")) == NULL) {
                    perror("fdopen(r)");
                    break;
                }
                if ((temp = players[*n_playersp].outp = fdopen(s, "w")) == NULL) {
                    perror("fdopen(w)");
                    break;
                }
                /* REVIEW(c17): blocking read from an unauthenticated new
                   connection inside the single-threaded server; a client that
                   connects and sends nothing hangs every other user. */
                if (fgets(devicename, 100, players[*n_playersp].inp) == NULL) {
                    perror("fgets(devicename)");
                    break;
                }
                taskptr->inp = players[*n_playersp].inp;
                taskptr->outp = stderr; /* to get account from intx or ints */

                /* REVIEW(c17): getrequest()'s result is ignored (the request
                   need not be XACCOUNT).  EOF here calls frontenddied(), which
                   longjmps to a stale jmp_buf (see bed.c). */
                getrequest(taskptr, &requestinstance);
                /* Fixed: a login whose account does not parse is now refused
                   (handled like the other connection errors above). */
                if (!getxaccount(taskptr, &(players[*n_playersp].account))) {
                    fprintf(stderr, "bad account from new connection\n");
                    /* Close the connection (both FILEs share socket s). */
                    fclose(players[*n_playersp].outp);
                    fclose(players[*n_playersp].inp);
                    break;
                }
                logaccount(&(players[*n_playersp].account));

                taskptr->outp = temp; /* Now make output go to right place */

#ifndef DISTRIBUTION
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

                    if (alloweddevice == NULL || strcmp(devicename, alloweddevice)) {
                        fprintf(stderr, "refusing device \"%s\" from new connection\n", devicename);
                        fclose(players[*n_playersp].outp);
                        fclose(players[*n_playersp].inp);
                        break;
                    }
                    if ((devin = fopen(alloweddevice, "r")) == NULL) {
                        perror("fopen(alloweddevice, r)");
                        break;
                    }
                    if ((devout = fopen(alloweddevice, "w")) == NULL) {
                        perror("fopen(alloweddevice, w)");
                        fclose(devin);
                        break;
                    }
                    /* Fixed: only the socket's fd used to be closed, leaking
                       the two FILEs fdopen()ed on it. */
                    fclose(players[*n_playersp].outp);
                    fclose(players[*n_playersp].inp);
                    taskptr->inp = players[*n_playersp].inp = devin;
                    taskptr->outp = players[*n_playersp].outp = devout;
                    s = fileno(devin);
                    players[*n_playersp].socket = s;
                }
                if (!establishprotocol(taskptr->inp, taskptr->outp)) {
                    break;
                }
                players[*n_playersp].wantsout = FALSE;

                /* REVIEW(c17): s is not checked against 32: fdtoplayer[s]
                   overflows and 1 << s is undefined for s >= 31.  With
                   MAX_PLAYERS 25 plus std streams, logs, the disk file and
                   the listening socket, fds >= 32 are reachable. */
                fdtoplayer[s] = (int)*n_playersp; /* a player index */
                inputfds |= (1 << s);
                nfds = max(s, nfds);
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
            inputfds ^= (1 << (players[i].socket));
            /* REVIEW(c17): only the fd is closed; the two FILEs from fdopen()
               (or fopen() for the devicename case, whose output fd is never
               closed at all) are never fclose'd, leaking memory and fds on
               every disconnect. */
            if (close(players[i].socket) != 0) {
                fprintf(stderr, "user %" XU_PRId ": ", i);
                perror("close player.socket");
            }
            /* REVIEW(c17): moving the last player into slot i without
               updating fdtoplayer[players[i].socket] leaves that fd mapped to
               the old (now free) index.  When a new player later takes that
               index, two fds share one slot and requests are read from / run
               as the wrong player.  Bert open-state is also keyed by this
               index (connection = user), so it is misattributed too. */
            if (*xn_players > 1) {
                players[i] = players[*xn_players - 1];
            }
            (*xn_players)--;
            --i; /* since this entry is new, test again */
        }
}

int open_sock(void) /* Open the main socket. */
{
    int s;
    struct sockaddr_in sockaddr;
    struct hostent *host;

    if ((s = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        perror("socket()");
        exit(1);
    }
    /*
     if ((host = gethostbyname(hostname)) == NULL) {
     perror("gethostbyname()");
     exit(1);
     }
     */
    sockaddr.sin_family = AF_INET;
    sockaddr.sin_port = htons(portname);
    sockaddr.sin_addr.s_addr = /*inetaddr*/ INADDR_ANY;

    fprintf(stderr, "calling bind s = %d \n", s);

    if (bind(s, (const struct sockaddr *)&sockaddr, sizeof(sockaddr)) < 0) {
        perror("bind()");
        exit(1);
    }
    if (listen(s, 0) < 0) {
        perror("listen()");
        exit(1);
    }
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
