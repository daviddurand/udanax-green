/* Backups of a live store (src/backup.c, TODO 48; docs/storage.md 2.14). */
#ifndef XU_BACKUP_H
#define XU_BACKUP_H
#include <stddef.h>
#include "xanadu.h"
#include "coredisk.h"

#define BACKUPMANIFEST "backup.manifest" /* in a backup's directory */
#define BACKUPPARTIAL ".partial"         /* suffix of a backup being made */

typedef enum {
    BACKUPIDLE,    /* no backup is being made */
    BACKUPRUNNING, /* more steps to go */
    BACKUPDONE,    /* the last step finished it */
    BACKUPFAILED   /* the last step failed: the partial copy is removed */
} backupstatus;

extern INT backupwritelimit; /* crash injection (test.backup_write_limit) */

bool backupstart(const char *dest, const char *prev, char *err, size_t errsize);
bool backupstartin(const char *dir, char *err, size_t errsize);
backupstatus backupstep(int64_t budget);
bool backuprunning(void);
void backupabandon(const char *why);
void backupforget(void);
bool backupdefer(typediskloafptrdigit block);
int backupverify(const char *dir);
#endif /* XU_BACKUP_H */
