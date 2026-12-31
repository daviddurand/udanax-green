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
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <sys/resource.h>
#include "xanadu.h"
#include "settings.h"
#include "backup.h"
#include "requests.h"
#include "connection.h"
#include "reqlog.h"
#include <errno.h>
#include <string.h>

bool isxumain = FALSE;

/*
 * Signals.  A handler only records the signal and writes a byte to the
 * signal pipe, which is in the loop's poll(), so the loop wakes and acts on
 * it between requests (handlesignals()): SIGINT starts a clean stop (the
 * requests in progress finish, then the daemon stops), a second SIGINT or
 * SIGTERM stops it at once (between requests), SIGHUP checkpoints, SIGTSTP
 * checkpoints and then suspends it, SIGUSR1 starts a backup into
 * backup.directory (backup.c), copied in steps between rounds of requests.
 */
static volatile sig_atomic_t intsignals = 0; /* SIGINTs received, up to 2 */
static volatile sig_atomic_t termsignal = 0;
static volatile sig_atomic_t hupsignal = 0;
static volatile sig_atomic_t tstpsignal = 0;
static volatile sig_atomic_t usr1signal = 0;
static int signalpipe[2] = {-1, -1}; /* read end, write end; both non-blocking */
static bool draining = FALSE;        /* a clean stop is under way (SIGINT) */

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
    else if (sig == SIGUSR1)
        usr1signal = 1;
    else if (sig == SIGINT)
        intsignals = intsignals < 2 ? intsignals + 1 : 2;
    else
        termsignal = 1;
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
    setnonblocking(signalpipe[0]);
    setnonblocking(signalpipe[1]);
}

/* Stop: checkpoint, give each connection's written replies one chance to
   go out (without waiting), close every connection, close enf.enf. */
_Noreturn static void stopnow(void) {
    int i;

    backupabandon("the server is stopping");
    reqlogcheckpointnow();
    for (i = 0; i < nconnections; i++)
        connwrite(connections[i]);
    dropallconnections(); /* their clients see the end of the stream */
    closelisteners();
    closediskfile();
    fprintf(stderr, "stopped\n");
    exit(0);
}

/*
 * Act on the signals received, between requests: nothing is half done, and
 * every request answered has been logged (reqlog.c), so a checkpoint here
 * leaves enf.enf complete.
 */
