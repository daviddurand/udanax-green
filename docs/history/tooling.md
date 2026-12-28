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
