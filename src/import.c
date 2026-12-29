/* Imports (TODO 45): the file an IMPORT or IMPORTDOCUMENT request names in
 * the import directory (the setting import.directory), or the one
 * `backend -i FILE' names, opened in the request's read phase.  Its bytes go
 * into the segment files (segimport(), segment.c), and the document gets
 * them as an INSERT would (doimport(), doimportdocument(), do1.c).
 * docs/storage.md 2.12, docs/protocol.md.
 *
 * A client names a file only within the import directory, by a plain name
 * (no '/'), and only a regular file is taken, never through a symbolic
 * link: so it cannot make the backend read anything else it can read
 * (enf.enf, the segment files, the system's files).  Without the setting,
 * the requests are refused.
 */
/* O_NOFOLLOW and O_DIRECTORY (POSIX 2008) are hidden on Darwin by the
   Makefile's _XOPEN_SOURCE unless _DARWIN_C_SOURCE is set. */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#endif
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "xanadu.h"
#include "segment.h"
#include "settings.h"

#define IMPORTNAMEMAX 255 /* the longest file name taken */

static int importfd = -1;      /* the request's file, open until importdone() */
static const char *importname; /* its name, for messages */
static char importnamebuf[IMPORTNAMEMAX + 1];

/* The file cannot be opened or read (errno e). */
_Noreturn static void importreadfailed(int e) {
    xu_fail(XU_EINPUT, "bad argument: file %s: cannot read it: %s", importname, strerror(e));
}

/* Take the open file fd (or, if fd < 0, the errno e of the open that
   failed) as the request's: its length.  Refused unless it is a regular
   file. */
static int64_t importtake(int fd, int e) {
    struct stat st;

    if (fd >= 0 && testimportfault == 1) { /* for the tests: as if it could not be opened */
        close(fd);
        fd = -1;
        e = EIO;
    }
    if (fd < 0) {
        if (e == ENOENT || e == ENOTDIR)
            xu_fail(XU_ENOTFOUND, "not found: file %s", importname);
        if (e == ELOOP)
            xu_fail(XU_EDENIED, "not permitted: file %s is a symbolic link", importname);
        importreadfailed(e);
    }
    importfd = fd;
    if (fstat(fd, &st) != 0)
        importreadfailed(errno);
    if (!S_ISREG(st.st_mode))
        xu_fail(XU_EINPUT, "bad argument: file %s: not a regular file", importname);
    return (int64_t)st.st_size;
}

/*
 * importopen(name, len) -- the read phase of IMPORT and IMPORTDOCUMENT: open
 * the file name (len bytes, not NUL-terminated) in the import directory.
 * Returns its length; importfile() is its descriptor until importdone()
 * (which readphasecleanup() calls if the request fails).  Refused if imports
 * are not enabled (code 5), the name is not a plain file name (1), the
 * directory or the file is not there (4), it is a symbolic link (5), cannot
 * be opened or is not a regular file (1).
 */
int64_t importopen(const char *name, INT len) {
    int dirfd, fd, e;

    assert(importfd < 0);
    if (!importdirectory[0])
        xu_fail(XU_EDENIED, "not permitted: imports are not enabled (import.directory)");
    if (len < 1 || len > IMPORTNAMEMAX || memchr(name, '/', (size_t)len) ||
        memchr(name, '\0', (size_t)len) || (len == 1 && name[0] == '.') ||
        (len == 2 && name[0] == '.' && name[1] == '.'))
        xu_fail(XU_EINPUT, "bad argument: file: not a file name in the import directory");
    memcpy(importnamebuf, name, (size_t)len);
    importnamebuf[len] = '\0';
    importname = importnamebuf;
    if ((dirfd = open(importdirectory, O_RDONLY | O_DIRECTORY)) < 0) {
        perror(importdirectory);
        xu_fail(XU_ENOTFOUND, "not found: the import directory");
    }
    /* not through a link; a FIFO must not block the open */
    fd = openat(dirfd, importname, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    e = errno;
    close(dirfd);
    return importtake(fd, e);
}

/* importopenpath(path) -- as importopen(), for `backend -i': any file the
   operator names, links followed. */
int64_t importopenpath(const char *path) {
    int fd;

    assert(importfd < 0);
    importname = path;
    fd = open(path, O_RDONLY | O_NONBLOCK);
    return importtake(fd, errno);
}

/* An import of the file's size bytes into room I-addresses: refused if
   empty or too long (before any change). */
void importcheck(int64_t size, INT room) {
    if (size == 0)
        xu_fail(XU_EINPUT, "bad argument: file %s: empty", importname);
    if (size > room)
        /* failure: any request */
        xu_fail(XU_EOVERFLOW, "tumbler overflow: an insertion of more than %" XU_PRId " bytes",
                room);
}

/* The last step of the read phase: the file's first *length bytes go into
   the segment files (segimport(); *length becomes fewer if the file is
   shorter now).  Refused if it cannot be read, is empty now, or its bytes
   cannot be stored (a full disk: code 3). */
void importstore(int64_t *length) {
    int e;

    switch (segimport(importfile(), length, &e)) {
        case SEGIMPORTED:
            return;
        case SEGIMPORTEMPTY:
            xu_fail(XU_EINPUT, "bad argument: file %s: empty", importname);
        case SEGIMPORTREAD:
            importreadfailed(e);
        case SEGIMPORTWRITE:
            xu_fail(XU_ELIMIT, "limit exceeded: cannot store file %s: %s", importname, strerror(e));
        case SEGIMPORTNONUMBERS:
            /* failure: any request */
            xu_fail(XU_ELIMIT, "limit exceeded: no segment numbers left for the text");
    }
    gerror("importstore: segimport() returned an unknown status\n");
}

/* The descriptor of the request's file (importopen()). */
int importfile(void) {
    assert(importfd >= 0);
    return importfd;
}

/* The end of an import request, or of its read phase when it failed
   (readphasecleanup()): the file is closed, and the bytes segimport() put
   in place are taken back unless the request went on to commit them. */
void importdone(void) {
    if (importfd >= 0 && close(importfd) != 0)
        perror("close import");
    importfd = -1;
    importname = NULL;
    segimportabandon();
}
