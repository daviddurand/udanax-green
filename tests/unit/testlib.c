/*
 * testlib.c -- data-file reader, case runner and reporting for the unit-test
 * drivers.  See testlib.h and tests/unit/README.md.
 */
/* mkdtemp() is POSIX 2008, but macOS hides it under _XOPEN_SOURCE=700. */
#define _DARWIN_C_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <dirent.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "testlib.h"

#define MAXTOKENS 32
#define MSGSIZE 400

typedef struct {
    int line;    /* line number in the data file */
    char *text;  /* the case as written (comment stripped) */
    char *words; /* the copy of the line that tokens and xfail point into */
    char *tokens[MAXTOKENS];
    int ntokens; /* tokens after the prefixes; tokens[0] is the op */
    const tl_op *op;
    const char *xfail; /* reference given with "xfail", or NULL */
    bool expect_abort; /* last token is "abort", or "abort" and a message */
    char *abortmsg;    /* the message its stderr must have, or NULL */
    bool skip;         /* not for this word size */
    const char *error; /* malformed case: why */
} step;

typedef struct {
    int first, count; /* steps[first .. first+count-1] */
    int line;         /* line of the "scenario" keyword, or of the case */
    const char *name; /* scenario name or NULL for a single case */
    char *words;      /* the copy of the line that name points into */
    bool skip;
} unit;

/* What a child reports to the parent through a pipe. */
enum { REC_BEGIN = 1, REC_END = 2 };
typedef struct {
    int kind;
    int step;
    int ok;
    char msg[MSGSIZE];
} record;

static const char *datafile;
static step *steps;
static int nsteps, stepcap;
static unit *units;
static int nunits, unitcap;

static int npass, nfail, nxfail, nxpass, nskip;

/* In the child: message for the step being run. */
static char curmsg[MSGSIZE];

void tl_fail(const char *fmt, ...) {
    va_list ap;
    size_t len = strlen(curmsg);

    if (len && len < sizeof(curmsg) - 3) {
        strcat(curmsg, "; ");
        len += 2;
    }
    va_start(ap, fmt);
    vsnprintf(curmsg + len, sizeof(curmsg) - len, fmt, ap);
    va_end(ap);
}

const char *tl_lastmessage(void) {
    return curmsg;
}

void tl_clearmessage(void) {
    curmsg[0] = '\0';
}

/* ------------------------------------------------------------------ */
/* Parsing helpers                                                     */
/* ------------------------------------------------------------------ */

static bool parse_ull(const char *s, unsigned long long *v, const char **end) {
    char *e;
    int base = 10;

    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        base = 16;
    if (!isdigit((unsigned char)*s))
        return FALSE;
    errno = 0;
    *v = strtoull(s, &e, base);
    if (errno || e == s)
        return FALSE;
    if (end)
        *end = e;
    else if (*e)
        return FALSE;
    return TRUE;
}

bool tl_parse_uint(const char *s, UINT *v) {
    unsigned long long x;

    if (!parse_ull(s, &x, NULL) || x > XU_UINT_MAX) {
        tl_fail("bad unsigned number '%s'", s);
        return FALSE;
    }
    *v = (UINT)x;
    return TRUE;
}

bool tl_parse_u64(const char *s, uint64_t *v) {
    unsigned long long x;

    if (!parse_ull(s, &x, NULL) || x > UINT64_MAX) {
        tl_fail("bad unsigned 64-bit number '%s'", s);
        return FALSE;
    }
    *v = (uint64_t)x;
    return TRUE;
}

bool tl_parse_int(const char *s, INT *v) {
    unsigned long long x;
    bool neg = (*s == '-');

    if (!parse_ull(s + neg, &x, NULL) ||
        x > (neg ? (unsigned long long)XU_INT_MAX + 1 : (unsigned long long)XU_INT_MAX)) {
        tl_fail("bad number '%s'", s);
        return FALSE;
    }
    *v = neg ? (INT)(-(long long)(x - 1) - 1) : (INT)x;
    return TRUE;
}

bool tl_parse_bool(const char *s, bool *v) {
    if (!strcmp(s, "true") || !strcmp(s, "yes") || !strcmp(s, "1")) {
        *v = TRUE;
        return TRUE;
    }
    if (!strcmp(s, "false") || !strcmp(s, "no") || !strcmp(s, "0")) {
        *v = FALSE;
        return TRUE;
    }
    tl_fail("bad boolean '%s'", s);
    return FALSE;
}

