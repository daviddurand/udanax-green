/*
 * xufe.c -- an interactive front end that speaks FEBE (protocol 2) to
 * backend (started on pipes) or backenddaemon (over TCP): pick a request by
 * its mnemonic, name or number, give its arguments on the line or answer
 * prompts for them, and see the framed request and reply and the reply
 * decoded.  For trying requests by hand and exploring a store.
 *
 * It links no engine code: the connection is src/febeclient.c, the
 * requests' names, mnemonics and argument and reply shapes are
 * src/requestinfo.c.  The notation (help notation) writes tumblers as
 * people do, 1.1.0.1.0.1; xufe converts them to the protocol's form.  When
 * its input is not a terminal it echoes each line after its prompt, so
 * that a script's output reads as a session (tests/xufe/).  Usage and
 * notation: docs/xufe.md.
 */
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <editline/readline.h>

#include "febeclient.h"
#include "requestinfo.h"
#include "requests.h"

#define MAXDIGITS 64       /* digits of a tumbler xufe handles (NPLACES is at most 32) */
#define MAXTOKENS 64       /* tokens of a line or a {group} */
#define SHOWFRAME 200      /* bytes of a framed request or reply shown */
#define SHOWTEXT 4096      /* bytes of a failure message shown (texts are shown whole) */
#define BODYCHUNK 65536    /* bytes of an upload's body sent at a time */
#define HANDSHAKE_MS 10000 /* the time limit of the handshake */

/* ---------------------------------------------------------------- state */

static febeconn conn;
static int timeout_ms = 60000; /* -t: the time limit of each reply */
static bool interactive;       /* the input is a terminal (readline) */
static bool showframes = true; /* frames on|off, -q */
static bool rawbytes;          /* -r: show bytes with no escapes at all */

/* A tumbler as a list of digits, trailing zeros dropped (0 has none). */
typedef struct {
    int n;
    long long d[MAXDIGITS];
} tumbler;

static tumbler base; /* the session's base address, as BASE last answered */
static bool hasbase;
static tumbler lastaddress; /* $: the last address a reply gave */
static bool haslast;

/* A growing byte buffer. */
typedef struct {
    char *p;
    size_t n, cap;
} buffer;

static void bufmem(buffer *b, const void *p, size_t n) {
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 256;

        while (cap < b->n + n + 1)
            cap *= 2;
        b->p = realloc(b->p, cap);
        if (b->p == NULL) {
            perror("xufe");
            exit(1);
        }
        b->cap = cap;
    }
    memcpy(b->p + b->n, p, n);
    b->n += n;
    b->p[b->n] = '\0';
}

static void bufstr(buffer *b, const char *s) {
    bufmem(b, s, strlen(s));
}

static void bufnum(buffer *b, long long v) {
    char s[32];

    snprintf(s, sizeof s, "%lld~", v);
    bufstr(b, s);
}

/* An argument's error: the message, and the command is not sent. */
static char errmsg[512];

static bool fail(const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(errmsg, sizeof errmsg, fmt, ap);
    va_end(ap);
    return false;
}

/* ------------------------------------------------------------- tumblers */

static void tumblerprint(FILE *f, const tumbler *t) {
    int i;

    if (t->n == 0) {
        fputs("0", f);
        return;
    }
    for (i = 0; i < t->n; ++i)
        fprintf(f, "%s%lld", i ? "." : "", t->d[i]);
}

/* The protocol's form: the leading zeros, then ".digit" for each further
   digit, then "~"; 0 is "0~". */
static void tumblerencode(buffer *b, const tumbler *t) {
    char s[32];
    int z, i;

    for (z = 0; z < t->n && t->d[z] == 0; ++z)
        ;
    if (z == t->n) {
        bufstr(b, "0~");
        return;
    }
    snprintf(s, sizeof s, "%d", z);
    bufstr(b, s);
    for (i = z; i < t->n; ++i) {
        snprintf(s, sizeof s, ".%lld", t->d[i]);
        bufstr(b, s);
    }
    bufstr(b, "~");
}

static void tumblertrim(tumbler *t) {
    while (t->n > 0 && t->d[t->n - 1] == 0)
        t->n--;
}

/* Digits "D.D.D" from S up to END into T after its digits; false (and
   errmsg) if malformed. */
static bool digitsparse(const char *s, const char *end, tumbler *t) {
    for (;;) {
        long long v = 0;
        const char *start = s;

        while (s < end && isdigit((unsigned char)*s)) {
            int d = *s++ - '0';

            if (v > (LLONG_MAX - d) / 10)
                return fail("a digit larger than %lld", LLONG_MAX);
            v = v * 10 + d;
        }
        if (s == start)
            return fail("a tumbler is digits separated by dots: 1.1.0.1");
        if (t->n == MAXDIGITS)
            return fail("more than %d digits", MAXDIGITS);
        t->d[t->n++] = v;
        if (s == end)
            return true;
        if (*s++ != '.' || s == end)
            return fail("a tumbler is digits separated by dots: 1.1.0.1");
    }
}

/* A tumbler written as people do, "1.1.0.1"; 0 is "0". */
static bool tumblerparse(const char *s, const char *end, tumbler *t) {
    t->n = 0;
    if (!digitsparse(s, end, t))
        return false;
    tumblertrim(t);
    return true;
}

/* An I-address: a tumbler, "$" (the last address replied) or a relative
   address, "+" and ".digit" for each digit to append to the base.  *REL is
   set for a relative address, which is sent as typed (the backend resolves
   it), and T is then what it resolves to with the base xufe knows (n = -1
   if none). */
static bool addressparse(const char *s, const char *end, tumbler *t, bool *rel) {
    *rel = false;
    if (end - s == 1 && *s == '$') {
        if (!haslast)
            return fail("$: no address replied yet");
        *t = lastaddress;
        return true;
    }
    if (s < end && *s == '+') {
        *rel = true;
        if (!hasbase) {
            t->n = -1;
            /* still check the syntax */
            if (end - s > 1) {
                tumbler dummy = {0};

                if (s[1] != '.' || !digitsparse(s + 2, end, &dummy))
                    return fail("a relative address is + and .digit for each digit: +.0.1");
            }
            return true;
        }
        *t = base;
        if (end - s > 1 && (s[1] != '.' || !digitsparse(s + 2, end, t)))
            return fail("a relative address is + and .digit for each digit: +.0.1");
        tumblertrim(t);
        return true;
    }
    return tumblerparse(s, end, t);
}

