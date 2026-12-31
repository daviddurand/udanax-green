/*
 * febeclient.h -- a small FEBE (protocol 2) client: connect to
 * backenddaemon over TCP or start backend on pipes, do the handshake, send
 * framed requests and raw bytes, and read framed replies, every read and
 * write with a time limit.  It links no engine code (docs/protocol.md
 * section 1 is all it knows), so it builds wherever the tests run; the
 * protocol tests (tests/protocol/protocol_test.c) drive it, and other
 * front ends may use it.
 */
#ifndef XU_FEBECLIENT_H
#define XU_FEBECLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

/* Results of the calls below (0 or a negative code). */
enum {
    FEBE_OK = 0,
    FEBE_TIMEOUT = -1,  /* nothing (or not enough) within the time limit */
    FEBE_EOF = -2,      /* the server closed the connection */
    FEBE_ERROR = -3,    /* a system call failed (errno says why) */
    FEBE_BADFRAME = -4, /* a reply that does not start with LENGTH: */
    FEBE_MISMATCH = -5  /* the handshake was answered with something else */
};

typedef struct {
    int wfd;   /* requests are written here: the socket, or backend's stdin */
    int rfd;   /* replies are read here: the socket, or backend's stdout */
    pid_t pid; /* the backend this connection started, or -1 */
    char *buf; /* bytes read and not yet consumed: buf[0 .. len) */
    size_t len, cap;
    size_t taken; /* bytes of buf handed out by the last read, dropped by the next */
} febeconn;

/* Connect to HOST (a numeric IPv4 or IPv6 address) PORT; 0 or
   FEBE_TIMEOUT / FEBE_ERROR. */
int febe_connect(febeconn *c, const char *host, int port, int timeout_ms);
/* Connect to the Unix-domain socket PATH; 0 or FEBE_TIMEOUT / FEBE_ERROR. */
int febe_connect_unix(febeconn *c, const char *path, int timeout_ms);
/* Start ARGV[0] (a path) with its stdin and stdout on pipes and its stderr
   on ERRFILE (NULL: inherited), in the current directory; 0 or FEBE_ERROR. */
int febe_spawn(febeconn *c, char *const argv[], const char *errfile);

/* Write N bytes; 0, FEBE_TIMEOUT (some may have gone), FEBE_EOF or FEBE_ERROR. */
int febe_write(febeconn *c, const void *p, size_t n, int timeout_ms);
/* Write a request framed: its length, a colon, the request. */
int febe_send(febeconn *c, const void *req, size_t n, int timeout_ms);
/* The handshake: a line, a newline and "P2~"; the answer must be "\nP2~"
   and the server's default account, which goes to ACCOUNT (SIZE bytes) as
   the protocol writes it, without its '~': "0.1.1.0.1". */
#define FEBE_ACCOUNTMAX 400
int febe_handshake(febeconn *c, char *account, size_t size, int timeout_ms);

/* Read one framed reply: *REPLY points at its N bytes (not terminated),
   valid until the next read on C.  FEBE_EOF also when the connection ends
   in the middle of a reply. */
int febe_reply(febeconn *c, const char **reply, size_t *n, int timeout_ms);
/* Read exactly N bytes, unframed. */
int febe_readn(febeconn *c, size_t n, const char **out, int timeout_ms);
/* Wait for the end of the connection: FEBE_EOF when it ends, FEBE_OK when
   bytes arrive instead (they stay buffered), FEBE_TIMEOUT. */
int febe_waiteof(febeconn *c, int timeout_ms);
/* Bytes buffered and not yet read. */
size_t febe_pending(const febeconn *c);

/* Close the connection's descriptors (a started backend sees the end of
   its input; it is not waited for: c->pid stays set). */
void febe_close(febeconn *c);

const char *febe_strerror(int code);

#endif /* XU_FEBECLIENT_H */
