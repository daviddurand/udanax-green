# Planned work

Tasks that have been discussed but are not specific bugs in the code
(those are `REVIEW(c17)` notes, listed in `docs/KNOWN_BUGS.md`), grouped
by topic.  The order in which we intend to do them is in `docs/PLAN.md`.

Item numbers are permanent (`PLAN.md` and commit messages refer to them):
a new item gets the next unused number, wherever it is placed, and a done
item is deleted, leaving a gap; what it built is described in the current
docs, and anything worth keeping about how (designs replaced,
measurements) goes to `docs/history/`.  The git history keeps the item's
text.  Designs for items not yet done are in `docs/design/`.

## Error handling, durability and recovery

The approach (discussed 2026-12-23): keep failing fast -- after an internal
error nothing in memory is trusted: the engine restarts in-process from the
store, keeping the connections, or the process aborts (`docs/protocol.md`
section 3) -- and make that cheap and safe, so that it loses at most the
request in progress, instead of trying to unwind a half-done request
(setjmp/longjmp with undo was considered and rejected: every state change
would need an undo, and an undo bug is silent corruption).  The
disk store is copy-on-write with atomic checkpoints, with no disk writes
in the middle of a request, and each changing request is made durable by
the request log before its reply (`docs/storage.md` sections 2.7, 2.10
and 2.13).

66. **Restart after internal errors outside a request** (not scheduled;
    left over from item 5, 2026-12-31): the engine restarts in-process
    only from `dorequest()`; an internal error in the daemon's main loop
    -- the idle checkpoint, the log sync after a round of requests (group
    commit), the checkpoint at the last client's departure -- still
    aborts the process and drops every connection.  A restart point in
    the event loop, with the same reset and replay; what the clients of
    the round whose sync failed receive (their replies are not yet sent:
    code 7, or a retry after the restart).  Tests: inject an internal
    error at each such point (`test.internal_error_at`); the other
    connections survive and see the state of the last answered request.

## Tumblers

7. **Typed tumblers**, where the validators and assertions
   (`docs/tumblers.md` section 7) show the roles are certain: either a
   runtime role tag (the unused `varandnotfixed` byte of the tumbler struct
   is free) or distinct C types at module boundaries (requests, allocation,
   I/V conversion, link/span code) with the generic enfilade core on raw
   tumblers behind conversion functions.  See `docs/tumblers.md`.
9. **Variable-length tumblers** (long term; the original struct's unused
   `xvartumbler` / `varandnotfixed` fields suggest this was planned).  Best
   combined with 7.  In memory only: on disk tumblers are already packed
   as humbers of variable length.  One option to explore: keep tumblers
   packed in memory too (humbers, as on disk), with arithmetic on the
   packed form or unpacked on demand.  64-bit digits (the ordinary build)
   make a fixed tumbler 144 bytes instead of 80 and crum memory 26 to 64%
   larger than the small build's (`docs/storage.md` 2.11), while a typical
   packed tumbler takes 5 to 15 bytes, which makes this more attractive.
   Measured 2026-12-31 (`docs/design/tumblers.md`): tumbler handling is
   67 to 82% of an edit's CPU (compares, `absadd()` and its whole-mantissa
   copies, `nstories()` scanning from place 16, `tumblerpackedsize()`);
   an inline form -- a count and the significant digits, 32 bits each,
   inline up to 8 to 12 (8 hold 95 to 99% of the tumblers held, 12 all
   those seen, the deepest a version chain's 13) -- does the per-son walks
   in 0.3 to 0.6 of the time (*estimate*: 30 to 50% less CPU per edit,
   crum memory about 13 MB instead of 30 in the medium edit), and would
   replace the `NPLACES` limit by a limit in bytes from node fit (section
   7 there).  The packed form loses on the walks (compare and add 1.5 to
   2.7 times slower) and is not a good in-memory form.  Do it after TODO
   69, which takes most of the CPU saving without changing the
   representation, and with TODO 7 (a role tag in the same header word).
10. **Settle the open questions** in `docs/tumblers.md` section 8: how an
   account's `node.0.account` separator is created (nodes and accounts are
   both allocated with depth 1); whether I-displacements can be negative;
   whether anything else depends on `nstories(0)` being 1 and on
   `tumblerlength(0)` (the packed form does: zero is written with one
   digit).
## Debugging and checks

