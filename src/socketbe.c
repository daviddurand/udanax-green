/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */

#include <assert.h>
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include "xanadu.h"
#include "connection.h"
#include "port.h"
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/time.h>
#include <netdb.h>
#include <string.h>

#define MAX_CONNECTIONS 25 /* max # concurrent connections */

/* portname is a setting (daemon.port, settings.c) */

/* The open connections, in no particular order (dropleaving() fills a gap
   with the last one: the pointer moves, the connection does not). */
static typeconnection *connections[MAX_CONNECTIONS];
int nconnections = 0;
/* Each open connection by its descriptor (< FD_SETSIZE), else NULL. */
static typeconnection *fdtoconnection[FD_SETSIZE];
fd_set inputfds; /* FD_ZERO()ed by openlistener() */
int nfds = 0;

static int main_socket = -1;
static uint32_t lastid = 0; /* the id of the last connection accepted */

/* A new connection id: the next after the last, skipping 0 (backend's and
   xumain's session) and, once the count has wrapped round, any still in use
   -- so no two open connections share an id, and their opens (bert) are
   never confused. */
static uint32_t newconnectionid(void) {
    int i;

    for (;;) {
        if (++lastid == 0)
            continue;
        for (i = 0; i < nconnections; i++)
            if (connections[i]->task.connection == lastid)
                break;
        if (i == nconnections)
            return lastid;
    }
}

/* Close a connection that is being refused or has ended, and free it.  Both
   FILEs; for a socket they share one descriptor, so the second fclose()
   only frees its FILE.  outp first, so that any pending output is flushed. */
static void freeconnection(typeconnection *c) {
    if (c->task.outp)
        fclose(c->task.outp);
    if (c->task.inp && c->task.inp != c->task.outp)
        fclose(c->task.inp);
    freetask(&c->task);
    free(c);
}

typeconnection *fdconnection(int fd) {
    assert(fd >= 0 && fd < FD_SETSIZE);
    return fdtoconnection[fd];
}

/*
 * Accept the connections waiting on the listening socket, one at a time,
 * each with its handshake.  If block is TRUE and none is waiting, wait for
 * one -- or, if wakefd is not -1, until wakefd is readable, and then return
 * without one.
 */
void acceptconnections(bool block, int wakefd) {
    fd_set readfds; /* for select() call    */
    int s;          /* temp holder for new socket   */
    typeconnection *c;
    struct sockaddr_in from;          /* connection acceptor */
    socklen_t fromlen = sizeof(from); /* was INT; accept() wants socklen_t */
    struct timeval t;                 /* don't let select() run forever */

    assert(main_socket >= 0 && main_socket < FD_SETSIZE && wakefd >= -1 && wakefd < FD_SETSIZE);
    for (;;) {
        /* Fixed: the fd set was kept as a bitmask in an integer and passed to
           select() as an fd_set *, which only worked for descriptors below the
           integer's width and relied on fd_set's internal layout. */
        FD_ZERO(&readfds);
        FD_SET(main_socket, &readfds);
        if (block && wakefd >= 0)
            FD_SET(wakefd, &readfds);
        /* 0 s: just look, unless waiting for a first client */
        t.tv_sec = 0L;
        t.tv_usec = 0L;
        if (select(max(main_socket, wakefd) + 1, &readfds, 0, 0, block ? NULL : &t) == -1) {
            if (errno != EINTR)
                perror("select");
            break; /* (a signal: the caller calls again) */
        }
        if (!FD_ISSET(main_socket, &readfds))
            break; /* nothing waiting, or a signal (wakefd) */
        if ((s = accept(main_socket, (struct sockaddr *)&from, &fromlen)) < 0) {
            perror("accept");
            break;
        }
        if (nconnections >= MAX_CONNECTIONS) {
            fprintf(stderr, "TOOMANY frontends: won't log another one\n");
            close(s);
        }
        else if (s >= FD_SETSIZE) {
            /* Fixed: s was not checked, so the descriptor's map entry and the
               fd-set bitmask (1 << s) overflowed for descriptors >= 32. */
            fprintf(stderr, "descriptor %d too large for select(): refusing connection\n", s);
            close(s);
        }
        else {
#if DEBUG_FEBE
            fprintf(stderr, "accepted connection from %d ", s);
#endif
            /* Fixed: the 'break' error paths below leaked the accepted
               socket and the FILEs already fdopen'd for it; they now close
               the connection (freeconnection()). */
            if ((c = malloc(sizeof(*c))) == NULL) {
                fprintf(stderr, "out of memory: refusing connection\n");
                close(s);
                break;
            }
            inittask(&c->task);
            c->fd = s;
            c->wantsout = FALSE;
            c->task.inp = c->task.outp = NULL;
            if ((c->task.inp = fdopen(s, "r")) == NULL) {
                perror("fdopen(r)");
                close(s);
                freeconnection(c);
                break;
            }
            if ((c->task.outp = fdopen(s, "w")) == NULL) {
                perror("fdopen(w)");
                freeconnection(c);
                break;
            }
            /* Fixed: the login was read here, before the handshake: a
               device line (SOCKET, or the one device of -d DEVICE, which
               the daemon then opened and talked over instead) and a
               framed XACCOUNT request whose getrequest() result was
               ignored, so any request was taken for the login, and which
               got no reply.  The login is now the connection's first
               request, an ordinary XACCOUNT answered like any other
               (xanadu(), bed.c); the device line is gone. */
            /* REVIEW(c17): blocking read from an unauthenticated new
               connection inside the single-threaded server: a client that
               connects and sends no handshake hangs every other user.
               (Needs non-blocking input or a timeout; see bed.c.) */
            if (!establishprotocol(c->task.inp, c->task.outp)) {
                fprintf(stderr, "handshake failed on new connection\n");
                freeconnection(c);
                break;
            }
            /* account and base clear (inittask()) until its XACCOUNT */
            c->task.loginrequired = TRUE;
            c->task.connection = newconnectionid();
            connections[nconnections++] = c;
            fdtoconnection[s] = c; /* s < FD_SETSIZE, checked above */
            FD_SET(s, &inputfds);
            nfds = max(s, nfds);
        }
        break;
    }
}

