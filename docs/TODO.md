# Planned work

Tasks that have been discussed but are not specific bugs in the code
(those are `REVIEW(c17)` notes, listed in `docs/KNOWN_BUGS.md`), grouped
by topic.  The order in which we intend to do them is in `docs/PLAN.md`.

Item numbers are permanent (`PLAN.md` and commit messages refer to them):
a new item gets the next unused number, wherever it is placed, and a done
item is deleted, leaving a gap.  The git history keeps the record.

## Error handling, durability and recovery

The approach (discussed 2026-12-23): keep failing fast -- an internal error
aborts the process -- but make an abort cheap and safe, so that it loses at
most the request in progress, instead of trying to unwind a half-done
request (setjmp/longjmp with undo was considered and rejected: every state
change would need an undo, and an undo bug is silent corruption).  In
order:

1. **Copy-on-write disk store with atomic checkpoints.**  Today the header
   and bitmap are rewritten in place with no fsync and no atomic swap; an
   unclean shutdown can leave `enf.enf` inconsistent or cause it to be
   silently re-initialized; and the only point where the file is known to
   be consistent is `writeenfilades()` (at exit, and in the daemon only
   when no client is connected).  Meanwhile the grim reaper writes
   modified subtrees in the middle of requests (`ealloc()` ->
   `grimlyreap()` -> `reap()` -> `subtreewrite()` / `orglwrite()`, reached
   from every allocation).  Needed: a write never overwrites a block that
   the last checkpoint uses (check `disk.c` refcounts, and the in-place
   updates of packed blocks in `multiloaf.c` / `corediskout.c`); blocks
   freed after a checkpoint are reused only after the next one is durable;
   the root locations and free-space tables live in a header switched
   atomically (e.g. two alternating header slots with a sequence number and
   checksum, written after an fsync of the data).  Recovery reads the
   newest valid header; blocks written after it are simply free.
   Analysis (2026-12-23; notes in `corediskout.c`, `disk.c`, `multiloaf.c`,
   `diskalloc.c`): a process crash in `backend` is survivable today only
   because of the POOM refcount=2 leak; the daemon's idle `diskflush()` and
   the unpaired root writes are real crash windows; nothing is ever
   fsynced.  Changes, roughly in order: two header slots (sequence number,
   checksum, root pointers, free-table pointer, format version; never
   re-initialize silently); roots written to new loaves like other nodes
   instead of the fixed `GRANFDISKLOCATION` / `SPANFDISKLOCATION`; pack new
   loaves only into blocks allocated since the last checkpoint; **replace
   the in-block reference counts by reachability** (decided 2026-12-23:
   free space is what is not reachable from the checkpoint's roots,
   computed by a mark-and-sweep at checkpoint time -- this removes
   `changerefcount()` / `changeunterrefcount()` and their known bugs and
   changes the loaf format); release freed space only after the next
   checkpoint is durable; bitmap / free table saved as part of the
   checkpoint (or derived from the sweep); fsync and short-read/write
   checks; the daemon's idle flush becomes a real checkpoint.  The disk
   tests are in `tests/unit/data/engine-disk.txt`; its
   `disk-space-is-reused` scenario shows the refcount leak (notes at
   `corediskout.c:336` and `:395`), which is deliberately left until this
   item (decided 2026-12-23: fixing it alone opens a crash window).
2. **A checkpoint after every editing request** (correctness first,
   I/O-heavy): at the end of each request that changed something, write
   all modified crums and switch the header.  No disk writes in the middle
   of a request: the reaper runs only between requests, where -- every
   crum being unmodified after the checkpoint -- it only frees memory.
   Mid-request, `ealloc()` grows the pool (with the larger pools of item
   14) instead of reaping; only when the OS refuses memory does the server
   abort, which is safe after 1.  A supervisor (or the user) restarts it.
