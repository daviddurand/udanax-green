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

1. **Copy-on-write disk store with atomic checkpoints** (stage 1 of the
   storage design; stage 2 is item 28).  Today the header and bitmap are
   rewritten in place with no fsync and no atomic swap, new loaves are
   packed into blocks the committed state uses, refcount changes and the
   granf/spanf roots (at fixed blocks) are written in place, and an
   unclean shutdown can leave `enf.enf` inconsistent.  The write path is
   already nearly copy-on-write: a modified node's sons go to a new loaf,
   unmodified sons are shared by the old and new parent (that is what the
   refcounts track), and no loaf is shared otherwise (versions and copies
   build new trees), so a rewritten node's old loaf is garbage exactly.
   Decided 2026-12-23:
   - Two header slots (blocks 0 and 1), each with a magic number, format
     version, sequence number, block size, the granf and spanf root
     pointers, pointers to the space map and free list, and a checksum.
     Opening reads the newer valid slot.  An existing file with no valid
     slot (or an old format) is refused, never re-initialized; a new file
     is made only when `enf.enf` does not exist.
   - The roots are ordinary loaves (no fixed `GRANFDISKLOCATION` /
     `SPANFDISKLOCATION`).
   - A block the last checkpoint uses is never written.  New loaves are
     packed only into blocks allocated since the last checkpoint; partly
     filled blocks stay in memory for further packing.  Each block holds
     loaves of one owner (a document, or the granfilade, or the
     spanfilade) and records the owner in its header (for item 28).
   - Dead loaves (decided 2026-12-23): the old loaf of a rewritten node
     is dead at once (one hook, where a node gets a new loaf); loaves freed
     by deletion or rebalancing (many code paths, indistinguishable from
     the reaper releasing memory) are found by a sweep of just their
     owner's tree, run when its blocks look wasteful or at a quiet time.
     A block's owner is the document address (humber-encoded in the block
     header), or a marker for the granfilade / spanfilade.
   - Space accounting instead of refcounts (removed in format 3, with
     `changerefcount()` / `changeunterrefcount()` and their notes): per
     block, live bytes, live loaves and owner, in memory; saved at each
     checkpoint as a space map, with the free list, both copy-on-write.
     Opening never scans the whole file.  A loaf that dies (the old copy
     of a rewritten node, a deleted subtree) is released only once the
     next checkpoint is durable; a block whose loaves are all dead goes to
     the free list.
   - A checkpoint: write the new blocks, fsync, write the other header
     slot, fsync.  Short reads and writes are errors.  The daemon's idle
     flush becomes a checkpoint.
   - Tests: crash injection (cut the writes off after N blocks, reopen,
     expect exactly the last checkpoint) at every N; a full reachability
     sweep under `CHECK_DISK` verifies the space accounting (and later an
     offline `fsck`).
   The disk tests are in `tests/unit/data/engine-disk.txt`; its
   `delete-everything-of-a-large-document` scenario shows the space that
   still leaks (the note at the top of `src/diskspace.c`).  Done: the refcounts
   are gone (format 3); a committed block is never written and the old
   loaf of a rewritten node is freed after the next checkpoint
   (`src/diskspace.c`), so every crash point in `engine-crash.txt`
   recovers the last checkpoint; each block records its owner in its
   header (format 4; text crums shrank to 863 bytes to leave room for the
   longest owner); the space map, saved to new blocks at each checkpoint,
   replaced the bitmap (format 5; no size cap; short reads and writes are
   errors); every checkpoint under `CHECK_DISK` walks the trees on disk
   and checks the accounting (`sweepdisk()`).  Still to do: the owner
   sweep, which releases the loaves orphaned by deletion.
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
   combined with 7.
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

14. **Raise the default sizes** chosen for 1980s machines: the crum
    budget (`memory.crum_budget`, 3 MB by default, in `xanadu.toml` or
    with `-o`), which bounds how much of the enfilades stays cached in
    memory before the grim reaper writes crums out and frees them; the
    disk block size (`XU_BLOCKSIZE`, 1 KB, `headers/diskformat.h`), which
    also limits crum size (item 29); the daemon's client limit
    (`MAX_PLAYERS`, 25 in `socketbe.c`).  Changing the block size changes the `enf.enf`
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

## Storage management

28. **Storage management, stage 2** (after items 1-4): incremental
    compaction.  Propagate storage use up the trees like widths -- for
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
    locality, and raise the largest loaf.  With item 2, a checkpoint
    writes its new blocks as one sequential batch.  Overlaps item 14.
    Derive the fan-out (`MAXUCINLOAF` etc.) from the block size too.
    Testing: small blocks stress the disk code as a small crum budget
    stresses the reaper (more block boundaries, frees and crash points;
    with a derived fan-out, deeper trees and more splits), so `make
    check` should also run a 512-byte-block build, and a large-block one
    for the per-block limits (`MAXLOAVESPERBLOCK`, the 3-byte loaf
    length).

32. **An incremental space map**: each checkpoint rewrites the whole
    space map (`spacemapsave()`), about 10 bytes per block in use, so its
    cost grows with the file -- a problem once item 2 makes a checkpoint
    per request.  Split the map into pages, each covering a fixed range
    of block numbers, rewrite only the pages that changed (copy-on-write,
    like loaves) and save a small index of pages in the slot or in its
    own block.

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
