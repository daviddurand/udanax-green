/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/*
 * settings.c -- run-time configuration: defaults, a TOML-subset reader and
 * KEY=VALUE overrides (headers/settings.h).  Replaces .backendrc (rcfile.c),
 * whose only settings in use were the port and the two arena sizes.
 */
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include "xanadu.h"
#include "settings.h"
#include "reqlog.h"
#include "backup.h"
#include "port.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/un.h>

size_t crumbudget = 128000000; /* docs/storage.md 2.11 */
long long crummaxbytes = 0;
int crumlowwater = 98;
int portname = PORT;
int daemonmaxclients = 256;
int daemonlogintimeout = 30;
char daemonbind[DAEMONBINDMAX] = "127.0.0.1";
char daemonsocket[DAEMONSOCKETMAX];
char daemonsocketmode[DAEMONSOCKETMODEMAX] = "0600";
char storenode[STORENODEMAX];
bool unsafenosync = FALSE;
char statsfilename[STATSFILENAMEMAX];
int testmaxsons = 0;
int testinlinebytes = 0;
int testsegmentshift = 32;
char importdirectory[IMPORTDIRECTORYMAX];
long long importappendmax = 500LL << 20;
long long uploadmax = 64LL << 30;
bool testimportcopy = FALSE;
int testimportfault = 0;
long long logcheckpointrequests = 10000; /* docs/storage.md 2.13 */
long long logcheckpointbytes = 64LL << 20;
int logcheckpointidle = 5;
long long logrecordmax = 1LL << 20;
int restartmax = 5;
int restartwindow = 60;
long long testinternalerror = 0;
long long testinternalerrorat = 0;
char backupdirectory[BACKUPDIRECTORYMAX];
long long backupstepbytes = 8LL << 20;
bool testbackupcopy = FALSE;
long long testbackupfault = 0;

typedef enum { S_INT, S_BOOL, S_STRING } settingtype;

/* The largest crum budget: size_t, so with 64-bit addresses very large
   (1 TB here, as a sanity bound); with 32-bit addresses 2 GB. */
#if SIZE_MAX > 0xFFFFFFFFu
#define CRUMBUDGETMAX (1LL << 40)
#else
#define CRUMBUDGETMAX 2000000000LL
#endif

/* One setting: where it lives, its type, range and meaning.  The default is
   the variable's initial value. */
typedef struct {
    const char *key;
    settingtype type;
    void *var;
    int size; /* of an integer variable: sizeof */
    long long min, max;
    const char *description;
} setting;