int tl_parse_hex(const char *s, unsigned char *buf, int max) {
    int n = 0, hi = -1, d;

    for (; *s; ++s) {
        if (*s == '.' || *s == ':' || *s == '-')
            continue;
        if (!isxdigit((unsigned char)*s))
            goto bad;
        d = isdigit((unsigned char)*s) ? *s - '0' : tolower((unsigned char)*s) - 'a' + 10;
        if (hi < 0) {
            hi = d;
        }
        else {
            if (n >= max)
                goto bad;
            buf[n++] = (unsigned char)(hi << 4 | d);
            hi = -1;
        }
    }
    if (hi >= 0)
        goto bad;
    return n;
bad:
    tl_fail("bad hex bytes '%s'", s);
    return -1;
}

const char *tl_fmt_hex(const unsigned char *buf, int n, char *out, size_t size) {
    size_t len = 0;
    int i;

    out[0] = '\0';
    for (i = 0; i < n && len + 3 < size; ++i)
        len += (size_t)snprintf(out + len, size - len, "%02x", buf[i]);
    return out;
}

/* The role prefixes of tumblers (TODO 7): "ia:", ...; "none:" is
   ROLE_NONE, written to say that a result has no role; "r<N>:" is role
   N, any byte. */
static const struct {
    const char *name;
    unsigned role;
} roleprefixes[] = {{"none", ROLE_NONE},       {"i", ROLE_I}, {"ia", ROLE_IA},
                    {"id", ROLE_ID},           {"v", ROLE_V}, {"vp", ROLE_VP},
                    {"vd", ROLE_VD},           {"s", ROLE_S}, {"sk", ROLE_SK},
                    {"sd", ROLE_SD},           {"k", ROLE_K}, {"dk", ROLE_DK},
                    {"kd", ROLE_K | ROLE_DISP}};

/* The length of s's role prefix ("ia:"), 0 if it has none; its role in
   *role. */
static size_t roleprefix(const char *s, unsigned *role) {
    size_t n = strspn(s, "abcdefghijklmnopqrstuvwxyz0123456789"), i;
    unsigned long r;
    char *e;

    if (n == 0 || s[n] != ':' || s[0] < 'a' || s[0] > 'z')
        return 0;
    if (s[0] == 'r' && n > 1) {
        r = strtoul(s + 1, &e, 10);
        if (e != s + n || r > UCHAR_MAX)
            return 0;
        *role = (unsigned)r;
        return n + 1;
    }
    for (i = 0; i < sizeof(roleprefixes) / sizeof(roleprefixes[0]); ++i)
        if (strlen(roleprefixes[i].name) == n && !strncmp(s, roleprefixes[i].name, n)) {
            *role = roleprefixes[i].role;
            return n + 1;
        }
    return 0;
}

bool tl_parse_role(const char *s, unsigned *role) {
    char b[16];

    if (strlen(s) + 2 > sizeof(b))
        return FALSE;
    snprintf(b, sizeof(b), "%s:", s);
    if (roleprefix(b, role) == strlen(b))
        return TRUE;
    tl_fail("bad role '%s'", s);
    return FALSE;
}

bool tl_tumbler_has_role(const char *s) {
    unsigned role;

    return roleprefix(s, &role) > 0;
}

bool tl_parse_tumbler(const char *s, tumbler *t) {
    const char *p = s, *e;
    unsigned long long x;
    long ex;
    char *ee;
    int n = 0;
    bool raw = FALSE;
    unsigned role = ROLE_NONE;

    tumblerclear(t);
    p += roleprefix(p, &role);
    if (*p == '-') {
        t->sign = 1;
        ++p;
    }
    if (*p == '@') {
        raw = TRUE;
        errno = 0;
        ex = strtol(p + 1, &ee, 10);
        if (errno || ee == p + 1 || *ee != ':' || ex < SHRT_MIN || ex > SHRT_MAX)
            goto bad;
        t->exp = (short)ex;
        p = ee + 1;
    }
    for (;;) {
        if (!parse_ull(p, &x, &e) || x > XU_UINT_MAX)
            goto bad;
        if (!raw && n == 0 && x == 0) {
            --t->exp; /* leading zero digit */
        }
        else {
            if (!tumblersetdigit(t, n++, (tdigit)x)) /* too many digits */
                goto bad;
        }
        p = e;
        if (*p == '\0')
            break;
        if (*p++ != '.')
            goto bad;
    }
    if (!raw && n == 0)
        t->exp = 0;                /* all zeros: the zero tumbler */
    t->role = (unsigned char)role; /* at most UCHAR_MAX: roleprefix() */
    return TRUE;
bad:
    tl_fail("bad tumbler '%s'", s);
    return FALSE;
}

