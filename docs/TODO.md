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

## Daemon

8. **Restructure the multi-user daemon's I/O** (`bed.c`, `socketbe.c`):
   non-blocking, per-client input buffering so that one slow or stalled
   client cannot block the others and pipelined requests are not stranded
   in a stdio buffer; per-connection state (including the bert open-state,
   now keyed by player slot).  The REVIEW notes in those files list the
   symptoms.

## Disk store (`enf.enf`)

9. **Crash consistency**: the header and bitmap are rewritten in place with
   no fsync and no atomic swap; an unclean shutdown can leave the file
   inconsistent or cause it to be silently re-initialized.  Consider a
   write-ahead or copy-on-write scheme.
10. **Explicit byte order** for the raw structures (file header, block
    header, free-space table), which are now in host byte order.
11. **Split crums that do not fit one disk block** instead of refusing them
    (`corediskout.c`).

## Tests

12. **Engine-level tests** for the code that is still untested: the 2D
    enfilade cutting and retrieval paths (`ndcuts.c`, `retrie.c` -- two
    fixes there have no test), rearrangement (`edit.c`), correspondence
    (`correspond.c`), links and the spanfilade.
13. **Protocol-level tests**: scripted FEBE sessions (insert, retrieve,
    rearrange, links, versions) against `backend` and several concurrent
    clients against `backenddaemon`.

## Tooling and strictness

14. **More compiler checks**: `-Wextra`, `-Wconversion`/`-Wsign-conversion`
    and `-Wcast-align` (about 60, 200 and 120 diagnostics when last
    measured); review the clang static analyzer's findings
    (`clang --analyze`, about 30, mostly null-dereference paths and dead
    stores).
15. **`.clangd` configuration** to silence clangd's "unused include"
    warning for the `xanadu.h` umbrella header.

## Review and clean-up

16. **Revisit decisions** made while fixing crashes: corrupt or
    inconsistent `enf.enf` data aborts rather than being reported; the
    daemon drops a client when writing to it fails; free-table entries
    larger than a block are dropped with a warning.  Some become request
    failures once item 1 exists.
17. **Remove dead code**: `#if 0` / commented-out blocks, the
    `DISTRIBUTION` variants, debugging code in `test.c` that nothing calls,
    and unused globals and functions.
