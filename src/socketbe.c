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
#include "settings.h"
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <string.h>

/* portname, daemonmaxclients, daemonlogintimeout are settings (settings.c) */

/* The open connections, in no particular order (dropleaving() fills a gap
   with the last one: the pointer moves, the connection does not); room for
   daemon.max_clients. */
typeconnection **connections;
int nconnections = 0;

static int main_socket = -1;
static time_t acceptpaused = 0; /* out of descriptors: no accept() before this */
static uint32_t lastid = 0;     /* the id of the last connection accepted */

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

static bool setnonblocking(int fd) {
    int fl;

    return (fl = fcntl(fd, F_GETFL)) >= 0 && fcntl(fd, F_SETFL, fl | O_NONBLOCK) >= 0;
}

/* Close a connection and free it; its opens (bert) are closed. */
static void freeconnection(typeconnection *c) {
    dobertexit(c->task.connection);
    close(c->fd);
    freetask(&c->task);
    free(c->outbuf);
    free(c);
}

/* Bytes of output still to be written. */
static size_t outpending(typeconnection *c) {
    return c->outlen - c->outpos;
}

/* Whether a connection is between requests: logged in, nothing of a
   request read, no request waiting. */
static bool connidle(typeconnection *c) {
    return c->handshake == HANDSHAKEDONE && !c->task.loginrequired && !c->task.frameready &&
           c->task.framestate == FRAMESTART;
}

/* Append to the connection's output (written by connwrite()). */
void connoutput(typeconnection *c, const char *bytes, size_t n) {
    if (c->outlen + n > c->outcap) {
        size_t cap = c->outcap ? c->outcap : 4096;
        char *p;

        while (cap < c->outlen + n)
            cap *= 2;
        if ((p = realloc(c->outbuf, cap)) == NULL)
            gerror("no memory for a client's replies\n");
        c->outbuf = p;
        c->outcap = cap;
    }
    memcpy(c->outbuf + c->outlen, bytes, n);
    c->outlen += n;
}

/* Write what the socket takes of the connection's output, without
   blocking.  A client gone (EPIPE, a reset) is dropped. */
void connwrite(typeconnection *c) {
    ssize_t n;

    while (outpending(c) > 0 && !c->dead) {
        n = write(c->fd, c->outbuf + c->outpos, outpending(c));
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                fprintf(stderr, "output error for connection %" PRIu32 ": dropping it (%s)\n",
                        c->task.connection, strerror(errno));
                c->dead = TRUE;
            }
            return;
        }
        c->outpos += (size_t)n; /* n >= 0 */
    }
    c->outpos = c->outlen = 0;
    if (c->outcap > (size_t)CONNOUTLIMIT) { /* after a large reply */
        free(c->outbuf);
        c->outbuf = NULL;
        c->outcap = 0;
    }
}

/*
 * The handshake (docs/protocol.md section 1), a byte at a time as it
 * arrives: a line (echoed to stderr), any newlines, then "P2~", answered
 * "\nP2~"; anything else is answered "\nP?~" and the connection closed.
 */
enum { HANDSHAKELINE, HANDSHAKENEWLINES, HANDSHAKE2, HANDSHAKETILDE };
_Static_assert(HANDSHAKEDONE == HANDSHAKETILDE + 1, "HANDSHAKEDONE follows the handshake states");

static void handshakebyte(typeconnection *c, char ch) {
    bool ok = TRUE;

    switch (c->handshake) {
        case HANDSHAKELINE:
            if (ch == '\n')
                c->handshake = HANDSHAKENEWLINES;
            else
                putc((ch > ' ' ? ch : '.'), stderr);
            return;
        case HANDSHAKENEWLINES:
            if (ch == '\n')
                putc(ch, stderr);
            else if (ch == 'P')
                c->handshake = HANDSHAKE2;
            else
                ok = FALSE;
            break;
        case HANDSHAKE2:
            ok = ch == '2';
            c->handshake = HANDSHAKETILDE;
            break;
        case HANDSHAKETILDE:
            ok = ch == '~';
            c->handshake = HANDSHAKEDONE;
            break;
    }
    if (!ok) {
        fprintf(stderr, "handshake failed on new connection\n");
        connoutput(c, "\nP?~", 4);
        c->wantsout = TRUE;
    }
    else if (c->handshake == HANDSHAKEDONE)
        connoutput(c, "\nP2~", 4);
}

