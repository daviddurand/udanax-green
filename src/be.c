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
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include "xanadu.h"
#include "settings.h"
#include "requests.h"
#include "players.h"
#include "reqlog.h"
#define MAX_PLAYERS 5
int user = 0;
PLAYER player[MAX_PLAYERS];

bool isxumain = FALSE;
static char outputbuffer[BUFSIZ];
static char inputbuffer[BUFSIZ];
bool logstuff;

/* backend -i: the file, and what the import made */
static const char *importpath;
static typeisa importeddoc;
static INT importedlength;

static void importlocal(typetask *taskptr) {
    int64_t size;

    xu_readphase(); /* until the new address is known (createorglgr()) */
    size = importopenpath(importpath);
    if (!doimportdocument(taskptr, size, &importeddoc, &importedlength))
        gerror("backend -i: the import failed after its checks\n");
    importdone();
}

/* backend -i FILE: an IMPORTDOCUMENT of any file, in the default account,
   outside a session; the exit status is 1 if it fails. */
_Noreturn static void importmain(void) {
    typetask task;

    init(1);
    inittask(&task);
    task.inp = stdin;
    task.outp = stdout;
    task.errp = stderr;
    initmagicktricks();
    movetumbler(&defaultaccount, &task.account);
    if (xu_runlocal(importlocal, &task) != XU_OK) {
        fprintf(stderr, "backend -i: %s\n", xu_failmessage());
        exit(1);
    }
    printf("%s %" XU_PRId "\n", tumblerstring(&importeddoc), importedlength);
    fflush(stdout);
    diskexit(); /* exits */
    exit(0);
}

static void usage(const char *progname) {
    fprintf(stderr,
            "usage: %s [-c file] [-o key=value]... [-l logfile]\n"
            "       %s [-c file] [-o key=value]... -i file\n"
            "  -c file     read the settings from file (default: ./xanadu.toml if it\n"
            "              exists)\n"
            "  -o key=value  change one setting (repeatable); -o help lists them\n"
            "  -l logfile  append a transcript of the front-end/back-end protocol\n"
            "              traffic to logfile\n"
            "  -i file     import file into a new document in the default account,\n"
            "              print the document and the bytes imported, and exit\n"
            "              (refused while another process has the store open)\n",
            progname, progname);
    exit(2);
}

int main(int argc, char *argv[]) {
    typetask task;

    FILE *transcript = NULL;
    int opt, noverrides = 0;
    const char *settingsfile = NULL;
    char *overrides[64];

    /* Parsed before stderr is redirected, so errors reach the user. */
    while ((opt = getopt(argc, argv, "c:o:l:i:")) != -1) {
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
            case 'i':
                importpath = optarg;
                break;
            default:
                usage(argv[0]);
        }
    }
    if (optind != argc)
        usage(argv[0]);
    settingsload(settingsfile, overrides, noverrides);
    if (importpath) {
        if (transcript)
            usage(argv[0]);
        febelog = interfaceinput = reallog = logfile = nulllog = fopen("/dev/null", "a");
        importmain();
    }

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
    setbase(&task, &task.account);

    for (;;) {
        ntaskorcommand++;
        xanadu(&task);
        logfile = nulllog;
    }
    /*lookatalloc();*/
}

/*
 * Before reading the next request: if logged requests wait for a checkpoint
 * (reqlog.c), checkpoint once no input has come for log.checkpoint_idle
 * seconds.  A request may already be in the stdio buffer, which poll()
 * does not see, so first a getc() with the descriptor non-blocking: it
 * returns a buffered byte at once, or EOF with EAGAIN when there is none.
 */
static void waitidle(FILE *inp) {
    long ms = reqlogidlems();
    int fd = fileno(inp), fl, c;
    struct pollfd pfd;

    if (ms < 0)
        return;
    if ((fl = fcntl(fd, F_GETFL)) < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0)
        return; /* (then only QUIT or the end of the input checkpoints) */
    c = getc(inp);
    (void)fcntl(fd, F_SETFL, fl);
    if (c != EOF) {
        ungetc(c, inp);
        return;
    }
    if (feof(inp))
        return;    /* the request read will see the end */
    clearerr(inp); /* EAGAIN */
    pfd.fd = fd;
    pfd.events = POLLIN;
    if (poll(&pfd, 1, ms > INT_MAX ? INT_MAX : (int)ms) == 0)
        reqlogidle();
}

void xanadu(typetask *taskptr) {
    typerequest request;

    waitidle(taskptr->inp);

    if (febelog && febelog != nulllog)
        fprintf(febelog, "\nfe:\n");
    logstuff = FALSE;
    request = dorequest(taskptr);
    sendresultoutput(taskptr);
    if (ferror(taskptr->outp)) { /* the front end is gone (e.g. EPIPE) */
        perror("output to the front end");
        frontenddied();
    }
    tfree(taskptr);
    /* QUIT ends the session once its reply is out: everything was
       checkpointed at the end of its request.  (quitxanadu() exited inside
       the request, before its reply could be sent.) */
    if (request == QUIT)
        diskexit();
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

    /* This is the metaprotocol for the time being */

    temptask.inp = inp;
    temptask.outp = outp;
    temptask.errp = stderr;

    /* Fixed: charinbuff was never initialized, so pullc() could return a
       garbage pushed-back character during the handshake. */
    temptask.charinbuff = FALSE;
    temptask.framed = FALSE;
    while (pullc(&temptask) != '\n')
        ;
    while ((ch = pullc(&temptask)) == '\n')
        ;
    /* Protocol 2: requests and replies are framed, "LENGTH:" and the
       request or reply (readrequest(), dorequest()); a failure reply is
       "?CODE~MESSAGE".  Protocol 1, whose replies were not framed, is
       gone (docs/protocol.md section 1). */
    if (ch == 'P' && pullc(&temptask) == '2' && pullc(&temptask) == '~') {
        xuputstring("\nP2~", temptask.outp);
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
void sourceunixcommand(typetask *taskptr) {
    (void)taskptr;
}

bool decrementusers(void) {
    return (FALSE);
}