static bool addressencode(buffer *b, const char *s, const char *end) {
    tumbler t;
    bool rel;

    if (!addressparse(s, end, &t, &rel))
        return false;
    if (rel) {
        bufmem(b, s, (size_t)(end - s));
        bufstr(b, "~");
    }
    else
        tumblerencode(b, &t);
    return true;
}

/* END - START, the width of a span from START to END (END excluded): zeros
   up to the first digit where they differ, the difference there, then the
   rest of END. */
static bool tumblerwidth(const tumbler *start, const tumbler *end, tumbler *w) {
    int i, n = start->n > end->n ? start->n : end->n;

    for (i = 0; i < n; ++i) {
        long long a = i < start->n ? start->d[i] : 0, e = i < end->n ? end->d[i] : 0;

        if (a == e)
            continue;
        if (e < a)
            break;
        w->n = 0;
        while (w->n < i)
            w->d[w->n++] = 0;
        w->d[w->n++] = e - a;
        for (++i; i < end->n; ++i)
            w->d[w->n++] = end->d[i];
        return true;
    }
    return fail("the end of a span must come after its start");
}

/* A span, START+WIDTH or START..END; ISADDRESS: the start is an I-address
   (relative addresses and $ allowed). */
static bool spanencode(buffer *b, const char *s, const char *end, bool isaddress) {
    const char *sep, *wstart;
    tumbler st, w;
    bool rel = false, dots;

    for (sep = s + 1; sep < end && *sep != '+' && !(*sep == '.' && sep + 1 < end && sep[1] == '.');
         ++sep)
        ;
    if (sep >= end)
        return fail("a span is START+WIDTH or START..END: 1.1+0.5, 1.1..1.6");
    dots = *sep == '.';
    wstart = sep + (dots ? 2 : 1);
    if (isaddress ? !addressparse(s, sep, &st, &rel) : !tumblerparse(s, sep, &st))
        return false;
    if (dots) {
        tumbler e;
        bool erel = false;

        if (isaddress ? !addressparse(wstart, end, &e, &erel) : !tumblerparse(wstart, end, &e))
            return false;
        if ((rel && st.n < 0) || (erel && e.n < 0))
            return fail("START..END with a relative address needs a base address");
        if (!tumblerwidth(&st, &e, &w))
            return false;
    }
    else if (!tumblerparse(wstart, end, &w))
        return false;
    if (rel) {
        bufmem(b, s, (size_t)(sep - s));
        bufstr(b, "~");
    }
    else
        tumblerencode(b, &st);
    tumblerencode(b, &w);
    return true;
}

/* -------------------------------------------------------------- tokens */

/* Split S into tokens: blanks separate them; "..." (with \ escapes) and
   {...} (nested, quotes inside) are one token each, kept with their
   quotes or braces.  Returns the count, or -1 (and errmsg). */
static int tokenizeinto(const char *s, char **tok, int max, int *n);

static void freetokens(char **tok, int n) {
    while (n > 0)
        free(tok[--n]);
}

static int tokenize(const char *s, char **tok, int max) {
    int n = 0;

    if (tokenizeinto(s, tok, max, &n) < 0) {
        freetokens(tok, n);
        return -1;
    }
    return n;
}

/* tokenize(): the tokens made are counted in *N, also when it fails. */
static int tokenizeinto(const char *s, char **tok, int max, int *np) {
    int n = 0;

    for (;;) {
        const char *start;

        *np = n;
        while (*s && isspace((unsigned char)*s))
            ++s;
        if (!*s)
            return n;
        start = s;
        if (*s == '"') {
            for (++s; *s && *s != '"'; ++s)
                if (*s == '\\' && s[1])
                    ++s;
            if (*s != '"')
                return fail("a \" without its end"), -1;
            ++s;
        }
        else if (*s == '{') {
            int depth = 0;

            for (; *s; ++s) {
                if (*s == '"') {
                    for (++s; *s && *s != '"'; ++s)
                        if (*s == '\\' && s[1])
                            ++s;
                    if (!*s)
                        break;
                }
                else if (*s == '{')
                    ++depth;
                else if (*s == '}' && --depth == 0)
                    break;
            }
            if (*s != '}')
                return fail("a { without its }"), -1;
            ++s;
        }
        else
            while (*s && !isspace((unsigned char)*s))
                ++s;
        if (n == max)
            return fail("more than %d items", max), -1;
        tok[n] = strndup(start, (size_t)(s - start));
        if (tok[n] == NULL) {
            perror("xufe");
            exit(1);
        }
        ++n;
    }
}

/* The items of a set argument: the tokens inside {...}, or the token
   itself. */
static int setitems(const char *arg, char **items) {
    size_t len = strlen(arg);

    if (arg[0] == '{') {
        char *inner = strndup(arg + 1, len - 2);
        int n;

        if (inner == NULL) {
            perror("xufe");
            exit(1);
        }
        n = tokenize(inner, items, MAXTOKENS);
        free(inner);
        return n;
    }
    items[0] = strdup(arg);
    if (items[0] == NULL) {
        perror("xufe");
        exit(1);
    }
    return 1;
}

/* --------------------------------------------------------------- texts */

/* The bytes of a text: "..." with escapes (\n \t \r \0 \\ \" \xHH), @FILE
   (the file's bytes), or any other token as it is. */
static bool textbytes(const char *arg, buffer *out) {
    if (arg[0] == '"') {
        const char *s = arg + 1, *end = arg + strlen(arg) - 1;

        while (s < end) {
            char c = *s++;

            if (c == '\\' && s < end) {
                c = *s++;
                switch (c) {
                    case 'n':
                        c = '\n';
                        break;
                    case 't':
                        c = '\t';
                        break;
                    case 'r':
                        c = '\r';
                        break;
                    case '0':
                        c = '\0';
                        break;
                    case 'x': {
                        int v = 0, k;

                        for (k = 0; k < 2 && s < end && isxdigit((unsigned char)*s); ++k, ++s)
                            v = v * 16 + (isdigit((unsigned char)*s)
                                              ? *s - '0'
                                              : tolower((unsigned char)*s) - 'a' + 10);
                        if (k == 0)
                            return fail("\\x needs hex digits");
                        c = (char)v; /* two hex digits: 0 to 255, a byte */
                        break;
                    }
                    default: /* \\, \", and any other character as itself */
                        break;
                }
            }
            bufmem(out, &c, 1);
        }
        return true;
    }
    if (arg[0] == '@') {
        FILE *f = fopen(arg + 1, "rb");
        char chunk[8192];
        size_t k;

        if (f == NULL)
            return fail("%s: %s", arg + 1, strerror(errno));
        do {
            k = fread(chunk, 1, sizeof chunk, f);
            if (k > 0)
                bufmem(out, chunk, k);
        }
        while (k == sizeof chunk);
        if (ferror(f)) {
            fclose(f);
            return fail("%s: %s", arg + 1, strerror(errno));
        }
        fclose(f);
        return true;
    }
    bufstr(out, arg);
    return true;
}

