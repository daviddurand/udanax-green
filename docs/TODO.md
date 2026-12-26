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
change would need an undo, and an undo bug is silent corruption).  The
first steps, a copy-on-write disk store with atomic checkpoints (item 1)
and a checkpoint at the end of every editing request, with no disk writes
in the middle of a request (item 2), are done: see docs/storage.md
(sections 2.7 and 2.10).  In order:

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
   time again.  Group commit (one fsync for several requests): since TODO 34
   the two full syncs per changing request dominate wall time, and each
   forces the drive to flush its cache, so grouping requests into one sync
   is the main lever for both speed and SSD wear (docs/storage.md section
   3.2, "SSDs").  Needs deterministic replay (no dependence on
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

6. **Validators and debug assertions** -- specified in `docs/tumblers.md`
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
   tumblers behind conversion functions.  See `docs/tumblers.md`.
9. **Variable-length tumblers** (long term; the original struct's unused
   `xvartumbler` / `varandnotfixed` fields suggest this was planned).  Best
   combined with 7.  In memory only: on disk tumblers are already packed
   as humbers of variable length.
10. **Settle the open questions** in `docs/tumblers.md` section 8: whether
   V-positions are always two digits; how an account's `node.0.account`
   separator is created (nodes and accounts are both allocated with depth
   1); whether I-displacements can be negative.

## Debugging and checks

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

14. **Raise the default sizes** chosen for 1980s machines.  The crum
    budget is done (64 MB and a low-water mark of 98%, from the
    production-size benchmarks, `docs/storage.md` section 2.11).  Left:
    the disk block size (`XU_BLOCKSIZE`, 1 KB; `make BLOCKSIZE=N`), which
    also limits crum size (item 29), to be chosen again with
    `tools/bench.py` after item 36b; the daemon's client limit
    (`MAX_PLAYERS`, 25 in `socketbe.c`).  Changing the block size changes
    the `enf.enf` format (allowed: there are no other clients).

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

## Storage management

28. **Storage management, stage 2** (after items 2-4): incremental
    compaction.  *Superseded by item 36* (one node per block): dead space
    then goes away with its node's block, and underfilled nodes are
    recombine's job; what may remain is clustering a document's blocks.
    Kept as the record of the loaf design.  Propagate storage use up the trees like widths -- for
    each node, its subtree's live bytes and the bytes of the blocks they
    occupy -- so that waste is known per document, per subtree and for the
    global trees; repack the subtrees with the most waste into fresh
    blocks (descending from the root), triggered by a waste threshold so
    that the cost is amortized over the edits that caused it, at times
    chosen to bound delays.  Repacking clusters by document, then
    account, lays a subtree out in tree order (locality in memory) and may
    leave slack (a fill factor) so later inserts write fewer blocks.
    Attributing a shared block's dead space to its subtrees needs
    measuring first.
29. **Block size per file**, chosen when `enf.enf` is made (a compile-time
    setting like `PLACES`, recorded in the header and checked at open; a
    runtime value would need the arrays sized by `NUMBYTESINLOAF` to go).
    Larger blocks suit SSDs, which care more about write size than
    locality, and raise the largest loaf.  With a checkpoint per editing
    request (item 2, done), a checkpoint writes its new blocks as one
    sequential batch.  Overlaps item 14.
    (The fan-out follows the block size since item 36a: it is by bytes.)
    Testing: small blocks stress the disk code as a small crum budget
    stresses the reaper (more block boundaries, frees and crash points;
    deeper trees and more splits), so `make
    check` should also run a 512-byte-block build, and a large-block one
    for the per-block limits (`MAXLOAVESPERBLOCK`, the 3-byte loaf
    length).  `make BLOCKSIZE=N` builds them (own build directory); the
    engine and smoke tests pass at 512 and 4096, but `disk.txt`'s expected
    values (file sizes, block numbers, 600-byte loaves) assume 1 KB.  4 KB
    blocks hit `NEW-multiloaf.c:loaves-per-block` in the benchmarks until
    item 36a (fewer, larger loaves since).  With `PLACES=32`, the
    `crummemory` bounds of `engine-disk.txt` (the two apexes, 1024 bytes)
    are too small: larger crums.
36. **One node per block** (docs/storage.md section 3.2): the sons of an
    upper crum fill exactly one block, so a block dies exactly when its
    node is rewritten and dead space needs no compaction (replaces item
    28).  Step a, the fan-out by bytes with loaves kept, is done
    (docs/storage.md sections 2.4 and 2.11).  What is left:
    b. *The apex in its father's record and one node per block, together,
       as one step* (format 7): a POOM's apex in its orgl crum, the global
       apexes in the slot; disk pointers become block numbers; inside
       numbers, `multiloaf.c`, loaf masks and live bytes go; the space map
       shrinks to state and owner per block; one slab per node (the
       reaper's unit since item 35, so that freeing a node is one `free()`)
       and variable-length text in memory (each text crum now carries an
       863-byte array).  Show that `enf.enf` stays proportional to the live
       data.
    After it, and after item 37, re-run the production-size
    benchmarks (`tools/bench.py`, docs/storage.md section 2.11, including
    the block-size sweep) and
    revisit the default crum budget and block size: each of these changes
    what the best sizes are.
37. **Allocate each checkpoint's fresh blocks contiguously.**
    `diskalloc()` takes the lowest free blocks, so a checkpoint's blocks
    are scattered over the file and each lands in its own OS page and its
    own NAND page.  Take a contiguous run of free blocks per checkpoint (a
    bump allocator over free extents), so that a checkpoint is one
    sequential write whose pages die together -- the cheapest case for an
    SSD's flash translation layer.  Later: separate hot nodes (the upper
    levels, rewritten by nearly every checkpoint) from cold ones (leaves).
    After item 36b, where every node is a block from `diskalloc()`;
    re-run the size benchmarks after it.
38. **Reap after the reply.**  `dorequest()` (`src/xuerror.c`) runs the
    reaper (`reaptobudget()`) before the front end sends the reply, so the
    request that takes crum memory over the budget waits for the whole
    reap: before item 35, up to 0.6 s at 64 MB with a low-water mark of 50,
    40-50 ms at the default 98 (docs/storage.md section 2.11).  Nothing in the reply
    depends on it: everything is checkpointed and the reaper only frees.
    Send the reply first and reap afterwards (all front ends: `be.c`,
    `bed.c`, `xumain.c`, `engine_test`), or between reading requests when
    no input is waiting; the daemon would still make the next client wait.
    Item 35 (done) shortened the reaps themselves: at most 0.7 ms at 64 MB
    in the benchmarks, so this matters less now.
39. **Cut in bulk, then recombine what the cuts split.**  Every insert,
    delete and rearrange in a POOM cuts the tree (`makecutsnd()`,
    `src/ndcuts.c`), and a cut splits the crum it passes through at every
    level; `insertnd()` recombines only when something split, so the
    fragments stay: after 8,000 inserts at random places the long
    benchmark's POOM is 23 levels high, with about 2 bottom crums per leaf
    and 1.1 sons per upper crum (docs/storage.md section 2.11; 190 levels
    before item 36a).  Recombining after every insert gives 3 levels, 42
    sons per leaf and a seventh of the file, but took 22 s of CPU instead
    of 1.3: the cutting code moves the sons beyond a cut one at a time
    (`peelsoncorrectly()`, `newpeelcrumoffnd()`), each followed by
    `setwispupwards()`, which with the fan-out by bytes is quadratic in it
    per level, and the next cut splits again what recombine merged.  The
    same cost makes the 4 KB-block long session take 9 s of CPU and medium
    edits 3.8 s at 1 KB (2.9 before item 36a).  Move the sons beyond a cut
    as one batch into one new brother (fitting both once), then recombine
    the crums the cut touched.  In the code where most of the crashes fixed
    so far were: crash and narrow-fan-out tests (`test.max_sons`) first.

## Editing semantics

27. **Rearrange cuts past the end of the text** are accepted: the text
    moved there leaves a gap in the document (tests/unit/data/
    engine-edit.txt, `rearrange-past-the-end`).  Odd, but kept for now;
    decide whether to reject them or close the gap.
31. **The spanfilade only grows**: deleting or rearranging text never
    removes its spanfilade entries (reported while writing
    `docs/algorithms.md`; to be confirmed), so FINDDOCSCONTAINING also
    reports documents that once contained the text.  Find out whether
    that is the intended semantics (Xanadu's "permanent" history may
    want it) and, if not, whether entries should be removed or the
    answers filtered against the current POOMs.  Independent of the
    storage work: copy-on-write handles spanfilade loaves like any
    other.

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
