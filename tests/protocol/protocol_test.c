/*
 * protocol_test.c -- runs the protocol tests' data files (sessions of FEBE
 * requests and replies) against backend over pipes and backenddaemon over
 * TCP, with febeclient.c.  No engine code is linked.
 *
 * Usage: protocol_test BUILD_DIR DATAFILE
 *
 * The format of the data files is in tests/protocol/README.md.  Every step
 * of a session is a case, run once per server the session names; each
 * session runs in a fresh temporary directory, and its servers are killed
 * at its end.  The report and the exit status are those of the unit-test
 * drivers (tests/unit/README.md): 0 every case passed, 1 the only failures
 * were expected (xfail), 2 something unexpected (FAIL, XPASS, an error).
 */
/* mkdtemp() is POSIX 2008, but macOS hides it under _XOPEN_SOURCE=700. */
#define _DARWIN_C_SOURCE
/* getifaddrs()'s flags (IFF_UP, ...) are hidden by glibc under _XOPEN_SOURCE=700. */
#define _DEFAULT_SOURCE
#include "febeclient.h"

#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <limits.h>
#include <net/if.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef XU_WORD_BITS
#define XU_WORD_BITS 64
#endif
#ifndef XU_TUMBLER_PLACES
#define XU_TUMBLER_PLACES 16
#endif

#define MAXTOK 8
#define MAXCLIENTS 26 /* A to Z */
#define MAXSETTINGS 16
#define MAXPROBES 64
#define START_MS 15000 /* for a daemon to start listening (slow with sanitizers) */

/* --- the data file -------------------------------------------------------- */

typedef struct {
    int line;
    char *text;     /* the step as written, for the report */
    char *xfail;    /* the xfail reference, or NULL */
    int timeout_ms; /* a timeout=S prefix, or 0: the session's */
    bool skip;      /* a w32/w64/a32/a64/pN prefix that does not apply */
    int client;     /* 0 .. 25, or -1 for a step of the server */
    char *op;
    char *arg[MAXTOK];
    int nargs;
} step;

typedef struct {
    int line;
    char *name;
    char *text;
    bool skip;
    bool recover;    /* a "recover" block */
    bool servers[2]; /* backend, daemon */
    int timeout_ms;  /* for each read and write */
    int fds;         /* extra descriptors the daemon inherits */
    bool nostart;    /* the daemon is not started with the session */
    bool needsipv6;  /* needs=ipv6: skipped where ::1 cannot be bound */
    char *settings[MAXSETTINGS];
    int nsettings;
    int first, count; /* its steps */
} session;

static const char *datafile, *builddir;
static step *steps;
static int nsteps, capsteps;
static session *sessions;
static int nsessions, capsessions;
static int errors;
static int ncases, npass, nfail, nxfail, nxpass, nskip;
static unsigned long seed;