12. **Commented-out debugging statements** (about 115 one-line
   comments holding a call, `/*fprintf(...)*/`, `/*foo(...)*/`,
   `/*checkalloc(...)*/`, and more in multi-line comments, among
   explanatory code samples; counted 2026-12-30) to become `#if DEBUG_<AREA>` / `#if CHECK_<AREA>`
   code.  Most are entry/exit tracing that would make the tests' build
   (`DEBUG=all`) very verbose; decide first whether tracing gets its own level (e.g.
   `#if DEBUG_DISK >= 2`) or switch.  Some will be stale and need fixing
   to compile.

## Resources

Nothing is planned here.

## Daemon

The daemon is one thread, a `poll()` event loop (`docs/protocol.md`
section 2; threads and a process per client were considered: the engine's
global state serializes requests anyway, and one process owns `enf.enf`);
what is planned for it is in `docs/design/protocol-2.md`.  Protocol 2
(the handshake, framing, failure replies and requests; FEBE evolved in
place, a new protocol was considered and not chosen) is built:
`docs/protocol.md` section 1.

54. **Authentication** (not scheduled; when there are remote users): a
   login that proves the account, e.g. challenge-response with a
   per-account secret, in the protocol 2 handshake.  The daemon has
   none: the `REVIEW(c17)` note in `src/socketbe.c`
   (`docs/KNOWN_BUGS.md`).
## Large data (`docs/design/large-data.md`)

Decided 2026-12-27 (`docs/design/large-data.md` section 2): 64-bit humbers; all
content out of the trees into an append-only byte stream kept in external
segment files; the byte as the atom; imported content cloned or copied
into Xanadu's directory, never referenced in place (all built: items 42,
43, 45, 46).

44. **Segment rewrites**: sealing the active segment by age (it is sealed
    when full: `docs/storage.md` 2.12);
    compression of sealed segments in independent frames with a seek table
    (e.g. zstd's seekable format), only where a sample compresses, the
    codec recorded in the segment table, with a cache of decompressed
    frames; merging small segments; moving a segment to another device;
    verification against per-frame or per-segment checksums.  One
    mechanism for all: write the new file, sync it and its directory,
    switch the table entry at the next checkpoint, delete the old file
    after that checkpoint commits -- and after any backup being made
    (`docs/storage.md` 2.14: its pin keeps blocks, not segment files, and
    it may be copying the old file); a backup's hard links keep a removed
    file's bytes in the backups.  Deduplication by content hash is
    possible later.
47. **Deleting content from a permanent store** (legal takedowns, privacy
    requests): decide the policy -- set aside for now (2026-12-27).  With segments, bytes can be blanked by a
    segment rewrite (item 44), leaving I-space, POOMs and links intact;
    retrieving them then fails with a specific error.  Backups
    (`docs/storage.md` 2.14) keep the bytes: the policy must say what
    happens to them.

## Storage management

37. **Allocate each checkpoint's fresh blocks contiguously.**
    `diskalloc()` takes the lowest free blocks, so a checkpoint's blocks
    are scattered over the file (1.1 to 1.9 blocks per run at every block
    size) and each lands in its own file-system page.  *Measured and
    deferred* (2026-12-26; `docs/history/storage.md` section 7, "Where each
    checkpoint's blocks go"; prototype on the unmerged branch
    `todo-37-run-allocator-prototype`): a run per checkpoint, in the first
    free stretch of at least G blocks, halves the 4 KB pages a checkpoint
    dirties at 1 KB blocks but costs 2 to 5 times the file, because block
    lifetimes vary within a checkpoint and the survivors break each run
    into holes shorter than G; leaves in a run of their own did not help.
    Worth doing only with a cleaner that moves live blocks out of mostly
    empty regions (rewriting them, and their path, at the next
    checkpoint), or with hole punching for free stretches
    (`F_PUNCHHOLE`, `fallocate()`) so that the space is given back to the
    drive.  With content outside the trees `enf.enf` holds only trees and
    is much smaller (1.2 MB instead of 21.2 after the medium load,
    `docs/storage.md` 2.11), so the cost in file size matters less:
    re-measure.  Checkpoints are rare too since the request log (TODO 4):
    one every 10,000 changing requests or when modified crums fill the
    budget, each writing every node changed since the one before (100 to
    850 blocks in the benchmarks), so what contiguous runs (and one
    `pwritev()` per checkpoint) would save is the length of a
    checkpoint's pause, not time per request; the writes' share of the
    request time when every request checkpointed is in
    `docs/history/storage.md` section 7.

70. **Shorter packed keys** (investigation, not scheduled; suggested
    2026-12-31 with TODO 29): how much of a node is the sons' tumblers,
    and could they be packed shorter?  Every son stores its dsp and wid
    in full in each dimension (length, exponent and every digit as a
    humber, `tumblerfixedtoptr()`), and a POOM bottom crum also its home
    document; brothers' keys share long prefixes (the V-dsps of a POOM's
    sons, the I-addresses under one document, the home document repeated
    in every son).  Candidates: each son's dsp as a difference from the
    previous brother's (the sons then written in key order); a prefix shared by
    all the sons stored once in the node header; the home document once
    per node with an index per son; and, in memory, tumblers shorter than
    `NPLACES` digits (TODO 9), which would also cheapen the copies of
    TODO 69.  First measure what the bytes of a node are (a histogram of
    field sizes over the benchmark databases, by tree and level), then
    estimate the gain: fewer blocks and smaller checkpoints for the same
    trees, or a larger fan-out at the same block size -- which costs CPU
    until the per-son scans of TODO 69 are cheaper.  A format change.
    Measured 2026-12-31 (`docs/design/tumblers.md` section 5, TODO 71):
    the dsps of bottom crums are short (relative to the father: a POOM's
    1 to 4 digits, widths 1), the long keys are absolute addresses (an
    upper POOM crum's I-dsp, 9 digits; a spanfilade crum's document dsp,
    4 to 10, and homedoc, 6 to 7), and a quarter of all tumblers are zero
    (each packed in 3 bytes, `nstories(0)` being 1).  Shorter keys do not
    follow from TODO 9: the in-memory form should not be the packed one.