3. **Stop and audit error statuses** once 2 is in place: every operation
   -- above all the known bugs and the overflow conditions (results
   needing more than `NPLACES` digits are silently truncated in several
   places and abort in another; see "Overflow / silent truncation" in
   `docs/KNOWN_BUGS.md` and the `NEW-tumble.c:overflow` xfail cases) --
   must return a status that says what happened, so that we can tell a
   request that failed cleanly from one that aborted.  The rule: a request
   validates everything (client input, addresses, overflow, address-space
   limits) before it changes any state, and reports failure to the client
   from that phase; the `do*` functions are already `&&` chains with a
   mostly read-only prefix.  A failure after state has started to change
   is an internal error and aborts (the checkpoint makes that safe).
   Decide per condition which side it is on; client input is never
   checked with `assert()`.  The mechanism exists (`headers/xuerror.h`):
   such errors use `xu_fail(code, ...)`, and a request handler marks its
   phases with `xu_readphase()` / `xu_changephase()`; unmarked requests
   are entirely "change phase", so `xu_fail()` aborts in them.  The
   dispatcher (`dorequest()`) still aborts on a failed request; before it
   answers "request failed" instead, check that the read phases leave
   nothing behind when jumped out of (reserved crums, saved globals).
4. **A request log with replay**, so that requests stay durable without a
   checkpoint each: after a request completes successfully and changed
   something, append it (with its account and connection context) to a
   log, fsync, then reply; recovery = last checkpoint + replay.  Requests
   that crash are never logged, so replay cannot crash on them again.
   Then checkpoint only every N requests / log size / when idle, and, with
   copy-on-write, let the reaper write modified crums to new blocks at any
   time again.  Group commit (one fsync for several requests) if the fsync
   is the bottleneck.  Needs deterministic replay (no dependence on
   pointer values, uninitialized memory or reaper timing -- keep the checks
   on), and a checkpoint before changing the code version.  Start from the
   daemon's existing edit log (`ln<date>`, `logstuff` / `interfaceinput`
   in `get1fe.c`, `get2fe.c`), which today logs requests as they are read
   (failed ones too), without context or fsync.  A replayable log is also a
   functional test (record, replay from an empty `enf.enf`, compare
   retrievals) and a crash test (kill at random points, recover, compare).
5. **Optional: restart in-process** -- on an internal error, longjmp to the
   request loop, discard the in-core state and reload from the last
   checkpoint (plus log), keeping the client connections.  Needs every
   global (bert open-state, allocator, reaper lists) to be resettable.

## Tumblers

6. **Validators and debug assertions** -- specified in `docs/TUMBLERS.md`
   section 7: kind validators (I-address, V-position, displacement,
   one-story, span key) and assertions at request boundaries, address
   allocation, arithmetic (the round-trip invariant `b + (a - b) == a`),
   `tumblerintdiff()`, the I-to-V width conversion in `insertpm()`,
   `tumblerincrement()` shifts, and enfilade consistency.  Enabled in debug
   builds and tests.
7. **Typed tumblers**, after 6 shows where the roles are certain: either a
   runtime role tag (the unused `varandnotfixed` byte of the tumbler struct
   is free) or distinct C types at module boundaries (requests, allocation,
   I/V conversion, link/span code) with the generic enfilade core on raw
   tumblers behind conversion functions.  See `docs/TUMBLERS.md`.
8. **Make `NPLACES` configurable** in `headers/config.h` (like the word
   size) and test at 11 and 20.  Today a link in a version of a version
   already needs 12 digits.  Needed alongside: extend or check `bert.c`'s
   `primes[]` (20 entries), parameterize the unit-test boundary cases written
   for 11, and measure memory (a tumbler is ~12 + 4*NPLACES bytes) and speed
   (several hot loops scan all `NPLACES` digits).
9. **Variable-length tumblers** (long term; the original struct's unused
   `xvartumbler` / `varandnotfixed` fields suggest this was planned).  Best
   combined with 7.
10. **Settle the open questions** in `docs/TUMBLERS.md` section 8: whether
   V-positions are always two digits; how an account's `node.0.account`
   separator is created (nodes and accounts are both allocated with depth
   1); whether I-displacements can be negative.

## Debugging and checks

11. **Re-enable the stubbed consistency checks.**  Their call sites are under
   `CHECK_<AREA>`, but most of the functions were disabled at the source
   by the original authors: `asserttreeisok()` starts with
   `return (TRUE);`, `checkwholesubtree()` and `check()` with
   `return (0);`, `checkmodifiednotthere()`, `checkpointer()` and
   `checkspecandstringbefore()` with `return;`.  Re-enable them one at a
   time, as predicates returning bool used as `assert(treeisok(p))`,
   and investigate (and note) whatever they find.  Some were probably
   switched off for speed (a whole-tree walk on every insert), which no
   longer matters for tests.
