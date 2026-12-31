/* Content outside the trees: segment files (src/segment.c, TODO 43). */
#ifndef XU_SEGMENT_H
#define XU_SEGMENT_H

#include "xanadu.h"
#include "coredisk.h"

/*
 * Every byte of content has a stream address: segment number * 2^SEGSHIFT
 * + its offset in the segment.  A granfilade text crum holds the stream
 * address of its first byte and its length (an extent); the bytes are in
 * the segment's file (the segment table names it: enf.seg/ followed by a
 * number in 16 hex digits, in the directory of enf.enf; docs/storage.md
 * 2.12).  The active segment takes the appends; its committed length --
 * what the last checkpoint made durable -- is in the checkpoint slot.  64 bits in every
 * build (stream addresses are not tumbler digits).
 */
typedef int64_t typestreamaddr;

#define SEGSHIFT 32      /* the default log2 of a segment's range (test.segment_shift) */
#define SEGFIRST 1       /* the first segment of a new store */
#define SEGDIR "enf.seg" /* the segments' directory, beside enf.enf */

extern INT segwritelimit; /* crash injection (segment.c) */

void segnewstore(void);
void segopen(int fd, const typecheckpoint *cp);
void segreplayed(void);
void segclose(void);
INT segroom(void);
bool segcanappend(INT n);
typestreamaddr segappend(const char *bytes, INT n, INT *len);
void segread(typestreamaddr a, char *buf, INT n);
bool segextentvalid(typestreamaddr a, INT n);
bool segcontinues(typestreamaddr end, typestreamaddr start);
int64_t segsealedcount(void);
int segtablelevel(void);
void segsync(void);
void segtablewrite(int fd, typecheckpoint *cp);
void segcheckpoint(typecheckpoint *cp);
void segtablecheckpointed(void);
void checksegtable(int fd);
typedef enum {
    SEGIMPORTED,       /* the bytes are in place */
    SEGIMPORTEMPTY,    /* the file is empty now */
    SEGIMPORTREAD,     /* it could not be read (errno) */
    SEGIMPORTWRITE,    /* the bytes could not be stored (errno) */
    SEGIMPORTNONUMBERS /* no segment numbers left */
} segimportstatus;
segimportstatus segimport(int srcfd, const char *staged, int64_t *length, int *err);
void segstagingpath(uint32_t connection, char *buf, size_t size);
int segstagingopen(uint32_t connection);
typestreamaddr segimportcommit(void);
void segimportabandon(void);
void segimportsync(void);
void segreattach(typestreamaddr a, int64_t length);
INT segextentroom(typestreamaddr a);
void segpath(int64_t file, char *buf, size_t size);
void segreadtable(int fd, const typecheckpoint *cp);
bool segclonefile(int srcfd, const char *path);
/* A segment file a checkpoint uses (segfileranges(), for backups). */
typedef struct {
    int64_t file;   /* its number: enf.seg/<16 hex digits> */
    int64_t length; /* the bytes of it the segments use, from its start */
    bool sealed;    /* never written again (not the active segment's) */
} typesegfilerange;
int64_t segfileranges(typesegfilerange **r);

#endif /* XU_SEGMENT_H */
