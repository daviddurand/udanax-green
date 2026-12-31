/*
 * febeclient.c -- a small FEBE (protocol 2) client (febeclient.h).
 *
 * Every descriptor is non-blocking and every wait is a poll() with what is
 * left of the call's time limit, so that a server that hangs makes a call
 * time out instead of hanging the client.
 */
#include "febeclient.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static long long nowms(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Milliseconds left until DEADLINE, for poll() (0 once it has passed). */
static int left(long long deadline) {
    long long l = deadline - nowms();

    if (l <= 0)
        return 0;
    return l > 1000000000 ? 1000000000 : (int)l; /* fits an int */
}

/* Non-blocking, and not inherited by the programs the client starts (a
   backend that held another's pipe open would keep it from seeing the end
   of its input). */
static int nonblocking(int fd) {
    int fl = fcntl(fd, F_GETFL);

    if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) < 0)
        return FEBE_ERROR;
    return FEBE_OK;
}

static void init(febeconn *c) {
    c->wfd = c->rfd = -1;
    c->pid = -1;
    c->buf = NULL;
    c->len = c->cap = c->taken = 0;
}

/* Connect a new socket to the address SA (non-blocking, within
   timeout_ms). */
static int connectto(febeconn *c, const struct sockaddr *sa, socklen_t salen, int timeout_ms) {
    struct pollfd pfd;
    long long deadline = nowms() + timeout_ms;
    int fd, err = 0;
    socklen_t errlen = sizeof(err);

    if ((fd = socket(sa->sa_family, SOCK_STREAM, 0)) < 0)
        return FEBE_ERROR;
    if (nonblocking(fd) < 0 ||
        (connect(fd, sa, salen) < 0 && errno != EINPROGRESS && errno != EAGAIN)) {
        close(fd);
        return FEBE_ERROR;
    }
    pfd.fd = fd;
    pfd.events = POLLOUT;
    for (;;) {
        int r = poll(&pfd, 1, left(deadline));

        if (r > 0)
            break;
        if (r == 0) {
            close(fd);
            return FEBE_TIMEOUT;
        }
        if (errno != EINTR) {
            close(fd);
            return FEBE_ERROR;
        }
    }
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &errlen) < 0 || err != 0) {
        if (err)
            errno = err;
        close(fd);
        return FEBE_ERROR;
    }
    c->wfd = c->rfd = fd;
    return FEBE_OK;
}

int febe_connect(febeconn *c, const char *host, int port, int timeout_ms) {
    struct sockaddr_in sin;
    struct sockaddr_in6 sin6;

    init(c);
    if (port < 1 || port > 65535) {
        errno = EINVAL;
        return FEBE_ERROR;
    }
    memset(&sin, 0, sizeof(sin));
    memset(&sin6, 0, sizeof(sin6));
    if (inet_pton(AF_INET, host, &sin.sin_addr) == 1) {
        sin.sin_family = AF_INET;
        sin.sin_port = htons((uint16_t)port); /* 1 .. 65535, checked above */
        return connectto(c, (struct sockaddr *)&sin, sizeof(sin), timeout_ms);
    }
    if (inet_pton(AF_INET6, host, &sin6.sin6_addr) == 1) {
        sin6.sin6_family = AF_INET6;
        sin6.sin6_port = htons((uint16_t)port);
        return connectto(c, (struct sockaddr *)&sin6, sizeof(sin6), timeout_ms);
    }
    errno = EINVAL;
    return FEBE_ERROR;
}

int febe_connect_unix(febeconn *c, const char *path, int timeout_ms) {
    struct sockaddr_un sun;

    init(c);
    memset(&sun, 0, sizeof(sun));
    if (strlen(path) >= sizeof(sun.sun_path)) {
        errno = ENAMETOOLONG;
        return FEBE_ERROR;
    }
    sun.sun_family = AF_UNIX;
    strcpy(sun.sun_path, path);
    return connectto(c, (struct sockaddr *)&sun, sizeof(sun), timeout_ms);
}