const char *tl_fmt_tumbler(const tumbler *t, char *buf, size_t size) {
    size_t len = 0;
    int i, n;
    bool zero, raw;

    n = (int)tumblerrawdigits(t); /* the digits that can be read */
    zero = n == 0;
    raw = zero ? t->exp != 0 : (tumblerdigit(t, 0) == 0 || t->exp > 0);
    buf[0] = '\0';
    if (t->role != ROLE_NONE) {
        size_t r;

        for (r = 1; r < sizeof(roleprefixes) / sizeof(roleprefixes[0]); ++r)
            if (roleprefixes[r].role == t->role)
                break;
        if (r < sizeof(roleprefixes) / sizeof(roleprefixes[0]))
            len += (size_t)snprintf(buf + len, size - len, "%s:", roleprefixes[r].name);
        else
            len += (size_t)snprintf(buf + len, size - len, "r%d:", t->role);
    }
    if (t->sign)
        len += (size_t)snprintf(buf + len, size - len, "-");
    if (raw) {
        len += (size_t)snprintf(buf + len, size - len, "@%d:", t->exp);
    }
    else {
        for (i = t->exp; i < 0 && len < size; ++i)
            len += (size_t)snprintf(buf + len, size - len, "0.");
    }
    for (i = 0; (i < n || i == 0) && len < size; ++i)
        len += (size_t)snprintf(buf + len, size - len, "%s%" XU_PRIu, i ? "." : "",
                                tumblerdigit(t, i));
    /* a digit count that disagrees with the digits (TODO 69, 9) */
    if ((n != t->ndigits || (n > 0 && tumblerdigit(t, n - 1) == 0)) && len < size)
        snprintf(buf + len, size - len, " [digit count %d]", t->ndigits);
    return buf;
}

const char *tl_fmt_value(const tumbler *t, char *buf, size_t size) {
    tumbler v = *t;

    v.role = ROLE_NONE;
    return tl_fmt_tumbler(&v, buf, size);
}

