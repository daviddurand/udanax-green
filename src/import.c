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
#include "engine.h"
#include "reqlog.h"

/* The file cannot be opened or read (errno e). */
_Noreturn static void importreadfailed(int e) {
    xu_fail(XU_EINPUT, "bad argument: file %s: cannot read it: %s", xu.import.importname,
            strerror(e));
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
            xu_fail(XU_ENOTFOUND, "not found: file %s", xu.import.importname);
        if (e == ELOOP)
            xu_fail(XU_EDENIED, "not permitted: file %s is a symbolic link", xu.import.importname);
        importreadfailed(e);
    }
    xu.import.importfd = fd;
    if (fstat(fd, &st) != 0)
        importreadfailed(errno);
    if (!S_ISREG(st.st_mode))
        xu_fail(XU_EINPUT, "bad argument: file %s: not a regular file", xu.import.importname);
    return (int64_t)st.st_size;
}

/*
 * importopen(name, len) -- the read phase of IMPORT and IMPORTDOCUMENT: open
 * the file name (len bytes, not NUL-terminated) in the import directory.
 * Returns its length; importfile() is its descriptor until importdone()
 * (which readphasecleanup() calls if the request fails).  Refused if imports
 * are not enabled (code 5), the name is not a plain file name (1), the
 * directory or the file is not there (4), it is a symbolic link (5), cannot
 * be opened or is not a regular file (1).  In a replay of the request log
 * the file is not opened: the length is the record's, whose bytes the
 * segments hold (importstore()).
 */
