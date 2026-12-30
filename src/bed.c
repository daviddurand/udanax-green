/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/*
 bed.d  - multi-user backend main
 */

#include <stdio.h>
#include <signal.h>
#include <sys/time.h> /* includes <time.h>*/
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include "xanadu.h"
#include "settings.h"
#include "requests.h"
#include "connection.h"
#include "reqlog.h"
#include <errno.h>
#include <string.h>
#include <setjmp.h> /* an easy way to deal with unexpected EOF on frontend input */

static jmp_buf frontendeof;
jmp_buf *frontendeofjmp = NULL;

bool isxumain = FALSE;
static char outputbuffer[BUFSIZ];
static char inputbuffer[BUFSIZ];
static struct timeval timeout;

/*
 * Signals.  A handler only records the signal and writes a byte to the
 * signal pipe, whose read end is in every select() the loop waits in, so
 * the loop wakes and acts on it between requests (handlesignals()):
 * SIGINT and SIGTERM stop the daemon cleanly, SIGHUP checkpoints, SIGTSTP
 * checkpoints and then suspends it.  The handlers are installed with
 * SA_RESTART, so a signal does not interrupt the reading of a request.
 */
static volatile sig_atomic_t stopsignal = 0; /* SIGINT or SIGTERM, or 0 */
static volatile sig_atomic_t hupsignal = 0;
static volatile sig_atomic_t tstpsignal = 0;
static int signalpipe[2] = {-1, -1}; /* read end, write end; both non-blocking */

static void usage(const char *progname) {
    fprintf(stderr,
            "usage: %s [-c file] [-o key=value]... [-l logfile]\n"
            "  -c file     read the settings from file (default: ./xanadu.toml if it\n"
            "              exists)\n"
            "  -o key=value  change one setting (repeatable); -o help lists them\n"
            "  -l logfile  append a transcript of the front-end/back-end protocol\n"
            "              traffic of all clients to logfile\n",
            progname);
    exit(2);
}

static void serve(typeconnection *c);

/* Fixed (TODO 52): the handlers did the work themselves.  SIGINT's called
   stdio, closediskfile() and exit() (not async-signal-safe: a signal in the
   middle of a malloc or a write to enf.enf could corrupt state), at once
   if the daemon was waiting, else after the request in progress; SIGHUP's,
   crash(), called fprintf(), closed descriptors 0 to 31 and exit(9),
   without a checkpoint; SIGTERM killed the daemon outright.  This only
   records the signal and wakes the loop (async-signal-safe: write() and
   sig_atomic_t stores, errno saved). */
static void onsignal(int sig) {
    int savederrno = errno;
    ssize_t n;

    if (sig == SIGHUP)
        hupsignal = 1;
    else if (sig == SIGTSTP)
        tstpsignal = 1;
    else
        stopsignal = sig;
    n = write(signalpipe[1], "", 1); /* if the pipe is full, a wake is pending */
    (void)n;
    errno = savederrno;
}

static void catchsignal(int sig) {
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = onsignal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    if (sigaction(sig, &sa, NULL) < 0) {
        perror("sigaction");
        exit(1);
    }
}

static void setnonblocking(int fd) {
    int fl;

    if ((fl = fcntl(fd, F_GETFL)) < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) {
        perror("fcntl(O_NONBLOCK)");
        exit(1);
    }
}

static void opensignalpipe(void) {
    if (pipe(signalpipe) < 0) {
        perror("pipe");
        exit(1);
    }
    if (signalpipe[0] >= FD_SETSIZE) {
        fprintf(stderr, "signal pipe descriptor %d too large for select()\n", signalpipe[0]);
        exit(1);
    }
    setnonblocking(signalpipe[0]);
    setnonblocking(signalpipe[1]);
}

/*
 * Act on the signals received, between requests: nothing is half done, and
 * every request answered has been logged (reqlog.c), so a checkpoint here
 * leaves enf.enf complete.
 */
static void handlesignals(void) {
    char buf[64];
    int sig;

    while (read(signalpipe[0], buf, sizeof(buf)) > 0)
        ; /* drained first: a signal from here on wakes the next select() */
    if ((sig = stopsignal) != 0) {
        fprintf(stderr, "signal %d: checkpointing and stopping\n", sig);
        reqlogcheckpointnow();
        dropallconnections(); /* their clients see the end of the stream */
        closediskfile();
        fprintf(stderr, "stopped\n");
        exit(0);
    }
    if (hupsignal) {
        hupsignal = 0;
        fprintf(stderr, "SIGHUP: checkpointing\n");
        reqlogcheckpointnow();
    }
    if (tstpsignal) {
        tstpsignal = 0;
        fprintf(stderr, "SIGTSTP: checkpointing and suspending\n");
        reqlogcheckpointnow();
        signal(SIGTSTP, SIG_DFL);
        /* Stops here until SIGCONT -- unless the daemon's process group is
           orphaned (no job-control shell over it: a container, a service
           manager), where the kernel discards it (Linux does), and the
           daemon carries on, checkpointed. */
        raise(SIGTSTP);
        catchsignal(SIGTSTP);
        fprintf(stderr, "continued\n");
    }
}