static void dataerror(int line, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void dataerror(int line, const char *fmt, ...) {
    va_list ap;

    printf("%s:%d: ERROR: ", datafile, line);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    ++errors;
}

static char *xstrdup(const char *s) {
    char *d = strdup(s);

    if (d == NULL) {
        perror("strdup");
        exit(2);
    }
    return d;
}

/* The prefixes of a step or a session: xfail REF, w32/w64, a32/a64, pN.
   Returns the index of the first other token. */
static int parsesecs(const char *s);

static int prefixes(char **tok, int ntok, char **xfail, bool *skip, int *timeout_ms) {
    int t = 0;
    int abits = (int)(sizeof(void *) * CHAR_BIT);

    *xfail = NULL;
    *skip = false;
    *timeout_ms = 0;
    for (; t < ntok; ++t) {
        const char *s = tok[t];

        if (!strcmp(s, "xfail") && t + 1 < ntok)
            *xfail = tok[++t];
        else if (!strncmp(s, "timeout=", 8) && parsesecs(s + 8) > 0)
            *timeout_ms = parsesecs(s + 8);
        else if (!strcmp(s, "w32") || !strcmp(s, "w64"))
            *skip |= atoi(s + 1) != XU_WORD_BITS;
        else if (!strcmp(s, "a32") || !strcmp(s, "a64"))
            *skip |= atoi(s + 1) != abits;
        else if (s[0] == 'p' && s[1] >= '1' && s[1] <= '9' &&
                 strspn(s + 1, "0123456789") == strlen(s + 1))
            *skip |= atoi(s + 1) != XU_TUMBLER_PLACES;
        else
            break;
    }
    return t;
}

/* The steps: their name, how many arguments (min, max) and whether they
   belong to a client (A, B, ...) or to the server. */
typedef struct {
    const char *name;
    int min, max;
    bool client;
} opinfo;

static const opinfo ops[] = {
    {"open", 0, 1, true},
    {"connect", 0, 0, true},
    {"handshake", 0, 1, true},
    {"send", 1, 1, true},
    {"expect", 1, 1, true},
    {"req", 2, 2, true},
    {"raw", 1, 1, true},
    {"read", 1, 1, true},
    {"silent", 1, 1, true},
    {"eof", 0, 0, true},
    {"close", 0, 0, true},
    {"exit", 0, 1, true},
    {"pause", 1, 1, false},
    {"kill", 0, 0, false},
    {"restart", 0, 1, false},
    {"alive", 0, 0, false},
    {"filesize", 2, 2, false},
    {"errlog", 1, MAXTOK, false},
    {"signal", 1, 1, false},
    {"exited", 0, 1, false},
    {"suspended", 0, 0, false},
    {"step", 1, 1, false},
    {"probe", 1, 1, false},
    {"refused", 0, 0, true},
    {"upload", 2, 2, false},
    {"stats", 2, 2, false},
    {"via", 1, 2, false},
    {"startfails", 1, MAXTOK, false},
    {"listen", 1, 1, false},
    {"socketfile", 2, 2, false},
    {"verify", 1, 2, false},
    {"cd", 1, 1, false},
    {"noerrlog", 1, MAXTOK, false},
    {"backups", 2, 2, false},
    {"partials", 2, 2, false},
    {"mkfile", 1, 1, false},
    {"copy", 2, 2, false},
};

static const opinfo *findop(const char *name) {
    size_t i;

    for (i = 0; i < sizeof(ops) / sizeof(ops[0]); ++i)
        if (!strcmp(ops[i].name, name))
            return &ops[i];
    return NULL;
}

/* "1.5" seconds -> milliseconds, or -1. */
static int parsesecs(const char *s) {
    char *end;
    double d = strtod(s, &end);

    if (end == s || *end || d < 0 || d > 3600)
        return -1;
    return (int)(d * 1000 + 0.5); /* at most 3,600,000 */
}

static void parseheader(session *se, char **tok, int ntok, int line) {
    int t;

    se->servers[0] = se->servers[1] = false;
    se->timeout_ms = 10000;
    se->fds = 0;
    se->nostart = se->needsipv6 = false;
    se->nsettings = 0;
    if (ntok < 3) {
        dataerror(line, "expected \"%s NAME backend|daemon|both [OPTION]...\"", tok[0]);
        return;
    }
    se->name = xstrdup(tok[1]);
    if (!strcmp(tok[2], "backend") || !strcmp(tok[2], "both"))
        se->servers[0] = true;
    if (!strcmp(tok[2], "daemon") || !strcmp(tok[2], "both"))
        se->servers[1] = true;
    if (!se->servers[0] && !se->servers[1])
        dataerror(line, "unknown server \"%s\" (backend, daemon or both)", tok[2]);
    for (t = 3; t < ntok; ++t) {
        if (!strncmp(tok[t], "timeout=", 8)) {
            if ((se->timeout_ms = parsesecs(tok[t] + 8)) <= 0)
                dataerror(line, "bad %s", tok[t]);
        }
        else if (!strncmp(tok[t], "fds=", 4)) {
            se->fds = atoi(tok[t] + 4);
            if (se->fds < 1 || se->fds > 200)
                dataerror(line, "bad %s", tok[t]);
        }
        else if (!strcmp(tok[t], "nostart"))
            se->nostart = true;
        else if (!strcmp(tok[t], "needs=ipv6"))
            se->needsipv6 = true;
        else if (strchr(tok[t], '=') && strchr(tok[t], '.') && se->nsettings < MAXSETTINGS)
            se->settings[se->nsettings++] = xstrdup(tok[t]);
        else
            dataerror(line, "unknown option \"%s\"", tok[t]);
    }
}

static int readdata(void) {
    FILE *f = fopen(datafile, "r");
    char *buf = NULL, *copy = NULL;
    size_t bufsize = 0, copysize = 0;
    int line = 0;
    session *cur = NULL;

    if (f == NULL) {
        perror(datafile);
        return -1;
    }
    while (getline(&buf, &bufsize, f) >= 0) {
        char *tok[MAXTOK + 8], *p;
        int ntok = 0, t;
        char *xfail;
        bool skip;
        int tmo;

        ++line;
        buf[strcspn(buf, "\r\n")] = '\0';
        /* the tokens point into copy, which the next line reuses */
        if (copy == NULL || copysize < bufsize) {
            copysize = bufsize;
            if ((copy = realloc(copy, copysize)) == NULL)
                exit(2);
        }
        memcpy(copy, buf, strlen(buf) + 1);
        for (p = strtok(copy, " \t"); p && ntok < (int)(sizeof(tok) / sizeof(tok[0]));
             p = strtok(NULL, " \t")) {
            if (p[0] == '#')
                break;
            tok[ntok++] = p;
        }
        if (ntok == 0)
            continue;
        t = prefixes(tok, ntok, &xfail, &skip, &tmo);
        if (t == ntok) {
            dataerror(line, "nothing after the prefixes");
            continue;
        }
        if (!strcmp(tok[t], "session") || !strcmp(tok[t], "recover")) {
            if (cur) {
                dataerror(line, "\"%s\" inside session %s (no \"end\")", tok[t], cur->name);
                continue;
            }
            if (nsessions == capsessions) {
                capsessions = capsessions ? 2 * capsessions : 32;
                sessions = realloc(sessions, (size_t)capsessions * sizeof(*sessions));
                if (sessions == NULL)
                    exit(2);
            }
            cur = &sessions[nsessions++];
            memset(cur, 0, sizeof(*cur));
            cur->line = line;
            cur->name = "?";
            cur->text = xstrdup(buf + strspn(buf, " \t"));
            cur->skip = skip;
            cur->recover = !strcmp(tok[t], "recover");
            cur->first = nsteps;
            if (xfail || tmo)
                dataerror(line, "xfail or timeout= before a session: put it on its steps");
            parseheader(cur, tok + t, ntok - t, line);
            continue;
        }
        if (!strcmp(tok[t], "end")) {
            if (!cur)
                dataerror(line, "\"end\" outside a session");
            else
                cur->count = nsteps - cur->first;
            cur = NULL;
            continue;
        }
        if (!cur) {
            dataerror(line, "a step outside a session");
            continue;
        }
        {
            step *s;
            const opinfo *op;
            int client = -1;

            if (tok[t][0] >= 'A' && tok[t][0] <= 'Z' && tok[t][1] == '\0') {
                client = tok[t][0] - 'A';
                ++t;
            }
            if (t == ntok || (op = findop(tok[t])) == NULL) {
                dataerror(line, "unknown step \"%s\"", t < ntok ? tok[t] : "");
                continue;
            }
            if (ntok - t - 1 < op->min || ntok - t - 1 > op->max) {
                dataerror(line, "%s takes %d to %d arguments", op->name, op->min, op->max);
                continue;
            }
            if ((!strcmp(op->name, "step") || !strcmp(op->name, "probe") ||
                 !strcmp(op->name, "upload")) != cur->recover) {
                dataerror(line, "%s in a %s block", op->name, cur->recover ? "recover" : "session");
                continue;
            }
            if (op->client && client < 0)
                client = 0; /* A */
            if (!op->client && client >= 0) {
                dataerror(line, "%s is not a step of a client", op->name);
                continue;
            }
            if (nsteps == capsteps) {
                capsteps = capsteps ? 2 * capsteps : 256;
                steps = realloc(steps, (size_t)capsteps * sizeof(*steps));
                if (steps == NULL)
                    exit(2);
            }
            s = &steps[nsteps++];
            s->line = line;
            s->text = xstrdup(buf + strspn(buf, " \t"));
            s->text[strcspn(s->text, "#")] = '\0';
            for (p = s->text + strlen(s->text); p > s->text && (p[-1] == ' ' || p[-1] == '\t');)
                *--p = '\0';
            s->xfail = xfail ? xstrdup(xfail) : NULL;
            s->skip = skip;
            s->timeout_ms = tmo;
            s->client = client;
            s->op = xstrdup(op->name);
            s->nargs = ntok - t - 1;
            for (int i = 0; i < s->nargs; ++i)
                s->arg[i] = xstrdup(tok[t + 1 + i]);
        }
    }
    free(copy);
    if (cur)
        dataerror(line, "session %s has no \"end\"", cur->name);
    free(buf);
    fclose(f);
    return 0;
}

/* --- bytes ---------------------------------------------------------------- */

typedef struct {
    char *p;
    size_t n;
    bool prefix; /* a trailing "*": the reply starts with p */
    bool any;    /* "_": any reply */
} bytes;

/* Decode a token: \s space, \n, \t, \\, \xHH, \* and \_ (literal), \{N*C}
   N copies of C; a trailing unescaped * makes a prefix, a lone _ any
   reply.  FALSE (with a message in ERR) if it is malformed. */
static bool decode(const char *s, bytes *b, char *err, size_t errsize) {
    size_t cap = strlen(s) + 1, n = 0;
    char *p = malloc(cap);

    b->prefix = b->any = false;
    if (p == NULL)
        exit(2);
    if (!strcmp(s, "_")) {
        b->p = p;
        b->n = 0;
        b->any = true;
        return true;
    }
    while (*s) {
        char c = *s++;

        if (c == '*' && *s == '\0') {
            b->prefix = true;
            break;
        }
        if (c == '\\') {
            c = *s++;
            switch (c) {
                case 's':
                    c = ' ';
                    break;
                case 'n':
                    c = '\n';
                    break;
                case 't':
                    c = '\t';
                    break;
                case '\\':
                case '*':
                case '_':
                    break;
                case 'x': {
                    unsigned v;

                    if (sscanf(s, "%2x", &v) != 1 || strspn(s, "0123456789abcdefABCDEF") < 2) {
                        snprintf(err, errsize, "bad \\x escape");
                        free(p);
                        return false;
                    }
                    s += 2;
                    c = (char)(unsigned char)v; /* v < 256 */
                    break;
                }
                case '{': {
                    char *end;
                    unsigned long count = strtoul(s, &end, 10);

                    if (end == s || *end != '*' || end[1] == '\0' || end[2] != '}' ||
                        count > 100000000UL) {
                        snprintf(err, errsize, "bad \\{N*C} repetition");
                        free(p);
                        return false;
                    }
                    if (n + count + strlen(end) + 1 > cap) {
                        cap = n + count + strlen(end) + 1;
                        if ((p = realloc(p, cap)) == NULL)
                            exit(2);
                    }
                    memset(p + n, end[1], count);
                    n += count;
                    s = end + 3;
                    continue;
                }
                default:
                    snprintf(err, errsize, "unknown escape \\%c", c ? c : '0');
                    free(p);
                    return false;
            }
        }
        p[n++] = c;
    }
    b->p = p;
    b->n = n;
    return true;
}

/* Bytes as a data-file token (escaped), at most about 300 characters. */
static const char *show(const char *p, size_t n) {
    static char out[1400];
    size_t o = 0, i;

    for (i = 0; i < n && o < 300; ++i) {
        unsigned char c = (unsigned char)p[i];

        if (c == ' ')
            o += (size_t)snprintf(out + o, sizeof(out) - o, "\\s");
        else if (c == '\n')
            o += (size_t)snprintf(out + o, sizeof(out) - o, "\\n");
        else if (c == '\\')
            o += (size_t)snprintf(out + o, sizeof(out) - o, "\\\\");
        else if (c < ' ' || c >= 127)
            o += (size_t)snprintf(out + o, sizeof(out) - o, "\\x%02x", c);
        else
            out[o++] = (char)c;
    }
    if (i < n)
        o += (size_t)snprintf(out + o, sizeof(out) - o, "... (%zu bytes)", n);
    out[o] = '\0';
    return out;
}

static bool matches(const bytes *want, const char *got, size_t n) {
    if (want->any)
        return true;
    if (want->prefix)
        return n >= want->n && !memcmp(got, want->p, want->n);
    return n == want->n && !memcmp(got, want->p, n);
}

/* --- servers and clients -------------------------------------------------- */

typedef struct {
    const session *se;
    bool daemon;
    char dir[PATH_MAX];
    pid_t dpid; /* the daemon, or -1 */
    int port;
    bool viaunix;     /* "via socket": clients connect to daemon.socket */
    char viaaddr[64]; /* "via tcp ADDR": the address they connect to */
    int listenfd;     /* a socket the driver listens on ("listen"), or -1 */
    bool skiprest;    /* the step asks for the rest of the session to be skipped */
    febeconn conn[MAXCLIENTS];
    bool used[MAXCLIENTS];
    int tmo;        /* the current step's time limit, ms */
    char msg[2048]; /* why the current step failed */
} run;

static void failmsg(run *r, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void failmsg(run *r, const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(r->msg, sizeof(r->msg), fmt, ap);
    va_end(ap);
}

static void sleepms(int ms) {
    struct timespec ts;

    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&ts, &ts) < 0 && errno == EINTR)
        ;
}

static void sleepus(long us) {
    struct timespec ts;

    ts.tv_sec = us / 1000000;
    ts.tv_nsec = (us % 1000000) * 1000L;
    while (nanosleep(&ts, &ts) < 0 && errno == EINTR)
        ;
}

