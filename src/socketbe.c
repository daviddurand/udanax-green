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
#include <sys/stat.h>
#include <sys/un.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <string.h>

/* portname, daemonbind, daemonsocket, daemonsocketmode, daemonmaxclients,
   daemonlogintimeout are settings (settings.c) */

/* The open connections, in no particular order (dropleaving() fills a gap
   with the last one: the pointer moves, the connection does not); room for
   daemon.max_clients. */
typeconnection **connections;
int nconnections = 0;

/* The listening sockets (-1: not listening): TCP, the Unix-domain socket. */
static int listeners[NLISTENERS] = {-1, -1};
enum { TCPLISTENER, UNIXLISTENER };
/* The Unix-domain socket's file as the daemon made it, so that it removes
   that file only, not one another daemon has put there since. */
static struct stat socketfile;
static bool socketmade = FALSE;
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
        /* Fixed: write() was given everything pending, which after a reply
           of more than 2 GiB is more than INT_MAX bytes: macOS refused the
           count (EINVAL) and the client was dropped without its reply.  Now
           at most IOMAX at a time (tools/large.py, scenario H). */
        n = write(c->fd, c->outbuf + c->outpos, min(outpending(c), IOMAX));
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
 * "\nP2~" and the store's default account; anything else is answered "\nP?~" and the connection closed.
 */
enum { HANDSHAKELINE, HANDSHAKENEWLINES, HANDSHAKE2, HANDSHAKETILDE };
_Static_assert(HANDSHAKEDONE == HANDSHAKETILDE + 1, "HANDSHAKEDONE follows the handshake states");

/* A good handshake's answer: "\nP2~" and the store's default account
   (puthandshake(), putfe.c), the account a client logs in as if it has no
   other (docs/protocol.md section 1). */
static void handshakeanswer(typeconnection *c) {
    char *answer = NULL;
    size_t n = 0;
    FILE *f = open_memstream(&answer, &n);
    tumbler account;

    if (f == NULL)
        gerror("open_memstream for the handshake\n");
    defaultaccount(&account);
    puthandshake(f, &account);
    if (fclose(f) != 0)
        gerror("the handshake's answer\n");
    connoutput(c, answer, n);
    free(answer);
}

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
        handshakeanswer(c);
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

/* Accept the connections waiting on a listening socket (TCPLISTENER or
   UNIXLISTENER), each with its handshake still to come (connparse()). */