int main(int argc, char *argv[]) {
    fd_set inputfds2;
    int i;
    typeconnection *c;
    int opt, noverrides = 0;
    FILE *transcript = NULL;
    const char *settingsfile = NULL;
    char *overrides[64];

    /* Parsed before stderr is redirected, so usage errors reach the user. */
    while ((opt = getopt(argc, argv, "c:o:l:")) != -1) {
        switch (opt) {
            case 'c':
                settingsfile = optarg;
                break;
            case 'o':
                if (noverrides == (int)(sizeof(overrides) / sizeof(overrides[0])))
                    usage(argv[0]);
                overrides[noverrides++] = optarg;
                break;
            case 'l':
                transcript = openfebelog(optarg);
                break;
            default:
                usage(argv[0]);
        }
    }
    if (optind != argc)
        usage(argv[0]);
    settingsload(settingsfile, overrides, noverrides);

    freopen("backenderror", "w", stderr);
    setbuf(stderr, NULL);

    backenddaemon = 1;

    /* Fixed: SIGPIPE -> crash() exited the whole daemon, so any one client
       disconnecting while the backend was writing to it killed every session
       without saving the enfilades.  SIGPIPE is now ignored: the failed write
       shows up as an output error (EPIPE) and serve() drops that client. */
    signal(SIGPIPE, SIG_IGN);
    signal(SIGXCPU, SIG_IGN);
    opensignalpipe();
    catchsignal(SIGINT);
    catchsignal(SIGTERM);
    catchsignal(SIGHUP);
    catchsignal(SIGTSTP);
    timeout.tv_sec = 2; /* wait 2 seconds on a select,
     then look for a new user*/

    /* Fixed: the daemon wrote an edit log, ln<month>.<day>.<hour>:<minute>,
       opened with an unchecked fopen(): in an unwritable directory it was
       NULL, and the unguarded fprintf()s in get1fe.c crashed the daemon on
       the first editing request.  It is gone; the request log (reqlog.c,
       TODO 4) records the changing requests. */
    febelog = logfile = nulllog = fopen("/dev/null", "a");

    if (transcript)
        febelog = transcript;

    setbuf(stdin, inputbuffer);
    setbuf(stdout, outputbuffer);
    debug = 0;
    init(1);
    errno = 0;
    initmagicktricks();
    openlistener();

    for (;;) {
        handlesignals();
        if (nconnections < 1) {
            /* No client: checkpoint the logged requests (reqlog.c) before
               waiting for one (or a signal). */
            reqlogcheckpointnow();
            acceptconnections(TRUE, signalpipe[0]);
            continue;
        }
        /* Fixed: an INT was used as an fd_set bitmask; see socketbe.c. */
        inputfds2 = inputfds;
        FD_SET(signalpipe[0], &inputfds2);
        /* Fixed: 'timeout' was set once, but Linux select() overwrites it with
           the time remaining, so after the first timeout the loop busy-spun. */
        timeout.tv_sec = 2;
        timeout.tv_usec = 0;
        reqlogidle(); /* checkpoint once idle for log.checkpoint_idle seconds */
        /* REVIEW(c17): the listening socket is not in this select(): a new
           connection is accepted only between rounds (acceptconnections()),
           so while the connected clients are idle it waits up to the 2 s
           timeout before its handshake is answered -- every connection
           after the first starts up to 2 s late. */
        /* REVIEW(c17): readiness is tested on the raw fd, but requests are
           read through stdio (the connection's task.inp).  If a client
           pipelines several requests, they all land in the FILE buffer,
           select() reports the fd idle, and the remaining requests stall
           until more bytes arrive. */
        if (select(max(nfds, signalpipe[0]) + 1, &inputfds2, 0, 0, &timeout) < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("select");
            gerror("select in main");
        }
        else {
            for (i = 0; i <= nfds; i++) {
                /* Fixed: this tested (1 << i) & inputfds2, undefined for
                   i >= 31, and fdtoplayer had only 32 entries, so fds >= 32
                   (easily reached with 25 players plus log/disk files)
                   indexed out of bounds.  nfds < FD_SETSIZE (socketbe.c). */
                if (FD_ISSET(i, &inputfds2) && (c = fdconnection(i)) != NULL) {
                    /* Fixed (TODO 52): the connection's streams, account,
                       base and login were copied into the one task shared
                       by all connections before each request, and XACCOUNT
                       and BASE wrote them back into the player's slot.
                       Each connection has a task of its own. */
                    /* REVIEW(c17): serve() reads the whole request with
                       blocking stdio; a client that sends a partial request
                       (or stalls mid-insert) hangs the server for all users. */
                    serve(c);
                    ntaskorcommand++;
                    handlesignals();
                }
            }
        }

        dropleaving();
        acceptconnections(FALSE, -1);
    }
}