int febe_spawn(febeconn *c, char *const argv[], const char *errfile) {
    int in[2], out[2];
    pid_t pid;

    init(c);
    if (pipe(in) < 0)
        return FEBE_ERROR;
    if (pipe(out) < 0) {
        close(in[0]);
        close(in[1]);
        return FEBE_ERROR;
    }
    pid = fork();
    if (pid < 0) {
        close(in[0]);
        close(in[1]);
        close(out[0]);
        close(out[1]);
        return FEBE_ERROR;
    }
    if (pid == 0) {
        if (errfile) {
            int e = open(errfile, O_WRONLY | O_CREAT | O_APPEND, 0644);

            if (e >= 0) {
                dup2(e, 2);
                close(e);
            }
        }
        dup2(in[0], 0);
        dup2(out[1], 1);
        close(in[0]);
        close(in[1]);
        close(out[0]);
        close(out[1]);
        execv(argv[0], argv);
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    c->wfd = in[1];
    c->rfd = out[0];
    c->pid = pid;
    if (nonblocking(c->wfd) < 0 || nonblocking(c->rfd) < 0) {
        febe_close(c);
        return FEBE_ERROR;
    }
    return FEBE_OK;
}

int febe_write(febeconn *c, const void *p, size_t n, int timeout_ms) {
    const char *s = p;
    long long deadline = nowms() + timeout_ms;
    struct pollfd pfd;

    if (c->wfd < 0) {
        errno = EBADF;
        return FEBE_ERROR;
    }
    pfd.fd = c->wfd;
    pfd.events = POLLOUT;
    while (n > 0) {
        ssize_t w = write(c->wfd, s, n);

        if (w > 0) {
            s += w;
            n -= (size_t)w; /* 0 < w <= n */
            continue;
        }
        if (w < 0 && errno == EPIPE)
            return FEBE_EOF;
        if (w < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
            return FEBE_ERROR;
        if (poll(&pfd, 1, left(deadline)) == 0)
            return FEBE_TIMEOUT;
    }
    return FEBE_OK;
}

int febe_send(febeconn *c, const void *req, size_t n, int timeout_ms) {
    char head[32];
    char *all;
    int hn = snprintf(head, sizeof(head), "%zu:", n), r;

    /* One write for the frame and the request, as a front end would. */
    if (hn < 0 || (size_t)hn >= sizeof(head) || (all = malloc((size_t)hn + n)) == NULL)
        return FEBE_ERROR;
    memcpy(all, head, (size_t)hn);
    if (n)
        memcpy(all + hn, req, n);
    r = febe_write(c, all, (size_t)hn + n, timeout_ms);
    free(all);
    return r;
}

/* Drop what the last read handed out. */
static void consume(febeconn *c) {
    if (c->taken) {
        memmove(c->buf, c->buf + c->taken, c->len - c->taken);
        c->len -= c->taken;
        c->taken = 0;
    }
}

/* Read more into the buffer, waiting until DEADLINE: FEBE_OK when some
   bytes came, else FEBE_TIMEOUT, FEBE_EOF or FEBE_ERROR. */
static int fill(febeconn *c, long long deadline) {
    struct pollfd pfd;

    if (c->rfd < 0) {
        errno = EBADF;
        return FEBE_ERROR;
    }
    if (c->cap - c->len < 4096) {
        size_t cap = c->cap ? c->cap * 2 : 65536;
        char *b = realloc(c->buf, cap);

        if (b == NULL)
            return FEBE_ERROR;
        c->buf = b;
        c->cap = cap;
    }
    pfd.fd = c->rfd;
    pfd.events = POLLIN;
    for (;;) {
        ssize_t r = read(c->rfd, c->buf + c->len, c->cap - c->len);

        if (r > 0) {
            c->len += (size_t)r; /* r > 0 */
            return FEBE_OK;
        }
        if (r == 0)
            return FEBE_EOF;
        if (errno == ECONNRESET)
            return FEBE_EOF;
        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
            return FEBE_ERROR;
        if (poll(&pfd, 1, left(deadline)) == 0)
            return FEBE_TIMEOUT;
    }
}

int febe_readn(febeconn *c, size_t n, const char **out, int timeout_ms) {
    long long deadline = nowms() + timeout_ms;

    consume(c);
    while (c->len < n) {
        int r = fill(c, deadline);

        if (r < 0)
            return r;
    }
    *out = c->buf;
    c->taken = n;
    return FEBE_OK;
}

int febe_reply(febeconn *c, const char **reply, size_t *n, int timeout_ms) {
    long long deadline = nowms() + timeout_ms;
    size_t i, length = 0;

    consume(c);
    for (;;) {
        /* Newlines between replies are skipped, as between requests. */
        while (c->len > 0 && c->buf[0] == '\n') {
            c->taken = 1;
            consume(c);
        }
        for (i = 0; i < c->len && c->buf[i] >= '0' && c->buf[i] <= '9'; ++i) {
            if (length > ((size_t)-1 - 9) / 10)
                return FEBE_BADFRAME;
            length = length * 10 + (size_t)(c->buf[i] - '0');
        }
        if (i < c->len) {
            if (i == 0 || c->buf[i] != ':')
                return FEBE_BADFRAME;
            break;
        }
        length = 0;
        {
            int r = fill(c, deadline);

            if (r < 0)
                return r;
        }
    }
    ++i; /* the colon */
    while (c->len - i < length) {
        int r = fill(c, deadline);

        if (r < 0)
            return r;
    }
    *reply = c->buf + i;
    *n = length;
    c->taken = i + length;
    return FEBE_OK;
}

int febe_waiteof(febeconn *c, int timeout_ms) {
    long long deadline = nowms() + timeout_ms;

    consume(c);
    if (c->len > 0)
        return FEBE_OK;
    return fill(c, deadline);
}

size_t febe_pending(const febeconn *c) {
    return c->len - c->taken;
}

int febe_handshake(febeconn *c, char *account, size_t size, int timeout_ms) {
    static const char hello[] = "febeclient\n\nP2~", answer[] = "\nP2~";
    const char *got;
    size_t n = 0;
    int r = febe_write(c, hello, sizeof(hello) - 1, timeout_ms);

    if (r < 0)
        return r;
    if ((r = febe_readn(c, sizeof(answer) - 1, &got, timeout_ms)) < 0)
        return r;
    if (memcmp(got, answer, sizeof(answer) - 1))
        return FEBE_MISMATCH;
    /* the server's default account, digits and dots up to a '~' */
    for (;;) {
        if ((r = febe_readn(c, 1, &got, timeout_ms)) < 0)
            return r;
        if (*got == '~')
            break;
        if (!((*got >= '0' && *got <= '9') || *got == '.') || n + 1 >= size)
            return FEBE_MISMATCH;
        account[n++] = *got;
    }
    if (n == 0)
        return FEBE_MISMATCH;
    account[n] = '\0';
    return FEBE_OK;
}

void febe_close(febeconn *c) {
    if (c->wfd >= 0)
        close(c->wfd);
    if (c->rfd >= 0 && c->rfd != c->wfd)
        close(c->rfd);
    c->wfd = c->rfd = -1;
    free(c->buf);
    c->buf = NULL;
    c->len = c->cap = c->taken = 0;
}

const char *febe_strerror(int code) {
    switch (code) {
        case FEBE_OK:
            return "ok";
        case FEBE_TIMEOUT:
            return "timed out";
        case FEBE_EOF:
            return "connection closed";
        case FEBE_ERROR:
            return strerror(errno);
        case FEBE_BADFRAME:
            return "a reply without a LENGTH: frame";
        case FEBE_MISMATCH:
            return "an unexpected handshake answer";
        default:
            return "unknown error";
    }
}