bool tl_tumbler_same(const tumbler *a, const tumbler *b) {
    int i;

    if (a->sign != b->sign || a->exp != b->exp || a->ndigits != b->ndigits || a->wide != b->wide ||
        a->role != b->role)
        return FALSE;
    for (i = 0; i < a->ndigits; ++i)
        if (tumblerdigit(a, i) != tumblerdigit(b, i))
            return FALSE;
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* Reading the data file                                               */
/* ------------------------------------------------------------------ */

static void *xrealloc(void *p, size_t n) {
    p = realloc(p, n);
    if (!p) {
        perror("realloc");
        exit(2);
    }
    return p;
}

static char *xstrdup(const char *s) {
    char *d = xrealloc(NULL, strlen(s) + 1);
    strcpy(d, s);
    return d;
}

/* The n words at w, joined by single spaces. */
static char *joinwords(char **w, int n) {
    size_t size = 1;
    char *s;
    int i;

    for (i = 0; i < n; ++i)
        size += strlen(w[i]) + 1;
    if (!(s = malloc(size))) {
        perror("malloc");
        exit(2);
    }
    s[0] = '\0';
    for (i = 0; i < n; ++i) {
        if (i)
            strcat(s, " ");
        strcat(s, w[i]);
    }
    return s;
}

static step *newstep(int line, const char *text) {
    step *s;

    if (nsteps == stepcap) {
        stepcap = stepcap ? 2 * stepcap : 256;
        steps = xrealloc(steps, (size_t)stepcap * sizeof(*steps));
    }
    s = &steps[nsteps++];
    memset(s, 0, sizeof(*s));
    s->line = line;
    s->text = xstrdup(text);
    return s;
}

static unit *newunit(int line, int first, const char *name) {
    unit *u;

    if (nunits == unitcap) {
        unitcap = unitcap ? 2 * unitcap : 256;
        units = xrealloc(units, (size_t)unitcap * sizeof(*units));
    }
    u = &units[nunits++];
    memset(u, 0, sizeof(*u));
    u->line = line;
    u->first = first;
    u->name = name;
    return u;
}

static int wordbits_ok(const char *tok, bool *skip) {
    if (!strcmp(tok, "w32")) {
        *skip |= XU_WORD_BITS != 32;
        return 1;
    }
    if (!strcmp(tok, "w64")) {
        *skip |= XU_WORD_BITS != 64;
        return 1;
    }
    if (!strcmp(tok, "a32") || !strcmp(tok, "a64")) {
        *skip |= (int)(sizeof(void *) * 8) != (tok[1] == '3' ? 32 : 64);
        return 1;
    }
    /* pN: only when tumblers hold N digits (NPLACES) */
    if (tok[0] == 'p' && isdigit((unsigned char)tok[1]) &&
        strspn(tok + 1, "0123456789") == strlen(tok + 1)) {
        *skip |= atoi(tok + 1) != NPLACES;
        return 1;
    }
    return 0;
}

static int readdata(const char *path, const tl_op *ops) {
    FILE *f;
    char *buf = NULL, *p, *tok[MAXTOKENS + 1];
    size_t cap = 0;
    ssize_t len;
    int line = 0, ntok, i, errors = 0;
    unit *scen = NULL;

    if (!(f = fopen(path, "r"))) {
        perror(path);
        return -1;
    }
    while (getline(&buf, &cap, f) >= 0) {
        ++line;
        if ((p = strchr(buf, '#')))
            *p = '\0';
        len = (ssize_t)strlen(buf);
        while (len > 0 && isspace((unsigned char)buf[len - 1]))
            buf[--len] = '\0';
        for (p = buf; isspace((unsigned char)*p); ++p)
            ;
        if (!*p)
            continue;
        {
            char *text = xstrdup(p), *save = NULL;
            bool skip = FALSE, toomany = FALSE;
            const char *xfail = NULL;
            int t = 0;

            ntok = 0;
            for (p = strtok_r(text, " \t", &save); p; p = strtok_r(NULL, " \t", &save)) {
                if (ntok == MAXTOKENS)
                    toomany = TRUE;
                else
                    tok[ntok++] = p;
            }
            /* prefixes */
            while (t < ntok) {
                if (wordbits_ok(tok[t], &skip)) {
                    ++t;
                }
                else if (!strcmp(tok[t], "xfail") && t + 1 < ntok) {
                    xfail = tok[t + 1];
                    t += 2;
                }
                else {
                    break;
                }
            }
            if (t < ntok && !strcmp(tok[t], "scenario")) {
                if (scen) {
                    fprintf(stderr, "%s:%d: nested scenario\n", path, line);
                    ++errors;
                }
                scen = newunit(line, nsteps, t + 1 < ntok ? tok[t + 1] : "?");
                scen->words = text;
                scen->skip = skip;
                continue;
            }
            if (t < ntok && !strcmp(tok[t], "end") && t + 1 == ntok) {
                free(text);
                if (!scen) {
                    fprintf(stderr, "%s:%d: 'end' outside a scenario\n", path, line);
                    ++errors;
                }
                else {
                    scen->count = nsteps - scen->first;
                    scen = NULL;
                }
                continue;
            }
            {
                step *s = newstep(line, buf + (size_t)(strspn(buf, " \t")));
                s->words = text;
                s->skip = skip || (scen && scen->skip);
                s->xfail = xfail;
                s->ntokens = ntok - t;
                for (i = 0; i < s->ntokens; ++i)
                    s->tokens[i] = tok[t + i];
                if (toomany)
                    s->error = "too many tokens";
                else if (s->ntokens == 0)
                    s->error = "no operation";
                else {
                    for (i = 0; ops[i].name && strcmp(ops[i].name, s->tokens[0]); ++i)
                        ;
                    if (!ops[i].name) {
                        s->error = "unknown operation";
                    }
                    else {
                        int nargs = s->ntokens - 1;
                        s->op = &ops[i];
                        s->expect_abort =
                            nargs >= ops[i].nin + 1 && !strcmp(s->tokens[1 + ops[i].nin], "abort");
                        if (s->expect_abort && nargs > ops[i].nin + 1)
                            s->abortmsg =
                                joinwords(s->tokens + 2 + ops[i].nin, nargs - ops[i].nin - 1);
                        if (!s->expect_abort && nargs != ops[i].nin + ops[i].nout)
                            s->error = "wrong number of arguments";
                    }
                }
                if (!scen)
                    newunit(line, nsteps - 1, NULL)->count = 1;
            }
        }
    }
    if (scen) {
        fprintf(stderr, "%s:%d: scenario '%s' has no 'end'\n", path, scen->line, scen->name);
        ++errors;
        scen->count = nsteps - scen->first;
    }
    free(buf);
    fclose(f);
    return errors;
}

/* ------------------------------------------------------------------ */
/* Running                                                             */
/* ------------------------------------------------------------------ */

static void sendrec(int fd, int kind, int stepno, int ok) {
    record r;
    const char *p = (const char *)&r;
    size_t left = sizeof(r);
    ssize_t n;

    memset(&r, 0, sizeof(r));
    r.kind = kind;
    r.step = stepno;
    r.ok = ok;
    if (kind == REC_END)
        snprintf(r.msg, sizeof(r.msg), "%s", curmsg);
    while (left > 0) {
        n = write(fd, p, left);
        if (n <= 0) {
            if (n < 0 && errno == EINTR)
                continue;
            _exit(3);
        }
        p += n;
        left -= (size_t)n;
    }
}

/* Run steps[from..to-1] (one segment of a unit) in this child process. */
static void runchild(int from, int to, int fd, void (*setup)(void)) {
    struct rlimit nocore = {0, 0};
    int i;

    setrlimit(RLIMIT_CORE, &nocore);
    signal(SIGPIPE, SIG_DFL);
    if (setup)
        setup();
    for (i = from; i < to; ++i) {
        step *s = &steps[i];
        bool ok;

        if (s->skip || s->error)
            continue;
        curmsg[0] = '\0';
        sendrec(fd, REC_BEGIN, i, 0);
        if (s->expect_abort) {
            static char *noexpect[MAXTOKENS];
            (void)s->op->fn(s->tokens + 1, noexpect);
            tl_fail("expected abort, but the operation returned");
            ok = FALSE;
        }
        else {
            ok = s->op->fn(s->tokens + 1, s->tokens + 1 + s->op->nin);
        }
        fflush(stdout);
        sendrec(fd, REC_END, i, ok);
    }
    fflush(stdout);
    _exit(0);
}

/* End of the segment of a unit that starts at steps[from]: just after the
   first step whose op ends the process, or the end of the unit. */
static int segmentend(const unit *u, int from) {
    int to;

    for (to = from; to < u->first + u->count; ++to) {
        if (!steps[to].skip && !steps[to].error && steps[to].op->endsprocess)
            return to + 1;
    }
    return to;
}

static void report(const step *s, const char *what, const char *msg) {
    printf("%s:%d: %s", datafile, s->line, what);
    if (s->xfail)
        printf(" [%s]", s->xfail);
    printf(": %s", s->text);
    if (msg && *msg)
        printf("\n    -> %s", msg);
    printf("\n");
}

static void describe_status(int status, char *buf, size_t size) {
    if (WIFSIGNALED(status)) {
        int sig = WTERMSIG(status);
        snprintf(buf, size, "killed by signal %d%s", sig,
                 sig == SIGABRT   ? " (SIGABRT)"
                 : sig == SIGSEGV ? " (SIGSEGV)"
                 : sig == SIGBUS  ? " (SIGBUS)"
                                  : "");
    }
    else {
        snprintf(buf, size, "exited with status %d", WEXITSTATUS(status));
    }
}

/* Does the child's stderr (errf) contain msg? */
static bool stderrhas(FILE *errf, const char *msg) {
    char line[1024];
    bool found = FALSE;

    fflush(errf);
    if (fseek(errf, 0, SEEK_SET) != 0)
        return FALSE;
    while (!found && fgets(line, sizeof(line), errf))
        found = strstr(line, msg) != NULL;
    fseek(errf, 0, SEEK_END);
    return found;
}

static void dumpstderr(FILE *errf) {
    char line[512];
    int n = 0;
    const char *all = getenv("XU_TEST_STDERR"); /* "all": no limit */
    int limit = all && !strcmp(all, "all") ? -1 : 30;

    fflush(errf);
    if (fseek(errf, 0, SEEK_SET) != 0)
        return;
    while (fgets(line, sizeof(line), errf)) {
        if (++n > limit && limit >= 0) {
            printf("    | ...\n");
            break;
        }
        printf("    | %s%s", line, strchr(line, '\n') ? "" : "\n");
    }
}

static void removetree(const char *dir) {
    DIR *d = opendir(dir);
    struct dirent *e;
    struct stat st;
    char path[1024];

    if (d) {
        while ((e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
                continue;
            snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
            if (lstat(path, &st) == 0 && S_ISDIR(st.st_mode))
                removetree(path);
            else
                unlink(path);
        }
        closedir(d);
    }
    rmdir(dir);
}

static int rununit(const unit *u, bool use_tmpdir, void (*setup)(void)) {
    enum { NOTRUN, STARTED, DONE };
    int from, to;
    int state[u->count + 1], okv[u->count + 1];
    char *msgs[u->count + 1];
    char tmpl[512], how[100];
    const char *tmpdir;
    int pfd[2], status, i, unitfail = 0, crashed = -1, runnable = 0;
    FILE *errf;
    pid_t pid;
    record r;

    for (i = 0; i < u->count; ++i) {
        step *s = &steps[u->first + i];
        state[i] = NOTRUN;
        okv[i] = 0;
        msgs[i] = NULL;
        if (s->error) {
            report(s, "FAIL", s->error);
            ++nfail;
            ++unitfail;
        }
        else if (s->skip) {
            ++nskip;
        }
        else {
            ++runnable;
        }
    }
    if (!runnable)
        return unitfail;

    tmpl[0] = '\0';
    if (use_tmpdir) {
        tmpdir = getenv("TMPDIR");
        snprintf(tmpl, sizeof(tmpl), "%s/xuunit.XXXXXX", tmpdir && *tmpdir ? tmpdir : "/tmp");
        if (!mkdtemp(tmpl)) {
            perror("mkdtemp");
            exit(2);
        }
    }
    if (!(errf = tmpfile())) {
        perror("tmpfile");
        exit(2);
    }
    /* One child process per segment (see segmentend()); the next segment
       runs only if this one's child exited normally having run every step. */
    for (from = u->first;; from = to) {
        to = segmentend(u, from);
        if (pipe(pfd) < 0) {
            perror("pipe");
            exit(2);
        }
        fflush(stdout);
        fflush(stderr);
        pid = fork();
        if (pid < 0) {
            perror("fork");
            exit(2);
        }
        if (pid == 0) {
            close(pfd[0]);
            dup2(fileno(errf), 2);
            if (use_tmpdir && chdir(tmpl) < 0)
                _exit(4);
            runchild(from, to, pfd[1], setup);
        }
        close(pfd[1]);
        for (;;) {
            size_t got = 0;
            ssize_t n;
            while (got < sizeof(r)) {
                n = read(pfd[0], (char *)&r + got, sizeof(r) - got);
                if (n < 0 && errno == EINTR)
                    continue;
                if (n <= 0)
                    break;
                got += (size_t)n;
            }
            if (got < sizeof(r))
                break;
            i = r.step - u->first;
            if (i < 0 || i >= u->count)
                continue;
            if (r.kind == REC_BEGIN) {
                state[i] = STARTED;
            }
            else {
                state[i] = DONE;
                okv[i] = r.ok;
                r.msg[sizeof(r.msg) - 1] = '\0';
                free(msgs[i]); /* a step reported twice keeps its last report */
                msgs[i] = xstrdup(r.msg);
            }
        }
        close(pfd[0]);
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
            ;
        /* A step that ends the process may end it with a simulated crash. */
        if (WIFEXITED(status) && WEXITSTATUS(status) == TL_CRASH_EXIT && to > from &&
            !steps[to - 1].skip && !steps[to - 1].error && steps[to - 1].op->endsprocess &&
            state[to - 1 - u->first] == STARTED) {
            state[to - 1 - u->first] = DONE;
            okv[to - 1 - u->first] = 1;
            free(msgs[to - 1 - u->first]);
            msgs[to - 1 - u->first] = xstrdup("");
            status = 0;
        }
        if (to >= u->first + u->count || !(WIFEXITED(status) && WEXITSTATUS(status) == 0))
            break;
        for (i = from; i < to; ++i) {
            if (!steps[i].skip && !steps[i].error && state[i - u->first] != DONE)
                break;
        }
        if (i < to || !okv[to - 1 - u->first]) /* a step not run, or the restart failed */
            break;
    }
    describe_status(status, how, sizeof(how));

    for (i = 0; i < u->count; ++i) {
        step *s = &steps[u->first + i];
        if (s->error || s->skip) {
            free(msgs[i]);
            continue;
        }
        if (state[i] == DONE) {
            if (okv[i] && !s->xfail) {
                ++npass;
            }
            else if (okv[i]) {
                report(s, "XPASS", "case is marked xfail but passed");
                ++nxpass;
                ++unitfail;
            }
            else if (s->xfail) {
                report(s, "XFAIL", msgs[i]);
                ++nxfail;
            }
            else {
                report(s, "FAIL", msgs[i]);
                ++nfail;
                ++unitfail;
            }
        }
        else if (state[i] == STARTED) {
            crashed = i;
            if (s->expect_abort && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT &&
                s->abortmsg && !stderrhas(errf, s->abortmsg)) {
                char m[600];
                snprintf(m, sizeof(m), "aborted, but without the message \"%s\"", s->abortmsg);
                if (s->xfail) {
                    report(s, "XFAIL", m);
                    ++nxfail;
                }
                else {
                    report(s, "FAIL", m);
                    ++nfail;
                    ++unitfail;
                }
            }
            else if (s->expect_abort && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT) {
                if (s->xfail) {
                    report(s, "XPASS", "case is marked xfail but passed (aborted as expected)");
                    ++nxpass;
                    ++unitfail;
                }
                else {
                    ++npass;
                }
            }
            else if (s->xfail) {
                report(s, "XFAIL", how);
                ++nxfail;
            }
            else {
                char m[200];
                snprintf(m, sizeof(m), "%s%s", how, s->expect_abort ? " (expected SIGABRT)" : "");
                report(s, "FAIL", m);
                ++nfail;
                ++unitfail;
            }
        }
        else { /* NOTRUN */
            if (crashed >= 0 && steps[u->first + crashed].xfail) {
                printf("%s:%d: SKIP (scenario stopped by xfail at line %d): %s\n", datafile,
                       s->line, steps[u->first + crashed].line, s->text);
                ++nskip;
            }
            else {
                char m[200];
                if (crashed >= 0)
                    snprintf(m, sizeof(m), "not run: the scenario stopped at line %d",
                             steps[u->first + crashed].line);
                else
                    snprintf(m, sizeof(m), "not run: child %s", how);
                report(s, "FAIL", m);
                ++nfail;
                ++unitfail;
            }
        }
        free(msgs[i]);
    }
    if (unitfail || (crashed < 0 && !(WIFEXITED(status) && WEXITSTATUS(status) == 0))) {
        if (!unitfail) {
            printf("%s:%d: FAIL: child %s after the last step\n", datafile, u->line, how);
            ++nfail;
            ++unitfail;
        }
        dumpstderr(errf);
    }
    fclose(errf);
    if (use_tmpdir)
        removetree(tmpl);
    return unitfail;
}

int tl_main(int argc, char **argv, const tl_op *ops, bool use_tmpdir, void (*setup)(void)) {
    const char *base;
    int errors, i;

    if (argc != 2) {
        fprintf(stderr, "usage: %s DATAFILE\n", argv[0]);
        return TL_EXIT_UNEXPECTED;
    }
    datafile = argv[1];
    errors = readdata(datafile, ops);
    if (errors < 0)
        return TL_EXIT_UNEXPECTED;
    for (i = 0; i < nunits; ++i)
        rununit(&units[i], use_tmpdir, setup);
    base = strrchr(datafile, '/');
    base = base ? base + 1 : datafile;
    printf(
        "%s (WORD_BITS=%d, NPLACES=%d): %d cases: %d passed, %d failed (%d expected [known bugs], %d "
        "unexpected), %d xpass, %d skipped",
        base, XU_WORD_BITS, NPLACES, nsteps, npass, nxfail + nfail, nxfail, nfail, nxpass, nskip);
    if (errors)
        printf(", %d data file error%s", errors, errors == 1 ? "" : "s");
    printf("\n");
    /*
     * Success means "no bugs detected": 0 only if every case passed; 1 if
     * the only failures are expected ones (xfail: known bugs); 2 if anything
     * unexpected happened (FAIL, XPASS, a malformed data file).
     */
    if (errors || nfail || nxpass)
        return TL_EXIT_UNEXPECTED;
    return nxfail ? TL_EXIT_KNOWN_BUGS : TL_EXIT_OK;
}