## Enfilade algorithms

67. **Cheaper edits than cutting** (not scheduled; decided 2026-12-31):
    the cuts show in profiles.  In the long session at 4 KB blocks (8,000
    inserts of 40 characters at random places in one document, each
    retrieved; 64 MB, no syncs; 1.4 s of CPU; profiled with macOS's
    `sample` on 2026-12-31 at a99956a) about 40% of the CPU is the
    inserts' cuts (`makegappm()` -> `makecutsnd()`: the fixed-point loops
    of `cutsons()` and `makecutsbackuptohere()`, a third of it
    `setwispupwards()` after each cut) and about 25% `recombinepm()` (half
    of that `sonsbytes()` of the sons it compares); the checkpoints, the
    log and the retrievals are under 10% together.  Either edit by descent
    (`docs/NOTES.md` note 4: walk down only through the crums that
    straddle a cut and apply each section's action -- shift, free, nothing
    -- to whole subtrees, slicing only bottom crums, so that no upper crum
    is split and an insert leaves nothing to recombine), or keep the cuts
    and make them cheaper (one `setwispupwards()` per crum after all its
    cuts; a node's size computed once, note 2).  Profile again first, at 2
    KB blocks too.

69. **Per-son scans that grow with the block size** (scheduled 2026-12-31;
    found 2026-12-31 while measuring block sizes, TODO 29): an edit's CPU
    grows with the fan-out, and so with the block size, much faster than
    the trees get shallower.  In the long session (30,000 inserts of 40
    characters at random places, each retrieved; 64 MB, no syncs; macOS's
    `sample`, branch `todo-29-block-size`) 8 KB blocks took 10.5 s of CPU
    against 3.5 at 1 KB, and the benchmarks of `docs/storage.md` 2.11 show
    the same (medium edit 0.7, 0.8, 1.3 and 1.8 s from 1 to 8 KB; long 0.8,
    1.5, 1.5, 2.4).  POOM leaves have about 10 sons at 1 KB and 180 at
    8 KB, but the POOM is only 3 to 4 levels high at 1 KB and 2 at 8 KB.
    Three walks over every son of a node, repeated on each node along the
    path of every edit, take most of the time (inclusive shares, 1 KB /
    8 KB): `sonsbytes()` 18% / 31% (`src/genf.c`: the packed size of all
    the sons, recomputed whenever asked -- by `recombinepm()` for each
    changed pair of brothers, by `toomanysons()` after each insert, by
    `takeovernephewsnd()` after each merge -- each son packing 4 or 5
    tumblers through `tumblerpackedsize()` and `nstories()`);
    `cutsons()` and its `whereoncrum()` on every son 25% / 40% (a POOM's
    sons are not in V order, so every one is tested against the knives);
    `setwispnd()` 47% / 24% (a crum's wisp recomputed from all its sons,
    with whole 16-place tumblers copied by `absadd()`).  Remedies, cheapest
    first: keep each crum's `sonsbytes()` with it, adjusted when a son is
    added, removed or changes size (or check the size while packing,
    `docs/NOTES.md` note 2); keep a 2D crum's sons in V order, so that a
    cut or a search stops at the first son past it; a cheaper tumbler
    add (no copy of the whole mantissa).  Overlaps TODO 67 (editing by
    descent would make fewer, not cheaper, walks) and TODO 9 (cheaper
    steps through a variable-length tumbler form).  Measured 2026-12-31
    (`docs/design/tumblers.md`, TODO 71), self time in the tumbler
    functions, 1 / 2 / 4 / 8 KB: 67 / 76 / 80 / 82% in the long session,
    69 / 74 / 75 / 80% in the medium edit -- compares 11 to 35%,
    arithmetic 17 to 25%, packed sizes 10 to 30% (rising with the block
    size), copies of whole tumblers 14 to 23% (`absadd()` copies the
    mantissa and then the answer: a third of its time).  Do this item
    first, before TODO 9: the cached `sonsbytes()`, an `absadd()` that
    writes in place and copies only the significant digits, and a digit
    count kept in the tumbler (the unused `varandnotfixed` byte, so that
    `nstories()`, compares and copies stop at the last digit) take a half
    to two thirds of what a variable-length form would save (*estimate*),
    with no change of representation.  Also look at the long session at
    4 KB: with 30,000 inserts it took 17.8 s of CPU against 6.9 at 2 KB
    and 10.5 at 8 KB, 71% of it `setwispnd()` under `recombinepm()`.  Measure again at each
    block size afterwards: the default stays 2 KB (decided with the user
    2026-12-31) because 4 KB costs 30 to 60% more CPU in the edits today;
    4 KB (one block per page of most file systems and SSDs) is preferred
    once it costs little.

## Editing semantics

27. **Rearrange cuts past the end of the text** are accepted: the text
    moved there leaves a gap in the document (tests/unit/data/
    engine-edit.txt, `rearrange-past-the-end`).  Odd, but kept for now;
    decide whether to reject them or close the gap.
31. **The spanfilade only grows**: deleting or rearranging text never
    removes its spanfilade entries (`dodeletevspan()` and `dorearrange()`
    change only the POOM; checked 2026-12-30), so FINDDOCSCONTAINING also
    reports documents that once contained the text.  Find out whether
    that is the intended semantics (Xanadu's "permanent" history may
    want it) and, if not, whether entries should be removed or the
    answers filtered against the current POOMs.  Independent of the
    storage work: copy-on-write handles spanfilade nodes like any
    other.
56. **A request for where content was typed** (not urgent): which parts
    of a document (within given V-spans) were typed into document D --
    the parts whose I-addresses lie under D's text space, D.0.1.  Needs
    nothing new stored: the I-address is the origin, and the lookup is
    `retrieverestricted()` of the document's POOM restricted in I (as
    `correspond.c` and `sporgl.c` already restrict).  A new FEBE request,
    in protocol 2's numbering (`docs/design/protocol-2.md`); the answer
    as V-spans of the document, per origin document, or as span pairs
    like SHOWRELATIONOF2VERSIONS.