static const setting settings[] =
    {
        {"memory.crum_budget", S_INT, &crumbudget, sizeof(crumbudget), 1024, CRUMBUDGETMAX,
         "bytes of crums (enfilade nodes in core) kept cached between requests; the grim reaper frees the rest after each request"},
        {"memory.crum_low_water", S_INT, &crumlowwater, sizeof(crumlowwater), 1, 100,
         "percent of crum_budget the grim reaper frees down to once the budget is exceeded (fewer, larger reaps)"},
        {"memory.crum_max", S_INT, &crummaxbytes, sizeof(crummaxbytes), 0, LLONG_MAX,
         "most bytes of crums (0: no limit); a request that needs more fails (it aborts once it has changed something)"},
        {"disk.unsafe_nosync", S_BOOL, &unsafenosync, sizeof(unsafenosync), 0, 0,
         "for benchmarks only: skip the syncs of enf.enf at each checkpoint (a crash of the machine may then lose or corrupt it)"},
        {"stats.file", S_STRING, statsfilename, sizeof(statsfilename), 0, 0,
         "write per-request counters and a summary at exit to this file, for benchmarks (tools/bench.py); empty: none"},
        {"import.directory", S_STRING, importdirectory, sizeof(importdirectory), 0, 0,
         "the directory the IMPORT and IMPORTDOCUMENT requests take files from, by name; empty: those requests are refused"},
        {"import.append_max", S_INT, &importappendmax, sizeof(importappendmax), 0, LLONG_MAX,
         "an imported file smaller than this many bytes is appended to the active segment, if it fits there; a larger one is cloned or copied into segments of its own"},
        {"upload.max", S_INT, &uploadmax, sizeof(uploadmax), 0, LLONG_MAX,
         "the largest body an UPLOAD or UPLOADDOCUMENT request may send, in bytes (0: uploads are refused); a larger one is read and discarded, and the request fails"},
        {"backup.directory", S_STRING, backupdirectory, sizeof(backupdirectory), 0, 0,
         "the directory backenddaemon makes a backup in when it gets SIGUSR1, as a new directory named by the time (UTC) and the checkpoint (relative: to the store directory); empty: SIGUSR1 is ignored"},
        {"backup.step_bytes", S_INT, &backupstepbytes, sizeof(backupstepbytes), NUMBYTESINLOAF,
         LLONG_MAX,
         "a backup copies at most about this many bytes between two rounds of requests, so that the clients are served meanwhile"},
        {"log.checkpoint_requests", S_INT, &logcheckpointrequests, sizeof(logcheckpointrequests), 1,
         LLONG_MAX,
         "checkpoint at the latest with this many changing requests since the last checkpoint (the rest are made durable by the request log); 1: a checkpoint for every changing request"},
        {"log.checkpoint_bytes", S_INT, &logcheckpointbytes, sizeof(logcheckpointbytes), 0,
         LLONG_MAX,
         "checkpoint instead of appending a request to the log when the log would grow beyond this many bytes"},
        {"log.checkpoint_idle", S_INT, &logcheckpointidle, sizeof(logcheckpointidle), 0, 86400,
         "checkpoint once no request has come for this many seconds after a logged one (0: never for idleness)"},
        {"log.record_max", S_INT, &logrecordmax, sizeof(logrecordmax), 0, LLONG_MAX,
         "a changing request longer than this many bytes is checkpointed instead of logged, so that its text is not written twice"},
        {"restart.max", S_INT, &restartmax, sizeof(restartmax), 0, RESTARTMAXMAX,
         "after an internal error in a request, backend and backenddaemon restart the engine in-process (the store read again, the connections kept) at most this many times within restart.window seconds; one more ends the process (0: an internal error always does)"},
        {"restart.window", S_INT, &restartwindow, sizeof(restartwindow), 1, 86400,
         "the seconds over which restart.max counts restarts"},
        {"store.node", S_STRING, storenode, sizeof(storenode), 0, 0,
         "the node a new store makes its addresses under (default 1.1; its default account is NODE.0.1): one field, at most NPLACES - 9 non-zero numbers (1.7); read when enf.enf is made, and another node for an existing store is refused"},
        {"daemon.port", S_INT, &portname, sizeof(portname), 1, 65535,
         "TCP port backenddaemon listens on (at daemon.bind)"},
        {"daemon.bind", S_STRING, daemonbind, sizeof(daemonbind), 0, 0,
         "the numeric IPv4 or IPv6 address backenddaemon listens on, with daemon.port: 127.0.0.1 or ::1 for this machine only, 0.0.0.0 or :: for every interface (there is no authentication: anyone who can reach it can act as any account); empty: no TCP"},
        {"daemon.socket", S_STRING, daemonsocket, sizeof(daemonsocket), 0, 0,
         "the path of a Unix-domain socket backenddaemon also listens on (relative: to the store directory), with the permissions of daemon.socket_mode; empty: none"},
        {"daemon.socket_mode", S_STRING, daemonsocketmode, sizeof(daemonsocketmode), 0, 0,
         "the permissions of daemon.socket, in octal: who may connect (write permission); \"0600\" the daemon's user only, \"0660\" its group too"},
        {"daemon.max_clients", S_INT, &daemonmaxclients, sizeof(daemonmaxclients), 1, 65535,
         "most client connections backenddaemon serves at once; one more is accepted and closed at once"},
        {"daemon.login_timeout", S_INT, &daemonlogintimeout, sizeof(daemonlogintimeout), 0, 86400,
         "seconds a new connection has for its handshake and login (XACCOUNT) before backenddaemon closes it (0: no limit)"},
        {"test.max_sons", S_INT, &testmaxsons, sizeof(testmaxsons), 0, 65535,
         "for tests only: a crum with more sons than this is split, as one whose sons do not fit a loaf is, so that small documents make deep trees (0: no limit; else at least 3)"},
        {"test.segment_shift", S_INT, &testsegmentshift, sizeof(testsegmentshift), 4, 40,
         "for tests only: a new store's segments take 2^this bytes of content each (32, 4 GiB, unless a test needs them to fill up)"},
        {"test.import_copy", S_BOOL, &testimportcopy, sizeof(testimportcopy), 0, 0,
         "for tests only: an imported file that gets segments of its own is copied, never cloned"},
        {"test.import_fault", S_INT, &testimportfault, sizeof(testimportfault), 0, 3,
         "for tests only: an import fails as if 1: its file could not be opened, 2: read, 3: stored (a full disk); 0: no fault"},
        {"test.backup_copy", S_BOOL, &testbackupcopy, sizeof(testbackupcopy), 0, 0,
         "for tests only: a backup copies segment files, never clones them (it still links those an earlier backup has)"},
        {"test.backup_fault", S_INT, &testbackupfault, sizeof(testbackupfault), 0, LLONG_MAX,
         "for tests only: the Nth write, link, clone, sync or rename of a backup fails as on a full disk (0: none)"},
        {"test.backup_write_limit", S_INT, &backupwritelimit, sizeof(backupwritelimit), -1, XU_INT_MAX, "for tests only: after this many more writes, links, clones, syncs and renames of a backup the process ends at once (exit status 1), as in a crash (-1: never)"},
        {"test.log_write_limit", S_INT, &logwritelimit, sizeof(logwritelimit), -1, XU_INT_MAX,
         "for tests only: after this many more appends and syncs of the request log the process ends at once (exit status 1), as in a crash (-1: never)"},
        {"test.internal_error", S_INT, &testinternalerror, sizeof(testinternalerror), -1, LLONG_MAX,
         "for tests only: the Nth request of the process (counted from 1) has an internal error at test.internal_error_at (-1: every request; 0: none)"},
        {"test.internal_error_at", S_INT, &testinternalerrorat, sizeof(testinternalerrorat), -3,
         LLONG_MAX,
         "for tests only: where test.internal_error strikes: N >= 0 at the request's (N+1)th change to the enfilades; -1 once it is durable (logged or checkpointed); -2 once its reply is out; -3 at the first block its checkpoint writes"},
        {"test.inline_bytes", S_INT, &testinlinebytes, sizeof(testinlinebytes), 0, INLINEAPEXBYTES,
         "for tests only: a POOM's apex node is kept inline in its orgl crum when the record takes at most this many bytes, instead of the built-in limit (0: the built-in limit; 1: never inline)"},
};
#define NSETTINGS ((int)(sizeof(settings) / sizeof(settings[0])))