void acceptconnections(int which) {
    int s;
    typeconnection *c;

    assert(which >= 0 && which < NLISTENERS);
    for (;;) {
        if ((s = accept(listeners[which], NULL, NULL)) < 0) {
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

/* A listening socket's descriptor for poll(), or -1 when the daemon is
   not listening there, or not accepting (stopping, or out of descriptors
   until acceptpaused). */
int listenerpollfd(int which, time_t now) {
    assert(which >= 0 && which < NLISTENERS);
    return now < acceptpaused ? -1 : listeners[which];
}

/* Whether accepting is paused at now (out of descriptors). */
bool acceptpausedat(time_t now) {
    return now < acceptpaused;
}

/* Stop listening (the daemon is stopping): new connections are refused,
   and the Unix-domain socket's file is removed -- if it is still the one
   the daemon made. */
void closelisteners(void) {
    struct stat st;
    int i;

    for (i = 0; i < NLISTENERS; i++) {
        if (listeners[i] >= 0)
            close(listeners[i]);
        listeners[i] = -1;
    }
    if (socketmade && lstat(daemonsocket, &st) == 0 && st.st_dev == socketfile.st_dev &&
        st.st_ino == socketfile.st_ino && unlink(daemonsocket) < 0)
        fprintf(stderr, "removing the socket %s: %s\n", daemonsocket, strerror(errno));
    socketmade = FALSE;
}

/* Make a new socket listen, non-blocking, or exit. */
static void startlistening(int s, const char *what) {
    if (listen(s, SOMAXCONN) < 0) {
        fprintf(stderr, "listen() on %s: %s\n", what, strerror(errno));
        exit(1);
    }
    if (!setnonblocking(s)) {
        perror("fcntl(O_NONBLOCK)");
        exit(1);
    }
}

/* Listen on TCP at daemon.bind (a numeric IPv4 or IPv6 address, checked by
   settingscheck()), port daemon.port. */
static int opentcp(void) {
    struct sockaddr_storage sa;
    struct sockaddr_in *sin = (struct sockaddr_in *)&sa;
    struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)&sa;
    socklen_t salen;
    int s;

    memset(&sa, 0, sizeof(sa));
    if (inet_pton(AF_INET, daemonbind, &sin->sin_addr) == 1) {
        sin->sin_family = AF_INET;
        sin->sin_port = htons((uint16_t)portname); /* 1 .. 65535 (settings.c) */
        salen = sizeof(*sin);
    }
    else if (inet_pton(AF_INET6, daemonbind, &sin6->sin6_addr) == 1) {
        sin6->sin6_family = AF_INET6;
        sin6->sin6_port = htons((uint16_t)portname);
        salen = sizeof(*sin6);
    }
    else
        gerror("daemon.bind is not a numeric address\n"); /* (settingscheck()) */
    if ((s = socket(sa.ss_family, SOCK_STREAM, 0)) < 0) {
        perror("socket()");
        exit(1);
    }
    /* REVIEW(c17): the daemon has no authentication: the account a client
       names in its login (its first request, XACCOUNT) is taken as is, so
       anyone who can reach the daemon can act as any account -- open, edit
       and create documents in it.  By default it listens on the loopback
       interface only (daemon.bind), so that is anyone with an account on
       this machine; with daemon.bind = "0.0.0.0" or "::", anyone who can
       reach the port.  (The Unix-domain socket, daemon.socket, is limited
       by its permissions, daemon.socket_mode.)  Authentication is TODO 54. */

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
    /* "::" is IPv6 only, whatever the system's default; "0.0.0.0" is IPv4 */
    if (sa.ss_family == AF_INET6 &&
        setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, &(int){1}, sizeof(int)) < 0) {
        perror("setsockopt(IPV6_V6ONLY)");
        exit(1);
    }
    if (bind(s, (const struct sockaddr *)&sa, salen) < 0) {
        perror("bind()"); /* (the protocol tests look for "bind()": the port was taken) */
        exit(1);
    }
    startlistening(s, "TCP");
    fprintf(stderr, "listening on %s port %d\n", daemonbind, portname);
    return s;
}

/* Listen on the Unix-domain socket daemon.socket (its length checked by
   settingscheck()), with the permissions of daemon.socket_mode.  A socket
   file left there by a daemon that did not stop cleanly is removed; one a
   program still listens on, or a file that is not a socket, is left, and
   the daemon exits. */
static int openunix(void) {
    struct sockaddr_un sa;
    struct stat st;
    mode_t oldmask;
    int s, mode = 0;

    if (!parsesocketmode(daemonsocketmode, &mode))
        gerror("daemon.socket_mode is not a mode\n"); /* (settingscheck()) */
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    assert(strlen(daemonsocket) < sizeof(sa.sun_path)); /* settingscheck() */
    strcpy(sa.sun_path, daemonsocket);
    if ((s = socket(AF_UNIX, SOCK_STREAM, 0)) < 0) {
        perror("socket(AF_UNIX)");
        exit(1);
    }
    if (lstat(daemonsocket, &st) == 0) {
        int probe;

        if (!S_ISSOCK(st.st_mode)) {
            fprintf(stderr, "daemon.socket %s exists and is not a socket\n", daemonsocket);
            exit(1);
        }
        if ((probe = socket(AF_UNIX, SOCK_STREAM, 0)) < 0) {
            perror("socket(AF_UNIX)");
            exit(1);
        }
        if (connect(probe, (const struct sockaddr *)&sa, sizeof(sa)) == 0) {
            fprintf(stderr, "daemon.socket %s: another program listens on it\n", daemonsocket);
            exit(1);
        }
        close(probe);
        fprintf(stderr, "removing the stale socket %s\n", daemonsocket);
        if (unlink(daemonsocket) < 0 && errno != ENOENT) {
            fprintf(stderr, "removing the socket %s: %s\n", daemonsocket, strerror(errno));
            exit(1);
        }
    }
    /* made with the mode asked for (no moment with a looser one), then set
       exactly, whatever the umask */
    oldmask = umask((mode_t)(0777 & ~mode)); /* mode <= 0777: parsesocketmode() */
    if (bind(s, (const struct sockaddr *)&sa, sizeof(sa)) < 0) {
        fprintf(stderr, "binding the socket %s: %s\n", daemonsocket, strerror(errno));
        exit(1);
    }
    umask(oldmask);
    if (lstat(daemonsocket, &socketfile) < 0) {
        fprintf(stderr, "the socket %s: %s\n", daemonsocket, strerror(errno));
        exit(1);
    }
    socketmade = TRUE;
    if (chmod(daemonsocket, (mode_t)mode) < 0) {
        fprintf(stderr, "setting the mode of the socket %s: %s\n", daemonsocket, strerror(errno));
        closelisteners();
        exit(1);
    }
    startlistening(s, daemonsocket);
    fprintf(stderr, "listening on socket %s (mode %04o)\n", daemonsocket, mode);
    return s;
}

/* Open the listening sockets: TCP unless daemon.bind is empty, the
   Unix-domain socket if daemon.socket is set (at least one: settingscheck()). */
void openlisteners(void) {
    tumbler account;

    if ((connections = calloc((size_t)daemonmaxclients, sizeof(*connections))) == NULL) {
        fprintf(stderr, "no memory for %d connections\n", daemonmaxclients);
        exit(1);
    }
    if (daemonbind[0])
        listeners[TCPLISTENER] = opentcp();
    if (daemonsocket[0])
        listeners[UNIXLISTENER] = openunix();
    assert(listeners[TCPLISTENER] >= 0 || listeners[UNIXLISTENER] >= 0);
    /* clients may connect from here on (the protocol tests wait for this) */
    defaultaccount(&account);
    fprintf(stderr, "accepting connections (the store's default account is %s)\n",
            tumblerstring(&account));
    fflush(stderr);
}