static long long nowus(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

/* Wait up to MS for PID to end; its status, or -1 if it has not. */
static int waitfor(pid_t pid, int ms) {
    int st, waited = 0;

    for (;;) {
        pid_t w = waitpid(pid, &st, WNOHANG);

        if (w == pid)
            return st;
        if (w < 0)
            return -1;
        if (waited >= ms)
            return -1;
        sleepms(5);
        waited += 5;
    }
}

static void killwait(pid_t pid) {
    if (pid > 0) {
        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
    }
}

static bool fileholds(const char *path, const char *text) {
    FILE *f = fopen(path, "r");
    char line[1024];
    bool found = false;

    if (f == NULL)
        return false;
    while (!found && fgets(line, sizeof(line), f))
        found = strstr(line, text) != NULL;
    fclose(f);
    return found;
}

/* A port nobody listens on now: the kernel's choice for port 0.  (Another
   program may take it before the daemon binds it; then the daemon fails to
   start and the next is tried.) */
/* REVIEW(c17): the port is free on IPv4 only.  A session that checks a
   refusal over ::1 (access.txt default-refuses-ipv6-loopback, at the port
   of its own daemon on 127.0.0.1) fails when another program listens on
   that port over IPv6 -- such as the daemon of a bind-ipv6 session in a
   test run going on at the same time (make check-all runs builds side by
   side).  It was seen once, in the 1 KB build ("refused -> the connection
   was accepted"), and not again in five reruns.  A port free on both
   (bind the IPv6 wildcard too, or check ::1) would close it. */
static int freeport(void) {
    struct sockaddr_in sa;
    socklen_t len = sizeof(sa);
    int s = socket(AF_INET, SOCK_STREAM, 0), port = -1;

    if (s < 0)
        return -1;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    sa.sin_port = 0;
    if (bind(s, (struct sockaddr *)&sa, sizeof(sa)) == 0 &&
        getsockname(s, (struct sockaddr *)&sa, &len) == 0)
        port = ntohs(sa.sin_port);
    close(s);
    return port;
}

/* The program's argument vector: PROG -o SETTING... [-o daemon.port=N]. */
static char **argvfor(const run *r, const char *prog, int port) {
    static char path[PATH_MAX], portset[64];
    static char *argv[2 * MAXSETTINGS + 4];
    int a = 0, i;

    snprintf(path, sizeof(path), "%s/%s", builddir, prog);
    argv[a++] = path;
    for (i = 0; i < r->se->nsettings; ++i) {
        argv[a++] = "-o";
        argv[a++] = r->se->settings[i];
    }
    if (port > 0) {
        snprintf(portset, sizeof(portset), "daemon.port=%d", port);
        argv[a++] = "-o";
        argv[a++] = portset;
    }
    argv[a] = NULL;
    return argv;
}

/* Fork and exec the daemon in the run's directory, on PORT; its pid or -1.
   Its stderr goes to a fresh backenderror. */
static pid_t spawndaemon(run *r, int port) {
    char **argv = argvfor(r, "backenddaemon", port);
    pid_t pid;

    unlink("backenderror");
    pid = fork();
    if (pid < 0) {
        failmsg(r, "fork: %s", strerror(errno));
        return -1;
    }
    if (pid == 0) {
        int i, null = open("/dev/null", O_RDWR);

        /* A session that sends signals gives the daemon a process group
           of its own: where the test's group is orphaned (in a container,
           under a service manager) the kernel drops SIGTSTP and the
           other stop signals sent to a process in an orphaned group. */
        for (i = 0; i < r->se->count; ++i) {
            if (!strcmp(steps[r->se->first + i].op, "signal")) {
                setpgid(0, 0);
                break;
            }
        }
        if (null >= 0) {
            dup2(null, 0);
            dup2(null, 1);
            dup2(null, 2); /* usage errors; backenderror has the rest */
            if (null > 2)
                close(null);
        }
        /* fds=N: descriptors the daemon inherits, so that its own get
           numbers above N */
        for (i = 0; i < r->se->fds; ++i)
            (void)open("/dev/null", O_RDONLY);
        execv(argv[0], argv);
        _exit(127);
    }
    return pid;
}

/* Start the daemon in the run's directory and wait until it listens: on
   PORT, or (PORT 0) on a free one, trying the next if another program takes
   it first. */
static bool startdaemon(run *r, int sameport) {
    int tries;

    for (tries = 0; tries < (sameport ? 1 : 20); ++tries) {
        int port = sameport ? sameport : freeport(), waited;
        pid_t pid;

        if (port < 0) {
            failmsg(r, "no free port: %s", strerror(errno));
            return false;
        }
        if ((pid = spawndaemon(r, port)) < 0)
            return false;
        for (waited = 0; waited < START_MS; waited += 10) {
            if (fileholds("backenderror", "accepting connections")) {
                r->dpid = pid;
                r->port = port;
                return true;
            }
            if (waitpid(pid, NULL, WNOHANG) == pid) {
                pid = -1;
                break;
            }
            sleepms(10);
        }
        if (pid > 0) {
            killwait(pid);
            failmsg(r, "backenddaemon did not start listening in %d s", START_MS / 1000);
            return false;
        }
        if (!fileholds("backenderror", "bind()") || sameport) {
            failmsg(r, "backenddaemon exited at start%s",
                    fileholds("backenderror", "bind()") ? ": bind() failed" : "");
            return false;
        }
    }
    failmsg(r, "backenddaemon could not bind a port in 20 tries");
    return false;
}

static void killall(run *r) {
    int i;

    for (i = 0; i < MAXCLIENTS; ++i) {
        if (r->used[i]) {
            killwait(r->conn[i].pid);
            r->conn[i].pid = -1;
        }
    }
    killwait(r->dpid);
    r->dpid = -1;
}

static void closeall(run *r) {
    int i;

    for (i = 0; i < MAXCLIENTS; ++i) {
        if (r->used[i]) {
            febe_close(&r->conn[i]);
            r->used[i] = false;
        }
    }
}

/* Connect C to the daemon the way the session says: "via tcp ADDR" (the
   default, 127.0.0.1) or "via socket" (the session's daemon.socket). */
static int connectvia(run *r, febeconn *c) {
    if (r->viaunix) {
        const char *path = NULL;
        int i;

        for (i = 0; i < r->se->nsettings; ++i)
            if (!strncmp(r->se->settings[i], "daemon.socket=", 14))
                path = r->se->settings[i] + 14;
        if (path == NULL || !*path) {
            failmsg(r, "via socket: the session has no daemon.socket= option");
            return FEBE_ERROR;
        }
        return febe_connect_unix(c, path, r->tmo);
    }
    return febe_connect(c, r->viaaddr, r->port, r->tmo);
}

/* A non-loopback IPv4 address of this machine, as text in OUT; false if
   there is none. */
static bool externaladdr(char *out, size_t size) {
    struct ifaddrs *list, *a;
    bool found = false;

    if (getifaddrs(&list) < 0)
        return false;
    for (a = list; a && !found; a = a->ifa_next) {
        const struct sockaddr_in *sa = (const struct sockaddr_in *)(const void *)a->ifa_addr;

        if (a->ifa_addr == NULL || a->ifa_addr->sa_family != AF_INET || !(a->ifa_flags & IFF_UP) ||
            (a->ifa_flags & IFF_LOOPBACK))
            continue;
        if ((ntohl(sa->sin_addr.s_addr) >> 24) == 127 || sa->sin_addr.s_addr == 0)
            continue;
        found = inet_ntop(AF_INET, &sa->sin_addr, out, (socklen_t)size) != NULL;
    }
    freeifaddrs(list);
    return found;
}

/* Can this machine bind the IPv6 loopback address? (Docker often has none.) */
static bool ipv6loopback(void) {
    struct sockaddr_in6 sa;
    int s = socket(AF_INET6, SOCK_STREAM, 0);
    bool ok;

    if (s < 0)
        return false;
    memset(&sa, 0, sizeof(sa));
    sa.sin6_family = AF_INET6;
    sa.sin6_addr = in6addr_loopback;
    ok = bind(s, (struct sockaddr *)&sa, sizeof(sa)) == 0;
    close(s);
    return ok;
}

/* Connect client CL (or start its backend). */
static bool connectclient(run *r, int cl) {
    int rc;

    if (r->used[cl]) {
        febe_close(&r->conn[cl]);
        r->used[cl] = false;
    }
    if (r->conn[cl].pid > 0) {
        /* its backend, ending (after QUIT, say): let it finish */
        if (waitfor(r->conn[cl].pid, r->tmo) < 0)
            killwait(r->conn[cl].pid);
        r->conn[cl].pid = -1;
    }
    if (r->daemon)
        rc = connectvia(r, &r->conn[cl]);
    else
        rc = febe_spawn(&r->conn[cl], argvfor(r, "backend", 0), "stderr.out");
    if (rc < 0) {
        failmsg(r, "%s: %s", r->daemon ? "connect" : "start backend", febe_strerror(rc));
        return false;
    }
    r->used[cl] = true;
    return true;
}

/* Read one reply on client CL and compare it with WANT. */
static bool expectreply(run *r, int cl, const char *wanttok) {
    bytes want;
    char err[128];
    const char *got;
    size_t n;
    int rc;
    bool ok;

    if (!decode(wanttok, &want, err, sizeof(err))) {
        failmsg(r, "the reply: %s", err);
        return false;
    }
    rc = febe_reply(&r->conn[cl], &got, &n, r->tmo);
    if (rc < 0) {
        failmsg(r, "no reply: %s", febe_strerror(rc));
        free(want.p);
        return false;
    }
    ok = matches(&want, got, n);
    if (!ok)
        failmsg(r, "got %s", show(got, n));
    free(want.p);
    return ok;
}

static bool sendtoken(run *r, int cl, const char *tok, bool framed) {
    bytes b;
    char err[128];
    int rc;

    if (!decode(tok, &b, err, sizeof(err))) {
        failmsg(r, "%s", err);
        return false;
    }
    rc = framed ? febe_send(&r->conn[cl], b.p, b.n, r->tmo)
                : febe_write(&r->conn[cl], b.p, b.n, r->tmo);
    free(b.p);
    if (rc < 0) {
        failmsg(r, "send: %s", febe_strerror(rc));
        return false;
    }
    return true;
}

static bool needclient(run *r, int cl) {
    if (!r->used[cl]) {
        failmsg(r, "client %c is not connected", 'A' + cl);
        return false;
    }
    return true;
}

/* The handshake and the login: XACCOUNT of ACCOUNT, or (NULL) of the
   default account the handshake's answer names. */
static bool login(run *r, int cl, const char *account) {
    char req[FEBE_ACCOUNTMAX + 16], named[FEBE_ACCOUNTMAX];
    int rc = febe_handshake(&r->conn[cl], named, sizeof(named), r->tmo);

    if (rc < 0) {
        failmsg(r, "handshake: %s", febe_strerror(rc));
        return false;
    }
    snprintf(req, sizeof(req), "34~%s~", account ? account : named);
    if ((rc = febe_send(&r->conn[cl], req, strlen(req), r->tmo)) < 0) {
        failmsg(r, "login: %s", febe_strerror(rc));
        return false;
    }
    return expectreply(r, cl, "34~");
}

/* Does FILE's size satisfy SPEC: N, >N, <N, or - (absent)? */
static bool sizeholds(run *r, const char *file, const char *spec) {
    struct stat st;
    char cmp = (*spec == '>' || *spec == '<') ? *spec++ : '=';
    long long want = atoll(spec);

    if (!strcmp(spec, "-")) {
        if (stat(file, &st) < 0 && errno == ENOENT)
            return true;
        failmsg(r, "%s exists", file);
        return false;
    }
    if (stat(file, &st) < 0) {
        failmsg(r, "%s: %s", file, strerror(errno));
        return false;
    }
    if ((cmp == '=' && st.st_size == want) || (cmp == '>' && st.st_size > want) ||
        (cmp == '<' && st.st_size < want))
        return true;
    failmsg(r, "%s has %lld bytes", file, (long long)st.st_size);
    return false;
}

/* --- backups (src/backup.c) ------------------------------------------------ */

static int comparenames(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The entries of DIR that are complete backups (WANTPARTIAL false) or
   partial copies (name ends in .partial), sorted by name, up to MAX of them
   (malloc()ed names in NAMES); how many there are. */
static int listbackups(const char *dir, bool wantpartial, char **names, int max) {
    DIR *d = opendir(dir);
    struct dirent *e;
    int n = 0;

    if (!d)
        return 0;
    while ((e = readdir(d)) != NULL && n < max) {
        size_t len = strlen(e->d_name);
        bool partial = len > 8 && !strcmp(e->d_name + len - 8, ".partial");

        if (e->d_name[0] == '.' || partial != wantpartial)
            continue;
        if (!(names[n] = strdup(e->d_name)))
            exit(2);
        ++n;
    }
    closedir(d);
    qsort(names, (size_t)n, sizeof(names[0]), comparenames);
    return n;
}

/* SPEC is a directory, or DIR@N: the Nth (1 is the oldest) complete backup
   in DIR.  The path in OUT; false (with the reason in the run) if there is
   none. */
static bool backuppath(run *r, const char *spec, char *out, size_t size) {
    char dir[PATH_MAX], *names[64], *hash;
    int n, i, nth;

    snprintf(dir, sizeof(dir), "%s", spec);
    if (!(hash = strchr(dir, '@'))) {
        snprintf(out, size, "%s", spec);
        return true;
    }
    *hash = '\0';
    nth = atoi(hash + 1);
    n = listbackups(dir, false, names, 64);
    if (nth < 1 || nth > n)
        failmsg(r, "%s has %d backups, not %d", dir, n, nth);
    else
        snprintf(out, size, "%s/%s", dir, names[nth - 1]);
    for (i = 0; i < n; ++i)
        free(names[i]);
    return nth >= 1 && nth <= n;
}

/* verify SPEC [bad]: backend -V on the backup; it must say OK (exit 0), or
   with "bad" BAD (exit 1). */
static bool verifybackup(run *r, const step *s) {
    char path[PATH_MAX], out[1024];
    int pfd[2], status;
    ssize_t got, n = 0;
    pid_t pid;
    bool wantbad = s->nargs > 1 && !strcmp(s->arg[1], "bad");

    if (s->nargs > 1 && !wantbad) {
        failmsg(r, "verify: unknown argument %s", s->arg[1]);
        return false;
    }
    if (!backuppath(r, s->arg[0], path, sizeof(path)))
        return false;
    if (pipe(pfd) < 0 || (pid = fork()) < 0) {
        failmsg(r, "verify: %s", strerror(errno));
        return false;
    }
    if (pid == 0) {
        char prog[PATH_MAX];

        snprintf(prog, sizeof(prog), "%s/backend", builddir);
        close(pfd[0]);
        dup2(pfd[1], 1);
        execl(prog, prog, "-V", path, (char *)NULL);
        _exit(127);
    }
    close(pfd[1]);
    while ((got = read(pfd[0], out + n, sizeof(out) - 1 - (size_t)n)) > 0 &&
           n + got < (ssize_t)sizeof(out) - 1)
        n += got;
    if (got > 0)
        n += got;
    out[n] = '\0';
    close(pfd[0]);
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != (wantbad ? 1 : 0) ||
        !strstr(out, wantbad ? ": BAD: " : ": OK: ")) {
        failmsg(r, "backend -V %s: %s %d, output \"%.300s\"", path,
                WIFEXITED(status) ? "exit status" : "signal",
                WIFEXITED(status) ? WEXITSTATUS(status) : WTERMSIG(status), out);
        return false;
    }
    return true;
}

static bool runstep(run *r, const step *s) {
    int cl = s->client, rc;
    febeconn *c = cl >= 0 ? &r->conn[cl] : NULL;
    const char *op = s->op;

    if (!strcmp(op, "open"))
        return connectclient(r, cl) && login(r, cl, s->nargs ? s->arg[0] : NULL);
    if (!strcmp(op, "connect"))
        return connectclient(r, cl);
    if (!strcmp(op, "refused")) {
        /* a connection attempt to the daemon that fails (nothing listens) */
        febeconn probe;

        if (!r->daemon) {
            failmsg(r, "refused: the daemon only");
            return false;
        }
        r->msg[0] = '\0';
        rc = connectvia(r, &probe);
        if (r->msg[0]) /* the session is wrong, not the daemon */
            return false;
        if (rc == FEBE_OK) {
            febe_close(&probe);
            failmsg(r, "the connection was accepted");
            return false;
        }
        if (rc != FEBE_ERROR) {
            failmsg(r, "%s", febe_strerror(rc));
            return false;
        }
        return true;
    }
    if (!strcmp(op, "via")) {
        /* how the following open, connect and refused steps reach the
           daemon: "tcp [ADDR]" (numeric IPv4 or IPv6, default 127.0.0.1;
           "external": a non-loopback IPv4 address of this machine, and the
           rest of the session is skipped if there is none) or "socket" */
        if (!r->daemon) {
            failmsg(r, "via: the daemon only");
            return false;
        }
        if (!strcmp(s->arg[0], "socket") && s->nargs == 1) {
            r->viaunix = true;
            return true;
        }
        if (strcmp(s->arg[0], "tcp")) {
            failmsg(r, "via: tcp [ADDR] or socket");
            return false;
        }
        r->viaunix = false;
        if (s->nargs == 1)
            snprintf(r->viaaddr, sizeof(r->viaaddr), "127.0.0.1");
        else if (!strcmp(s->arg[1], "external")) {
            if (!externaladdr(r->viaaddr, sizeof(r->viaaddr))) {
                failmsg(r, "this machine has no non-loopback IPv4 address");
                r->skiprest = true;
                return false;
            }
        }
        else if (strlen(s->arg[1]) >= sizeof(r->viaaddr)) {
            failmsg(r, "via: the address is too long");
            return false;
        }
        else
            strcpy(r->viaaddr, s->arg[1]);
        return true;
    }
    if (!strcmp(op, "listen")) {
        /* the driver itself listens on a Unix-domain socket (until the
           session ends): another program that listens on it */
        struct sockaddr_un sa;

        if (r->listenfd >= 0 || strlen(s->arg[0]) >= sizeof(sa.sun_path)) {
            failmsg(r, "listen: already listening, or the path is too long");
            return false;
        }
        memset(&sa, 0, sizeof(sa));
        sa.sun_family = AF_UNIX;
        strcpy(sa.sun_path, s->arg[0]);
        r->listenfd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (r->listenfd < 0 || bind(r->listenfd, (struct sockaddr *)&sa, sizeof(sa)) < 0 ||
            listen(r->listenfd, 5) < 0) {
            failmsg(r, "listen %s: %s", s->arg[0], strerror(errno));
            return false;
        }
        return true;
    }
    if (!strcmp(op, "socketfile")) {
        /* PATH is a socket with permission bits MODE (octal), or (-) does
           not exist; polled up to the time limit */
        int waited = 0;
        bool want = strcmp(s->arg[1], "-") != 0;
        unsigned long mode = want ? strtoul(s->arg[1], NULL, 8) : 0;

        for (;;) {
            struct stat st;

            if (lstat(s->arg[0], &st) < 0) {
                if (!want && errno == ENOENT)
                    return true;
                failmsg(r, "%s: %s", s->arg[0], strerror(errno));
            }
            else if (!want)
                failmsg(r, "%s exists", s->arg[0]);
            else if (!S_ISSOCK(st.st_mode))
                failmsg(r, "%s is not a socket", s->arg[0]);
            else if ((unsigned long)(st.st_mode & 0777) == mode)
                return true;
            else
                failmsg(r, "%s has mode %04o", s->arg[0], (unsigned)(st.st_mode & 0777));
            if (waited >= r->tmo)
                return false;
            sleepms(10);
            waited += 10;
        }
    }
    if (!strcmp(op, "startfails")) {
        /* start the daemon (not running) with the session's settings: it
           must exit by itself with status 1 within the time limit, without
           "accepting connections", and say TEXT */
        char text[512] = "";
        int i, st;
        pid_t pid;

        if (!r->daemon || (r->dpid > 0 && waitpid(r->dpid, NULL, WNOHANG) == 0)) {
            failmsg(r, "startfails: the daemon is running (or not the daemon)");
            return false;
        }
        for (i = 0; i < s->nargs; ++i) {
            if (i)
                strncat(text, " ", sizeof(text) - strlen(text) - 1);
            strncat(text, s->arg[i], sizeof(text) - strlen(text) - 1);
        }
        r->dpid = -1;
        if ((pid = spawndaemon(r, freeport())) < 0)
            return false;
        st = waitfor(pid, r->tmo);
        if (st < 0) {
            killwait(pid);
            failmsg(r, "the daemon did not exit");
            return false;
        }
        if (!WIFEXITED(st) || WEXITSTATUS(st) != 1) {
            failmsg(r, "the daemon %s %d",
                    WIFEXITED(st) ? "exited with status" : "was killed by signal",
                    WIFEXITED(st) ? WEXITSTATUS(st) : WTERMSIG(st));
            return false;
        }
        if (fileholds("backenderror", "accepting connections")) {
            failmsg(r, "the daemon said \"accepting connections\"");
            return false;
        }
        if (!fileholds("backenderror", text)) {
            failmsg(r, "backenderror does not say \"%s\"", text);
            return false;
        }
        return true;
    }
    if (!strcmp(op, "pause")) {
        sleepms(parsesecs(s->arg[0]));
        return true;
    }
    if (!strcmp(op, "kill")) {
        killall(r);
        closeall(r);
        return true;
    }
    if (!strcmp(op, "restart")) {
        /* the daemon, unless it is running (on its port again with
           "sameport"); a backend starts with its client */
        if (!r->daemon || (r->dpid > 0 && waitpid(r->dpid, NULL, WNOHANG) == 0))
            return true;
        if (s->nargs && strcmp(s->arg[0], "sameport")) {
            failmsg(r, "restart: unknown argument %s", s->arg[0]);
            return false;
        }
        r->dpid = -1;
        return startdaemon(r, s->nargs ? r->port : 0);
    }
    if (!strcmp(op, "alive")) {
        pid_t pid = r->daemon ? r->dpid : r->conn[0].pid;

        if (pid > 0 && waitpid(pid, NULL, WNOHANG) == 0)
            return true;
        if (pid > 0) {
            if (r->daemon)
                r->dpid = -1;
            else
                r->conn[0].pid = -1;
        }
        failmsg(r, "the %s is not running", r->daemon ? "daemon" : "backend");
        return false;
    }
    if (!strcmp(op, "signal")) {
        static const struct {
            const char *name;
            int sig;
        } sigs[] = {{"INT", SIGINT},   {"TERM", SIGTERM}, {"HUP", SIGHUP},   {"TSTP", SIGTSTP},
                    {"CONT", SIGCONT}, {"QUIT", SIGQUIT}, {"USR1", SIGUSR1}, {"USR2", SIGUSR2},
                    {"PIPE", SIGPIPE}, {"STOP", SIGSTOP}, {"KILL", SIGKILL}};
        const char *name = s->arg[0];
        pid_t pid = r->daemon ? r->dpid : r->conn[0].pid;
        size_t i;

        if (!strncmp(name, "SIG", 3))
            name += 3;
        for (i = 0; i < sizeof(sigs) / sizeof(sigs[0]) && strcmp(sigs[i].name, name); ++i)
            ;
        if (i == sizeof(sigs) / sizeof(sigs[0])) {
            failmsg(r, "signal: unknown signal %s", s->arg[0]);
            return false;
        }
        if (pid <= 0 || kill(pid, sigs[i].sig) < 0) {
            failmsg(r, "signal: the %s is not running", r->daemon ? "daemon" : "backend");
            return false;
        }
        return true;
    }
    if (!strcmp(op, "exited")) {
        /* the daemon ends by itself (not killed by a signal) with STATUS;
           its clients' connections are dropped, and "restart" starts it
           again */
        int want = s->nargs ? atoi(s->arg[0]) : 0, st;

        if (!r->daemon) {
            failmsg(r, "exited: only for the daemon (use exit for a backend)");
            return false;
        }
        if (r->dpid <= 0) {
            failmsg(r, "the daemon is not running");
            return false;
        }
        st = waitfor(r->dpid, r->tmo);
        if (st < 0) {
            failmsg(r, "the daemon did not exit");
            return false;
        }
        r->dpid = -1;
        closeall(r);
        if (!WIFEXITED(st) || WEXITSTATUS(st) != want) {
            failmsg(r, "the daemon %s %d",
                    WIFEXITED(st) ? "exited with status" : "was killed by signal",
                    WIFEXITED(st) ? WEXITSTATUS(st) : WTERMSIG(st));
            return false;
        }
        return true;
    }
    if (!strcmp(op, "suspended")) {
        /* the daemon is stopped (SIGTSTP), polled up to the time limit */
        int waited = 0;

        if (!r->daemon || r->dpid <= 0) {
            failmsg(r, "suspended: no daemon is running");
            return false;
        }
        for (;;) {
            int st;
            pid_t w = waitpid(r->dpid, &st, WNOHANG | WUNTRACED);

            if (w == r->dpid && WIFSTOPPED(st))
                return true;
            if (w == r->dpid || w < 0) {
                failmsg(r, "the daemon ended instead of stopping");
                r->dpid = -1;
                return false;
            }
            if (waited >= r->tmo)
                break;
            sleepms(10);
            waited += 10;
        }
        failmsg(r, "the daemon is not stopped");
        return false;
    }
    if (!strcmp(op, "filesize")) {
        /* polled until it holds, for up to the step's time limit: the
           servers checkpoint (and so cut enf.log back) in their own time */
        int waited = 0;

        while (!sizeholds(r, s->arg[0], s->arg[1]) && waited < r->tmo) {
            sleepms(10);
            waited += 10;
        }
        return sizeholds(r, s->arg[0], s->arg[1]);
    }
    if (!strcmp(op, "stats")) {
        /* KEY OP N: the "# summary" line of the stats file (the session's
           stats.file= setting), which the daemon writes at a clean exit,
           has KEY=value with value (=, <, >) N */
        const char *name = NULL, *spec = s->arg[1];
        char line[4096], pat[64], cmp = '=';
        char *p, *end;
        long long got, want;
        bool found = false;
        FILE *f;
        int i;

        if (*spec == '>' || *spec == '<' || *spec == '=')
            cmp = *spec++;
        want = atoll(spec);
        for (i = 0; i < r->se->nsettings; ++i)
            if (!strncmp(r->se->settings[i], "stats.file=", 11))
                name = r->se->settings[i] + 11;
        if (!name) {
            failmsg(r, "stats: the session has no stats.file= option");
            return false;
        }
        if (!(f = fopen(name, "r"))) {
            failmsg(r, "%s: %s", name, strerror(errno));
            return false;
        }
        snprintf(pat, sizeof(pat), " %s=", s->arg[0]);
        while (!found && fgets(line, sizeof(line), f))
            found = !strncmp(line, "# summary", 9);
        fclose(f);
        if (!found) {
            failmsg(r, "%s has no summary line", name);
            return false;
        }
        if (!(p = strstr(line, pat))) {
            failmsg(r, "the summary has no %s", s->arg[0]);
            return false;
        }
        got = strtoll(p + strlen(pat), &end, 10);
        if ((cmp == '=' && got == want) || (cmp == '>' && got > want) || (cmp == '<' && got < want))
            return true;
        failmsg(r, "%s is %lld", s->arg[0], got);
        return false;
    }
    if (!strcmp(op, "verify"))
        return verifybackup(r, s);
    if (!strcmp(op, "cd")) {
        /* the later steps (and the daemon started by restart) work in
           DIR: a copy of the store, or a directory of backups */
        char path[PATH_MAX];

        if (!backuppath(r, s->arg[0], path, sizeof(path)))
            return false;
        if (chdir(path) < 0) {
            failmsg(r, "cd %s: %s", path, strerror(errno));
            return false;
        }
        return true;
    }
    if (!strcmp(op, "copy")) {
        /* copy SPEC DST: the backup (or directory) as a new directory DST,
           so that a daemon can run on it and the backup stay as it was */
        char path[PATH_MAX];
        int status;
        pid_t pid;

        if (!backuppath(r, s->arg[0], path, sizeof(path)))
            return false;
        if ((pid = fork()) < 0) {
            failmsg(r, "fork: %s", strerror(errno));
            return false;
        }
        if (pid == 0) {
            execlp("cp", "cp", "-R", path, s->arg[1], (char *)NULL);
            _exit(127);
        }
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
            ;
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            failmsg(r, "cp -R %s %s failed", path, s->arg[1]);
            return false;
        }
        return true;
    }
    if (!strcmp(op, "backups") || !strcmp(op, "partials")) {
        /* DIR holds N complete backups / partial copies */
        char *names[64];
        int i, n = listbackups(s->arg[0], !strcmp(op, "partials"), names, 64);

        for (i = 0; i < n; ++i)
            free(names[i]);
        if (n == atoi(s->arg[1]))
            return true;
        failmsg(r, "%s has %d %s", s->arg[0], n, op);
        return false;
    }
    if (!strcmp(op, "mkfile")) {
        /* a small file, its directories made as need be */
        char path[PATH_MAX], *slash;
        int fd;

        snprintf(path, sizeof(path), "%s", s->arg[0]);
        for (slash = strchr(path + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
            *slash = '\0';
            if (mkdir(path, 0777) < 0 && errno != EEXIST) {
                failmsg(r, "mkdir %s: %s", path, strerror(errno));
                return false;
            }
            *slash = '/';
        }
        if ((fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666)) < 0 ||
            write(fd, "junk\n", 5) != 5 || close(fd) < 0) {
            failmsg(r, "%s: %s", path, strerror(errno));
            return false;
        }
        return true;
    }
    if (!strcmp(op, "noerrlog")) {
        /* backenderror does not (yet) contain TEXT */
        char text[512] = "";
        int i;

        for (i = 0; i < s->nargs; ++i) {
            if (i)
                strncat(text, " ", sizeof(text) - strlen(text) - 1);
            strncat(text, s->arg[i], sizeof(text) - strlen(text) - 1);
        }
        if (!fileholds("backenderror", text))
            return true;
        failmsg(r, "backenderror says \"%s\"", text);
        return false;
    }
    if (!strcmp(op, "errlog")) {
        char text[512] = "";
        int i, waited = 0;

        for (i = 0; i < s->nargs; ++i) {
            if (i)
                strncat(text, " ", sizeof(text) - strlen(text) - 1);
            strncat(text, s->arg[i], sizeof(text) - strlen(text) - 1);
        }
        /* polled, as filesize is: a signal is acted on in the daemon's
           own time */
        while (!fileholds("backenderror", text) && waited < r->tmo) {
            sleepms(10);
            waited += 10;
        }
        if (fileholds("backenderror", text))
            return true;
        failmsg(r, "backenderror does not say \"%s\"", text);
        return false;
    }
    /* the steps from here on are a client's: readdata() gave them one */
    assert(cl >= 0 && cl < MAXCLIENTS && c != NULL);
    if (!needclient(r, cl))
        return false;
    if (!strcmp(op, "handshake")) {
        char named[FEBE_ACCOUNTMAX];

        if ((rc = febe_handshake(c, named, sizeof(named), r->tmo)) < 0) {
            failmsg(r, "%s", febe_strerror(rc));
            return false;
        }
        if (s->nargs && strcmp(named, s->arg[0])) {
            failmsg(r, "the handshake named the account %s, not %s", named, s->arg[0]);
            return false;
        }
        return true;
    }
    if (!strcmp(op, "send"))
        return sendtoken(r, cl, s->arg[0], true);
    if (!strcmp(op, "raw"))
        return sendtoken(r, cl, s->arg[0], false);
    if (!strcmp(op, "expect"))
        return expectreply(r, cl, s->arg[0]);
    if (!strcmp(op, "req"))
        return sendtoken(r, cl, s->arg[0], true) && expectreply(r, cl, s->arg[1]);
    if (!strcmp(op, "read")) {
        bytes want;
        char err[128];
        const char *got;

        if (!decode(s->arg[0], &want, err, sizeof(err))) {
            failmsg(r, "read: %s", err);
            return false;
        }
        if (want.prefix || want.any) {
            failmsg(r, "read: exact bytes only");
            free(want.p);
            return false;
        }
        rc = febe_readn(c, want.n, &got, r->tmo);
        if (rc < 0) {
            /* what came before the end */
            failmsg(r, "%s after %s", febe_strerror(rc),
                    show(c->buf ? c->buf : "", febe_pending(c)));
            free(want.p);
            return false;
        }
        if (memcmp(got, want.p, want.n)) {
            failmsg(r, "got %s", show(got, want.n));
            free(want.p);
            return false;
        }
        free(want.p);
        return true;
    }
    if (!strcmp(op, "silent") || !strcmp(op, "eof")) {
        bool silent = !strcmp(op, "silent");

        rc = febe_waiteof(c, silent ? parsesecs(s->arg[0]) : r->tmo);
        if (rc == FEBE_OK) {
            const char *got;
            size_t n = febe_pending(c);

            (void)febe_readn(c, n, &got, 0);
            failmsg(r, "got %s", show(got, n));
            return false;
        }
        if (silent && rc == FEBE_TIMEOUT)
            return true;
        if (!silent && rc == FEBE_EOF)
            return true;
        failmsg(r, "%s", febe_strerror(rc));
        return false;
    }
    if (!strcmp(op, "close") || !strcmp(op, "exit")) {
        int st;

        febe_close(c);
        r->used[cl] = false;
        if (c->pid < 0) {
            if (!strcmp(op, "exit")) {
                failmsg(r, "exit: not a backend this session started");
                return false;
            }
            return true;
        }
        st = waitfor(c->pid, r->tmo);
        if (st < 0) {
            failmsg(r, "the backend did not exit");
            killwait(c->pid);
            c->pid = -1;
            return false;
        }
        c->pid = -1;
        if (!strcmp(op, "exit")) {
            int want = s->nargs ? atoi(s->arg[0]) : 0;

            if (!WIFEXITED(st) || WEXITSTATUS(st) != want) {
                failmsg(r, "the backend %s %d",
                        WIFEXITED(st) ? "exited with status" : "was killed by signal",
                        WIFEXITED(st) ? WEXITSTATUS(st) : WTERMSIG(st));
                return false;
            }
        }
        return true;
    }
    failmsg(r, "step %s not handled", op);
    return false;
}