static bool fail(char *errbuf, size_t errsize, const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(errbuf, errsize, fmt, ap);
    va_end(ap);
    return FALSE;
}

static const setting *findsetting(const char *key) {
    int i;

    for (i = 0; i < NSETTINGS; ++i) {
        if (!strcmp(settings[i].key, key))
            return &settings[i];
    }
    return NULL;
}

/* Parse a TOML value at *pp (leading blanks skipped) into the setting s;
   *pp is left after it.  bare: a string may also be unquoted (for -o). */
static bool parsevalue(const setting *s, const char **pp, bool bare, char *errbuf, size_t errsize) {
    const char *p = *pp;
    long long v = 0;
    bool neg = FALSE, digits = FALSE;

    while (*p == ' ' || *p == '\t')
        ++p;
    switch (s->type) {
        case S_INT:
            if (*p == '+' || *p == '-')
                neg = *p++ == '-';
            for (; isdigit((unsigned char)*p) ||
                   (*p == '_' && digits && isdigit((unsigned char)p[1]));
                 ++p) {
                if (*p == '_')
                    continue;
                if (v > (LLONG_MAX - (*p - '0')) / 10)
                    return fail(errbuf, errsize, "%s: number too large", s->key);
                v = v * 10 + (*p - '0');
                digits = TRUE;
            }
            if (!digits)
                return fail(errbuf, errsize, "%s: expected an integer", s->key);
            if (neg)
                v = -v;
            if (v < s->min || v > s->max)
                return fail(errbuf, errsize, "%s: %lld is outside %lld..%lld", s->key, v, s->min,
                            s->max);
            if (s->size == 8) {
                int64_t v64 = (int64_t)v;
                memcpy(s->var, &v64, sizeof(v64));
            }
            else if (s->size == 4) {
                int32_t v32 = (int32_t)v;
                memcpy(s->var, &v32, sizeof(v32));
            }
            else
                return fail(errbuf, errsize, "%s: unsupported integer size", s->key);
            break;
        case S_BOOL:
            if (!strncmp(p, "true", 4))
                *(bool *)s->var = TRUE, p += 4;
            else if (!strncmp(p, "false", 5))
                *(bool *)s->var = FALSE, p += 5;
            else
                return fail(errbuf, errsize, "%s: expected true or false", s->key);
            break;
        case S_STRING: {
            char *out = (char *)s->var;
            int n = 0;

            if (*p != '"' && !bare)
                return fail(errbuf, errsize, "%s: expected a \"string\"", s->key);
            if (*p == '"') {
                for (++p; *p && *p != '"'; ++p) {
                    char c = *p;
                    if (c == '\\') {
                        c = *++p;
                        c = c == 'n' ? '\n' : c == 't' ? '\t' : c;
                        if (!c)
                            break;
                    }
                    if (n + 1 >= s->size)
                        return fail(errbuf, errsize, "%s: string too long", s->key);
                    out[n++] = c;
                }
                if (*p != '"')
                    return fail(errbuf, errsize, "%s: unterminated string", s->key);
                ++p;
            }
            else {
                for (; *p && *p != ' ' && *p != '\t'; ++p) {
                    if (n + 1 >= s->size)
                        return fail(errbuf, errsize, "%s: string too long", s->key);
                    out[n++] = *p;
                }
            }
            out[n] = '\0';
            break;
        }
    }
    *pp = p;
    return TRUE;
}

