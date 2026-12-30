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
#include "players.h"
#include "reqlog.h"
#include <errno.h>
#include <setjmp.h> /* an easy way to deal with unexpected EOF on frontend input */

static jmp_buf frontendeof;
jmp_buf *frontendeofjmp = NULL;

int user = 0; /* Global current user ID */

bool isxumain = FALSE;
static char outputbuffer[BUFSIZ];
static char inputbuffer[BUFSIZ];
bool logstuff;
static struct timeval timeout;
static tumbler currentaccount;
static bool quitafteruser = FALSE;
static bool mightbeblocked = FALSE;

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

int main(int argc, char *argv[]) {
    typetask task;
    char buf[100];
    struct tm *local;
    long clock;
    /* unique parameter to above */
    /* if broken pipe, release port (I hope) */

    fd_set inputfds2;
    INT i;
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
       shows up as an output error (EPIPE) and xanadu() drops that client. */
    signal(SIGPIPE, SIG_IGN);
    signal(SIGHUP, crash);
    signal(SIGXCPU, SIG_IGN);
    signal(SIGINT, flagquitting);
    timeout.tv_sec = 2; /* wait 2 seconds on a select,
     then look for a new user*/

    febelog = interfaceinput = reallog = logfile = nulllog = fopen("/dev/null", "a");

    clock = time(0);
    local = localtime(&clock);
    sprintf(buf, "ln%d.%d.%d:%d", local->tm_mon + 1, local->tm_mday, local->tm_hour, local->tm_min);
    /* REVIEW(c17): unchecked -- if the log cannot be created (e.g. an
       unwritable current directory) interfaceinput is NULL, and the
       unguarded fprintf(interfaceinput, ...) calls in get1fe.c crash the
       daemon on the first editing request. */
    interfaceinput = fopen(buf, "w");
    if (transcript)
        febelog = transcript;

    setbuf(stdin, inputbuffer);
    setbuf(stdout, outputbuffer);
    debug = 0;
    init(1);
    inittask(&task);
    errno = 0;
    initmagicktricks();
    main_socket = open_sock();

    if (n_players < 1) {
        mightbeblocked = TRUE;
        new_players(player, &n_players, TRUE); /* wait for fe to talk to */
        mightbeblocked = FALSE;
    }
    for (;;) {
        if (n_players < 1) {
            /* No client: checkpoint the logged requests (reqlog.c) before
               waiting for one. */
            reqlogcheckpointnow();
            mightbeblocked = TRUE;
            new_players(player, &n_players, TRUE); /* wait for fe to talk to */
            mightbeblocked = FALSE;
        }
        /* Fixed: an INT was used as an fd_set bitmask; see socketbe.c. */
        inputfds2 = inputfds;
        /* Fixed: 'timeout' was set once, but Linux select() overwrites it with
           the time remaining, so after the first timeout the loop busy-spun. */
        timeout.tv_sec = 2;
        timeout.tv_usec = 0;
        reqlogidle(); /* checkpoint once idle for log.checkpoint_idle seconds */
        /* REVIEW(c17): readiness is tested on the raw fd, but requests are
           read through stdio (player[].inp).  If a client pipelines several
           requests, they all land in the FILE buffer, select() reports the fd
           idle, and the remaining requests stall until more bytes arrive. */
        if (select(nfds + 1, &inputfds2, 0, 0, &timeout) < 0) {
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
                if (FD_ISSET(i, &inputfds2)) {
                    user = fdtoplayer[i];
                    task.inp = player[user].inp;
                    task.outp = player[user].outp;
                    task.account = player[user].account;
                    task.base = player[user].base;
                    task.hasbase = player[user].hasbase;
                    task.loginrequired = !player[user].loggedin;
                    if (!tumblereq(&currentaccount, &task.account)) {
                        currentaccount = task.account;
                        logaccount(&task.account);
                    }
                    /* REVIEW(c17): xanadu() reads the whole request with
                       blocking stdio; a client that sends a partial request
                       (or stalls mid-insert) hangs the server for all users. */
                    xanadu(&task);
                    if (quitafteruser) {
                        if (interfaceinput) {
                            fprintf(interfaceinput, "%d~\n", QUIT);
                            fclose(interfaceinput);
                        }
                        reqlogcheckpointnow();
                        closediskfile();
                        exit(0);
                    }
                    ntaskorcommand++;
                }
            }
        }

        leave(player, &n_players);
        mightbeblocked = TRUE;
        new_players(player, &n_players, FALSE);
        mightbeblocked = FALSE;
    }
}

void xanadu(typetask *taskptr) {
    typerequest request;

    if (febelog && febelog != nulllog)
        fprintf(febelog, "\nfe (user %d):\n", user);
    logstuff = FALSE;
    if (setjmp(frontendeof)) {
        frontendeofjmp = NULL;
        xu_resetrequest(); /* the longjmp may have left a request */
        /* The client went away while its request was being read (EOF, a
           framing error): nothing has been changed yet.  An output error
           does not jump here (xuputc()), so no request is ever left
           half-done with its change in memory and not checkpointed. */
        if (xu_requestchanged())
            gerror("front end gone in the middle of a change\n");
        dobertexit(user);
        player[user].wantsout = TRUE;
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
            player[user].wantsout = TRUE;
        }
        else if (!player[user].loggedin) {
            /* The login (the connection's first request, XACCOUNT) was
               refused, and its failure reply sent: close the connection. */
            fprintf(stderr, "login refused for user %d: dropping it\n", user);
            player[user].wantsout = TRUE;
        }
        else if (ferror(taskptr->outp)) {
            /* The client is gone (e.g. EPIPE): drop just this one. */
            fprintf(stderr, "output error for user %d: dropping it\n", user);
            dobertexit(user);
            player[user].wantsout = TRUE;
        }
        frontendeofjmp = NULL;
    }
    tfree(taskptr);
    if (interfaceinput && interfaceinput != nulllog)
        fflush(interfaceinput);
    logstuff = FALSE;
}

void flagquitting(int sig) { /* SIGINT handler */
    (void)sig;
    /* REVIEW(c17): this handler calls stdio, close() and exit(), which
       (apart from close()) are not async-signal-safe; it can corrupt state
       if the signal arrives in the middle of a malloc.  (It no longer
       writes the enfilades: every change is checkpointed at the end of its
       request.) */
    signal(SIGINT, SIG_IGN); /* Don't die too early */
    if (mightbeblocked) {
        if (interfaceinput) {
            fprintf(interfaceinput, "%d~\n", QUIT);
            fclose(interfaceinput);
        }
        /* No checkpoint here, in a signal handler: the next start replays
           the log. */
        closediskfile();
        exit(0);
    }
    else
        quitafteruser = TRUE; /* Flag to stop backend after current request */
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

bool decrementusers(void) {
    if (n_players > 1) {
        player[user].wantsout = 1;
    }
    return (n_players > 1);
}