/* --- running and reporting ----------------------------------------------- */

static void rmtree(const char *path) {
    DIR *d = opendir(path);
    struct dirent *e;
    char sub[PATH_MAX];
    struct stat st;

    if (d) {
        while ((e = readdir(d)) != NULL) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
                continue;
            snprintf(sub, sizeof(sub), "%s/%s", path, e->d_name);
            if (lstat(sub, &st) == 0 && S_ISDIR(st.st_mode))
                rmtree(sub);
            else
                unlink(sub);
        }
        closedir(d);
    }
    rmdir(path);
}

static char origdir[PATH_MAX];

/* A fresh directory for a run, made current. */
static bool begin(run *r, const session *se, bool daemon) {
    const char *tmp = getenv("TMPDIR");

    memset(r, 0, sizeof(*r));
    r->se = se;
    r->tmo = se->timeout_ms;
    r->daemon = daemon;
    r->dpid = -1;
    r->listenfd = -1;
    snprintf(r->viaaddr, sizeof(r->viaaddr), "127.0.0.1");
    for (int i = 0; i < MAXCLIENTS; ++i)
        r->conn[i].pid = -1;
    snprintf(r->dir, sizeof(r->dir), "%s/xuproto.XXXXXX", tmp && *tmp ? tmp : "/tmp");
    if (mkdtemp(r->dir) == NULL || chdir(r->dir) < 0) {
        printf("%s:%d: ERROR: temporary directory: %s\n", datafile, se->line, strerror(errno));
        ++errors;
        return false;
    }
    return true;
}

