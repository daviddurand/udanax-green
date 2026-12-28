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

The approach (discussed 2026-12-23): keep failing fast -- an internal error
aborts the process -- but make an abort cheap and safe, so that it loses at
most the request in progress, instead of trying to unwind a half-done
request (setjmp/longjmp with undo was considered and rejected: every state
change would need an undo, and an undo bug is silent corruption).  The
disk store is copy-on-write with atomic checkpoints, one at the end of
every changing request, with no disk writes in the middle of a request
(`docs/storage.md` sections 2.7 and 2.10).  What remains, in order:

3. **Stop and audit error statuses** (design in
   `docs/design/protocol-2.md` section 3; a read-phase failure reaches the
   client as a failure reply with a code, `docs/protocol.md` section 3):
   every operation -- above all the known bugs and the overflow
   conditions (results needing more than `NPLACES` digits are silently
   truncated in several places and abort in another; see "Overflow / silent truncation" in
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
   (INSERT, COPY, REARRANGE, DELETEVSPAN, XACCOUNT, OPEN, CLOSE, QUIT) are
   entirely "change phase", so `xu_fail()` aborts in them.  Each FALSE
   return of a `do*` function, answered with code 7 ("failed, not
   classified": `failed()` in `src/fns.c`), becomes an `xu_fail()` with its
   proper code (not found, not permitted,
   bad input, ...) in the read phase, or an internal error after it; the
   `gerror()`s clients can reach (`do1.c` createnewversion, the
   `tumble.c` note), the ignored `docopyinternal()` result (`do1.c`)
   and the aborts on a span whose arithmetic overflows in COPY,
   DELETEVSPAN and CREATELINK (the `do1.c` notes on `docopy()`,
   `dodeletevspan()`, `docreatelink()`) are part of it.  Decided
   (2026-12-27): a request is refused as soon as possible, so an address
   with no room for its content is refused when it is allocated:
   CREATENEWDOCUMENT and CREATENEWVERSION fail with code 2, before
   anything changes, when the new document's address leaves fewer than 3
   places for its content's I-addresses (doc.0.1.N, doc.0.2.N; with 16
   places, more than 13 digits -- the 8th version in a chain from
   1.1.0.1.0.1).  Today such documents are made, and INSERT into them
   aborts (the `granf2.c` note), a version of 16 digits aborts while its
   content is copied and COPY into one aborts (the `spanf1.c` note), and
   SHOWRELATIONOF2VERSIONS of one fails with code 2 because its reply
   writes each position as one tumbler doc.0.1.N.  Tests: a `febe` case per condition, expecting its
   failure code; the xfail cases of the notes it fixes.  Also revisit the
   decisions made while fixing crashes (was item 22): corrupt or
   inconsistent `enf.enf` data aborts rather than being reported, and the
   daemon drops a client when writing to it fails -- decide with the user
   which become request failures.
4. **A request log with replay**, so that requests stay durable without a
   checkpoint each (design in `docs/design/protocol-2.md`): after a request
   completes successfully and changed something, `dorequest()` appends a
   record -- sequence number, account, connection, the raw framed request
   bytes (already in the task's request buffer), a checksum -- to a log
   next to `enf.enf`, syncs it, then lets the reply go (`dorequest()` is
   the one place a reply leaves).  Recovery: the last
   checkpoint, whose slot records the sequence number of the last request
   it includes, then replay of the later records in replay mode (no reply,
   no per-request checkpoint, no bert checks: the request was permitted
   when it ran; a replay failure is an internal error; a torn last record is
   dropped).  Requests that fail or crash are never logged, so replay cannot
   crash on them again; read-only requests are not logged.  Checkpoints
   become rare: every N requests, log bytes, idle seconds, a clean
   shutdown, and when modified crums near the crum budget (the reaper
   cannot free them unwritten).  Open question: the triggers' defaults,
   to be proposed to the user from `tools/bench.py` measurements, whose
   wall time is today the two full syncs per changing request, a quarter
   as many syncs is the target.  Both front ends (backend and
   daemon), one sync per request; group commit is item 51.  Needs
   deterministic replay (no dependence on pointer values, uninitialized
   memory or reaper timing -- keep the checks on), and a checkpoint before
   changing the code version (the log holds protocol bytes).  The
   daemon's edit log (`ln<date>`, `logstuff` / `interfaceinput` in
   `get1fe.c`, `get2fe.c`, the `bed.c` note on its unchecked `fopen()`)
   goes.  Tests: engine-level scenarios that restart without a checkpoint
   and check what replay restores; crash cases (as `engine-crash.txt`) cut
   off in the log append, in the checkpoint, and with a torn last record;
   record a session, replay it into an empty `enf.enf` and compare
   retrievals; the kill-at-random-points test with item 19's client; the
   benchmarks before and after.  Later, not scheduled: let the reaper
   write modified crums to fresh blocks between checkpoints, so that memory
   no longer forces checkpoints.  With content outside the trees
   (item 43), a request that carries large content (an import or upload)
   should be logged with its content named by stream address rather than
   as raw bytes, so that it is not written twice; the segment is synced
   before the log record (`docs/design/large-data.md` section 4).
51. **Group commit** (after items 4 and 15): one log sync for several
   requests.  Each sync forces the drive to flush its cache, so grouping is
   the main lever for both speed and SSD wear (`docs/storage.md` section
   3, "SSDs").  In the event loop: run the whole requests that are ready
   (one per connection per round), append each changing one to the log,
   sync once, then release all the round's replies (no reply may show state
   a crash could still lose).  Tests: protocol tests with several clients
   (replies arrive, in order per connection); a kill between the appends
   and the sync loses only unanswered requests; a benchmark with
   concurrent clients.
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
   as humbers of variable length.  One option to explore: keep tumblers
   packed in memory too (humbers, as on disk), with arithmetic on the
   packed form or unpacked on demand.  Item 42 (64-bit digits) takes a
   fixed tumbler from 80 to 144 bytes and crum memory up by 26 to 64%
   (measured, `docs/design/large-data.md` 3.1.1), while a typical packed tumbler
   takes 5 to 15 bytes, which makes this more attractive.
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
    budget and the block size have been raised (`docs/storage.md` section
    3); left: the daemon's client limit (`MAX_PLAYERS`, 25 in
    `socketbe.c`) becomes a setting with item 15.
