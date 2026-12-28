# Unit tests

Data-driven tests of the lowest layers of the engine.  Each group has a small
driver program and a plain-text data file; new cases are added by editing
the data file only.

`engine-edit.txt`, `engine-disk.txt` and `engine-crash.txt` are generated
by `tools/testgen/` (see its README): add their cases there and
regenerate.

| Group   | Driver           | Data file          | Covers |
|---------|------------------|--------------------|--------|
| tumbler | `tumbler_test.c` | `data/tumbler.txt` | `tumble.c` (compare, add, subtract, increment, justify, ...), `tumbleari.c` (humber and vartumbler encoding) |
| disk    | `disk_test.c`    | `data/disk.txt`    | `diskalloc.c` (blocks in use, checkpoint slots), `diskspace.c` (fresh and committed blocks, dead nodes, the space map), `disk.c` (one node per block: readnodeblock/writenewnode), `cashedisk.c` (block cache) |
| engine  | `engine_test.c`  | `data/engine.txt`  | `credel.c` (core allocator), `context.c` (retrieval contexts), `test.c` (dumps), `genf.c` (sons on disk), and FEBE requests run against a whole, initialized engine |
|         |                  | `data/engine-edit.txt` | editing a document end to end through FEBE requests: rearrangement (`edit.c`), each step checked against the text and the V-addresses it should leave |
|         |                  | `data/engine-disk.txt` | writing enfilades to `enf.enf` and reading them back (`corediskout.c`, `corediskin.c`): edits followed by restarts (a new process reads the file), flushes and forced reaping, a larger document, and whether disk space is reused |
|         |                  | `data/engine-links.txt` | links, the spanfilade and version comparison through FEBE requests (`do1.c`, `do2.c`, `sporgl.c`, `spanf1.c`, `spanf2.c`, `correspond.c`): CREATELINK, FOLLOWLINK, FINDLINKS..., FINDDOCSCONTAINING, RETRIEVEENDSETS, SHOWRELATIONOF2VERSIONS over specsets of several items and documents (hand-written) |
|         |                  | `data/engine-operations.txt` | one example per FEBE request, from which `tools/operations.py` writes the examples of `docs/operations.md` (`make check` fails when that file is out of date) |
|         |                  | `data/engine-crash.txt` | crashes in the checkpoint at the end of an editing request (`crash N REQUEST` cuts its writes off after N blocks): what a new process reads back must be the state before or after that request |

A group may have more data files, `data/GROUP-*.txt`; `make unit` runs each
with the group's driver.

`make unit` builds the drivers into the build directory of the current
configuration (`build/w<WORD_BITS>-a<ADDR>/`) and runs them; `make check`
runs the smoke tests and then the unit tests; `make sanitize` does the same
with AddressSanitizer and UndefinedBehaviorSanitizer (in
`build/w<WORD_BITS>-a<ADDR>-san/`).  A driver can also be run by hand:

    build/w32-anative/tumbler_test tests/unit/data/tumbler.txt

The drivers link the engine and the FEBE front end like `backend` does;
`stubs.c` provides the few globals and hooks that `be.c` would.
`testlib.c` reads the data files, runs the cases and reports.

## Data file format

* One case per line; `#` starts a comment, blank lines are ignored, tokens
  are separated by blanks.
* A case is `OPERATION ARGUMENTS... EXPECTED...`.  The operations and their
  arguments are listed at the top of each data file.
* If the last token is `abort` instead of the expected result(s), the
  operation must call `abort()` (e.g. through `gerror()`).
* Optional prefixes before the operation:
  * `xfail REF` -- the case demonstrates a known bug that is not fixed yet.
    `REF` is the `REVIEW(c17)` note as `file:line` (as listed in
    `docs/KNOWN_BUGS.md`), or `NEW-file.c:function` for a bug that has no
    REVIEW note yet.
  * `w32` / `w64` -- run the case only for `WORD_BITS=32` / `64`.
  * `a32` / `a64` -- run the case only with 32- / 64-bit addresses.
  * `p11`, `p16`, ... (`pN`) -- run the case only when tumblers have N
    places (`NPLACES`, `make PLACES=N`; default 16).