static void end(run *r) {
    const char *keep = getenv("XU_PROTO_KEEP");

    killall(r);
    closeall(r);
    if (r->listenfd >= 0)
        close(r->listenfd);
    if (chdir(origdir) < 0)
        perror(origdir);
    if (keep && *keep)
        printf("    (kept %s)\n", r->dir);
    else
        rmtree(r->dir);
}

static void dumperrlog(const run *r) {
    char path[PATH_MAX + 32], line[512];
    FILE *f;
    long n = 0, from;

    snprintf(path, sizeof(path), "%s/backenderror", r->dir);
    if ((f = fopen(path, "r")) == NULL)
        return;
    while (fgets(line, sizeof(line), f))
        ++n;
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return;
    }
    from = n > 15 ? n - 15 : 0;
    printf("    backenderror%s:\n", from ? " (its last 15 lines)" : "");
    for (n = 0; fgets(line, sizeof(line), f); ++n)
        if (n >= from)
            printf("      %s", line);
    fclose(f);
}

static const char *servername(bool daemon) {
    return daemon ? "daemon" : "backend";
}

/* Count and report the outcome of one case. */
static void outcome(const run *r, int line, const char *xfail, const char *text, bool ok,
                    bool skipped, const char *skipwhy) {
    const char *what;

    ++ncases;
    if (skipped) {
        ++nskip;
        printf("%s:%d: SKIP (%s, %s): %s\n", datafile, line, servername(r->daemon), skipwhy, text);
        return;
    }
    if (ok && !xfail) {
        ++npass;
        return;
    }
    if (ok) {
        ++nxpass;
        what = "XPASS";
    }
    else if (xfail) {
        ++nxfail;
        what = "XFAIL";
    }
    else {
        ++nfail;
        what = "FAIL";
    }
    printf("%s:%d: %s (%s)", datafile, line, what, servername(r->daemon));
    if (xfail)
        printf(" [%s]", xfail);
    printf(": %s", text);
    if (!ok && r->msg[0])
        printf("\n    -> %s", r->msg);
    printf("\n");
    if (!ok && !xfail)
        dumperrlog(r);
}

