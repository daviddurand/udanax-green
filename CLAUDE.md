# Working on the Udanax Green (Xanadu) port

C17 port of the 1980s Udanax Green backend.  Read `README.md` first; the
tumbler model is in `docs/tumblers.md`, the enfilades and the operations
on them in `docs/algorithms.md`, the disk store and crum memory in
`docs/storage.md`, the FEBE protocol, the request cycle, errors on the
wire and the daemon in `docs/protocol.md`; each request's arguments,
reply and an example in `docs/operations.md` (its table and examples are
generated, `make operations`); designs for work not yet built
(protocol 2, the request log, the daemon's event loop, large data) in
`docs/design/`; how things got this way (superseded designs, decisions,
earlier measurements) in `docs/history/`; remaining bugs in
`docs/KNOWN_BUGS.md`, observations and open questions in `docs/NOTES.md`,
planned work in `docs/TODO.md` (item numbers are
permanent), and the order we are doing it in `docs/PLAN.md` -- take the
next step from there, and remove its line (and the TODO item) when done.
Each PLAN item is done by its own sub-agent, on its own branch, so that
the top-level session keeps its context for coordinating; the brief
carries the ground rules below (they apply to the sub-agent too).

## Ground rules

- This repository is all the Xanadu Green code that exists.  There are no
  other clients, so the FEBE protocol, the daemon login, the `enf.enf`
  format and internal interfaces may change freely; no compatibility shims.
- Bugs are fixed only when the user asks.  Otherwise **note every bug as
  soon as it is found** -- including during analysis or while answering a
  question:
  1. a `/* REVIEW(c17): ... */` comment at the site explaining what is
     wrong and what can happen;
  2. an `xfail REF` case in `tests/unit/data/*.txt` when the bug can be
     shown there (REF names the note; `NEW-<file>:<what>` for new ones);
  3. `make known-bugs` to regenerate `docs/KNOWN_BUGS.md` (classify a new
     note in `tools/known_bugs_categories.json`; the command says how);
  4. its own commit.
- When fixing: replace the note with a `/* Fixed: ... */` comment saying
  what was wrong; drop the `xfail` prefix of the cases that now pass and add
  new cases; regenerate `docs/KNOWN_BUGS.md`.  Say explicitly when a fix
  changes behaviour.  Ask the user about judgement calls.
- **Docs describe what is.**  `docs/*.md` (and README) describe the
  current system, with at most a short note on why it is that way.  When a
  change makes a description wrong, rewrite it in the present tense --
  no "until TODO N", "now", "no longer" -- and move what it replaces
  (the old design, how the decision was reached, superseded
  measurements) to `docs/history/<area>.md`, dated and with its TODO
  number.  Keep one current set of figures per measurement (with its date
  and commit); the series goes to history.  A design for work not yet
  built lives in `docs/design/`; as each part is built, describe it in
  the current doc and move the design text to history.  Settled NOTES
  and done TODO items are removed (their numbers stay unused).  Keep
  section numbers stable where code comments cite them
  (`docs/storage.md` 2.x).
- Commit documentation separately from code changes.  For comment-only
  commits, prove it with `tools/comments-only.sh` (compares the comment-free
  preprocessor output with HEAD).

## Build and test

- `make check` -- build, smoke tests, unit tests.  Success means *no bugs
  detected*: it fails while known bugs remain, but says whether every
  failure was expected.  `make check KNOWN_BUGS_OK=1` accepts expected
  failures; use it to check that nothing *unexpected* broke.
- Before committing code: `make check KNOWN_BUGS_OK=1` and
  `make WORD_BITS=32 check KNOWN_BUGS_OK=1` (the small build); for memory-related changes also
  `make sanitize KNOWN_BUGS_OK=1` -- or all three at once, with `make check`
  at the smallest and largest block sizes (1 KB and 8 KB) and the static
  analyzer (`make analyze`, both word sizes with `DEBUG=all CHECK=all`, and
  the default build),
  with `make check-all KNOWN_BUGS_OK=1`; for portability, protocol or disk-format
  changes also `make check-linux KNOWN_BUGS_OK=1` (gcc on Linux in Docker,
  native architecture, about as fast as a local check).
- `make check32 KNOWN_BUGS_OK=1` (32-bit addresses: gcc on i386 in
  Docker, emulated, so slow) only for a branch that changes the storage
  format (`enf.enf`: `ENFFORMAT`, the block, node, slot or space-map
  layout), once, before handing the branch over -- and even then ask the
  user first: ask whether to run it, start a 5-minute timer in the
  background (e.g. `sleep 300`) and end the turn; if the user has not
  answered when the timer fires, run it (in the background).  For such a
  branch also `make check-be KNOWN_BUGS_OK=1` (big-endian: gcc on s390x
  in Docker, emulated, slow; in the background).
- The build must stay warning-free (strict flags in the Makefile: `-Wall
  -Wextra -Wconversion -Wcast-align` and more) with clang and gcc and with
  both word sizes, and `make analyze` must find nothing.  A conversion gets
  an explicit cast only where the value is known to fit, with a note of
  why; one that can lose a value is a bug to note, not a cast to add.  A
  parameter that a signature requires (a request handler, one of two
  implementations of an interface, a test op) but the function does not
  use gets `(void)x;`; other unused parameters go.  An analyzer false
  positive is answered in the code -- an `assert()` of the invariant it
  could not see, or a clearer construction -- never by suppressing it.
- Unit tests are data-driven: add cases to `tests/unit/data/*.txt` (format
  at the top of each file and in `tests/unit/README.md`), not C code.
- Code style: `make format` (4-space indents, braces as in the existing
  code, closing braces on their own line).

## Errors

- An error that is not an internal bug -- bad client input, tumbler
  overflow, an exhausted limit -- is reported with `xu_fail(code, ...)`
  (`headers/xuerror.h`), never `gerror()`; internal errors (broken
  invariants, corrupt `enf.enf`) use `gerror()`.  Both never return.
- A request handler that has been checked marks its phases:
  `xu_readphase()` at the start, `xu_changephase()` just before its first
  change.  Only read-phase failures reach the dispatcher as ordinary
  failures; any other failure is an internal error: in a request of
  `backend` or the daemon it restarts the engine in-process (code 7 to
  the client, `docs/protocol.md` section 3), elsewhere it aborts.  Never
  rely on a restart to recover from a bug: it is a safety net, and a
  restart is a bug to fix.  Mark a read phase only where nothing
  persistent has changed.

## Debugging output and checks

- Debugging output goes under `#if DEBUG_<AREA>`, expensive consistency
  checks under `#if CHECK_<AREA>` (areas and rules in `headers/debug.h`).
  Always `#if`, never `#ifdef` (`-Wundef` catches misspellings).  Choose
  the area by what the code inspects, not by file.
- Cheap local invariants: plain `assert()`.  Never use `assert()` or a
  `CHECK_` switch to validate client input or `enf.enf` contents.
- Functions that print or check are always compiled; only call sites are
  conditional.  A conditional block must never be the sole body of an
  `if`/`else`/`for` -- use braces, so the build without it behaves the
  same apart from output.
- Fatal errors keep their detailed message unconditionally; state dumps
  before them go under `DEBUG_<AREA>`.
- The default build is quiet (`DEBUG=none CHECK=none`); tests always run
  with everything on (`DEBUG=all CHECK=all`, in `build/...-dall-call/`),
  and `make check` also builds the default build and checks that it is
  the quiet one.

## Navigating and changing code

- Use the LSP tool (clangd, via the `clangd-lsp` plugin) for definitions,
  references and call hierarchies -- whenever reading code, including
  analysis and answering questions, not only when refactoring; grep is for
  text (comments, strings, REVIEW notes).  It resolves macros such as
  `tumbleradd` -> `functiontumbleradd`, which grep does not.  It needs
  `compile_commands.json`: run `make compdb` in a fresh checkout and after
  adding source files (the file is not committed).  Caveat: `be.c`,
  `bed.c` and `xumain.c` each define `main()`, `xanadu()` and other
  same-named functions, and clangd's call hierarchy has been seen to miss
  calls made from them; for those, cross-check with grep.  LSP positions are
  line/column: look them up freshly; they go stale after edits.
- The LSP tool may be deferred: if its schema is not loaded, load it with
  ToolSearch (`select:LSP`) -- do not fall back to grep because it seems
  unavailable.  This applies to subagents too: a brief for any agent that
  reads code must require the LSP tool and say how to load it, with no
  "if available" escape.
- **Engine state lives in `xu`.**  Every mutable engine global or static
  -- anything a restart of the engine must reset -- is a field of `struct
  xuengine xu` (`headers/engine.h`), in the part of the module that owns
  it, with its comment and its initial value (`src/entexit.c`).  A module
  touches only its own part; the exceptions are listed at the part.
  Settings and test hooks, constant tables, front-end and connection
  state and statistics are not engine state.  Never add a static or
  global for engine state, and make sure `enginerestart()`
  (`src/entexit.c`) resets what you add.
- For structured edits across many files use Coccinelle (`spatch`, semantic
  patches); for single sites, ordinary edits.  clang-tidy and clang-query are
  not installed (no Homebrew LLVM by choice); use clangd and Coccinelle.
- Tumbler functions document their contracts (argument and result kinds) in
  comments in `src/tumble.c` and `src/tumbleari.c`; keep these and
  `docs/tumblers.md` in sync with any change.