static bool iskeychar(int c) {
    return isalnum(c) || c == '_' || c == '-';
}

bool settingsset(const char *assignment, char *errbuf, size_t errsize) {
    char key[128];
    const char *eq = strchr(assignment, '='), *p;
    const setting *s;
    size_t n;

    if (!eq || eq == assignment)
        return fail(errbuf, errsize, "expected KEY=VALUE, got \"%s\"", assignment);
    for (n = (size_t)(eq - assignment); n > 0 && (assignment[n - 1] == ' '); --n)
        ;
    if (n >= sizeof(key))
        return fail(errbuf, errsize, "key too long");
    memcpy(key, assignment, n);
    key[n] = '\0';
    if (!(s = findsetting(key)))
        return fail(errbuf, errsize, "unknown setting \"%s\" (settings: -o help)", key);
    p = eq + 1;
    if (!parsevalue(s, &p, TRUE, errbuf, errsize))
        return FALSE;
    while (*p == ' ' || *p == '\t')
        ++p;
    if (*p)
        return fail(errbuf, errsize, "%s: unexpected \"%s\" after the value", key, p);
    return TRUE;
}

bool settingsreadfile(const char *path, char *errbuf, size_t errsize) {
    FILE *f;
    char line[1024], table[128] = "", key[256];
    const char *name = path ? path : SETTINGSFILENAME;
    const setting *s;
    int lineno = 0;
    char msg[400];

    if (!(f = fopen(name, "r"))) {
        if (!path && errno == ENOENT)
            return TRUE; /* no ./xanadu.toml: the defaults */
        return fail(errbuf, errsize, "%s: %s", name, strerror(errno));
    }
    while (fgets(line, sizeof(line), f)) {
        char *p = line, *k;
        size_t n;

        ++lineno;
        if (!strchr(line, '\n') && !feof(f)) {
            fclose(f);
            return fail(errbuf, errsize, "%s:%d: line too long", name, lineno);
        }
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p == '#' || *p == '\n' || *p == '\r' || !*p)
            continue;
        if (*p == '[') {
            for (k = ++p; iskeychar((unsigned char)*p) || *p == '.'; ++p)
                ;
            n = (size_t)(p - k);
            if (*p != ']' || n == 0 || n >= sizeof(table)) {
                fclose(f);
                return fail(errbuf, errsize, "%s:%d: bad [table]", name, lineno);
            }
            memcpy(table, k, n);
            table[n] = '\0';
            ++p;
        }
        else {
            for (k = p; iskeychar((unsigned char)*p); ++p)
                ;
            n = (size_t)(p - k);
            if (n == 0 || strlen(table) + n + 2 > sizeof(key)) {
                fclose(f);
                return fail(errbuf, errsize, "%s:%d: expected KEY = VALUE", name, lineno);
            }
            snprintf(key, sizeof(key), "%s%s%.*s", table, *table ? "." : "", (int)n, k);
            while (*p == ' ' || *p == '\t')
                ++p;
            if (*p++ != '=') {
                fclose(f);
                return fail(errbuf, errsize, "%s:%d: expected KEY = VALUE", name, lineno);
            }
            if (!(s = findsetting(key))) {
                fclose(f);
                return fail(errbuf, errsize, "%s:%d: unknown setting \"%s\"", name, lineno, key);
            }
            if (!parsevalue(s, (const char **)&p, FALSE, msg, sizeof(msg))) {
                fclose(f);
                return fail(errbuf, errsize, "%s:%d: %s", name, lineno, msg);
            }
        }
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
            ++p;
        if (*p && *p != '#') {
            fclose(f);
            return fail(errbuf, errsize, "%s:%d: unexpected \"%.40s\"", name, lineno, p);
        }
    }
    fclose(f);
    return TRUE;
}

