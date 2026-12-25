/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* Xanadu main program */
/* backend version */

/*#include <signal.h>*/
#include <time.h>
#include <unistd.h>
#include "xanadu.h"
#include "settings.h"
#include "requests.h"
#include "players.h"
#define MAX_PLAYERS 5
int user = 0;
PLAYER player[MAX_PLAYERS];

bool isxumain = FALSE;
static char outputbuffer[BUFSIZ];
static char inputbuffer[BUFSIZ];
bool logstuff;
static typetask *taskptrx;

static void usage(const char *progname) {
    fprintf(stderr,
            "usage: %s [-c file] [-o key=value]... [-l logfile]\n"
            "  -c file     read the settings from file (default: ./xanadu.toml if it\n"
            "              exists)\n"
            "  -o key=value  change one setting (repeatable); -o help lists them\n"
            "  -l logfile  append a transcript of the front-end/back-end protocol\n"
            "              traffic to logfile\n",
            progname);
    exit(2);
}

int main(int argc, char *argv[]) {
    typetask task;

    FILE *transcript = NULL;
    int opt, noverrides = 0;
    const char *settingsfile = NULL;
    char *overrides[64];

    /* Parsed before stderr is redirected, so errors reach the user. */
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

    taskptrx = &task;
    febelog = interfaceinput = reallog = logfile = nulllog = fopen("/dev/null", "a");
    if (transcript)
        febelog = transcript;

    freopen("backenderror", "w", stderr); /* CHANGE THIS ?? */
    setbuf(stderr, NULL);

    setbuf(stdin, inputbuffer);
    setbuf(stdout, outputbuffer);

    if (!establishprotocol(stdin, stdout))
        exit(1);

    debug = FALSE;

    init(1);
    inittask(&task);

    initmagicktricks();

    movetumbler(&defaultaccount, &task.account);

    for (;;) {
        ntaskorcommand++;
        xanadu(&task);
        /* A walk over every crum in memory: a consistency check, so under
           CHECK_ALLOC (it ran after every request unconditionally). */
#if CHECK_ALLOC
        testforreservedness("main");
#endif
        logfile = nulllog;
    }
    /*lookatalloc();*/
}

void xanadu(typetask *taskptr) {
    typerequest request;

    if (febelog && febelog != nulllog)
        fprintf(febelog, "\nfe:\n");
    firstputforrequest = TRUE;
    logstuff = FALSE;
    if (getrequest(taskptr, &request)) {
        dorequest(taskptr, request);
        sendresultoutput(taskptr);
        if (ferror(taskptr->outp)) { /* the front end is gone (e.g. EPIPE) */
            perror("output to the front end");
            frontenddied();
        }
    }
    else {
        taskptr->inp = stdin;
    }
    tfree(taskptr);
    /*lookatalloc();*/
    if (interfaceinput && interfaceinput != nulllog)
        fflush(interfaceinput);
    logstuff = FALSE;
}

bool establishprotocol(FILE *inp, FILE *outp) {
    char ch;
    typetask temptask;

    if (febelog && febelog != nulllog)
        fprintf(febelog, "fe:\n");
    firstputforrequest = TRUE;

    /* This is the metaprotocol for the time being */

    temptask.inp = inp;
    temptask.outp = outp;
    temptask.errp = stderr;

    /* Fixed: charinbuff was never initialized, so pullc() could return a
       garbage pushed-back character during the handshake. */
    temptask.charinbuff = FALSE;
    temptask.framed = FALSE;
    while ((ch = pullc(&temptask)) != '\n')
        ;
    while ((ch = pullc(&temptask)) == '\n')
        ;
    /* Protocol 1: requests are length-prefixed (see readrequest()). */
    if (ch == 'P' && pullc(&temptask) == '1' && pullc(&temptask) == '~') {
        xuputstring("\nP1~", temptask.outp);
        sendresultoutput(&temptask);
        return TRUE;
    }
    else {
        xuputstring("\nP?~", temptask.outp);
        sendresultoutput(&temptask);
        return FALSE;
    }
}

void frontenddied(void) {
    /* Fixed: a crash if the front end disconnected during the handshake
       (e.g. input "P1" then EOF): establishprotocol() runs before init(),
       so granf and spanf were still NULL and diskexit() -> writeenfilades()
       dereferenced them (SIGSEGV).  diskexit() no longer writes anything
       (every change is checkpointed at the end of its request), and
       closediskfile() does nothing before enf.enf is opened. */
    fprintf(stderr, "The frontend apparently has died.\n");
    diskexit();
    gerror("The frontend died");
}

/* for  linker until we get this cleaned up */
void setmaximumsetupsize(typetask *taskptr) {
}

void sourceunixcommand(typetask *taskptr) {
}

bool decrementusers(void) {
    return (FALSE);
}

int isthisusersdocument(tumbler *tp) {
    bool result = tumbleraccounteq(tp, &taskptrx->account);

    return result;
}