static void runsession(const session *se, bool daemon) {
    run r;
    int i, stopped = 0;
    char stopwhy[sizeof(r.msg)] = "";

    if (!begin(&r, se, daemon))
        return;
    if (daemon && se->needsipv6 && !ipv6loopback()) {
        stopped = se->line;
        snprintf(stopwhy, sizeof(stopwhy), "this machine cannot bind ::1");
    }
    else if (daemon && !se->nostart && !startdaemon(&r, 0)) {
        printf("%s:%d: FAIL (daemon): %s\n    -> %s\n", datafile, se->line, se->text, r.msg);
        ++ncases;
        ++nfail;
        dumperrlog(&r);
        stopped = se->line;
    }
    for (i = se->first; i < se->first + se->count; ++i) {
        const step *s = &steps[i];
        char why[sizeof(r.msg)];
        bool ok;

        if (s->skip)
            continue;
        if (stopped) {
            if (stopwhy[0])
                snprintf(why, sizeof(why), "%s", stopwhy);
            else
                snprintf(why, sizeof(why), "the session stopped at line %d", stopped);
            outcome(&r, s->line, s->xfail, s->text, false, true, why);
            continue;
        }
        r.msg[0] = '\0';
        r.tmo = s->timeout_ms ? s->timeout_ms : se->timeout_ms;
        ok = runstep(&r, s);
        if (!ok && r.skiprest) {
            /* the machine cannot do what the session needs: SKIP, not FAIL */
            snprintf(stopwhy, sizeof(stopwhy), "%s", r.msg);
            outcome(&r, s->line, s->xfail, s->text, false, true, stopwhy);
            stopped = s->line;
            continue;
        }
        outcome(&r, s->line, s->xfail, s->text, ok, false, NULL);
        if (!ok)
            stopped = s->line; /* the connections' state is unknown */
    }
    end(&r);
}