static bool textencode(buffer *b, const char *arg) {
    buffer t = {0};
    char s[32];

    if (!textbytes(arg, &t)) {
        free(t.p);
        return false;
    }
    snprintf(s, sizeof s, "t%zu~", t.n);
    bufstr(b, s);
    if (t.n)
        bufmem(b, t.p, t.n);
    free(t.p);
    return true;
}

/* ------------------------------------------------------------ arguments */

/* An enumeration's mnemonics, by value from FIRST. */
static const char *const opentypes[] = {"none", "read", "write", NULL};
static const char *const openmodes[] = {"only", "copyif", "copy", NULL};
static const char *const linkends[] = {"from", "to", "three", NULL};

static bool enumencode(buffer *b, const char *arg, const char *const *names, int first) {
    int i;
    char *e;
    long v;

    for (i = 0; names[i]; ++i)
        if (strcasecmp(arg, names[i]) == 0) {
            bufnum(b, first + i);
            return true;
        }
    v = strtol(arg, &e, 10);
    if (*arg && !*e && v >= first && v < first + i) {
        bufnum(b, v);
        return true;
    }
    return fail("one of %s|%s|%s (or %d to %d)", names[0], names[1], names[2], first,
                first + i - 1);
}

static bool specitemencode(buffer *b, const char *item) {
    const char *colon = strchr(item, ':'), *end = item + strlen(item), *s;
    int n = 0;
    buffer spans = {0};

    if (colon == NULL)
        return fail("%s: a V-spec is DOC:SPAN,... and an I-span i:SPAN", item);
    if (colon - item == 1 && (item[0] == 'i' || item[0] == 's')) {
        bufstr(b, "s~");
        return spanencode(b, colon + 1, end, true);
    }
    bufstr(b, "v~");
    if (!addressencode(b, item, colon))
        return false;
    for (s = colon + 1; s < end; ++n) {
        const char *comma = memchr(s, ',', (size_t)(end - s));

        if (comma == NULL)
            comma = end;
        if (!spanencode(&spans, s, comma, false)) {
            free(spans.p);
            return false;
        }
        s = comma < end ? comma + 1 : end;
    }
    bufnum(b, n);
    if (spans.n)
        bufmem(b, spans.p, spans.n);
    free(spans.p);
    return true;
}

/* A set argument: the count, then each item encoded by ENC. */
static bool setencode(buffer *b, const char *arg, bool (*enc)(buffer *, const char *)) {
    char *items[MAXTOKENS];
    int n = setitems(arg, items), i;
    bool ok = n >= 0;

    if (ok) {
        bufnum(b, n);
        for (i = 0; i < n && ok; ++i)
            ok = enc(b, items[i]);
        freetokens(items, n);
    }
    return ok;
}

static bool ispanencode(buffer *b, const char *item) {
    return spanencode(b, item, item + strlen(item), true);
}

static bool vaddrencode(buffer *b, const char *arg) {
    tumbler t;

    if (!tumblerparse(arg, arg + strlen(arg), &t))
        return false;
    tumblerencode(b, &t);
    return true;
}

/* Encode ARG, an argument of KIND (not XU_ARG_CUTS or XU_ARG_BODY). */
static bool argencode(buffer *b, xu_argkind kind, const char *arg) {
    char *e;
    long long v;

    switch (kind) {
        case XU_ARG_ADDRESS:
            return addressencode(b, arg, arg + strlen(arg));
        case XU_ARG_VADDRESS:
            return vaddrencode(b, arg);
        case XU_ARG_VSPAN:
            return spanencode(b, arg, arg + strlen(arg), false);
        case XU_ARG_SPECSET:
            return setencode(b, arg, specitemencode);
        case XU_ARG_ISPANSET:
            return setencode(b, arg, ispanencode);
        case XU_ARG_TEXTSET:
            return setencode(b, arg, textencode);
        case XU_ARG_TEXT:
            return textencode(b, arg);
        case XU_ARG_NUMBER:
            errno = 0;
            v = strtoll(arg, &e, 10);
            if (!*arg || *e || errno || v < 0)
                return fail("a number: digits");
            bufnum(b, v);
            return true;
        case XU_ARG_OPENTYPE:
            return enumencode(b, arg, opentypes, 0);
        case XU_ARG_OPENMODE:
            return enumencode(b, arg, openmodes, 1);
        case XU_ARG_LINKEND:
            return enumencode(b, arg, linkends, 1);
        default:
            return fail("(an argument xufe cannot encode)");
    }
}

/* How each kind is written, for help and the prompts. */
static const char *kindhint(xu_argkind kind) {
    switch (kind) {
        case XU_ARG_ADDRESS:
            return "an I-address: 1.1.0.1.0.1, +.0.1 (relative to the base), + (the base), "
                   "$ (the last address replied)";
        case XU_ARG_VADDRESS:
            return "a V-address: 1.1";
        case XU_ARG_VSPAN:
            return "a V-span: START+WIDTH or START..END (end excluded): 1.1+0.5, 1.1..1.6";
        case XU_ARG_SPECSET:
            return "a spec set: an item or {ITEM ...}; DOC:SPAN,SPAN... a V-spec, i:SPAN an "
                   "I-span; {} empty";
        case XU_ARG_ISPANSET:
            return "a set of I-spans: a span or {SPAN ...}; {} empty";
        case XU_ARG_TEXTSET:
            return "text: \"...\" (escapes \\n \\t \\xHH), @FILE, a word, or {TEXT ...}";
        case XU_ARG_TEXT:
            return "a name: a word or \"...\"";
        case XU_ARG_NUMBER:
            return "a number";
        case XU_ARG_OPENTYPE:
            return "none|read|write (0-2)";
        case XU_ARG_OPENMODE:
            return "only|copyif|copy (1-3): if it is open in a conflicting way, fail, or "
                   "open a new version; or always a new version";
        case XU_ARG_LINKEND:
            return "from|to|three (1-3)";
        case XU_ARG_CUTS:
            return "3 or 4 V-addresses: 1.1 1.7 1.12";
        case XU_ARG_BODY:
            return "the text sent as the body: @FILE (streamed) or \"...\"";
        default:
            return "";
    }
}

/* The default of an argument left off the line, which is not prompted for
   (NULL: prompt for it). */