static void handlesignals(void) {
    char buf[64];

    while (read(signalpipe[0], buf, sizeof(buf)) > 0)
        ; /* drained first: a signal from here on wakes the next poll() */
    if (termsignal || intsignals >= 2) {
        fprintf(stderr, "%s: checkpointing and stopping now\n",
                termsignal ? "SIGTERM" : "SIGINT again");
        stopnow();
    }
    if (intsignals == 1 && !draining) {
        fprintf(stderr, "SIGINT: finishing the requests in progress, then stopping\n");
        draining = TRUE;
        closelisteners(); /* new connections are refused */
        connsdrain();
    }
    if (hupsignal) {
        hupsignal = 0;
        fprintf(stderr, "SIGHUP: checkpointing\n");
        reqlogcheckpointnow();
    }
    if (usr1signal) {
        char err[512];

        usr1signal = 0;
        if (!backupdirectory[0])
            fprintf(stderr, "SIGUSR1: no backup.directory: ignored\n");
        else if (backuprunning())
            fprintf(stderr, "SIGUSR1: a backup is being made: ignored\n");
        else if (!backupstartin(backupdirectory, err, sizeof(err)))
            fprintf(stderr, "SIGUSR1: no backup: %s\n", err);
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

/* Room for daemon.max_clients connections and the daemon's own files: the
   soft limit on descriptors raised as far as the hard one allows. */
static void raisefdlimit(void) {
    struct rlimit rl;
    rlim_t want = (rlim_t)daemonmaxclients + 64;

    if (getrlimit(RLIMIT_NOFILE, &rl) < 0 || rl.rlim_cur >= want)
        return;
    rl.rlim_cur = rl.rlim_max == RLIM_INFINITY || rl.rlim_max > want ? want : rl.rlim_max;
    if (setrlimit(RLIMIT_NOFILE, &rl) < 0)
        perror("setrlimit(RLIMIT_NOFILE)");
}

/* Run the connection's next request, whose frame is whole in its task
   (connparse()); the reply goes to its output. */
static void serve(typeconnection *c) {
    typetask *taskptr = &c->task;
    typerequest request;
    char *reply = NULL;
    size_t replylen = 0;

    if (febelog && febelog != nulllog) {
        fprintf(febelog, "\nfe (connection %" PRIu32 "):\n%" XU_PRId ":", taskptr->connection,
                taskptr->framelen);
        fwrite(taskptr->reqbuf, 1, (size_t)taskptr->framelen, febelog);
    }
    if ((taskptr->outp = open_memstream(&reply, &replylen)) == NULL)
        gerror("open_memstream for a reply\n");
    request = dorequest(taskptr);
    /* Fixed (TODO 15): the reply was written with blocking stdio, so a
       client that stopped reading its replies hung the whole daemon, for
       every user, once its socket's send buffer was full.  It goes to the
       connection's output, written as the socket takes it (connwrite()),
       and the client's next requests wait while more than CONNOUTLIMIT of
       it is unwritten (connrunnable()). */
    if (fclose(taskptr->outp) != 0)
        gerror("closing a reply's memory stream\n");
    taskptr->outp = NULL;
    connoutput(c, reply, replylen);
    free(reply);
    if (request == QUIT || c->lastrequest) {
        c->wantsout = TRUE;
    }
    else if (taskptr->loginrequired) {
        /* The login (the connection's first request, XACCOUNT) was
           refused, and its failure reply sent: close the connection. */
        fprintf(stderr, "login refused for connection %" PRIu32 ": dropping it\n",
                taskptr->connection);
        c->wantsout = TRUE;
    }
    tfree(taskptr);
    if (taskptr->reqcap > (INT)CONNREQKEEP) { /* after a large request: give it back */
        free(taskptr->reqbuf);
        taskptr->reqbuf = NULL;
        taskptr->reqcap = 0;
    }
    connparse(c); /* the next request, if it has come */
}

/*
 * One round: run one request of each connection that has a whole one
 * ready (and is reading its replies), the connections taken in turn from
 * a starting point that moves on each round.  The changing ones are
 * appended to the request log unsynced; the caller syncs once for them all
 * (reqlogsync()) before it writes the replies.  Returns whether any ran.
 */
static bool runround(void) {
    static int start = 0;
    int i, n = nconnections;
    bool ran = FALSE;
    typeconnection *c;

    if (n == 0)
        return FALSE;
    start %= n;
    for (i = 0; i < n; i++) {
        c = connections[(start + i) % n];
        if (!connrunnable(c))
            continue;
        serve(c);
        ntaskorcommand++;
        ran = TRUE;
        if (termsignal || intsignals >= 2)
            break; /* (stopping now: handlesignals()) */
    }
    start++;
    return ran;
}

int main(int argc, char *argv[]) {
    int opt, noverrides = 0, i, nfds, timeout;
    long ms;
    FILE *transcript = NULL;
    const char *settingsfile = NULL;
    char *overrides[64];
    struct pollfd *fds;
    time_t now;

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
       shows up as an output error (EPIPE) and connwrite() drops that client. */
    signal(SIGPIPE, SIG_IGN);
    signal(SIGXCPU, SIG_IGN);
    opensignalpipe();
    catchsignal(SIGINT);
    catchsignal(SIGTERM);
    catchsignal(SIGHUP);
    catchsignal(SIGTSTP);
    catchsignal(SIGUSR1);
    raisefdlimit();

    /* Fixed: the daemon wrote an edit log, ln<month>.<day>.<hour>:<minute>,
       opened with an unchecked fopen(): in an unwritable directory it was
       NULL, and the unguarded fprintf()s in get1fe.c crashed the daemon on
       the first editing request.  It is gone; the request log (reqlog.c,
       TODO 4) records the changing requests. */
    febelog = logfile = nulllog = fopen("/dev/null", "a");

    if (transcript)
        febelog = transcript;

    debug = 0;
    init(1);
    xu_allowrestarts(); /* an internal error in a request restarts the engine */
    errno = 0;
    initmagicktricks();
    openlisteners();
    reqlogdefersync(); /* group commit: one log sync per round (runround()) */
    if ((fds = malloc(((size_t)daemonmaxclients + 1 + NLISTENERS) * sizeof(*fds))) == NULL)
        gerror("no memory for the poll set\n");

    /*
     * The loop (docs/protocol.md section 2): one poll() over the signal
     * pipe, the listening sockets and the connections; then new connections
     * are accepted, what has arrived is read and parsed, a round of
     * requests is run and the replies are written -- none of it blocking.
     */
    for (;;) {
        handlesignals();
        now = time(NULL);
        ms = connsexpire(now);
        dropleaving();
        if (draining && nconnections == 0) {
            fprintf(stderr, "the requests in progress are done\n");
            stopnow();
        }
        if (nconnections == 0)
            reqlogcheckpointnow(); /* no client: checkpoint the logged requests */
        else
            reqlogidle(); /* once idle for log.checkpoint_idle seconds */

        nfds = 0;
        fds[nfds].fd = signalpipe[0];
        fds[nfds++].events = POLLIN;
        for (i = 0; i < NLISTENERS; i++) {
            fds[nfds].fd = draining ? -1 : listenerpollfd(i, now);
            fds[nfds++].events = POLLIN;
        }
        timeout = backuprunning() ? 0 : -1; /* a backup goes on between the rounds */
        for (i = 0; i < nconnections; i++) {
            fds[nfds].fd = connections[i]->fd;
            fds[nfds++].events = connpollevents(connections[i]);
            if (connrunnable(connections[i]))
                timeout = 0; /* a request is waiting already */
        }
        if (timeout < 0) {
            long idle = reqlogidlems();

            if (idle >= 0 && (ms < 0 || idle < ms))
                ms = idle;
            if (!draining && acceptpausedat(now) && (ms < 0 || ms > 1000))
                ms = 1000; /* accepting again after running out of descriptors */
            timeout = ms < 0 ? -1 : ms > INT_MAX ? INT_MAX : (int)ms;
        }
        /* Fixed (TODO 15): the main loop select()ed on the clients'
           descriptors only, with a 2 s timeout, and accepted new
           connections between rounds, so a client connecting while the
           others were idle waited up to 2 s for its handshake's answer.
           The listening sockets are in the poll() set. */
        if (poll(fds, (nfds_t)nfds, timeout) < 0) {
            if (errno == EINTR)
                continue; /* (a signal: handlesignals()) */
            perror("poll");
            gerror("poll in main");
        }
        for (i = 0; i < NLISTENERS; i++) {
            if (fds[1 + i].fd >= 0 && (fds[1 + i].revents & POLLIN))
                acceptconnections(i);
        }
        /* Fixed (TODO 15): requests were read with blocking stdio, so a
           client that sent part of a request (or stalled in the middle of
           an insert) hung the server for every user; and readiness was
           tested on the descriptor while requests were read through stdio,
           so requests a client sent together sat in the FILE buffer, the
           descriptor idle, until more bytes came.  What arrives is read
           into the connection's buffer and parsed as it comes; a request
           runs only once its whole frame is there, and the requests after
           it wait in the buffer, not in a FILE (connread(), connparse()). */
        for (i = 1 + NLISTENERS; i < nfds; i++) {
            if (fds[i].revents & (POLLIN | POLLHUP | POLLERR))
                connread(connections[i - 1 - NLISTENERS]); /* (accepted ones come after nfds) */
        }
        (void)runround();
        /* Group commit: the round's changing requests are appended to the
           log; one sync makes them durable, and only then are their
           replies written (no reply shows what a crash could lose). */
        reqlogsync();
        for (i = 0; i < nconnections; i++)
            connwrite(connections[i]);
        /* A backup (SIGUSR1) copies a step between rounds, so that the
           clients are served while it runs (backup.c). */
        if (backuprunning())
            (void)backupstep(backupstepbytes);
    }
}

void frontenddied(void) {
    /* The daemon reads no stream with getc() (requests come whole, from
       connparse()), so the end of a client's input never reaches pullc(). */
    gerror("frontenddied() in the daemon\n");
}

/* for  linker until we get this cleaned up */
void sourceunixcommand(typetask *taskptr) {
    (void)taskptr;
}