58. **SHOWRELATIONOF2VERSIONS in time proportional to its input and
    answer.**  `showrelationof2specsets()` (`src/correspond.c`) compares
    every piece of the first specset with every piece of the second (n x
    m `pairofpieces()` calls, twice: once to count, once to fill), and
    then merges each pair into any earlier pair it continues by scanning
    all of them (quadratic in the number of pairs k).  Not acceptable for
    large, fragmented documents (decided 2026-12-27).  Instead: sort both
    piece lists by I-start and sweep them together, so only overlapping
    pieces meet (O((n + m) log(n + m) + k)), or look up each piece of the
    smaller set in the other document's POOM restricted in I
    (`retrieverestricted()`, as `sporgl.c` does); and merge through a
    table keyed by each pair's end (both positions), after the sort by
    the second position, then the first.  Same answers: the existing
    cases (`engine-links.txt`, `engine-edit.txt`, the model-checked
    `engine-versions.txt`) must pass unchanged; add a scenario with two
    large, fragmented versions (thousands of pieces each) whose run time
    shows the difference (`tools/bench.py` or a `blockwrites`-style
    bound).

## Daemon

The daemon's design is in `docs/design/protocol-2.md`: one thread, a
`poll()` event loop (threads and a process per client were considered:
the engine's global state serializes requests anyway, and one process owns
`enf.enf`).

52. **Per-connection state and safe signals** (before item 15, behaviour
   otherwise unchanged, still blocking): a connection structure (streams,
   account, an id that never moves) replaces the player slots and the
   copying into the one shared task; bert is keyed by the connection id
   (the `socketbe.c` note on moved players); the signal handlers only set
   a flag (or write to a self-pipe) and the loop shuts down cleanly between
   requests (the `bed.c` and `socketbe.c` signal notes).  Tests: item 19's
   client -- two clients open documents, the first leaves, the second's
   opens still hold; SIGINT and SIGHUP while idle and while a client is
   connected end the daemon cleanly and `enf.enf` reopens.
