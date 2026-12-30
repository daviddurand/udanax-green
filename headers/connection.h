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

#include <setjmp.h>
#include <sys/select.h>
#include "xanadu.h"

/*
 * One client connection, allocated when it is accepted and freed when it
 * is closed; it does not move meanwhile.  Its task is its session: the
 * streams, the account, the base address, whether it has logged in, and
 * its id (task.connection), the key of its opens in bert.  The engine
 * sees the connection only through the task it is handed.
 */
typedef struct connection {
    typetask task;
    int fd;        /* the socket; task.inp and task.outp are fdopen()ed on it */
    bool wantsout; /* close it once the current round of requests is done */
} typeconnection;

/* The open connections, for the daemon's select(): their descriptors, and
   the highest of them and of the descriptors bed.c adds. */
extern fd_set inputfds;
extern int nfds;
extern int nconnections;

/* Where frontenddied() longjmp()s to (EOF from the front end), or NULL. */
extern jmp_buf *frontendeofjmp;

/* socketbe.c */
void openlistener(void);
void acceptconnections(bool block, int wakefd);
typeconnection *fdconnection(int fd);
void dropleaving(void);
void dropallconnections(void);
void crash(int sig);

/* bed.c */
void flagquitting(int sig);

#endif /* XU_CONNECTION_H */