12. **Commented-out debugging statements** (about 190 one-line
   `/*fprintf(...)*/`, `/*foo(...)*/`, `/*checkalloc(...)*/` and more in
   multi-line comments) to become `#if DEBUG_<AREA>` / `#if CHECK_<AREA>`
   code.  Most are entry/exit tracing that would make the default build
   very verbose; decide first whether tracing gets its own level (e.g.
   `#if DEBUG_DISK >= 2`) or switch.  Some will be stale and need fixing
   to compile.
13. **Turn debugging off by default** once things are stable: change
    `DEBUG ?= all` (and perhaps `CHECK`) in the Makefile; no code changes
    needed.  Tests keep everything on.

## Resources

14. **Raise the default sizes** chosen for 1980s machines: the initial
    core allocation (`ALLOCSIZE`, 3 MB, in `headers/alloc.h`) and its
    increment (`INCREMENTALALLOCSIZE`, 250 KB; both can be set in
    `.backendrc`), which bound how much of the enfilades stays cached in
    core before the grim reaper writes crums out and frees them (and, with
    item 2, how big a single request can be before the pool must grow); the
    disk block size (`XUBUFSIZ`, 1 KB, and `NUMDISKBLOCKSINLOAF`), which
    also limits crum size; the free-space bitmap (`NUMLOAFSOFBITMAP`, which caps
    the size of `enf.enf`); the daemon's client limit (`MAX_PLAYERS`, 25 in
    `socketbe.c`).  Changing the block or bitmap size changes the `enf.enf`
    format (allowed: there are no other clients).  Measure before and after.

## Daemon

15. **Restructure the multi-user daemon's I/O** (`bed.c`, `socketbe.c`):
   non-blocking, per-client input buffering so that one slow or stalled
   client cannot block the others and pipelined requests are not stranded
   in a stdio buffer; per-connection state (including the bert open-state,
   now keyed by player slot).  The REVIEW notes in those files list the
   symptoms.  The daemon's always-on edit log
   (`ln<month>.<day>.<hour>:<minute>` in the current directory) becomes the
   request log of item 4.

## Disk store (`enf.enf`)

16. **Explicit byte order** for the raw structures (file header, block
    header, free-space table), which are now in host byte order.
17. **Split crums that do not fit one disk block** instead of refusing them
    (`corediskout.c`).

## Tests

18. **Engine-level tests** for the code that is still untested: links and
    the spanfilade (CREATELINK, FOLLOWLINK, FINDLINKS..., FINDDOCSCONTAINING),
    many versions of one document, and the 2D enfilade cutting and
    retrieval paths beyond what editing exercises (`ndcuts.c`, `retrie.c` --
    two fixes there have no test).  Writing and reading enfilades on disk,
    rearrangement, insert, delete, copy and SHOWRELATIONOF2VERSIONS are
    covered by `tests/unit/data/engine-edit.txt` and `engine-disk.txt`.
19. **Protocol-level tests**: scripted FEBE sessions (insert, retrieve,
    rearrange, links, versions) against `backend` and several concurrent
    clients against `backenddaemon`.

## Protocol

25. **Exactly one reply per request.**  Check every request handler: a
    handler that writes part of a reply and then fails, or answers before
    doing the work (as rearrange did), leaves the client reading replies out
    of step or misinformed.
26. **A better protocol** (long term): FEBE is a 1980s ad-hoc text format
    -- 7-bit text, no escaping, no request ids, one "?" for every kind of
    failure.  Length-prefixed requests (PLAN) fix the framing only.

## Editing semantics

27. **Rearrange cuts past the end of the text** are accepted: the text
    moved there leaves a gap in the document (tests/unit/data/
    engine-edit.txt, `rearrange-past-the-end`).  Odd, but kept for now;
    decide whether to reject them or close the gap.

## Tooling and strictness

20. **More compiler checks**: `-Wextra`, `-Wconversion`/`-Wsign-conversion`
    and `-Wcast-align` (about 60, 200 and 120 diagnostics when last
    measured); review the clang static analyzer's findings
    (`clang --analyze`, about 30, mostly null-dereference paths and dead
    stores).
21. **`.clangd` configuration** to silence clangd's "unused include"
    warning for the `xanadu.h` umbrella header.

## Review and clean-up

22. **Revisit decisions** made while fixing crashes: corrupt or
    inconsistent `enf.enf` data aborts rather than being reported; the
    daemon drops a client when writing to it fails; free-table entries
    larger than a block are dropped with a warning.  Some become request
    failures with item 3.