/* Close the connections that want out. */
void dropleaving(void) {
    int i;
    typeconnection *c;

    for (i = 0; i < nconnections; i++) {
        c = connections[i];
        if (!c->wantsout)
            continue;
        FD_CLR(c->fd, &inputfds);
        fdtoconnection[c->fd] = NULL;
        /* Fixed: only the fd was closed; the two FILEs from fdopen() (or
           fopen() for the devicename case, whose output fd was never
           closed at all) were never fclose'd, leaking memory and fds on
           every disconnect. */
        freeconnection(c);
        /* Fixed: the last player was moved into the freed slot without
           updating fdtoplayer[] for its descriptor, so its requests were
           read and run as the wrong player.  Fixed (TODO 52): bert keyed a
           player's opens by its slot index, which was not moved with it, so
           a moved player lost its opens and the next player given its old
           slot found them as its own.  A connection is never moved, only
           the pointer to it, and bert keys its opens by its id
           (task.connection), which no other open connection has. */
        connections[i--] = connections[--nconnections]; /* test it again */
    }
}

/* Close every connection, as the daemon stops (bed.c): their clients see
   the end of the stream. */
void dropallconnections(void) {
    int i;

    for (i = 0; i < nconnections; i++)
        connections[i]->wantsout = TRUE;
    dropleaving();
}

void openlistener(void) /* Open the main socket. */
{
    int s;
    struct sockaddr_in sockaddr;

    if ((s = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        perror("socket()");
        exit(1);
    }
    if (s >= FD_SETSIZE) {
        fprintf(stderr, "listening descriptor %d too large for select()\n", s);
        exit(1);
    }
    /* REVIEW(c17): the daemon listens on every interface (INADDR_ANY) and
       has no authentication: the account a client names in its login (its
       first request, XACCOUNT) is taken as is, so anyone who can reach
       the port can act as any account -- open, edit and create documents
       in it. */
    sockaddr.sin_family = AF_INET;
    sockaddr.sin_port = htons((uint16_t)portname); /* 1 .. 65535 (settings.c) */
    sockaddr.sin_addr.s_addr = /*inetaddr*/ INADDR_ANY;

    FD_ZERO(&inputfds);
    fprintf(stderr, "calling bind s = %d \n", s);

    /* REVIEW(c17): no SO_REUSEADDR: the daemon closes its connections
       first (QUIT, a refused login, its exit or a crash), which leaves them
       in TIME_WAIT on its port for a minute or more, and until then a
       restarted daemon -- after a crash, or a clean stop -- cannot bind
       the port and exits ("Address already in use"). */
    if (bind(s, (const struct sockaddr *)&sockaddr, sizeof(sockaddr)) < 0) {
        perror("bind()");
        exit(1);
    }
    if (listen(s, 0) < 0) {
        perror("listen()");
        exit(1);
    }
    /* clients may connect from here on (the protocol tests wait for this) */
    fprintf(stderr, "listening on port %d\n", portname);
    fflush(stderr);
    main_socket = s;
}

void crash(int sig) { /* signal handler */
    int i;

    (void)sig;
    /* REVIEW(c17): fprintf, close and exit are not async-signal-safe; this
       handler should only use _exit() and write(). */

    fprintf(stderr, "CRASH while serving the daemon's clients\n");
    for (i = 0; i < 32; i++)
        close(i); /* BOO HISS: too many closes */
    exit(9);
}