/* Run the connection's next request. */
static void serve(typeconnection *c) {
    typetask *taskptr = &c->task;
    typerequest request;

    if (febelog && febelog != nulllog)
        fprintf(febelog, "\nfe (connection %" PRIu32 "):\n", taskptr->connection);
    if (setjmp(frontendeof)) {
        frontendeofjmp = NULL;
        xu_resetrequest(); /* the longjmp may have left a request */
        /* The client went away while its request was being read (EOF, a
           framing error): nothing has been changed yet.  An output error
           does not jump here (xuputc()), so no request is ever left
           half-done with its change in memory and not checkpointed. */
        if (xu_requestchanged())
            gerror("front end gone in the middle of a change\n");
        dobertexit(taskptr->connection);
        c->wantsout = TRUE;
    }
    else {
        frontendeofjmp = &frontendeof;
        request = dorequest(taskptr);
        /* REVIEW(c17): the reply is written with blocking stdio (here, and
           whenever the BUFSIZ buffer fills as dorequest() writes it): a
           client that stops reading its replies hangs the whole daemon, for
           every user, once its socket's send buffer is full. */
        sendresultoutput(taskptr);
        if (request == QUIT) {
            c->wantsout = TRUE;
        }
        else if (taskptr->loginrequired) {
            /* The login (the connection's first request, XACCOUNT) was
               refused, and its failure reply sent: close the connection. */
            fprintf(stderr, "login refused for connection %" PRIu32 ": dropping it\n",
                    taskptr->connection);
            c->wantsout = TRUE;
        }
        else if (ferror(taskptr->outp)) {
            /* The client is gone (e.g. EPIPE): drop just this one. */
            fprintf(stderr, "output error for connection %" PRIu32 ": dropping it\n",
                    taskptr->connection);
            dobertexit(taskptr->connection);
            c->wantsout = TRUE;
        }
        frontendeofjmp = NULL;
    }
    tfree(taskptr);
}

bool establishprotocol(FILE *inp, FILE *outp) {
    metachar ch;

    /* This is the metaprotocol for the time being */
    /* Fixed: there was no EOF check, so a client that connected and closed
       before sending a newline made this loop spin forever (getc kept
       returning EOF), hanging the whole daemon and flooding backenderror
       with '.'.  EOF now fails the handshake. */
    while ((ch = getc(inp)) != '\n') {
        if (ch == EOF)
            return FALSE;
        putc((ch > ' ' ? ch : '.'), stderr);
    }
    while ((ch = getc(inp)) == '\n')
        putc(ch, stderr);
    /* Protocol 2 (see be.c's establishprotocol()). */
    if (ch == 'P' && getc(inp) == '2' && getc(inp) == '~') {
        if (!feof(inp)) { /* Don't send to a dead pipe */
            xuputstring("\nP2~", outp);
            fflush(outp);
            return TRUE;
        }
    }
    else {
        if (!feof(inp)) { /* Don't send to a dead pipe */
            xuputstring("\nP?~", outp);
            fflush(outp);
        }
    }
    return FALSE;
}

void frontenddied(void) {
    /* Fixed: this always longjmp()ed to frontendeof, which is only valid
       while xanadu() is active, but pullc()/xuputc() also run from
       new_players() (getrequest/getxaccount on a fresh connection); EOF there
       jumped into a returned frame (or an unset jmp_buf on the first
       connection).  Now it goes wherever frontendeofjmp points: xanadu() or
       new_players()'s login, which each drop just that client. */
    if (frontendeofjmp == NULL)
        gerror("frontenddied() outside a request\n");
    longjmp(*frontendeofjmp, 1);
}

/* for  linker until we get this cleaned up */
void sourceunixcommand(typetask *taskptr) {
    (void)taskptr;
}
