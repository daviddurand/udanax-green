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
 * globals tied to their own types: common.h, coredisk.h, players.h.)  The
 * engine's state is not here: it is in xu (engine.h).
 *
 * Included from the bottom of xanadu.h; do not include directly.
 */
#ifndef XU_GLOBALS_H
#define XU_GLOBALS_H

/* Defined by each main program (be.c, bed.c, xumain.c). */
extern bool isxumain; /* TRUE only in xumain */

/* init.c: front-end log streams */
extern FILE *logfile;
extern FILE *nulllog;
extern FILE *febelog;

/* diskalloc.c: xumain's SETMAXIMUMSETUPSIZE */
extern INT maximumsetupsize;

/* granf1.c: TRUE in the multi-user daemon */
extern int backenddaemon;

/* settings.c: daemon.port (settings.h) */
extern int portname;

/* recombine.c: statistics */
extern long noishouldbother;
extern long notakenephewnd;
extern long noeatbrosnd;

#endif /* XU_GLOBALS_H */
