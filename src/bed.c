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
#include "requests.h"
#include "players.h"
#include <errno.h>
#include <setjmp.h> /* an easy way to deal with unexpected EOF on frontend input */

static jmp_buf frontendeof;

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
            "usage: %s [-d device]\n"
            "  -d device  the one device (e.g. a tty) a front end may ask the\n"
            "             daemon to talk over instead of its socket\n",
            progname);
    exit(2);
}

int main(int argc, char *argv[]) {
    typetask task;
    char buf[100];
    FILE *fd;
    struct tm *local;
    long clock;
    /* unique parameter to above */
    /* if broken pipe, release port (I hope) */

    INT s; /* for socket*/
    INT inputfds2;
    INT i;
    int opt;

    /* Parsed before stderr is redirected, so usage errors reach the user. */
    while ((opt = getopt(argc, argv, "d:")) != -1) {
        switch (opt) {
            case 'd':
                alloweddevice = optarg;
                break;
            default:
                usage(argv[0]);
        }
    }
    if (optind != argc)
        usage(argv[0]);

    freopen("backenderror", "w", stderr);
    setbuf(stderr, NULL);

    backenddaemon = 1;

    processrcfile();

    /* REVIEW(c17): SIGPIPE -> crash() exits the whole daemon, so any one
       client disconnecting while the backend is writing to it kills every
       session without saving the enfilades.  Ignoring SIGPIPE and handling
       EPIPE per player would be safer. */
    signal(SIGPIPE, crash);
    signal(SIGHUP, crash);
    signal(SIGXCPU, SIG_IGN);
    signal(SIGINT, flagquitting);
    timeout.tv_sec = 2; /* wait 2 seconds on a select,
     then look for a new user*/

    febelog = interfaceinput = reallog = logfile = nulllog = fopen("/dev/null", "a");

    clock = time(0);
    local = localtime(&clock);
    sprintf(buf, "ln%d.%d.%d:%d", local->tm_mon + 1, local->tm_mday, local->tm_hour, local->tm_min);
    interfaceinput = fopen(buf, "w");
#ifndef DISTRIBUTION
    sprintf(buf, "febe%d.%d.%d:%d", local->tm_mon + 1, local->tm_mday, local->tm_hour,
            local->tm_min);
    febelog = fopen(buf, "w");
    if (febelog == NULL) /* Fixed: was unchecked; setbuf(NULL, ...) crashed */
        febelog = nulllog;
    setbuf(febelog, NULL);
#endif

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
        new_players(player, &n_players, TRUE, &task); /* wait for fe to talk to */
        mightbeblocked = FALSE;
    }
    for (;;) {
        if (n_players < 1) {
            diskflush(); /* Write out everything when no one around */
            mightbeblocked = TRUE;
            new_players(player, &n_players, TRUE, &task); /* wait for fe to talk to */
            mightbeblocked = FALSE;
        }
        /* REVIEW(c17): INT used as an fd_set bitmask; see socketbe.c. */
        inputfds2 = inputfds;
        /* Fixed: 'timeout' was set once, but Linux select() overwrites it with
           the time remaining, so after the first timeout the loop busy-spun. */
        timeout.tv_sec = 2;
        timeout.tv_usec = 0;
        /* REVIEW(c17): readiness is tested on the raw fd, but requests are
           read through stdio (player[].inp).  If a client pipelines several
           requests, they all land in the FILE buffer, select() reports the fd
           idle, and the remaining requests stall until more bytes arrive. */
        if (select(nfds + 1, (fd_set *)&inputfds2, 0, 0, &timeout) < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("select");
            gerror("select in main");
        }
        else {
            for (i = 0; i <= nfds; i++) {
                /* REVIEW(c17): 1 << i is undefined for i >= 31 and fdtoplayer
                   has only 32 entries; fds >= 32 (easily reached with 25
                   players plus log/disk files) index out of bounds. */
                if ((1 << i) & inputfds2) {
                    user = fdtoplayer[i];
                    task.inp = player[user].inp;
                    task.outp = player[user].outp;
                    task.account = player[user].account;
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
                        writeenfilades();
                        closediskfile();
                        exit(0);
                    }
                    /*testforreservedness("main");*/
                    /*          logfile = nulllog; */
                    ntaskorcommand++;
                }
            }
        }

        leave(player, &n_players);
        mightbeblocked = TRUE;
        new_players(player, &n_players, FALSE, &task);
        mightbeblocked = FALSE;
    }
}

void xanadu(typetask *taskptr) {
    typerequest request;

    logstuff = FALSE;
    if (setjmp(frontendeof)) {
        dobertexit(user);
        player[user].wantsout = TRUE;
    }
    else if (getrequest(taskptr, &request)) {
        (*requestfns[request])(taskptr);
        sendresultoutput(taskptr);
        if (request == QUIT) {
            player[user].wantsout = TRUE;
        }
    }
    tfree(taskptr);
    if (interfaceinput && interfaceinput != nulllog)
        fflush(interfaceinput);
    logstuff = FALSE;
}

void flagquitting(int sig) { /* SIGINT handler */
    (void)sig;
    /* REVIEW(c17): this handler calls stdio, writeenfilades() and exit(),
       none of which are async-signal-safe; it can corrupt state if the
       signal arrives in the middle of a request or a malloc. */
    signal(SIGINT, SIG_IGN); /* Don't die too early */
    if (mightbeblocked) {
        if (interfaceinput) {
            fprintf(interfaceinput, "%d~\n", QUIT);
            fclose(interfaceinput);
        }
        writeenfilades();
        closediskfile();
        exit(0);
    }
    else
        quitafteruser = TRUE; /* Flag to stop backend after current request */
}

bool establishprotocol(FILE *inp, FILE *outp) {
    metachar ch;

    /* This is the metaprotocol for the time being */
    /* REVIEW(c17): no EOF check -- a client that connects and closes before
       sending a newline makes this loop spin forever (getc keeps returning
       EOF), hanging the whole daemon and flooding backenderror with '.'. */
    while ((ch = getc(inp)) != '\n')
        putc((ch > ' ' ? ch : '.'), stderr);
    while ((ch = getc(inp)) == '\n')
        putc(ch, stderr);
    if (ch == 'P' && getc(inp) == '0' && getc(inp) == '~') {
        if (!feof(inp)) { /* Don't send to a dead pipe */
            xuputstring("\nP0~", outp);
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
    /* REVIEW(c17): frontendeof is only valid while xanadu() is active, but
       pullc()/xuputc() also run from new_players() (getrequest/getxaccount
       on a fresh connection).  EOF there longjmps into a returned frame (or
       an unset jmp_buf on the first connection): undefined behavior/crash. */
    longjmp(frontendeof, 1);
}

/* for  linker until we get this cleaned up */
void setmaximumsetupsize(typetask *taskptr) {
}

void sourceunixcommand(typetask *taskptr) {
}

bool decrementusers(void) {
    if (n_players > 1) {
        player[user].wantsout = 1;
    }
    return (n_players > 1);
}
