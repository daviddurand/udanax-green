/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
#ifndef XU_CONNECTION_H
#define XU_CONNECTION_H

/* The daemon's connections (socketbe.c, bed.c). */

#include <poll.h>
#include <time.h>
#include "xanadu.h"

#define CONNINBUF (64 * 1024)   /* bytes read from a socket at a time */
#define CONNOUTLIMIT (1L << 20) /* unwritten reply bytes past which a client's requests wait */
#define CONNREQKEEP (1L << 20)  /* a request buffer larger than this is freed after its request */

/*
 * One client connection, allocated when it is accepted and freed when it
 * is closed; it does not move meanwhile.  Its task is its session: the
 * account, the base address, whether it has logged in, its id
 * (task.connection, the key of its opens in bert) and the request being
 * read (framefeed(), into task.reqbuf).  The engine sees the connection
 * only through the task it is handed.  The socket is non-blocking: what
 * arrives is read into inbuf and parsed (the handshake, then request
 * frames) as it comes; a request runs once its whole frame is there, and
 * its reply goes to outbuf, written as the socket takes it.
 */
typedef struct connection {
    typetask task;
    int fd;
    int handshake;   /* where it is in the handshake (socketbe.c); HANDSHAKEDONE after */
    time_t accepted; /* for daemon.login_timeout */
    char inbuf[CONNINBUF];
    size_t inpos, inlen; /* inbuf[inpos .. inlen) is read and not yet parsed */
    char *outbuf;
    size_t outpos, outlen, outcap; /* outbuf[outpos .. outlen) is still to be written */
    bool eof;                      /* the client has closed its side: no more input */
    bool wantsout;                 /* run no more requests; close once the output is written */
    bool lastrequest; /* the daemon is stopping: run the request in progress, then wantsout */
    bool dead;        /* close at once, dropping any output (an error, EOF mid-request) */
} typeconnection;

#define HANDSHAKEDONE 4

extern typeconnection **connections; /* the open ones, nconnections of them */
extern int nconnections;

/* socketbe.c */
/* The listening sockets: TCP (daemon.bind, daemon.port) and the
   Unix-domain socket (daemon.socket), each in use or not. */
#define NLISTENERS 2
void openlisteners(void);
void closelisteners(void);
int listenerpollfd(int which, time_t now);
bool acceptpausedat(time_t now);
void acceptconnections(int which);
void connread(typeconnection *c);
void connparse(typeconnection *c);
void connwrite(typeconnection *c);
void connoutput(typeconnection *c, const char *bytes, size_t n);
bool connrunnable(typeconnection *c);
short connpollevents(typeconnection *c);
void connsdrain(void);
long connsexpire(time_t now);
void dropleaving(void);
void dropallconnections(void);

#endif /* XU_CONNECTION_H */