/* daemon.socket_mode: octal digits, at most 0777. */
bool parsesocketmode(const char *text, int *mode) {
    int m = 0;
    const char *p;

    for (p = text; *p >= '0' && *p <= '7' && m <= 0777; ++p)
        m = m * 8 + (*p - '0');
    if (p == text || *p || m > 0777)
        return FALSE;
    *mode = m;
    return TRUE;
}

/* store.node: numbers separated by dots, each at most XU_INT_MAX, making a
   valid node (isvalidnode(), tumble.c). */
bool parsenode(const char *text, tumbler *node) {
    const char *p = text;
    int n = 0;

    tumblerclear(node);
    for (;;) {
        unsigned long long d = 0;
        const char *start = p;

        for (; *p >= '0' && *p <= '9' && d <= (unsigned long long)XU_INT_MAX; ++p)
            d = d * 10 + (unsigned long long)(*p - '0');
        if (p == start || d > (unsigned long long)XU_INT_MAX || n >= NPLACES)
            return FALSE;
        if (!tumblersetdigit(node, n++, (tdigit)d)) /* at most XU_INT_MAX: checked */
            return FALSE;                           /* too many digits with one of 2^32 or more */
        if (*p == '\0')
            break;
        if (*p++ != '.')
            return FALSE;
    }
    return isvalidnode(node);
}

