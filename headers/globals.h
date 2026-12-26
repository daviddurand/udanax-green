/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/*
 * globals.h -- extern declarations for every global variable that is shared
 * between source files, grouped by the file that defines it.  Globals used
 * by only one file are static in that file.  (Other headers declare the
 * globals tied to their own types: common.h, coredisk.h, players.h.)
 *
 * Included from the bottom of xanadu.h; do not include directly.
 */
#ifndef XU_GLOBALS_H
#define XU_GLOBALS_H

/* Defined by each main program (be.c, bed.c, xumain.c). */
extern bool isxumain; /* TRUE only in xumain */
extern bool logstuff;

/* init.c: front-end log streams */
extern FILE *logfile;
extern FILE *nulllog;
extern FILE *reallog;
extern FILE *interfaceinput;
extern FILE *febelog;

/* context.c: allocation counters */
extern INT contextnum;
extern INT c2dontextnum;

/* credel.c: crum reaper */
extern typecorecrum *allcrums; /* every crum in memory (credel.c) */
extern INT ingrimreaper;

/* disk.c: the enf.enf file and I/O counters */
extern int enffiledes;

/* disk.c: while a request runs (xu_runrequest()) and while the reaper frees crums
   between requests (reaptobudget()), nothing may be written to enf.enf:
   every write belongs to the checkpoint at the end of a request
   (docs/storage.md, TODO 2).  diskwritehook() aborts a write then. */
extern bool diskwritesforbidden;
extern INT nolread;
extern INT nolwrote;

/* diskalloc.c */
extern bool maximumsetupsizehasbeenhit;
extern INT maximumsetupsize;

/* granf1.c: TRUE in the multi-user daemon */
extern int backenddaemon;

/* putfe.c */
extern bool firstputforrequest;

/* settings.c: daemon.port (settings.h) */
extern int portname;

/* recombine.c: statistics */
extern long noishouldbother;
extern long notakenephewnd;
extern long noeatbrosnd;

/* socketbe.c */
extern int main_socket;
extern char *alloweddevice;

#endif /* XU_GLOBALS_H */