/*
 * Parse what has been read: the handshake, then request frames
 * (framefeed()), up to the end of the next request -- which waits in the
 * task until it is run (serve(), bed.c); the bytes after it wait in inbuf.
 * At the end of the input, a handshake or a request left incomplete drops
 * the connection (nothing has changed for it).
 */
void connparse(typeconnection *c) {
    const char *why = NULL;
    long n;

    while (c->inpos < c->inlen && !c->wantsout && !c->dead && !c->task.frameready) {
        if (c->handshake != HANDSHAKEDONE) {
            handshakebyte(c, c->inbuf[c->inpos++]);
            continue;
        }
        n = framefeed(&c->task, c->inbuf + c->inpos, c->inlen - c->inpos, &why);
        if (n < 0) {
            fprintf(stderr, "FEBE protocol violation from connection %" PRIu32 ": %s\n",
                    c->task.connection, why);
            c->dead = TRUE;
            return;
        }
        c->inpos += (size_t)n; /* <= inlen - inpos */
    }
    if (c->inpos == c->inlen)
        c->inpos = c->inlen = 0;
    if (c->eof && !c->wantsout && !c->dead && c->inpos == c->inlen &&
        (c->handshake != HANDSHAKEDONE ||
         (!c->task.frameready && c->task.framestate != FRAMESTART))) {
        fprintf(stderr, "EOF on connection %" PRIu32 " in the middle of a %s\n", c->task.connection,
                c->handshake != HANDSHAKEDONE ? "handshake" : "request");
        c->dead = TRUE;
    }
}

/* Read what has arrived on the connection (once: the others' turn comes
   too), and parse it. */
void connread(typeconnection *c) {
    ssize_t n;

    if (c->eof || c->dead || c->inlen == CONNINBUF)
        return;
    n = read(c->fd, c->inbuf + c->inlen, CONNINBUF - c->inlen);
    if (n < 0) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
            return;
        fprintf(stderr, "input error for connection %" PRIu32 ": dropping it (%s)\n",
                c->task.connection, strerror(errno));
        c->dead = TRUE;
        return;
    }
    if (n == 0)
        c->eof = TRUE;
    c->inlen += (size_t)n; /* n >= 0 */
    connparse(c);
}

/* Whether the connection has a request to run now: whole, and its client
   reading its replies (no more than CONNOUTLIMIT of them unwritten). */
bool connrunnable(typeconnection *c) {
    return c->task.frameready && !c->wantsout && !c->dead && outpending(c) < (size_t)CONNOUTLIMIT;
}

/* What to poll() the connection's socket for. */
short connpollevents(typeconnection *c) {
    short ev = 0;

    if (!c->eof && !c->dead && !c->wantsout && c->inlen < CONNINBUF)
        ev |= POLLIN;
    if (outpending(c) > 0 && !c->dead)
        ev |= POLLOUT;
    return ev;
}

/* The daemon is stopping cleanly (SIGINT, bed.c): connections between
   requests (or not yet logged in) are closed; one with a request in
   progress -- partly read, or whole and waiting -- runs it, and is closed
   once its reply is written. */
void connsdrain(void) {
    int i;
    typeconnection *c;

    for (i = 0; i < nconnections; i++) {
        c = connections[i];
        if (connidle(c) || c->handshake != HANDSHAKEDONE || c->task.loginrequired)
            c->wantsout = TRUE;
        else
            c->lastrequest = TRUE;
    }
}

/* Drop the connections whose login is overdue (daemon.login_timeout).
   Returns the milliseconds until the next login falls due, or -1. */
long connsexpire(time_t now) {
    int i;
    long ms, next = -1;
    typeconnection *c;

    if (daemonlogintimeout == 0)
        return -1;
    for (i = 0; i < nconnections; i++) {
        c = connections[i];
        if (!c->task.loginrequired || c->dead || c->wantsout)
            continue;
        if (now - c->accepted >= daemonlogintimeout) {
            fprintf(stderr, "connection %" PRIu32 " not logged in after %d s: dropping it\n",
                    c->task.connection, daemonlogintimeout);
            c->dead = TRUE;
            continue;
        }
        ms = (long)(daemonlogintimeout - (now - c->accepted)) * 1000;
        if (next < 0 || ms < next)
            next = ms;
    }
    return next;
}

/* Accept the connections waiting on the listening socket, each with its
   handshake still to come (connparse()). */