static const char *argdefault(int request, const struct xu_requestarg *a) {
    if (a->kind == XU_ARG_OPENMODE)
        return "only";
    if (a->kind == XU_ARG_ISPANSET)
        return "{}";
    if (request == BASE)
        return "+";
    if (request == FINDNEXTNLINKSFROMTOTHREE && a->kind == XU_ARG_ADDRESS)
        return "0";
    return NULL;
}

/* -------------------------------------------------------------- input */

/* Read a line after PROMPT: readline on a terminal, else stdin, echoed
   after the prompt.  NULL at the end of the input.  The caller frees it. */
static char *readinput(const char *prompt) {
    char *line = NULL;
    size_t cap = 0;
    ssize_t n;

    if (interactive) {
        line = readline(prompt);
        if (line && *line)
            add_history(line);
        return line;
    }
    fputs(prompt, stdout);
    n = getline(&line, &cap, stdin);
    if (n < 0) {
        free(line);
        fputs("\n", stdout);
        return NULL;
    }
    if (n > 0 && line[n - 1] == '\n')
        line[--n] = '\0';
    fputs(line, stdout);
    fputs("\n", stdout);
    return line;
}

/* ----------------------------------------------------------- showing */

/* N bytes of P, at most MAX of them, then "..." and the count if there
   are more.  Content is taken to be UTF-8 or another 8-bit encoding:
   bytes 128-255 and whitespace are written as they are, so the terminal
   shows the text.  The other control bytes are escaped (\xHH), so that
   content cannot drive the terminal, and \\ (\" too if QUOTED); with -r
   (rawbytes) nothing is escaped.  A cut does not split a UTF-8
   sequence. */
static void showbytes(FILE *f, const char *p, size_t n, size_t max, bool quoted) {
    size_t i, stop = n < max ? n : max, back = 0;

    /* Back up over at most 3 continuation bytes (a sequence is at most 4
       bytes); anything longer is not UTF-8 and is cut where it falls. */
    while (stop < n && back < 3 && stop > back && ((unsigned char)p[stop - back] & 0xc0) == 0x80)
        ++back;
    if (stop < n && ((unsigned char)p[stop - back] & 0xc0) == 0xc0)
        stop -= back;
    for (i = 0; i < stop; ++i) {
        unsigned char c = (unsigned char)p[i];

        if (rawbytes || isspace(c) ||
            (c >= 0x20 && c != 0x7f && c != '\\' && !(quoted && c == '"')))
            fputc(c, f);
        else if (c == '\\' || c == '"')
            fprintf(f, "\\%c", c);
        else
            fprintf(f, "\\x%02x", c);
    }
    if (n > max)
        fprintf(f, "... (%zu bytes)", n);
}

/* A reply being decoded. */
typedef struct {
    const char *p, *end;
} cursor;

static bool rdnumber(cursor *c, long long *v) {
    const char *start = c->p;

    *v = 0;
    while (c->p < c->end && isdigit((unsigned char)*c->p)) {
        int d = *c->p++ - '0';

        if (*v > (LLONG_MAX - d) / 10)
            return false;
        *v = *v * 10 + d;
    }
    return c->p > start && c->p < c->end && *c->p++ == '~';
}

static bool rdtumbler(cursor *c, tumbler *t) {
    long long exp;

    t->n = 0;
    {
        const char *start = c->p;

        exp = 0;
        while (c->p < c->end && isdigit((unsigned char)*c->p)) {
            if (exp > MAXDIGITS)
                return false;
            exp = exp * 10 + (*c->p++ - '0');
        }
        if (c->p == start || exp > MAXDIGITS)
            return false;
    }
    while (t->n < exp)
        t->d[t->n++] = 0;
    while (c->p < c->end && *c->p == '.') {
        long long v = 0;
        const char *start = ++c->p;

        while (c->p < c->end && isdigit((unsigned char)*c->p)) {
            int d = *c->p++ - '0';

            if (v > (LLONG_MAX - d) / 10)
                return false;
            v = v * 10 + d;
        }
        if (c->p == start || t->n == MAXDIGITS)
            return false;
        t->d[t->n++] = v;
    }
    if (c->p >= c->end || *c->p++ != '~')
        return false;
    tumblertrim(t);
    return true;
}

static bool rdspan(cursor *c, FILE *f) {
    tumbler s, w;

    if (!rdtumbler(c, &s) || !rdtumbler(c, &w))
        return false;
    tumblerprint(f, &s);
    fputc('+', f);
    tumblerprint(f, &w);
    return true;
}

static void setlast(const tumbler *t) {
    lastaddress = *t;
    haslast = true;
}

/* An item set: a count, then text items, V-specs ("v~", a document and a
   set of V-spans), I-spans ("s~", a span) and addresses (a tumbler). */
static bool rditemset(cursor *c, const char *label) {
    long long n, i;

    if (!rdnumber(c, &n))
        return false;
    printf("  %s%s%lld item%s\n", label, *label ? " " : "", n, n == 1 ? "" : "s");
    for (i = 0; i < n; ++i) {
        printf("    ");
        if (c->p < c->end && *c->p == 't') {
            long long len;

            ++c->p;
            if (!rdnumber(c, &len) || len > c->end - c->p)
                return false;
            printf("text \"");
            showbytes(stdout, c->p, (size_t)len, SIZE_MAX, true);
            printf("\"\n");
            c->p += len;
        }
        else if (c->end - c->p >= 2 && c->p[0] == 's' && c->p[1] == '~') {
            c->p += 2;
            printf("i:");
            if (!rdspan(c, stdout))
                return false;
            printf("\n");
        }
        else if (c->end - c->p >= 2 && c->p[0] == 'v' && c->p[1] == '~') {
            tumbler doc;
            long long k, j;

            c->p += 2;
            if (!rdtumbler(c, &doc) || !rdnumber(c, &k))
                return false;
            tumblerprint(stdout, &doc);
            for (j = 0; j < k; ++j) {
                fputc(j ? ',' : ':', stdout);
                if (!rdspan(c, stdout))
                    return false;
            }
            printf("\n");
        }
        else {
            tumbler t;

            if (!rdtumbler(c, &t))
                return false;
            tumblerprint(stdout, &t);
            printf("\n");
            setlast(&t);
        }
    }
    return true;
}

/* Decode a success reply after its request number, by the request's reply
   shapes; false if it does not match them. */