57. **Record and query which document content was copied from** (not
    urgent): a POOM bottom crum has a homedoc (`type2dbottomcruminfo`),
    but only a link's POOM fills it in (the document each piece of an
    end was made from); a document's crums all get 0, because COPY and
    CREATENEWVERSION insert content as I-spans (`docopy()`,
    `docopyinternal()`), losing the source.  If E copies from C what C
    had copied from D, the I-address says D and the homedoc would say C.
    Pass the source document through (the sporgls of
    `specset2sporglset()` carry it), so that each crum records it -- the
    field is already in `enf.enf` (packed, so a zero costs a byte; a
    document address costs more, and fewer crums fit a node), and an
    insert already extends a crum only if the homedocs match
    (`insertnd.c`), so crums would also be split by source -- and add a FEBE
    request answering "which parts of E came from C" with the homedoc
    restriction of `retrieverestricted()`, which is implemented and
    tested (`retrieve-restricted-by-homedoc` in `engine.txt`) but used by
    no request (`docs/NOTES.md` note 18).  INSERT's own text would get
    the document itself.
68. **FOLLOWLINK's result sorted and merged per document** (not
    scheduled; decided 2026-12-31), as RETRIEVEENDSETS's is: one V-spec
    per document, in the order the documents first appear, its V-spans
    sorted and merged (`addtospanset()`).  `linksporglset2specset()`
    (`src/sporgl.c`) makes consecutive pieces of one document one V-spec,
    but a document whose pieces are not consecutive appears more than
    once, and its V-spans are in I order.  A change of behaviour:
    `docs/algorithms.md` 5.8 and the expected values in
    `tests/unit/data/engine-links.txt` change with it.
