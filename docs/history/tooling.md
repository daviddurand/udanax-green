# History: tooling and strictness

## More compiler checks and the static analyzer (TODO 20, 2026-12-28)

Before: `-Wall` and a hand-picked set (`-Wsign-compare -Wstrict-prototypes
-Wshadow -Wunreachable-code -Wundef`, clang also
`-Wconditional-uninitialized -Wshorten-64-to-32
-Wmissing-variable-declarations`).  TODO 20 estimated about 60, 200 and 120
diagnostics for `-Wextra`, `-Wconversion`/`-Wsign-conversion` and
`-Wcast-align`, and about 30 analyzer findings.

Survey at the start (unique sites over `src/` and `tests/unit/`, both word
sizes, `DEBUG`/`CHECK` all and none; Apple clang 21, gcc 12 on arm64):

| Flag | clang | gcc | What they were |
|---|---|---|---|
| `-Wextra` | 205 | 206 | 107 `-Wmissing-field-initializers` (the unit-test op tables), 98 `-Wunused-parameter`; gcc also one `-Wtype-limits` (an `itemid < 0` test on a `char`, unsigned on arm64) and, when optimizing, one `-Wclobbered` |
| `-Wconversion` (incl. `-Wsign-conversion`) | 116 | 124 | bounded values stored in `char`/`short` fields, the signed `INT` / unsigned `tdigit` mix of the tumbler code, humber decoding |
| `-Wcast-align` | 111 | 0 | 107 in the 32-bit-word build: casts of the allocators' `INT *` results (4-byte aligned as types go) to struct pointers |
| `clang --analyze` | 24 (+1 with `DEBUG=none`) | -- | 5 null-dereference / use-after-free / leak paths in `src/`, all false positives; dead stores; unchecked streams and small leaks in the test drivers |

Decided with the user: adopt all four flags (gcc also
`-Wcast-align=strict`, since its plain `-Wcast-align` is silent on x86 and
arm64); complete the test tables; drop unused parameters except where a
signature requires them (`(void)x;` there); casts only where a value is
known to fit, type changes where a type was wrong; the allocators return
`void *` and the enfilade handles (`typegranf`, `typespanf`, `typeorgl`)
are `struct structcuc *`; `make analyze` as a target that fails on any
finding, run by `check-all`, with false positives answered in the code
(asserts of the invariants, clearer constructions), not suppressed.

Real bugs found, noted, then fixed at the user's request:

* `-Wconversion`: a client's tumbler exponent was stored in a short
  unchecked (`65536.1.1.0.1.0.1` named document `1.1.0.1.0.1`); the same
  for an exponent read from `enf.enf`; `tumblerjustify()` could push the
  exponent below `SHRT_MIN`, where it wrapped.
* `-Wsign-conversion`: `intof()` decoded humbers up to 2^32 - 2, which
  became negative `INT`s with 32-bit words (the known bug of a negative
  son count in `varunpackloaf()`); `tumblerincrement()` of a zero tumbler
  checked neither its count nor its level, and a count of 0 left the zero
  unnormalized.

After: no diagnostics with either compiler, either word size, with or
without debugging output and checks; no analyzer findings.

## Debugging off by default (TODO 13, 2026-12-31)

Before: `DEBUG ?= all` and `CHECK ?= all`, so a plain `make` built with
every debugging switch and consistency check on, into
`build/w<W>-a<A>/`, and the quiet build went to
`build/w<W>-a<A>-dnone-cnone/` (`tools/bench.py` and `tools/large.py`
always measured that one); `make check` compiled it with `DEBUG=none
CHECK=none`, and `check-all` analyzed the default and `DEBUG=none
CHECK=none`.  INSTALL.md advised building a server with `DEBUG=none
CHECK=none`.  The default became `none` for both, the tests' build moved
to `-dall-call`, and `make check` checks that the default build is the
quiet one.  Under `DEBUG_FEBE` the daemon printed only "accepted
connection from N"; no operator-visible message is lost.

Optimization was measured before keeping `-O1 -g` (commit d44cb41,
`tools/bench.py run --sizes medium,long --budgets 64 --blocks 2048`,
clang, macOS on Apple silicon; CPU seconds, two runs each):

| Session | `-O1 -g` | `-O2 -g` | `-O2 -g -fno-strict-aliasing` |
|---|---|---|---|
| medium load | 1.87 / 1.87 | 1.84 / 1.83 | 1.89 / 1.83 |
| medium edit | 0.79 / 0.76 | 0.76 / 0.77 | 0.77 / 0.78 |
| medium read-hot | 0.43 / 0.43 | 0.41 / 0.41 | 0.41 / 0.42 |
| medium read-cold | 0.43 / 0.45 | 0.42 / 0.42 | 0.44 / 0.42 |
| medium links | 0.10 / 0.10 | 0.10 / 0.10 | 0.10 / 0.10 |
| long (8,000 inserts) | 1.28 / 1.28 | 1.33 / 1.35 | 1.36 / 1.36 |

-O2 gained nothing measurable (and the long session was about 5%
slower), while it would bring gcc's strict aliasing, more gcc flow
warnings and harder debugging; `assert()`s stay on (no `-DNDEBUG`).

Also: a build directory's objects are rebuilt when its compiler or flags
change (before, an `OPTFLAGS` change, or the new default, silently reused
the old objects).