static bool decode(const struct xu_requestinfo *r, int request, cursor *c) {
    static const char *const endnames[] = {"from-set:", "to-set:", "three-set:"};
    int k;

    if (r->reply[0] == XU_REPLY_END)
        printf("  ok\n");
    for (k = 0; k < XU_MAXREPLY && r->reply[k] != XU_REPLY_END; ++k) {
        tumbler t;
        long long n, i;

        switch (r->reply[k]) {
            case XU_REPLY_ADDRESS:
                if (!rdtumbler(c, &t))
                    return false;
                printf("  ");
                tumblerprint(stdout, &t);
                printf("\n");
                setlast(&t);
                if (request == BASE) {
                    base = t;
                    hasbase = t.n > 0;
                }
                break;
            case XU_REPLY_NUMBER:
                if (!rdnumber(c, &n))
                    return false;
                printf("  %lld\n", n);
                break;
            case XU_REPLY_SPAN:
                printf("  ");
                if (!rdspan(c, stdout))
                    return false;
                printf("\n");
                break;
            case XU_REPLY_SPANSET:
                if (!rdnumber(c, &n))
                    return false;
                printf("  {");
                for (i = 0; i < n; ++i) {
                    if (i)
                        printf(" ");
                    if (!rdspan(c, stdout))
                        return false;
                }
                printf("}\n");
                break;
            case XU_REPLY_ADDRESSES:
            case XU_REPLY_ITEMSET:
                if (!rditemset(c, request == RETRIEVEENDSETS ? endnames[k] : ""))
                    return false;
                break;
            case XU_REPLY_SPANPAIRS:
                if (!rdnumber(c, &n))
                    return false;
                printf("  %lld piece%s (in the first, in the second, width)\n", n,
                       n == 1 ? "" : "s");
                for (i = 0; i < n; ++i) {
                    tumbler a, b, w;

                    if (!rdtumbler(c, &a) || !rdtumbler(c, &b) || !rdtumbler(c, &w))
                        return false;
                    printf("    ");
                    tumblerprint(stdout, &a);
                    printf("  ");
                    tumblerprint(stdout, &b);
                    printf("  ");
                    tumblerprint(stdout, &w);
                    printf("\n");
                }
                break;
            default:
                return false;
        }
    }
    return c->p == c->end;
}

/* ------------------------------------------------------------ talking */

static void showframe(const char *dir, const char *head, size_t headlen, const char *p, size_t n) {
    if (!showframes)
        return;
    printf("  %s ", dir);
    showbytes(stdout, head, headlen, SHOWFRAME, false);
    showbytes(stdout, p, n, headlen < SHOWFRAME ? SHOWFRAME - headlen : 0, false);
    printf("\n");
}

static void lost(int r) {
    printf("xufe: %s\n", r == FEBE_EOF ? "the server closed the connection" : febe_strerror(r));
    febe_close(&conn);
    exit(1);
}

/* Send REQ framed, with an upload's body (BODY: SIZE bytes of the file
   BODYFILE, or of BODYTEXT) if HASBODY. */
static void sendrequest(const buffer *req, bool hasbody, const char *bodyfile,
                        const buffer *bodytext, size_t size) {
    char head[64];
    int r;

    if (hasbody)
        snprintf(head, sizeof head, "%zu/%zu:", req->n, size);
    else
        snprintf(head, sizeof head, "%zu:", req->n);
    showframe(">", head, strlen(head), req->p, req->n);
    if (hasbody && showframes) {
        if (bodyfile)
            printf("    + %zu bytes of %s\n", size, bodyfile);
        else {
            printf("    + ");
            showbytes(stdout, bodytext->p, bodytext->n, SHOWFRAME, false);
            printf("\n");
        }
    }
    fflush(stdout);
    if ((r = febe_write(&conn, head, strlen(head), timeout_ms)) < 0 ||
        (r = febe_write(&conn, req->p, req->n, timeout_ms)) < 0)
        lost(r);
    if (!hasbody)
        return;
    if (bodyfile) {
        FILE *f = fopen(bodyfile, "rb");
        char *chunk = malloc(BODYCHUNK);
        size_t sent = 0, k;

        if (f == NULL || chunk == NULL) {
            /* checked before the request was sent; gone since */
            printf("xufe: %s: %s; the connection cannot go on\n", bodyfile, strerror(errno));
            exit(1);
        }
        while (sent < size &&
               (k = fread(chunk, 1, size - sent < BODYCHUNK ? size - sent : BODYCHUNK, f)) > 0) {
            if ((r = febe_write(&conn, chunk, k, timeout_ms)) < 0)
                lost(r);
            sent += k;
        }
        fclose(f);
        free(chunk);
        if (sent < size) {
            printf("xufe: %s became shorter; the connection cannot go on\n", bodyfile);
            exit(1);
        }
    }
    else if (size && (r = febe_write(&conn, bodytext->p, size, timeout_ms)) < 0)
        lost(r);
}

/* Read the reply to REQUEST (-1: whatever it is), show it framed and
   decoded.  Returns the request number it answers (-1 for a failure). */
static long long readreply(long long request, bool quiet) {
    const char *p;
    size_t n;
    char head[32];
    int r = febe_reply(&conn, &p, &n, timeout_ms);
    cursor c;
    long long num;
    const struct xu_requestinfo *info;

    if (r < 0)
        lost(r);
    snprintf(head, sizeof head, "%zu:", n);
    if (!quiet)
        showframe("<", head, strlen(head), p, n);
    c.p = p;
    c.end = p + n;
    if (n > 0 && *p == '?') {
        long long code;

        ++c.p;
        if (rdnumber(&c, &code)) {
            printf("  failed (%lld): ", code);
            showbytes(stdout, c.p, (size_t)(c.end - c.p), SHOWTEXT, false);
            printf("\n");
        }
        else
            printf("  failed: a failure reply xufe cannot read\n");
        return -1;
    }
    if (!rdnumber(&c, &num) || (request >= 0 && num != request)) {
        printf("  (a reply xufe cannot read)\n");
        return -1;
    }
    info = xu_request(num);
    if (quiet) {
        tumbler t;

        if (num == BASE && rdtumbler(&c, &t)) {
            base = t;
            hasbase = t.n > 0;
        }
        return num;
    }
    if (info == NULL || !decode(info, (int)num, &c))
        printf("  (does not decode as %s's reply)\n", info ? info->name : "a known request");
    return num;
}

/* Ask BASE for the base address, showing nothing. */
static void refreshbase(void) {
    int r = febe_send(&conn, "37~+~", 5, timeout_ms);

    if (r < 0)
        lost(r);
}

static void endsession(int status) {
    febe_close(&conn);
    if (conn.pid > 0)
        waitpid(conn.pid, NULL, 0);
    exit(status);
}

/* ------------------------------------------------------------- help */