* The disk tests use scenarios: `scenario NAME` ... `end` around a sequence
  of steps that share state.  Every step is a case of its own.  A step
  whose operation ends the process (the engine tests' `restart`) splits a
  scenario: the steps after it run in a new child process in the same
  directory, so they see only what was written to disk.

Tumblers are written as for xumain: `1.1.0.1`; leading zeros become a
negative exponent (`0.0.5` is exp -2, mantissa 5); `0` is zero; `-0.3` is
negative; `@E:d.d.d` is a raw, non-normalized tumbler (exponent `E`,
mantissa exactly as written, e.g. `@0:0.5`).

## How cases run and are reported

Every case -- every scenario for the disk tests -- runs in its own forked
child process (the disk ones in a fresh temporary directory, because the
engine uses `./enf.enf`), so an abort or crash only ends that case or
scenario.  A driver prints one line per case that did not simply pass:

* `FAIL` -- an *unexpected* failure: a wrong result, a crash or (for
  `abort` cases) no abort; the reason follows on a `->` line, and the
  child's stderr is shown (its first 30 lines; all of it with
  `XU_TEST_STDERR=all` in the environment).
  The engine tests can change settings before `init` (`set
  memory.crum_budget=16384`), e.g. to run a scenario with a tiny crum
  budget; `XU_TEST_SETTINGS=KEY=VALUE,...` applies settings to a whole file.
  `make check` runs the engine tests a second time with a small crum
  budget and a third time with `test.max_sons=4`, which splits crums of
  more than 4 sons so that the tests' small documents build trees of
  several levels (the fan-out is otherwise by bytes, about 40 sons per
  1 KB block).
* `XFAIL` -- an *expected* failure: an `xfail` case failed, i.e. the known
  bug it names is still there.
* `XPASS` -- an `xfail` case passed: the bug seems to have been fixed, so
  the `xfail` prefix must be removed.  Counts as unexpected.
* `SKIP` -- a scenario step that could not run because an earlier `xfail`
  step crashed.

Every case passes or fails; there is no third outcome.  A failure is
either expected (`XFAIL`) or unexpected (`FAIL`).  The summary line says
which, e.g.

    tumbler.txt (WORD_BITS=32): 393 cases: 364 passed, 19 failed (19 expected [known bugs], 0 unexpected), 0 xpass, 10 skipped

Success means **no bugs detected**.  A driver exits with

* 0 -- every case passed (no failures, no XPASS);
* 1 -- some cases failed, but all of them were expected (known bugs);
* 2 -- something unexpected happened: a `FAIL`, an `XPASS`, or an error
  in the driver or the data file.

`make unit` and `make check` therefore fail whenever any case fails, and
print a `RESULT` line saying whether all failures were expected.  With
`KNOWN_BUGS_OK=1` (e.g. `make check KNOWN_BUGS_OK=1`, also passed through by
`make check-linux` and `make check32`) a run whose only failures are expected ones counts as
success; unexpected failures still fail.

## Adding a case

1. Add a line to the data file (inside a `scenario` for the disk tests),
   using an operation listed at the top of that file.
2. Base the expected value on what the code is meant to do, not on what it
   currently does.  If the case fails because of a bug, do not change the
   expectation: mark it `xfail REF`, and if there is no `REVIEW(c17)` note
   for the bug, add one to the source (and `docs/KNOWN_BUGS.md`).
3. Run `make unit` (and `make WORD_BITS=64 unit`).

A new operation needs a function and an entry in the `ops[]` table of the
driver; a new group needs a driver `<group>_test.c`, a data file
`data/<group>.txt` and the group's name in `UNIT_GROUPS` in the Makefile.

## Not covered

Some cases only show their bug as memory corruption rather than a wrong
value (e.g. `context2d` in `engine.txt`, or exponent differences of
NPLACES and more in `tumbler.txt` before they were fixed).  They pass in
a normal build either way; run `make sanitize` (AddressSanitizer and
UndefinedBehaviorSanitizer) to check them.  The daemon's behaviour with
clients that disconnect, and with descriptors above 32, is tested by
`tests/smoke.sh`.