/* --- recover blocks: kill and recover ------------------------------------- */

/* The replies of the probes, joined (each framed again, so that they cannot
   run together). */
typedef struct {
    char *p;
    size_t n;
    bool valid;
    long us; /* for a step's reply: the longest the step took, microseconds */
} state;

static void appendbytes(state *st, const char *p, size_t n) {
    char head[32];
    int hn = snprintf(head, sizeof(head), "%zu:", n);

    st->p = realloc(st->p, st->n + (size_t)hn + n + 1);
    if (st->p == NULL)
        exit(2);
    memcpy(st->p + st->n, head, (size_t)hn);
    memcpy(st->p + st->n + hn, p, n);
    st->n += (size_t)hn + n;
}

/* The bytes a step or probe puts on the wire (the tokens were already
   checked by checkrecover()): the request framed "LENGTH:"; for an upload,
   the request and then its body, framed "LENGTH/SIZE:". */
static bytes reqbytes(const step *s) {
    bytes b, body, all;
    char err[128], head[64];
    int hn;

    if (!decode(s->arg[0], &b, err, sizeof(err)))
        exit(2);
    if (!strcmp(s->op, "upload")) {
        if (!decode(s->arg[1], &body, err, sizeof(err)))
            exit(2);
        hn = snprintf(head, sizeof(head), "%zu/%zu:", b.n, body.n);
    }
    else {
        body.p = NULL;
        body.n = 0;
        hn = snprintf(head, sizeof(head), "%zu:", b.n);
    }
    all.prefix = all.any = false;
    all.n = (size_t)hn + b.n + body.n;
    all.p = malloc(all.n + 1);
    if (all.p == NULL)
        exit(2);
    memcpy(all.p, head, (size_t)hn);
    memcpy(all.p + hn, b.p, b.n);
    if (body.n)
        memcpy(all.p + hn + b.n, body.p, body.n);
    free(b.p);
    free(body.p);
    return all;
}

/* Run steps [0, k) of the block on client A, checking each reply against
   REPLIES (and recording it there when not yet known). */
static bool runsteps(run *r, const step *st, int k, state *replies) {
    int i;

    for (i = 0; i < k; ++i) {
        bytes b = reqbytes(&st[i]);
        const char *got = NULL;
        size_t n = 0;
        long long t0 = nowus();
        int rc = febe_write(&r->conn[0], b.p, b.n, r->tmo);

        free(b.p);
        if (rc == 0)
            rc = febe_reply(&r->conn[0], &got, &n, r->tmo);
        if (nowus() - t0 > replies[i].us)
            replies[i].us = (long)(nowus() - t0); /* < r->tmo * 1000 */
        if (rc < 0) {
            failmsg(r, "step %d (line %d): %s", i + 1, st[i].line, febe_strerror(rc));
            return false;
        }
        if (!replies[i].valid) {
            replies[i].p = malloc(n + 1);
            if (replies[i].p == NULL)
                exit(2);
            memcpy(replies[i].p, got, n);
            replies[i].n = n;
            replies[i].valid = true;
        }
        else if (n != replies[i].n || memcmp(got, replies[i].p, n)) {
            failmsg(r, "step %d (line %d): got %s", i + 1, st[i].line, show(got, n));
            return false;
        }
    }
    return true;
}

/* Run the probes on a fresh client A; their replies into OUT. */
static bool probe(run *r, const step *pr, int np, state *out) {
    int i;

    out->p = NULL;
    out->n = 0;
    out->valid = false;
    if (!connectclient(r, 0) || !login(r, 0, NULL))
        return false;
    for (i = 0; i < np; ++i) {
        bytes b = reqbytes(&pr[i]);
        const char *got = NULL;
        size_t n = 0;
        int rc = febe_write(&r->conn[0], b.p, b.n, r->tmo);

        free(b.p);
        if (rc == 0)
            rc = febe_reply(&r->conn[0], &got, &n, r->tmo);
        if (rc < 0) {
            failmsg(r, "probe (line %d): %s", pr[i].line, febe_strerror(rc));
            return false;
        }
        appendbytes(out, got, n);
    }
    out->valid = true;
    return true;
}