static const struct xu_requestinfo *findrequest(const char *word) {
    long long n;
    char *e;

    n = strtoll(word, &e, 10);
    if (*word && !*e)
        return xu_request(n);
    for (n = 0; n < NREQUESTS; ++n) {
        const struct xu_requestinfo *r = xu_request(n);

        if (r &&
            (strcasecmp(word, r->name) == 0 || (r->mnemonic && strcmp(word, r->mnemonic) == 0)))
            return r;
    }
    return NULL;
}

static int requestnumber(const struct xu_requestinfo *r) {
    int n;

    for (n = 0; n < NREQUESTS; ++n)
        if (xu_request(n) == r)
            return n;
    return -1;
}

static const char *replydesc(xu_replykind k) {
    switch (k) {
        case XU_REPLY_ADDRESS:
            return "an address";
        case XU_REPLY_NUMBER:
            return "a number";
        case XU_REPLY_SPAN:
            return "a span";
        case XU_REPLY_SPANSET:
            return "a set of spans";
        case XU_REPLY_ADDRESSES:
            return "a list of addresses";
        case XU_REPLY_ITEMSET:
            return "a list of texts, V-specs and I-spans";
        case XU_REPLY_SPANPAIRS:
            return "a list of span pairs";
        default:
            return "";
    }
}

static void helpnotation(void) {
    printf(
        "Notation (tumblers are written as people write them; xufe sends the protocol's form):\n"
        "  address    1.1.0.1.0.1   +.0.1 (relative to the base)   + (the base)   $ (the last\n"
        "             address replied)   0\n"
        "  V-address  1.1\n"
        "  span       START+WIDTH: 1.1+0.11    START..END (end excluded): 1.1..1.12\n"
        "  V-spec     DOC:SPAN,SPAN...: +.0.1:1.1+0.5,2.1+0.3\n"
        "  I-span     i:START+WIDTH: i:+.0.1.0.1.1+0.0.0.0.0.0.0.0.5\n"
        "  spec set   one item, {ITEM ITEM ...}, or {} (empty)\n"
        "  span set   one span, {SPAN ...}, or {}\n"
        "  text       \"hello\\n\" (escapes \\n \\t \\r \\0 \\\\ \\\" \\xHH), @FILE, or a word;\n"
        "             a text set: one of these, or {TEXT ...}\n"
        "  open       type none|read|write (0-2); mode only|copyif|copy (1-3), default only\n"
        "  end        from|to|three (1-3)\n"
        "  cuts       3 or 4 V-addresses: 1.1 1.7 1.12\n"
        "Arguments left off the end of a line take their defaults (help REQUEST shows\n"
        "them) or are asked for one at a time.  At a prompt for text the whole line is the\n"
        "text unless it starts with \", @ or {; for a set, several items may be given.\n");
}

static void helprequest(const struct xu_requestinfo *r) {
    int i, n = requestnumber(r);

    printf("%s (%d, %s): %s\n  %s", r->name, n, r->mnemonic, r->summary, r->mnemonic);
    for (i = 0; i < XU_MAXARGS && r->args[i].kind != XU_ARG_NONE; ++i) {
        const char *d = argdefault(n, &r->args[i]);

        printf(" %s%s%s", d ? "[" : "", r->args[i].name, d ? "]" : "");
    }
    printf("\n");
    for (i = 0; i < XU_MAXARGS && r->args[i].kind != XU_ARG_NONE; ++i) {
        const char *d = argdefault(n, &r->args[i]);

        printf("  %-16s %s", r->args[i].name, kindhint(r->args[i].kind));
        if (d)
            printf(" [default %s]", d);
        printf("\n");
    }
    printf("  reply: ");
    if (r->reply[0] == XU_REPLY_END)
        printf("no results");
    for (i = 0; i < XU_MAXREPLY && r->reply[i] != XU_REPLY_END; ++i)
        printf("%s%s", i ? ", " : "", replydesc(r->reply[i]));
    printf("\n  (docs/operations.md has its failures and an example)\n");
}

static void help(const char *word) {
    int n;

    if (word && strcmp(word, "notation") == 0) {
        helpnotation();
        return;
    }
    if (word) {
        const struct xu_requestinfo *r = findrequest(word);

        if (r == NULL || !r->febe)
            printf("xufe: %s: no such request\n", word);
        else
            helprequest(r);
        return;
    }
    printf("Requests (type the mnemonic, the name or the number, then the arguments):\n");
    for (n = 0; n < NREQUESTS; ++n) {
        const struct xu_requestinfo *r = xu_request(n);

        if (r && r->febe)
            printf("  %-10s %-26s %2d  %s\n", r->mnemonic, r->name, n, r->summary);
    }
    printf("Commands:\n"
           "  help REQUEST     a request's arguments and reply\n"
           "  help notation    how to write addresses, spans, spec sets and texts\n"
           "  base ..          move the base address up a level (base ADDRESS sets it,\n"
           "                   base 0 clears it, base alone reports it)\n"
           "  raw REQUEST      send REQUEST in the protocol's notation (35~+.0.1~2~1~), framed\n"
           "  frames on|off    show the framed requests and replies (on)\n"
           "  # ...            a comment\n"
           "  end of input     (Ctrl-D) end the session; QUIT does too\n");
}

/* ----------------------------------------------------------- commands */

static void rawcommand(const char *s) {
    buffer req = {0};
    long long num;

    while (*s && isspace((unsigned char)*s))
        ++s;
    /* the rest of the line, with the escapes of texts */
    while (*s) {
        char c = *s++;

        if (c == '\\' && *s) {
            c = *s++;
            if (c == 'n')
                c = '\n';
            else if (c == 't')
                c = '\t';
            else if (c == 'x' && isxdigit((unsigned char)s[0]) && isxdigit((unsigned char)s[1])) {
                char hex[3] = {s[0], s[1], 0};

                c = (char)strtol(hex, NULL, 16); /* two hex digits: a byte */
                s += 2;
            }
        }
        bufmem(&req, &c, 1);
    }
    if (req.n == 0) {
        printf("xufe: raw REQUEST: a request in the protocol's notation\n");
        return;
    }
    sendrequest(&req, false, NULL, NULL, 0);
    free(req.p);
    num = readreply(-1, false);
    if (num == QUIT)
        endsession(0);
    if (num == XACCOUNT) {
        refreshbase();
        readreply(BASE, true);
    }
}

/* T as people write it, in S (of SIZE bytes). */
static void tumblerstring(const tumbler *t, char *s, size_t size) {
    size_t k = 0;
    int i;

    snprintf(s, size, "0");
    for (i = 0; i < t->n && k < size; ++i)
        k += (size_t)snprintf(s + k, size - k, "%s%lld", i ? "." : "", t->d[i]);
}