int64_t importopen(const char *name, INT len) {
    int dirfd, fd, e;
    int64_t a, length;

    assert(xu.import.importfd < 0);
    if (reqlogreplayimport(&a, &length)) { /* a replay: the bytes are in the segments */
        xu.import.importname = "the import";
        return length;
    }
    if (!importdirectory[0])
        xu_fail(XU_EDENIED, "not permitted: imports are not enabled (import.directory)");
    if (len < 1 || len > IMPORTNAMEMAX || memchr(name, '/', (size_t)len) ||
        memchr(name, '\0', (size_t)len) || (len == 1 && name[0] == '.') ||
        (len == 2 && name[0] == '.' && name[1] == '.'))
        xu_fail(XU_EINPUT, "bad argument: file: not a file name in the import directory");
    memcpy(xu.import.importnamebuf, name, (size_t)len);
    xu.import.importnamebuf[len] = '\0';
    xu.import.importname = xu.import.importnamebuf;
    if ((dirfd = open(importdirectory, O_RDONLY | O_DIRECTORY)) < 0) {
        perror(importdirectory);
        xu_fail(XU_ENOTFOUND, "not found: the import directory");
    }
    /* not through a link; a FIFO must not block the open */
    fd = openat(dirfd, xu.import.importname, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    e = errno;
    close(dirfd);
    return importtake(fd, e);
}

/* importopenpath(path) -- as importopen(), for `backend -i': any file the
   operator names, links followed. */
int64_t importopenpath(const char *path) {
    int fd;

    assert(xu.import.importfd < 0);
    xu.import.importname = path;
    fd = open(path, O_RDONLY | O_NONBLOCK);
    return importtake(fd, errno);
}

/* An import of the file's size bytes into room I-addresses: refused if
   empty or too long (before any change). */
void importcheck(int64_t size, INT room) {
    if (size == 0)
        xu_fail(XU_EINPUT, "bad argument: file %s: empty", xu.import.importname);
    if (size > room)
        /* failure: any request */
        xu_fail(XU_EOVERFLOW, "tumbler overflow: an insertion of more than %" XU_PRId " bytes",
                room);
}

/* The last step of the read phase: the file's first *length bytes go into
   the segment files (segimport(); *length becomes fewer if the file is
   shorter now).  Refused if it cannot be read, is empty now, or its bytes
   cannot be stored (a full disk: code 3).  In a replay the bytes the record
   names are taken where they are (segreattach()). */
void importstore(int64_t *length) {
    int64_t a, n;
    int e;

    if (reqlogreplayimport(&a, &n)) { /* a replay: where the import put them */
        assert(n == *length);         /* (importopen() returned it) */
        segreattach(a, n);
        return;
    }
    switch (segimport(importfile(), xu.import.importstaged[0] ? xu.import.importstaged : NULL,
                      length, &e)) {
        case SEGIMPORTED:
            return;
        case SEGIMPORTEMPTY:
            xu_fail(XU_EINPUT, "bad argument: file %s: empty", xu.import.importname);
        case SEGIMPORTREAD:
            importreadfailed(e);
        case SEGIMPORTWRITE:
            xu_fail(XU_ELIMIT, "limit exceeded: cannot store file %s: %s", xu.import.importname,
                    strerror(e));
        case SEGIMPORTNONUMBERS:
            /* failure: any request */
            xu_fail(XU_ELIMIT, "limit exceeded: no segment numbers left for the text");
    }
    gerror("importstore: segimport() returned an unknown status\n");
}

/* The descriptor of the request's file (importopen()). */
int importfile(void) {
    assert(xu.import.importfd >= 0);
    return xu.import.importfd;
}

/* The end of an import request, or of its read phase when it failed
   (readphasecleanup()): the file is closed, and the bytes segimport() put
   in place are taken back unless the request went on to commit them. */
void importdone(void) {
    if (xu.import.importfd >= 0 && close(xu.import.importfd) != 0)
        perror("close import");
    xu.import.importfd = -1;
    xu.import.importname = NULL;
    segimportabandon();
    if (xu.import.importstaged[0] && unlink(xu.import.importstaged) != 0 &&
        errno != ENOENT) /* (renamed: gone) */
        perror(xu.import.importstaged);
    xu.import.importstaged[0] = '\0';
}

/*
 * Uploads (TODO 61): UPLOAD and UPLOADDOCUMENT send the text as a body
 * after the request ("LENGTH/SIZE:", framefeed(), get2fe.c), streamed into
 * a staging file in the segments' directory as it arrives (in the daemon,
 * while the other clients are served).  Once the body is whole the request
 * runs, and imports the staging file as IMPORT imports a file: appended to
 * the active segment if small, else renamed to be the file of segments of
 * its own (segimport()).
 */

/* The frame's body begins: open its staging file -- or, over upload.max
   (or with uploads off) or if it cannot be made, discard the body as it
   comes, and fail the request (uploadopen()). */
void uploadbegin(typetask *taskptr) {
    assert(taskptr->bodyfd < 0 && taskptr->bodysize > 0);
    taskptr->bodyfill = 0;
    taskptr->uploaderr = 0;
    if (taskptr->bodysize > uploadmax)
        taskptr->uploaderr = EFBIG;
    else if ((taskptr->bodyfd = segstagingopen(taskptr->connection)) < 0) {
        taskptr->uploaderr = errno ? errno : EIO;
        perror("an upload's staging file");
    }
}

/* n more bytes of the body: to the staging file, unless it is discarded. */
void uploadwrite(typetask *taskptr, const char *buf, size_t n) {
    if (taskptr->bodyfd >= 0 && !taskptr->uploaderr) {
        if (testimportfault == 3) /* for the tests: as if the disk were full */
            taskptr->uploaderr = ENOSPC;
        else if (!writefully(taskptr->bodyfd, (off_t)taskptr->bodyfill, buf, n))
            taskptr->uploaderr = errno ? errno : EIO; /* (a full disk) */
    }
    taskptr->bodyfill += (int64_t)n; /* n <= what the body has left */
}

/* The request's body, if it has one (the read phase of UPLOAD and
   UPLOADDOCUMENT): its staging file becomes the import's file (importfile(),
   until importdone()).  Returns its length.  Refused without a body (code
   1), with uploads off (5), over upload.max (3), or if it could not be
   stored (3).  In a replay of the request log the length is the record's
   (importopen()). */
int64_t uploadopen(typetask *taskptr) {
    int e = taskptr->uploaderr;
    int64_t a, length;

    assert(xu.import.importfd < 0);
    if (reqlogreplayimport(&a, &length)) { /* a replay: the bytes are in the segments */
        xu.import.importname = "the upload";
        return length;
    }
    if (taskptr->bodysize == 0)
        xu_fail(XU_EINPUT, "bad argument: an upload without a body (\"LENGTH/SIZE:\")");
    if (e == EFBIG && uploadmax == 0)
        xu_fail(XU_EDENIED, "not permitted: uploads are not enabled (upload.max)");
    if (e == EFBIG)
        xu_fail(XU_ELIMIT, "limit exceeded: an upload of %lld bytes, more than upload.max (%lld)",
                (long long)taskptr->bodysize, uploadmax);
    if (e)
        xu_fail(XU_ELIMIT, "limit exceeded: cannot store the upload: %s", strerror(e));
    segstagingpath(taskptr->connection, xu.import.importstaged, sizeof(xu.import.importstaged));
    xu.import.importname = "the upload";
    xu.import.importfd = taskptr->bodyfd;
    taskptr->bodyfd = -1; /* the import's now (importdone() closes it) */
    return taskptr->bodysize;
}

/* After a request (or when its connection ends): an upload's body not taken
   by uploadopen() -- another request sent one, or the upload was refused
   first -- is dropped with its staging file. */
void uploaddone(typetask *taskptr) {
    char path[64];

    if (taskptr->bodyfd >= 0) {
        close(taskptr->bodyfd);
        segstagingpath(taskptr->connection, path, sizeof(path));
        if (unlink(path) != 0)
            perror(path);
    }
    taskptr->bodyfd = -1;
    taskptr->bodysize = taskptr->bodyfill = 0;
    taskptr->uploaderr = 0;
}
