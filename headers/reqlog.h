/*
 * reqlog.h -- the request log (src/reqlog.c; docs/storage.md 2.13,
 * docs/protocol.md section 2).
 *
 * A changing request that succeeds is made durable by appending it -- the
 * raw FEBE request with the account and base it ran with -- to enf.log and
 * syncing that, rather than by a checkpoint; a checkpoint comes every so
 * many requests, log bytes or idle seconds, at a clean exit, for a request
 * too long to log (a large insert; an import is logged by the stream
 * address of its bytes, which are in the segments already), and when modified crums
 * keep crum memory over its budget.  The checkpoint slot records the last
 * logged request it includes; opening the store replays the records after
 * it.
 */
#ifndef XU_REQLOG_H
#define XU_REQLOG_H

#include "xanadu.h"

/* The record's flags. */
#define LOGOPENVERSION 1 /* an OPEN that made a new version (doopen()) */
#define LOGIMPORT 2      /* an import: the record names its bytes (reqlogimport()) */

extern INT logwritelimit; /* crash injection for tests, as segwritelimit */

/* The slot (diskalloc.c): the last request a checkpoint includes. */
void reqlogsetlast(uint64_t seq);
uint64_t reqloglast(void);
void reqlogcheckpointed(void);

/* Opening the store (initmagicktricks()): replay what the last checkpoint
   does not include, checkpoint it, and start the log afresh. */
void reqlogopen(void);
void reqlogclose(void);
/* A restart: forget the log's state (entexit.c, enginerestart()). */
void reqlogdiscard(void);

/* The running request: what it must be logged with. */
void reqlogbegin(typetask *taskptr);
void reqlogflag(int flag);
int reqlogreplayflags(void);
void reqlogimport(int64_t a, int64_t length);
bool reqlogreplayimport(int64_t *a, int64_t *length);
void reqlogforcecheckpoint(void);

/* After a request that changed something succeeded: log it (and sync the
   log) or checkpoint. */
void reqlogcommit(typetask *taskptr);

/* After the reaper: checkpoint if modified crums keep crum memory over its
   budget, so that the reaper can free them. */
void reqlogmemory(void);

/* Whether there are logged requests no checkpoint includes; how many
   milliseconds until the idle checkpoint is due (-1: none is); checkpoint
   them if the idle time has passed / now (a clean exit, no clients). */
bool reqlogpending(void);
uint64_t reqlogpendingcount(void);
void reqlogpretendidle(long seconds); /* tests */
long reqlogidlems(void);
void reqlogidle(void);
void reqlogcheckpointnow(void);
void reqlogdefersync(void);
void reqlogsync(void);

#endif /* XU_REQLOG_H */