/* base ..: the base address up a level -- its last digit dropped, and the
   0 before it (1.1.0.1.0.1 -> 1.1.0.1); *ARG becomes that address. */
static bool baseup(char **arg) {
    tumbler t = base;
    char s[MAXDIGITS * 21];

    if (!hasbase || t.n == 0)
        return fail("no base address to move up from");
    t.n--;
    tumblertrim(&t);
    tumblerstring(&t, s, sizeof s);
    free(*arg);
    *arg = strdup(s);
    if (*arg == NULL) {
        perror("xufe");
        exit(1);
    }
    return true;
}

/* Get the argument of A: the next token of the line, its default, or an
   answer to a prompt.  *ARG is set (allocated); false if the input ended. */
static bool getarg(int request, const struct xu_requestarg *a, char **tok, int ntok, int *next,
                   char **arg) {
    const char *d = argdefault(request, a);

    if (*next < ntok) {
        if (a->kind == XU_ARG_CUTS && tok[*next][0] != '{') {
            /* the rest of the line */
            buffer b = {0};

            bufstr(&b, "{");
            while (*next < ntok) {
                bufstr(&b, tok[(*next)++]);
                bufstr(&b, " ");
            }
            bufstr(&b, "}");
            *arg = b.p;
            return true;
        }
        *arg = strdup(tok[(*next)++]);
        return *arg != NULL;
    }
    if (d) {
        *arg = strdup(d);
        return *arg != NULL;
    }
    for (;;) {
        char prompt[256], *line;

        snprintf(prompt, sizeof prompt, "  %s: ", a->name);
        line = readinput(prompt);
        if (line == NULL)
            return false;
        {
            char *s = line, *e = line + strlen(line);

            while (*s && isspace((unsigned char)*s))
                ++s;
            while (e > s && isspace((unsigned char)e[-1]))
                --e;
            *e = '\0';
            if (*s == '\0') {
                free(line);
                printf("  (%s)\n", kindhint(a->kind));
                continue;
            }
            if ((a->kind == XU_ARG_TEXTSET || a->kind == XU_ARG_TEXT || a->kind == XU_ARG_BODY) &&
                *s != '"' && *s != '@' && *s != '{') {
                /* the whole line is the text */
                buffer b = {0};
                const char *q;

                bufstr(&b, "\"");
                for (q = s; *q; ++q) {
                    if (*q == '"' || *q == '\\')
                        bufstr(&b, "\\");
                    bufmem(&b, q, 1);
                }
                bufstr(&b, "\"");
                *arg = b.p;
                free(line);
                return true;
            }
            if (a->kind == XU_ARG_CUTS || a->kind == XU_ARG_SPECSET || a->kind == XU_ARG_ISPANSET ||
                a->kind == XU_ARG_TEXTSET) {
                /* several items: a set */
                char *items[MAXTOKENS];
                int n = tokenize(s, items, MAXTOKENS);

                if (n < 0) {
                    printf("xufe: %s\n", errmsg);
                    free(line);
                    continue;
                }
                freetokens(items, n);
                if (n > 1 || a->kind == XU_ARG_CUTS) {
                    buffer b = {0};

                    bufstr(&b, "{");
                    bufstr(&b, s);
                    bufstr(&b, "}");
                    *arg = b.p;
                    free(line);
                    return true;
                }
            }
            *arg = strdup(s);
            free(line);
            return *arg != NULL;
        }
    }
}

/* Run a request: its arguments from TOK[1..] or prompts, encoded, sent
   framed, the reply shown. */
static void runrequest(const struct xu_requestinfo *r, char **tok, int ntok) {
    int request = requestnumber(r), i, next = 1;
    buffer req = {0}, bodytext = {0};
    const char *bodyfile = NULL;
    char *bodyarg = NULL;
    bool hasbody = false, ok = true;
    size_t size = 0;
    long long num;

    bufnum(&req, request);
    for (i = 0; ok && i < XU_MAXARGS && r->args[i].kind != XU_ARG_NONE; ++i) {
        const struct xu_requestarg *a = &r->args[i];
        char *arg = NULL;

        if (!getarg(request, a, tok, ntok, &next, &arg)) {
            free(req.p);
            printf("\n");
            endsession(0);
        }
        if (request == BASE && strcmp(arg, "..") == 0)
            ok = baseup(&arg);
        if (!ok)
            ;
        else if (a->kind == XU_ARG_CUTS) {
            char *items[MAXTOKENS];
            int n = setitems(arg, items), k;

            ok = n >= 0;
            if (ok && n != 3 && n != 4)
                ok = fail("3 or 4 cuts, not %d", n);
            if (ok) {
                bufnum(&req, n);
                for (k = 0; k < n && ok; ++k)
                    ok = vaddrencode(&req, items[k]);
            }
            if (n >= 0)
                freetokens(items, n);
        }
        else if (a->kind == XU_ARG_BODY) {
            hasbody = true;
            if (arg[0] == '@') {
                struct stat st;

                if (stat(arg + 1, &st) < 0)
                    ok = fail("%s: %s", arg + 1, strerror(errno));
                else if (!S_ISREG(st.st_mode))
                    ok = fail("%s: not a regular file", arg + 1);
                else {
                    size = (size_t)st.st_size; /* a regular file's size, not negative */
                    bodyarg = arg;             /* freed once the request is sent */
                    bodyfile = arg + 1;
                    arg = NULL;
                }
            }
            else {
                ok = textbytes(arg, &bodytext);
                size = bodytext.n;
            }
        }
        else
            ok = argencode(&req, a->kind, arg);
        if (!ok)
            printf("xufe: %s: %s\n", a->name, errmsg);
        free(arg);
    }
    if (ok && next < ntok) {
        printf("xufe: %s: too many arguments from \"%s\" (help %s)\n", r->name, tok[next],
               r->mnemonic);
        ok = false;
    }
    if (ok) {
        sendrequest(&req, hasbody, bodyfile, &bodytext, size);
        num = readreply(request, false);
        if (num == QUIT)
            endsession(0);
        if (num == XACCOUNT) {
            refreshbase();
            readreply(BASE, true);
        }
    }
    free(bodyarg);
    free(req.p);
    free(bodytext.p);
}