15. **The daemon as an event loop** (`bed.c`, `socketbe.c`): one thread,
   `poll()` over the listening socket and the connections, all
   non-blocking.  Per connection an input buffer (a request runs only when
   its whole frame is there, so a partial request or a silent new
   connection blocks nobody, and requests sent together are not stranded
   in a stdio buffer) and an output buffer (written when the socket is
   writable; past a limit of unread replies the client's requests wait).
   Requests run one at a time, round-robin over connections with a whole
   request ready.  Login is a connection state, with a timeout, as is a
   half-sent request.  `daemon.max_clients` replaces `MAX_PLAYERS` (item
   14); `poll()` lifts the `FD_SETSIZE` limit.  Fixes the `bed.c` notes
   (readiness on the raw fd, blocking reads, blocking writes) and the
   `socketbe.c` login note.  Tests: item 19's xfail cases for each of those
   hangs pass; many clients (more than 25); a client that sends a request a
   byte at a time.  Large uploads (items 43, 45): a request runs only
   when its whole frame is there, so a large import would be held in
   memory whole; the body of a large frame should instead be streamed into
   a fresh segment file as it arrives (`docs/design/large-data.md` section 4).
53. **Daemon access** (after item 15): listen on the loopback interface by
   default (`daemon.bind`), and optionally on a Unix-domain socket
   (`daemon.socket`) whose permissions say who may connect.  Narrows the
   `socketbe.c` note on `INADDR_ANY` and the trusted account (that note
   stays until item 54).  Tests: item 19's client over the Unix socket;
   the settings.
54. **Authentication** (not scheduled; when there are remote users): a
   login that proves the account, e.g. challenge-response with a
   per-account secret, in the protocol 2 handshake.

## Large data (`docs/design/large-data.md`)

Decided 2026-12-27 (`docs/design/large-data.md` section 2): 64-bit humbers; all
content out of the trees into an append-only byte stream kept in external
segment files; the byte as the atom; imported content cloned or copied
into Xanadu's directory, never referenced in place.

42. **64-bit humbers and tumbler digits.**  `humberput()` and
    `functionintof()` (`src/tumbleari.c`) accept values up to 2^64 - 1 (the
    tag 128 + k with k up to 9; smaller values keep their encoding);
    `MAXPACKEDHUMBER` 9, with the bounds derived from it
    (`headers/diskformat.h`); ordinary builds 64-bit everywhere (`INT`,
    `tdigit`, addresses), the small build 32-bit (decision 9); 64-bit
    overflow checks in the FEBE readers.  Block numbers 64-bit too: the slot's and the space
    map's fields (signed 32-bit, little-endian, `headers/coredisk.h`).
    Bound unassigned disk pointers in the fan-out (`SONPTRBYTES`) by the
    high-water mark, not the format, or checkpoints write about 15% more
    blocks.  Measured (`docs/design/large-data.md` 3.1.1): 26 to 64% more crum
    memory, no change in file size or CPU; a one-dimensional crum type
    (granfilade crums carry two unused tumblers) would win some of it
    back.  Fix the unbounded reads of corrupt nodes noted in
    `corediskin.c` and `tumblerptrtofixed()` with it.  Agreed: a small
    build with 32-bit `INT`, addresses and digits, its digit width
    recorded in the slot (`docs/design/large-data.md` section 2, decision 9).
    Keep `docs/tumblers.md` and the contracts in `src/tumble.c` and
    `src/tumbleari.c` in sync.  Changes the format.
43. **Content outside the trees** (after 42 and protocol 2's requests, item 50):
    granfilade text crums become extent crums holding a stream address
    instead of the bytes; a segment table (a copy-on-write structure in
    `enf.enf`, committed by the checkpoint) maps stream addresses to
    segment files; one active segment takes appends, its committed length
    recorded by the checkpoint, which syncs the segment before the slot;
    orphan segment files are removed at opening; crash injection
    (`docs/storage.md` section 4) for each step.  `GRANTEXTLENGTH` and the
    per-element text limit go; contiguous inserts widen one crum; retrieval
    reads segments (page cache or `mmap`).  Re-run the production-size
    benchmarks (`docs/storage.md` 2.11).  Changes the format.
44. **Segment rewrites**: sealing the active segment (by size or age);
    compression of sealed segments in independent frames with a seek table
    (e.g. zstd's seekable format), only where a sample compresses, the
    codec recorded in the segment table, with a cache of decompressed
    frames; merging small segments; moving a segment to another device;
    verification against per-frame or per-segment checksums.  One
    mechanism for all: write the new file, sync it and its directory,
    switch the table entry at the next checkpoint, delete the old file
    after that checkpoint commits.  Deduplication by content hash is
    possible later.
45. **Imports**: a local file becomes a sealed segment by `clonefile()`
    (APFS) or `FICLONE` (Linux), or a copy, in Xanadu's own directory; a
    remote upload is streamed into a fresh segment (item 15's note).  Then one
    granfilade leaf, one POOM leaf and one spanfilade entry for the whole
    file.
46. **8-bit content**: bytes as atoms for UTF-8 text and binary data
    alike.  The protocol side, 8-bit clean text (the `REVIEW` note at
    `src/get2fe.c:40`), is item 50.  Content types (an optional
    per-document "this is UTF-8" flag or the like) are set aside for now
    (2026-12-27); clients must not cut a UTF-8 sequence.
47. **Deleting content from a permanent store** (legal takedowns, privacy
    requests): decide the policy -- set aside for now (2026-12-27).  With segments, bytes can be blanked by a
    segment rewrite (item 44), leaving I-space, POOMs and links intact;
    retrieving them then fails with a specific error.
48. **Backup and copying a live store**: a consistent copy is a slot, the
    blocks it names, the sealed segments and the active segment up to its
    committed length; sealed segments never change, so incremental backup
    is simple.  A tool or a request to make one.
49. **Large-scale tests**: synthetic imports of several gigabytes on
    sparse files (`tools/bench.py`), widths and digits above 2^32 in the
    unit tests (after 42), memory and checkpoint cost with many documents
    and versions.

## Tests

19. **Protocol-level tests** (`docs/design/protocol-2.md`): a small C client
    in `tests/protocol/` (no engine code linked, so it builds wherever
    `make check` runs, Docker included) and data files of sessions, one or
    more clients each: send a request (framed by the client) and expect
    its reply, send raw bytes, pause, read with a timeout, close, kill and
    restart the server, compare.  Against `backend` over pipes and
    `backenddaemon` over TCP, several clients at once.  Takes over the
    daemon tests of `tests/smoke.sh` (the perl client); the daemon's hangs
    (a partial request, a silent connection, requests sent together, a
    client that does not read) become `xfail` cases naming the `bed.c` and
    `socketbe.c` notes; scripted sessions of insert, retrieve, rearrange,
    links and versions.  Run by `make check`.  Item 4's kill-and-recover
    test uses it.

## Protocol

The protocol's design is in `docs/design/protocol-2.md`: FEBE evolves
in place to protocol 2 (a new protocol was considered and not chosen).

50. **Protocol 2, requests**: text 8-bit clean (the
    `get2fe.c` bit-7 note); numbers checked, an overflow is bad input (the
    `get2fe.c` overflow note); the daemon's login after the handshake, as
    an ordinary XACCOUNT request with a reply (the `socketbe.c`
    unchecked-`getrequest()` note), and decide with the user whether the
    device line (`SOCKET` / `-d DEVICE`) stays; the argument checks of
    OPEN, CLOSE and CREATENODE_OR_ACCOUNT (the `get1fe.c` notes), and
    whether OPEN checks that the document exists (the `bert.c` note).  Updates `README.md`'s protocol summary and
    `docs/protocol.md` section 1.  Tests: 8-bit text round trip; overflowed
    numbers, counts and text lengths fail with code 1; the login
    sequence in the daemon tests; OPEN with NOBERTREQUIRED; CLOSE and
    CREATENODE_OR_ACCOUNT without a tumbler fail.
    The large-data work (`docs/design/large-data.md`, items 42-49) needs from
    protocol 2: 64-bit numbers (item 42: the overflow check is then at
    2^64); no per-element text limit once text is out of the granfilade
    (item 43; today `GRANTEXTLENGTH`); uploads streamed into a segment
    (item 15's note) and streamed replies for large retrievals.  The
    8-bit clean text here is item 46's protocol side.

## Storage management

29. **Block size per file**, chosen when `enf.enf` is made (a compile-time
    setting like `PLACES`, recorded in the header and checked at open; a
    runtime value would need the arrays sized by `NUMBYTESINLOAF` to go).
    Larger blocks suit SSDs, which care more about write size than
    locality, and raise the largest node.  Once content is out of the
    trees (item 43), the block size no longer bounds a text chunk
    (`GRANTEXTLENGTH`) and matters only for the fan-out and the longest
    tumblers.  Overlaps item 14.
    Testing: small blocks stress the disk code as a small crum budget
    stresses the reaper (more block boundaries, frees and crash points;
    deeper trees and more splits), so `make check` should also run a
    512-byte-block build, and a large-block one.  `make BLOCKSIZE=N`
    builds them (own build directory); every test passes at 1, 2 (the
    default) and 4 KB.  At 512 the smoke tests pass, but `disk.txt`'s
    test nodes of 600 bytes do not fit a block, and some bounds of
    `engine.txt` (tree heights and blocks written per checkpoint in
    `a-checkpoint-writes-each-block-once` and `fanout-fragmented-poom`) and three cases of `engine-disk.txt` fail.  With `PLACES=32`, the
    `crummemory` bounds of `engine-disk.txt` (the two apexes, 1024 bytes)
    are too small: larger crums; and `fanout-fragmented-poom` writes 9
    blocks per checkpoint where it allows 8.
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
    drive.  With content outside the trees (item 43) `enf.enf` holds only
    trees and is much smaller, so the cost in file size matters less:
    re-measure then.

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

## Tooling and strictness

20. **More compiler checks**: `-Wextra`, `-Wconversion`/`-Wsign-conversion`
    and `-Wcast-align` (about 60, 200 and 120 diagnostics when last
    measured); review the clang static analyzer's findings
    (`clang --analyze`, about 30, mostly null-dereference paths and dead
    stores).