void acceptconnections(void) {
    int s;
    typeconnection *c;
    struct sockaddr_in from;
    socklen_t fromlen;

    for (;;) {
        fromlen = sizeof(from);
        if ((s = accept(main_socket, (struct sockaddr *)&from, &fromlen)) < 0) {
            if (errno == EMFILE || errno == ENFILE) {
                /* the connection waits in the backlog meanwhile */
                fprintf(stderr, "accept: out of descriptors: not accepting for 1 s\n");
                acceptpaused = time(NULL) + 1;
            }
            else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR &&
                     errno != ECONNABORTED)
                perror("accept");
            return;
        }
        if (nconnections >= daemonmaxclients) {
            fprintf(stderr, "TOOMANY frontends: won't log another one\n");
            close(s);
            continue;
        }
        if (!setnonblocking(s)) {
            perror("fcntl(O_NONBLOCK)");
            close(s);
            continue;
        }
#if DEBUG_FEBE
        fprintf(stderr, "accepted connection from %d ", s);
#endif
        /* Fixed (TODO 15): the handshake was read here with blocking
           stdio, so a client that connected and sent no handshake hung
           every other user.  It is parsed as it arrives (connparse()). */
        if ((c = calloc(1, sizeof(*c))) == NULL) {
            fprintf(stderr, "out of memory: refusing connection\n");
            close(s);
            continue;
        }
        inittask(&c->task);
        c->task.inp = c->task.outp = NULL; /* (serve() gives it an output stream) */
        c->fd = s;
        c->handshake = HANDSHAKELINE;
        c->accepted = time(NULL);
        /* account and base clear (inittask()) until its XACCOUNT */
        c->task.loginrequired = TRUE;
        c->task.connection = newconnectionid();
        connections[nconnections++] = c;
    }
}

/* Close the connections that are done: dead, or wanting out (or at the end
   of their input) with nothing more to run or write. */
void dropleaving(void) {
    int i;
    typeconnection *c;

    for (i = 0; i < nconnections; i++) {
        c = connections[i];
        if (!c->dead && !((c->wantsout || c->eof) && !c->task.frameready && outpending(c) == 0))
            continue;
        freeconnection(c);
        /* A connection is never moved, only the pointer to it, and bert keys
           its opens by its id (task.connection). */
        connections[i--] = connections[--nconnections]; /* test it again */
    }
}

/* Close every connection, as the daemon stops (bed.c): their clients see
   the end of the stream. */
void dropallconnections(void) {
    int i;

    for (i = 0; i < nconnections; i++)
        connections[i]->dead = TRUE;
    dropleaving();
}

/* The listening socket's descriptor for poll(), or -1 when the daemon is
   not accepting (stopping, or out of descriptors until acceptpaused). */
int listenerpollfd(time_t now) {
    return now < acceptpaused ? -1 : main_socket;
}

/* Stop listening (the daemon is stopping): new connections are refused. */
void closelistener(void) {
    if (main_socket >= 0)
        close(main_socket);
    main_socket = -1;
}

void openlistener(void) /* Open the main socket. */
{
    int s;
    struct sockaddr_in sockaddr;

    if ((connections = calloc((size_t)daemonmaxclients, sizeof(*connections))) == NULL) {
        fprintf(stderr, "no memory for %d connections\n", daemonmaxclients);
        exit(1);
    }
    if ((s = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        perror("socket()");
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

    fprintf(stderr, "calling bind s = %d \n", s);

    /* Fixed (TODO 63): no SO_REUSEADDR: the daemon closes its
       connections first (QUIT, a refused login, its exit or a crash), which
       leaves them in TIME_WAIT on its port for a minute or more, and until
       then a restarted daemon -- after a crash, or a clean stop -- could not
       bind the port and exited ("Address already in use").  (It does not
       let two daemons listen on one port: the second's bind() still
       fails.) */
    if (setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &(int){1}, sizeof(int)) < 0) {
        perror("setsockopt(SO_REUSEADDR)");
        exit(1);
    }
    if (bind(s, (const struct sockaddr *)&sockaddr, sizeof(sockaddr)) < 0) {
        perror("bind()");
        exit(1);
    }
    if (listen(s, SOMAXCONN) < 0) {
        perror("listen()");
        exit(1);
    }
    if (!setnonblocking(s)) {
        perror("fcntl(O_NONBLOCK)");
        exit(1);
    }
    /* clients may connect from here on (the protocol tests wait for this) */
    fprintf(stderr, "listening on port %d\n", portname);
    fflush(stderr);
    main_socket = s;
}
