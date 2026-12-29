/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

 * This code is licensed under the terms of The Udanax Open-Source License,
 * which contains precisely the terms of the X11 License.  The full text of
 * The Udanax Open-Source License can be found in the distribution in the file
 * license.html.  If this file is absent, a copy can be found at
 * http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
 */
/* Xanadu main program */
/* stand alone version */

/*#include <signal.h>*/
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "xanadu.h"
#include "settings.h"
#include "requests.h"

#include "players.h"
#define MAX_PLAYERS 5
#define XUMAINTEXTCHUNK 65536 /* bytes per text item read from a file (getmuchtext()) */
int user = 0;
PLAYER player[MAX_PLAYERS];

bool isxumain = TRUE;
bool logstuff;
static typetask *taskptrx;

int main(void) /* inside temporary */
{
    typetask task;

    setbuf(stderr, NULL);
    debug = FALSE;
    settingsload(NULL, NULL, 0); /* ./xanadu.toml, if any */
    init(0);
    /* The debugging requests, for the terminal only: they prompt for and
       read their answers there (not in the FEBE front ends' table). */
    requestfns[SETDEBUG] = setdebug;
    requestfns[SHOWENFILADES] = showenfilades;
    requestfns[EXAMINE] = examine;
    requestfns[DUMPGRANFWIDS] = dumpgranfwids;
    requestfns[IOINFO] = ioinfo;
    requestfns[SETMAXIMUMSETUPSIZE] = setmaximumsetupsize;
    inittask(&task);
    task.interactive = TRUE; /* prompts and answers go to the terminal */
    initmagicktricks();
    taskptrx = &task;
    /* Fixed: getaccount() cleared the account, so xumain worked in account
       0, not in the default account 1.1.0.1 as backend does: its first new
       document was 0.0.1 (not an I-address, docs/tumblers.md section 2.1),
       and documents made by backend were another account's. */
    movetumbler(&defaultaccount, &task.account);
    setbase(&task, &task.account);
    for (;;) {
        ntaskorcommand++;
        /*
         fprintf(stderr,"%d ",i++);
         */
        xanadu(&task);
    }
}

/* "xanadu" is the backend request dispatcher */
void xanadu(typetask *taskptr) {
    typerequest request;

    logstuff = FALSE;
    request = dorequest(taskptr);
    logstuff = FALSE;
    tfree(taskptr);
    if (request == QUIT)
        diskexit(); /* everything was checkpointed at the end of its request */
}

void setmaximumsetupsize(typetask *taskptr) {
    char buff[100];

    fprintf(taskptr->outp, "maximumsetupsize = ? ");
    if (fgets(buff, 100, taskptr->inp)) /* Fixed: atoi(NULL) crashed on EOF */
        maximumsetupsize = atoi(buff);
}

void sourceunixcommand(typetask *taskptr) {
    char unixcommand[132];
    char file[64];
    typeisa docisa;
    typetext *textsetptr;
    FILE *infile;
    INT count, lines, bugger;
    INT status;

    count = 0;
    lines = 0;
    bugger = debug;

    prompt(taskptr, " Enter unix command : ");
    /* Fixed: the fgets() result was unchecked (unixcommand uninitialized on
       EOF) and an empty line indexed unixcommand[-1]. */
    if (!fgets(unixcommand, 132, taskptr->inp))
        return;
    if (strlen(unixcommand) > 0 && unixcommand[strlen(unixcommand) - 1] == '\n')
        unixcommand[strlen(unixcommand) - 1] = '\0';
    /* REVIEW(c17): 'file' is never initialized (the sprintf that named it
       was commented out), so garbage is appended to the shell command,
       then fopen()ed and unlink()ed below.  Also, a command of up to 131
       chars plus " >" plus file overflows unixcommand[132]. */
    strcat(unixcommand, " >");
    strcat(unixcommand, file);
    if (status = system(unixcommand)) {
        fprintf(stderr, "Exit status = %" XU_PRId "\n", status);
        perror("Xanadu(system call 0)");
    }
    if (debug) {
        prompt(taskptr, "lines until debug : ");
        /* Fixed: atoi(NULL) crashed if fgets() hit EOF. */
        count = fgets(unixcommand, 132, taskptr->inp) ? atoi(unixcommand) : 0;
        if (count)
            debug = 0;
    }

    docreatenewdocument(taskptr, &docisa);
    putcreatenewdocument(taskptr, &docisa);

    infile = taskptr->inp;
    if (!(taskptr->inp = fopen(file, "r"))) {
        perror("xanadu");
        fprintf(stderr, "Couldn't open %s\n", file);
        gerror("Awful badness in sourceunixfile.\n");
    }
    while ((textsetptr = (typetext *)taskalloc(taskptr, sizeof(typetext))) &&
           (getmuchtext(taskptr, textsetptr) || (textsetptr->length > 0))) {
        if (debug)
            fprintf(stderr, "line # %" XU_PRId "\n", lines);
        textsetptr->next = NULL;
        textsetptr->itemid = TEXTID;
        textsetptr->length = (INT)strlen(textsetptr->string);
        doappend(taskptr, &docisa, textsetptr);
        ++lines;
        tfree(taskptr);
        if (count && --count == 0)
            debug = bugger;
    }
    fclose(taskptr->inp);
    unlink(file);
    taskptr->inp = infile;
}

bool getmuchtext(
    /*
     this code stolen from get2.d which could use some improvement
     but be careful
     */
    typetask *taskptr, typetext *textptr) {
    INT numinstring = 0;
    INT temp;

    /* whole lines, up to about XUMAINTEXTCHUNK bytes per text item */
    textptr->string = taskalloc(taskptr, XUMAINTEXTCHUNK + 1);
    textptr->string[0] = '\0';
    for (;;) {
        if (!fgets(textptr->string + numinstring, (int)(XUMAINTEXTCHUNK + 1 - numinstring),
                   taskptr->inp)) {
            break;
        }
        temp = (INT)strlen(textptr->string + numinstring);
        if (temp < 1) {
            break;
        }
        numinstring += temp;
        if (numinstring >= XUMAINTEXTCHUNK) {
            break;
        }
    }
    if (numinstring == 0) {
        textptr->length = 0;
        return (FALSE);
    }
    textptr->length = numinstring;
    textptr->itemid = TEXTID;
    return (TRUE);
}

bool decrementusers(void) {
    return (FALSE);
}

int isthisusersdocument(tumbler *tp) {
    return tumbleraccounteq(tp, &taskptrx->account);
}
