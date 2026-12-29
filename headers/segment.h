/* Content outside the trees: segment files (src/segment.c, TODO 43). */
#ifndef XU_SEGMENT_H
#define XU_SEGMENT_H

#include "xanadu.h"
#include "coredisk.h"

/*
 * Every byte of content has a stream address: segment number * 2^SEGSHIFT
 * + its offset in the segment.  A granfilade text crum holds the stream
 * address of its first byte and its length (an extent); the bytes are in
 * the segment's file, enf.seg/ followed by the segment number in 16 hex
 * digits, in the directory of enf.enf (docs/storage.md 2.12).  The active
 * segment takes the appends; its committed length -- what the last
 * checkpoint made durable -- is in the checkpoint slot.  64 bits in every
 * build (stream addresses are not tumbler digits).
 */
typedef int64_t typestreamaddr;

#define SEGSHIFT 32      /* a segment's range of stream addresses: 2^SEGSHIFT */
#define SEGFIRST 1       /* the first segment of a new store */
#define SEGDIR "enf.seg" /* the segments' directory, beside enf.enf */
#define SEGRANGE ((int64_t)1 << SEGSHIFT)

void segnewstore(void);
void segopen(const typecheckpoint *cp);
void segclose(void);
INT segroom(void);
typestreamaddr segappend(const char *bytes, INT n);
void segread(typestreamaddr a, char *buf, INT n);
bool segextentvalid(typestreamaddr a, INT n);
void segsync(void);
void segcheckpoint(typecheckpoint *cp);

#endif /* XU_SEGMENT_H */