/* Start the server (daemon) and client A. */
static bool startup(run *r) {
    if (r->daemon && !startdaemon(r, 0))
        return false;
    return connectclient(r, 0) && login(r, 0, NULL);
}

/* A clean stop: QUIT, then the backend exits; the daemon goes on. */
static bool quit(run *r) {
    int rc = febe_send(&r->conn[0], "16~", 3, r->tmo);
    const char *got;
    size_t n;

    if (rc == 0)
        rc = febe_reply(&r->conn[0], &got, &n, r->tmo);
    if (rc < 0) {
        failmsg(r, "QUIT: %s", febe_strerror(rc));
        return false;
    }
    febe_close(&r->conn[0]);
    r->used[0] = false;
    if (!r->daemon && waitfor(r->conn[0].pid, r->tmo) < 0) {
        failmsg(r, "the backend did not exit after QUIT");
        return false;
    }
    r->conn[0].pid = -1;
    return true;
}

static unsigned long nextrand(void) {
    seed = seed * 6364136223846793005UL + 1442695040888963407UL;
    return (unsigned long)(seed >> 33);
}

static void recoverblock(const session *se, bool daemon) {
    int ns = 0, np = 0, k, i;
    step stepv[256], probev[MAXPROBES];
    state *replies, *ref;
    run r;
    char text[256];

    for (i = se->first; i < se->first + se->count; ++i) {
        const step *s = &steps[i];

        if (s->skip)
            continue;
        if ((!strcmp(s->op, "step") || !strcmp(s->op, "upload")) &&
            ns < (int)(sizeof(stepv) / sizeof(stepv[0])))
            stepv[ns++] = *s;
        else if (!strcmp(s->op, "probe") && np < MAXPROBES)
            probev[np++] = *s;
    }
    int inflight = 0, infdone = 0; /* kills in a request that changes the probes */

    replies = calloc((size_t)ns + 1, sizeof(*replies));
    ref = calloc((size_t)ns + 1, sizeof(*ref));
    if (replies == NULL || ref == NULL)
        exit(2);

    /* The reference states: after k steps and a clean stop -- QUIT, and for
       the backend a new one -- the probes' replies on a fresh connection. */
    for (k = 0; k <= ns; ++k) {
        bool ok = begin(&r, se, daemon) && startup(&r) && runsteps(&r, stepv, k, replies) &&
                  quit(&r) && probe(&r, probev, np, &ref[k]);

        if (!ok) {
            snprintf(text, sizeof(text), "recover %s: the reference run of %d steps", se->name, k);
            outcome(&r, k ? stepv[k - 1].line : se->line, NULL, text, false, false, NULL);
            end(&r);
            goto done;
        }
        end(&r);
    }

    /* Killed after the reply to step k: the probes give the state after k
       steps.  Killed while step k + 1 runs -- sent, then a random wait of up
       to one and a half times the longest it took in the reference runs:
       after k or k + 1 steps, nothing between. */
    for (k = 0; k <= ns; ++k) {
        int jitter;

        for (jitter = 0; jitter < 2; ++jitter) {
            long us = 0;
            state got = {NULL, 0, false, 0};
            bool ok;
            int line = k ? stepv[k - 1].line : se->line;

            if (jitter && k == ns)
                break;
            if (jitter) {
                us = (long)(nextrand() % (unsigned long)(replies[k].us * 3 / 2 + 1));
                line = stepv[k].line;
                snprintf(text, sizeof(text), "recover %s: killed %ld us into step %d", se->name, us,
                         k + 1);
            }
            else
                snprintf(text, sizeof(text), "recover %s: killed after step %d", se->name, k);
            ok = begin(&r, se, daemon) && startup(&r) && runsteps(&r, stepv, k, replies);
            if (ok && jitter) {
                bytes b = reqbytes(&stepv[k]);

                ok = febe_write(&r.conn[0], b.p, b.n, r.tmo) == 0;
                free(b.p);
                if (!ok)
                    failmsg(&r, "sending step %d failed", k + 1);
                sleepus(us);
            }
            if (ok) {
                killall(&r);
                closeall(&r);
                ok = (!daemon || startdaemon(&r, 0)) && probe(&r, probev, np, &got);
            }
            if (ok) {
                bool before = got.n == ref[k].n && !memcmp(got.p, ref[k].p, got.n);
                bool after = jitter && got.n == ref[k + 1].n && !memcmp(got.p, ref[k + 1].p, got.n);

                if (jitter && ref[k].n != ref[k + 1].n) {
                    ++inflight;
                    infdone += !before;
                }
                if (!before && !after) {
                    ok = false;
                    failmsg(&r, "the state after the restart is neither that after %d steps%s: %s",
                            k, jitter ? " nor after one more" : "", show(got.p, got.n));
                }
            }
            outcome(&r, line, NULL, text, ok, false, NULL);
            free(got.p);
            end(&r);
        }
    }
    printf("%s:%d: recover %s (%s): %d of %d kills during a change found it done\n", datafile,
           se->line, se->name, servername(daemon), infdone, inflight);
done:
    for (k = 0; k <= ns; ++k) {
        free(replies[k].p);
        free(ref[k].p);
    }
    free(replies);
    free(ref);
}

/* Every token of a recover block must decode. */
static void checktokens(void) {
    int i, a;

    for (i = 0; i < nsteps; ++i) {
        for (a = 0; a < steps[i].nargs; ++a) {
            bytes b;
            char err[128];

            if (!strcmp(steps[i].op, "errlog") || !strcmp(steps[i].op, "filesize") ||
                !strcmp(steps[i].op, "stats") || !strcmp(steps[i].op, "pause") ||
                !strcmp(steps[i].op, "silent") || !strcmp(steps[i].op, "signal") ||
                !strcmp(steps[i].op, "exited") || !strcmp(steps[i].op, "open") ||
                !strcmp(steps[i].op, "exit") || !strcmp(steps[i].op, "via") ||
                !strcmp(steps[i].op, "startfails") || !strcmp(steps[i].op, "listen") ||
                !strcmp(steps[i].op, "socketfile") || !strcmp(steps[i].op, "verify") ||
                !strcmp(steps[i].op, "cd") || !strcmp(steps[i].op, "noerrlog") ||
                !strcmp(steps[i].op, "backups") || !strcmp(steps[i].op, "partials") ||
                !strcmp(steps[i].op, "mkfile") || !strcmp(steps[i].op, "copy"))
                continue;
            if (!decode(steps[i].arg[a], &b, err, sizeof(err)))
                dataerror(steps[i].line, "%s", err);
            else
                free(b.p);
        }
        if ((!strcmp(steps[i].op, "pause") || !strcmp(steps[i].op, "silent")) &&
            parsesecs(steps[i].arg[0]) < 0)
            dataerror(steps[i].line, "bad seconds \"%s\"", steps[i].arg[0]);
    }
}

int main(int argc, char **argv) {
    const char *base, *s;
    int i;

    if (argc != 3) {
        fprintf(stderr, "usage: %s BUILD_DIR DATAFILE\n", argv[0]);
        return 2;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    if (getcwd(origdir, sizeof(origdir)) == NULL) {
        perror("getcwd");
        return 2;
    }
    {
        static char bd[PATH_MAX];

        if (realpath(argv[1], bd) == NULL) {
            perror(argv[1]);
            return 2;
        }
        builddir = bd;
    }
    datafile = argv[2];
    if (readdata() < 0)
        return 2;
    checktokens();
    s = getenv("XU_PROTO_SEED");
    seed = s && *s ? strtoul(s, NULL, 10) : (unsigned long)time(NULL) ^ (unsigned long)getpid();
    {
        unsigned long shown = seed;
        bool anyrecover = false;

        for (i = 0; i < nsessions; ++i)
            anyrecover |= sessions[i].recover && !sessions[i].skip;
        if (anyrecover)
            printf("%s: kill points with seed %lu (XU_PROTO_SEED=%lu repeats them)\n", datafile,
                   shown, shown);
    }
    if (!errors) {
        for (i = 0; i < nsessions; ++i) {
            const session *se = &sessions[i];
            int d;

            if (se->skip)
                continue;
            for (d = 0; d < 2; ++d) {
                if (!se->servers[d])
                    continue;
                if (se->recover)
                    recoverblock(se, d == 1);
                else
                    runsession(se, d == 1);
            }
        }
    }
    base = strrchr(datafile, '/');
    base = base ? base + 1 : datafile;
    printf(
        "%s (WORD_BITS=%d, NPLACES=%d): %d cases: %d passed, %d failed (%d expected [known bugs], %d "
        "unexpected), %d xpass, %d skipped",
        base, XU_WORD_BITS, XU_TUMBLER_PLACES, ncases, npass, nxfail + nfail, nxfail, nfail, nxpass,
        nskip);
    if (errors)
        printf(", %d data file error%s", errors, errors == 1 ? "" : "s");
    printf("\n");
    if (errors || nfail || nxpass)
        return 2;
    return nxfail ? 1 : 0;
}