static void command(char *line) {
    char *tok[MAXTOKENS];
    int ntok;
    const struct xu_requestinfo *r;

    while (*line && isspace((unsigned char)*line))
        ++line;
    if (strncmp(line, "raw", 3) == 0 && (line[3] == '\0' || isspace((unsigned char)line[3]))) {
        rawcommand(line + 3);
        return;
    }
    if (*line == '#')
        return; /* a comment */
    ntok = tokenize(line, tok, MAXTOKENS);
    if (ntok < 0) {
        printf("xufe: %s\n", errmsg);
        return;
    }
    if (ntok == 0)
        return;
    if (strcmp(tok[0], "help") == 0 || strcmp(tok[0], "?") == 0)
        help(ntok > 1 ? tok[1] : NULL);
    else if (strcmp(tok[0], "frames") == 0) {
        if (ntok == 2 && (strcmp(tok[1], "on") == 0 || strcmp(tok[1], "off") == 0))
            showframes = strcmp(tok[1], "on") == 0;
        else
            printf("xufe: frames on|off\n");
    }
    else if ((r = findrequest(tok[0])) == NULL)
        printf("xufe: %s: no such request or command (help lists them)\n", tok[0]);
    else if (!r->febe)
        printf("xufe: %s is xumain's only (debugging; not in the protocol)\n", r->name);
    else
        runrequest(r, tok, ntok);
    freetokens(tok, ntok);
}

/* --------------------------------------------------------------- main */

static void usage(void) {
    fprintf(stderr,
            "usage: xufe [-q] [-r] [-t SECONDS] [-b BACKEND] [-- BACKEND-OPTIONS...]\n"
            "       xufe [-q] [-r] [-t SECONDS] -p PORT [-h HOST] [-a ACCOUNT]\n"
            "       xufe [-q] [-r] [-t SECONDS] -s SOCKET [-a ACCOUNT]\n"
            "  Starts BACKEND (default: the backend beside xufe) in the current directory,\n"
            "  or connects to backenddaemon on HOST (a numeric IPv4 or IPv6 address,\n"
            "  default 127.0.0.1) PORT, or on its Unix-domain socket SOCKET (a path), and\n"
            "  logs in as ACCOUNT (default: the store's default account, which the\n"
            "  handshake names).  -q: do not show the framed bytes;\n"
            "  -r: show the bytes of texts and frames with no escapes at all;\n"
            "  -t: the time limit of each reply (60).  Type help for the requests.\n");
    exit(2);
}

int main(int argc, char **argv) {
    const char *host = "127.0.0.1", *account = NULL, *backend = NULL, *socketpath = NULL;
    char where[1100], named[FEBE_ACCOUNTMAX];
    char *defaultbackend = NULL;
    int port = 0, opt, r;

    while ((opt = getopt(argc, argv, "qrt:b:p:h:a:s:")) != -1) {
        switch (opt) {
            case 'q':
                showframes = false;
                break;
            case 'r':
                rawbytes = true;
                break;
            case 't':
                timeout_ms = atoi(optarg) * 1000;
                if (timeout_ms <= 0)
                    usage();
                break;
            case 'b':
                backend = optarg;
                break;
            case 'p':
                port = atoi(optarg);
                if (port <= 0 || port > 65535)
                    usage();
                break;
            case 'h':
                host = optarg;
                break;
            case 'a':
                account = optarg;
                break;
            case 's':
                socketpath = optarg;
                break;
            default:
                usage();
        }
    }
    interactive = isatty(0) != 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (port && socketpath)
        usage();
    if (port || socketpath) {
        buffer req = {0};
        long long num;

        if (optind < argc)
            usage();
        if (socketpath) {
            snprintf(where, sizeof where, "%s", socketpath);
            r = febe_connect_unix(&conn, socketpath, HANDSHAKE_MS);
        }
        else {
            snprintf(where, sizeof where, strchr(host, ':') ? "[%s]:%d" : "%s:%d", host, port);
            r = febe_connect(&conn, host, port, HANDSHAKE_MS);
        }
        if (r < 0) {
            printf("xufe: %s: %s\n", where, febe_strerror(r));
            return 1;
        }
        if ((r = febe_handshake(&conn, named, sizeof named, HANDSHAKE_MS)) < 0)
            lost(r);
        if (account == NULL) {
            /* the server's default account, 0.NODE.0.ACCOUNT: an exponent 0 */
            if (strncmp(named, "0.", 2) != 0) {
                printf("xufe: the server named the account %s, not an address\n", named);
                return 1;
            }
            account = named + 2;
        }
        bufnum(&req, XACCOUNT);
        if (!addressencode(&req, account, account + strlen(account))) {
            printf("xufe: -a %s: %s\n", account, errmsg);
            free(req.p);
            return 2;
        }
        printf("xufe: connected to %s, protocol 2; logging in as %s\n", where, account);
        sendrequest(&req, false, NULL, NULL, 0);
        free(req.p);
        num = readreply(XACCOUNT, false);
        if (num != XACCOUNT)
            endsession(1);
    }
    else {
        char **bargv = calloc((size_t)(argc - optind) + 2, sizeof *bargv);
        int i, err;

        if (bargv == NULL) {
            perror("xufe");
            return 1;
        }
        if (backend == NULL) {
            /* the backend beside xufe */
            const char *slash = strrchr(argv[0], '/');
            size_t dir = slash ? (size_t)(slash - argv[0]) + 1 : 0;

            defaultbackend = malloc(dir + sizeof "backend");
            if (defaultbackend == NULL) {
                perror("xufe");
                free(bargv);
                return 1;
            }
            memcpy(defaultbackend, argv[0], dir);
            strcpy(defaultbackend + dir, "backend");
            backend = defaultbackend;
        }
        bargv[0] = (char *)backend; /* execv() takes char *const[]; it does not change it */
        for (i = optind; i < argc; ++i)
            bargv[i - optind + 1] = argv[i];
        r = access(backend, X_OK) < 0 ? FEBE_ERROR : febe_spawn(&conn, bargv, NULL);
        err = errno;
        free(bargv);
        if (r < 0) {
            printf("xufe: %s: %s\n", backend, strerror(err));
            free(defaultbackend);
            return 1;
        }
        if ((r = febe_handshake(&conn, named, sizeof named, HANDSHAKE_MS)) < 0)
            lost(r);
        printf("xufe: %s started, protocol 2\n",
               strrchr(backend, '/') ? strrchr(backend, '/') + 1 : backend);
    }
    refreshbase();
    readreply(BASE, true);
    printf("xufe: help lists the requests\n");
    for (;;) {
        char prompt[MAXDIGITS * 21 + 8], *line;

        if (hasbase)
            tumblerstring(&base, prompt, sizeof prompt - 3);
        else
            snprintf(prompt, sizeof prompt, "(no base)");
        strcat(prompt, "> ");
        line = readinput(prompt);
        if (line == NULL)
            break;
        command(line);
        free(line);
    }
    free(defaultbackend);
    endsession(0);
}
