/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/*
 * settings.h -- run-time configuration (see docs/storage.md).
 *
 * Every setting has a built-in default (settings.c, the table).  A TOML file
 * -- ./xanadu.toml if it exists, or the file given with -c -- changes some,
 * and -o KEY=VALUE options change them again, in order.  The file may use
 * a subset of TOML: [tables], KEY = VALUE with integers (digits, an
 * optional sign, "_" between digits), "strings" and true/false, and #
 * comments.  A key is TABLE.NAME, e.g. memory.crum_budget.  Anything else --
 * an unknown key, a value of the wrong type or out of range -- is an error,
 * and the programs refuse to start.
 *
 * (Compile-time settings, which change the format of enf.enf, are in
 * headers/config.h and the Makefile.)
 */
#ifndef XU_SETTINGS_H
#define XU_SETTINGS_H

#include "xanadu.h"

#define SETTINGSFILENAME "xanadu.toml"

/* Read the TOML file path; if path is NULL, ./xanadu.toml if it exists.
   On an error, writes a message to errbuf and returns FALSE. */
bool settingsreadfile(const char *path, char *errbuf, size_t errsize);

/* Apply one "KEY=VALUE" (as -o KEY=VALUE).  On an error, writes a message
   to errbuf and returns FALSE. */
bool settingsset(const char *assignment, char *errbuf, size_t errsize);

/* Check the settings against each other (after all of them are read). */
bool settingscheck(char *errbuf, size_t errsize);

/* daemon.socket_mode's text (octal, at most 0777) -> *mode; FALSE if it is
   not one. */
bool parsesocketmode(const char *text, int *mode);

/* store.node's text ("1.7": digits separated by dots) -> *node; FALSE if it
   is not a node address (isvalidnode()). */
bool parsenode(const char *text, tumbler *node);

/* Print every setting with its value and description (TOML). */
void settingsprint(FILE *f);

/* For main(): read file (NULL: ./xanadu.toml if any), apply the overrides
   ("KEY=VALUE", as given with -o) in order and check the result.  On an
   error, print it and exit(2); with the override "help", print the
   settings (as TOML, with their current values) and exit(0). */
void settingsload(const char *file, char **overrides, int noverrides);

/* The settings (settings.c). */
extern size_t crumbudget;      /* memory.crum_budget: reap beyond this many bytes of crums */
extern long long crummaxbytes; /* memory.crum_max: fail beyond this; 0 = no limit */
extern int crumlowwater;       /* memory.crum_low_water: percent of the budget to reap down to */
extern int portname;           /* daemon.port */
extern int daemonmaxclients;   /* daemon.max_clients */
extern int daemonlogintimeout; /* daemon.login_timeout: seconds, 0 = none */
#define DAEMONBINDMAX 64
extern char daemonbind[DAEMONBINDMAX]; /* daemon.bind: numeric address; "" = no TCP */
#define DAEMONSOCKETMAX 1024
extern char daemonsocket[DAEMONSOCKETMAX]; /* daemon.socket: Unix socket path; "" = none */
#define DAEMONSOCKETMODEMAX 8
extern char daemonsocketmode[DAEMONSOCKETMODEMAX]; /* daemon.socket_mode: octal */
#define STORENODEMAX 128
extern char storenode[STORENODEMAX]; /* store.node: a new store's node; "" = 1.1 */
extern bool unsafenosync;            /* disk.unsafe_nosync: skip the syncs (benchmarks only) */
#define STATSFILENAMEMAX 1024
extern char statsfilename[STATSFILENAMEMAX]; /* stats.file: "" = no stats (stats.c) */
#define IMPORTDIRECTORYMAX 1024
extern char importdirectory[IMPORTDIRECTORYMAX]; /* import.directory: "" = no imports by FEBE */
extern long long importappendmax; /* import.append_max: smaller imports are appended */
extern long long uploadmax;       /* upload.max: bytes; 0 = uploads refused */
extern bool testimportcopy;       /* test.import_copy: copy, never clone, an import */
extern int testimportfault;       /* test.import_fault: fail an import (1 open, 2 read, 3 store) */
extern long long logcheckpointrequests; /* log.checkpoint_requests (reqlog.c) */
extern long long logcheckpointbytes;    /* log.checkpoint_bytes */
extern int logcheckpointidle;           /* log.checkpoint_idle: seconds, 0 = never */
extern long long logrecordmax;          /* log.record_max: longer requests are checkpointed */
extern int restartmax;    /* restart.max: restarts after internal errors within restart.window */
extern int restartwindow; /* restart.window: seconds */
#define RESTARTMAXMAX 100
#define BACKUPDIRECTORYMAX 1024
extern char backupdirectory[BACKUPDIRECTORYMAX]; /* backup.directory: "" = SIGUSR1 ignored */
extern long long backupstepbytes;                /* backup.step_bytes: bytes per step */
extern bool testbackupcopy;                      /* test.backup_copy: never clone */
extern long long testbackupfault;                /* test.backup_fault: fail the Nth operation */
extern long long testinternalerror;   /* test.internal_error: which request (xuerror.c) */
extern long long testinternalerrorat; /* test.internal_error_at: where in it */
extern int testsegmentshift;          /* test.segment_shift: log2 of a new store's segment size */
extern int testmaxsons; /* test.max_sons: also split beyond this many sons; 0 = no limit */
extern int
    testinlinebytes; /* test.inline_bytes: limit of an inline POOM apex record; 0 = INLINEAPEXBYTES */

#endif /* XU_SETTINGS_H */
