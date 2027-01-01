/*
 * testlib.h -- shared support for the data-driven unit-test drivers.
 *
 * A driver defines a table of operations (tl_op) and calls tl_main().  The
 * data file is read line by line (see tests/unit/README.md for the format);
 * every case, and every scenario block, runs in its own fork()ed child so
 * that a crash or an expected abort() cannot take the driver down and state
 * never leaks from one case into the next.
 */
#ifndef XU_TESTLIB_H
#define XU_TESTLIB_H

#include "xanadu.h"

/*
 * One operation.  A case line is "NAME IN... OUT..." with exactly nin input
 * tokens followed by exactly nout expected-result tokens, or "NAME IN...
 * abort" when the operation is expected to abort().  fn gets the input
 * tokens in in[] and the expected tokens in out[] (all of out[] is NULL when
 * abort is expected, and out[0] is NULL when nout is 0).  It returns TRUE
 * when the case passed; on failure it should call tl_fail() to say why.
 */
typedef struct {
    const char *name;
    int nin;
    int nout;
    bool (*fn)(char **in, char **out);
    /* If TRUE, a scenario's process ends after this step when it passes, and
       the following steps run in a new child process in the same directory
       (e.g. to check what a fresh process reads back from enf.enf). */
    bool endsprocess;
} tl_op;

/* Exit status of a scenario's child process that a step ended on purpose by
   simulating a crash (an op with endsprocess): the scenario goes on in a
   new process, as after any endsprocess step. */
#define TL_CRASH_EXIT 75

/* Exit status of a driver (tl_main()'s result). */
enum {
    TL_EXIT_OK = 0,         /* every case passed: no bugs detected */
    TL_EXIT_KNOWN_BUGS = 1, /* the only failures are expected (xfail) ones */
    TL_EXIT_UNEXPECTED = 2  /* FAIL, XPASS or a driver/data-file error */
};

/*
 * Run the data file argv[1] against ops.  If use_tmpdir is TRUE each case /
 * scenario runs in a fresh temporary directory (its current directory),
 * removed afterwards.  setup (may be NULL) runs in the child before the
 * first step.  Returns the process exit status (TL_EXIT_*).
 */
int tl_main(int argc, char **argv, const tl_op *ops, bool use_tmpdir, void (*setup)(void));

/* Record a failure message for the current step (printf-style). */
void tl_fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* The current step's failure messages so far, and forgetting them (for an
   operation that tries alternatives). */
const char *tl_lastmessage(void);
void tl_clearmessage(void);

/* --- parsing helpers; on a parse error they call tl_fail and return FALSE --- */

/*
 * Tumbler syntax:
 *   1.1.0.1     digits; leading zero digits become a negative exponent, so
 *               0.0.5 is exp -2, mantissa {5} (as gettumbler() in get2.c)
 *   0           the zero tumbler
 *   -1.2        negative (sign = 1)
 *   @E:d.d.d    raw form: exp = E and the digits stored as given, without
 *               normalization (for non-normalized inputs), e.g. @0:0.5
 */
/* Whether s starts with a role prefix ("ia:"; TODO 7). */
bool tl_tumbler_has_role(const char *s);
/* A role by its prefix's name ("ia", "none", "r<N>"). */
bool tl_parse_role(const char *s, unsigned *role);
bool tl_parse_tumbler(const char *s, tumbler *t);
/* Format a tumbler in the same syntax (raw form only if not normalized). */
const char *tl_fmt_tumbler(const tumbler *t, char *buf, size_t size);
/* tl_fmt_tumbler() without the role prefix (the value only). */
const char *tl_fmt_value(const tumbler *t, char *buf, size_t size);
/* TRUE if sign, exp and all mantissa digits are equal. */
bool tl_tumbler_same(const tumbler *a, const tumbler *b);

bool tl_parse_u64(const char *s, uint64_t *v); /* decimal or 0x..., 0 .. 2^64 - 1 */
bool tl_parse_int(const char *s, INT *v);      /* decimal, may be negative */
bool tl_parse_uint(const char *s, UINT *v);    /* decimal or 0x hex */
bool tl_parse_bool(const char *s, bool *v);    /* true/false/yes/no/1/0 */
/* Hex bytes, e.g. "8280" or "82.80"; returns the count or -1. */
int tl_parse_hex(const char *s, unsigned char *buf, int max);
const char *tl_fmt_hex(const unsigned char *buf, int n, char *out, size_t size);

#define TL_BUFSIZE 256

#endif /* XU_TESTLIB_H */