bool settingscheck(char *errbuf, size_t errsize) {
    unsigned char addr[sizeof(struct in6_addr)];
    int mode;
    tumbler node;

    if (testmaxsons > 0 && testmaxsons < 3)
        return fail(errbuf, errsize, "test.max_sons (%d) must be 0 or at least 3", testmaxsons);
    if (crummaxbytes && (unsigned long long)crummaxbytes < (unsigned long long)crumbudget)
        return fail(errbuf, errsize,
                    "memory.crum_max (%lld) is smaller than memory.crum_budget (%lld)",
                    crummaxbytes, (long long)crumbudget);
    if (daemonbind[0] && inet_pton(AF_INET, daemonbind, addr) != 1 &&
        inet_pton(AF_INET6, daemonbind, addr) != 1)
        return fail(errbuf, errsize, "daemon.bind (\"%s\") is not a numeric IPv4 or IPv6 address",
                    daemonbind);
    if (!daemonbind[0] && !daemonsocket[0])
        return fail(errbuf, errsize,
                    "daemon.bind and daemon.socket are both empty: the daemon would not listen");
    if (strlen(daemonsocket) >= sizeof(((struct sockaddr_un *)0)->sun_path))
        return fail(errbuf, errsize, "daemon.socket is too long for a socket address (%zu bytes)",
                    sizeof(((struct sockaddr_un *)0)->sun_path) - 1);
    if (!parsesocketmode(daemonsocketmode, &mode))
        return fail(errbuf, errsize, "daemon.socket_mode (\"%s\") is not an octal mode up to 0777",
                    daemonsocketmode);
    if (storenode[0] && !parsenode(storenode, &node))
        return fail(errbuf, errsize,
                    "store.node (\"%s\") is not a node address: one field (1.7), of at most %d "
                    "non-zero numbers",
                    storenode, NODEMAXDIGITS);
    return TRUE;
}

void settingsprint(FILE *f) {
    int i;
    const char *table = "", *dot;
    size_t tablelen = 0;

    for (i = 0; i < NSETTINGS; ++i) {
        const setting *s = &settings[i];
        size_t tl;

        dot = strchr(s->key, '.');
        tl = (size_t)(dot - s->key);
        /* Fixed: table was the whole key ("memory.crum_budget") and was
           compared as if it were the table name, so every key got its own
           "[memory]" header -- a table defined twice, which TOML forbids.
           table is the key of the setting that started the current table,
           and tablelen the length of that table's name. */
        if (tablelen != tl || strncmp(table, s->key, tl)) {
            fprintf(f, "%s[%.*s]\n", i ? "\n" : "", (int)tl, s->key);
            table = s->key;
            tablelen = tl;
        }
        fprintf(f, "# %s\n%s = ", s->description, dot + 1);
        switch (s->type) {
            case S_INT: {
                int64_t v64 = 0;
                int32_t v32 = 0;

                if (s->size == 8)
                    memcpy(&v64, s->var, sizeof(v64));
                else {
                    memcpy(&v32, s->var, sizeof(v32));
                    v64 = v32;
                }
                fprintf(f, "%lld\n", (long long)v64);
                break;
            }
            case S_BOOL:
                fprintf(f, "%s\n", *(bool *)s->var ? "true" : "false");
                break;
            case S_STRING:
                fprintf(f, "\"%s\"\n", (char *)s->var);
                break;
        }
    }
}

void settingsload(const char *file, char **overrides, int noverrides) {
    char msg[600];
    int i;

    if (!settingsreadfile(file, msg, sizeof(msg))) {
        fprintf(stderr, "configuration: %s\n", msg);
        exit(2);
    }
    for (i = 0; i < noverrides; ++i) {
        if (!strcmp(overrides[i], "help")) {
            settingsprint(stdout);
            exit(0);
        }
        if (!settingsset(overrides[i], msg, sizeof(msg))) {
            fprintf(stderr, "configuration: -o %s\n", msg);
            exit(2);
        }
    }
    if (!settingscheck(msg, sizeof(msg))) {
        fprintf(stderr, "configuration: %s\n", msg);
        exit(2);
    }
}
