# Planned work

Tasks that have been discussed but are not specific bugs in the code
(those are `REVIEW(c17)` notes, listed in `docs/KNOWN_BUGS.md`).  Roughly
in the order they build on each other.  When a task is done, remove it
(the git history keeps the record).

## Error handling and robustness

1. **A way to fail an operation safely.**  Today the only error mechanism
   below the request level is `gerror()`/`qerror()`, which abort the whole
   process -- for the multi-user daemon, one bad request or one overflow
   kills every session.  Introduce an error result that propagates up to
   the request handler, which then answers "request failed" and keeps
   running.  Prerequisite for most of the items below.  Decide which
   conditions remain fatal (internal invariant violations, corrupt
   `enf.enf`) and which become request failures (bad client input,
   overflow, out of address space).
2. **Detect tumbler overflow consistently.**  Results needing more than
   `NPLACES` digits are silently truncated in several places and abort in
   another (see "Overflow / silent truncation" in `docs/KNOWN_BUGS.md`, and
   the `NEW-tumble.c:overflow` xfail cases).  Make every operation detect it
   and fail via item 1.

## Tumblers

3. **Validators and debug assertions** -- specified in `docs/TUMBLERS.md`
   section 7: kind validators (I-address, V-position, displacement,
   one-story, span key) and assertions at request boundaries, address
   allocation, arithmetic (the round-trip invariant `b + (a - b) == a`),
   `tumblerintdiff()`, the I-to-V width conversion in `insertpm()`,
   `tumblerincrement()` shifts, and enfilade consistency.  Enabled in debug
   builds and tests.
4. **Typed tumblers**, after 3 shows where the roles are certain: either a
   runtime role tag (the unused `varandnotfixed` byte of the tumbler struct
   is free) or distinct C types at module boundaries (requests, allocation,
   I/V conversion, link/span code) with the generic enfilade core on raw
   tumblers behind conversion functions.  See `docs/TUMBLERS.md`.
5. **Make `NPLACES` configurable** in `headers/config.h` (like the word
   size) and test at 11 and 20.  Today a link in a version of a version
   already needs 12 digits.  Needed alongside: extend or check `bert.c`'s
   `primes[]` (20 entries), parameterize the unit-test boundary cases written
   for 11, and measure memory (a tumbler is ~12 + 4*NPLACES bytes) and speed
   (several hot loops scan all `NPLACES` digits).
6. **Variable-length tumblers** (long term; the original struct's unused
   `xvartumbler` / `varandnotfixed` fields suggest this was planned).  Best
   combined with 4.
7. **Settle the open questions** in `docs/TUMBLERS.md` section 8: whether
   V-positions are always two digits; how an account's `node.0.account`
   separator is created (nodes and accounts are both allocated with depth
   1); whether I-displacements can be negative.

## Debugging and checks

8. **Re-enable the stubbed consistency checks.**  Their call sites are under
   `CHECK_<AREA>`, but most of the functions were disabled at the source
   by the original authors: `asserttreeisok()` starts with
   `return (TRUE);`, `checkwholesubtree()` and `check()` with
   `return (0);`, `checkmodifiednotthere()`, `checkpointer()` and
   `checkspecandstringbefore()` with `return;`.  Re-enable them one at a
   time, as predicates returning bool used as `assert(treeisok(p))`,
   and investigate (and note) whatever they find.  Some were probably
   switched off for speed (a whole-tree walk on every insert), which no
   longer matters for tests.
9. **Commented-out debugging statements** (about 190 one-line
   `/*fprintf(...)*/`, `/*foo(...)*/`, `/*checkalloc(...)*/` and more in
   multi-line comments) to become `#if DEBUG_<AREA>` / `#if CHECK_<AREA>`
   code.  Most are entry/exit tracing that would make the default build
   very verbose; decide first whether tracing gets its own level (e.g.
   `#if DEBUG_DISK >= 2`) or switch.  Some will be stale and need fixing
   to compile.
10. **Turn debugging off by default** once things are stable: change
    `DEBUG ?= all` (and perhaps `CHECK`) in the Makefile; no code changes
    needed.  Tests keep everything on.

## Resources

11. **Raise the default sizes** chosen for 1980s machines: the initial
    core allocation (`ALLOCSIZE`, 3 MB, in `headers/alloc.h`) and its
    increment (`INCREMENTALALLOCSIZE`, 250 KB; both can be set in
    `.backendrc`), which bound how much of the enfilades stays cached in
    core before the grim reaper writes crums out and frees them; the disk
    block size (`XUBUFSIZ`, 1 KB, and `NUMDISKBLOCKSINLOAF`), which also
    limits crum size; the free-space bitmap (`NUMLOAFSOFBITMAP`, which caps
    the size of `enf.enf`); the daemon's client limit (`MAX_PLAYERS`, 25 in
    `socketbe.c`).  Changing the block or bitmap size changes the `enf.enf`
    format (allowed: there are no other clients).  Measure before and after.

## Daemon

12. **Restructure the multi-user daemon's I/O** (`bed.c`, `socketbe.c`):
   non-blocking, per-client input buffering so that one slow or stalled
   client cannot block the others and pipelined requests are not stranded
   in a stdio buffer; per-connection state (including the bert open-state,
   now keyed by player slot).  The REVIEW notes in those files list the
   symptoms.  Also: the daemon always writes an edit-request log,
   `ln<month>.<day>.<hour>:<minute>`, into the current directory (and
   crashes on the first edit if it cannot be created); make it an option
   like `-l`.

## Disk store (`enf.enf`)

13. **Crash consistency**: the header and bitmap are rewritten in place with
   no fsync and no atomic swap; an unclean shutdown can leave the file
   inconsistent or cause it to be silently re-initialized.  Consider a
   write-ahead or copy-on-write scheme.
14. **Explicit byte order** for the raw structures (file header, block
    header, free-space table), which are now in host byte order.
15. **Split crums that do not fit one disk block** instead of refusing them
    (`corediskout.c`).

## Tests

16. **Engine-level tests** for the code that is still untested: the 2D
    enfilade cutting and retrieval paths (`ndcuts.c`, `retrie.c` -- two
    fixes there have no test), rearrangement (`edit.c`), correspondence
    (`correspond.c`), links and the spanfilade.
17. **Protocol-level tests**: scripted FEBE sessions (insert, retrieve,
    rearrange, links, versions) against `backend` and several concurrent
    clients against `backenddaemon`.

## Tooling and strictness

18. **More compiler checks**: `-Wextra`, `-Wconversion`/`-Wsign-conversion`
    and `-Wcast-align` (about 60, 200 and 120 diagnostics when last
    measured); review the clang static analyzer's findings
    (`clang --analyze`, about 30, mostly null-dereference paths and dead
    stores).
19. **`.clangd` configuration** to silence clangd's "unused include"
    warning for the `xanadu.h` umbrella header.

## Review and clean-up

20. **Revisit decisions** made while fixing crashes: corrupt or
    inconsistent `enf.enf` data aborts rather than being reported; the
    daemon drops a client when writing to it fails; free-table entries
    larger than a block are dropped with a warning.  Some become request
    failures once item 1 exists.
21. **Remove dead code**: `#if 0` / `#ifdef UnDeFineD` / `if (FALSE && ...)`
    blocks, commented-out old logic (as opposed to debugging statements,
    item 9), debugging code in `test.c` that nothing calls, and unused
    globals and functions.
