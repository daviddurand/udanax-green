# Storage: history

How the disk store and crum memory came to be as `docs/storage.md`
describes them: the designs they replaced, the decisions and how they were
reached, and the measurements of each step.  Nothing here describes the
current system; where it disagrees with `docs/storage.md`, that document
is right.  TODO numbers are those of `docs/TODO.md` (a done item is
deleted there; the git history keeps its text).

Most of this file was moved from `docs/storage.md` (as of commit
e20f7e7), largely as it was written at the time, so it speaks of "today"
and "now" as of its date.  In it, "section 2.N" means that section of
`docs/storage.md`; references to the parts that moved were changed to the
sections of this file.

## 1. Timeline

| Date | Step | Format |
|---|---|---|
| before 2026-12-23 | the port's starting point: a free-block bitmap in blocks 2..51 (a file of at most about 400 MB) rewritten in place at each checkpoint, loaf refcounts, the roots in loaves at fixed blocks rewritten in place, the grim reaper writing modified crums at any point of a request, crums from arenas of our own | -- |
| 2026-12-23 | the copy-on-write design decided (TODO 1; section 3) | -- |
| 2026-12-24 | one header for the disk-format sizes (increment 1) | -- |
| | the refcounts removed (increment 2) | 3 |
| | block states, fresh-only packing, release of dead loaves (increment 3) | 3 |
| | block owners (increment 3a) | 4 |
| | the saved space map, a chain of blocks rewritten whole (increment 4) | 5 |
| | the owner sweep releases orphaned loaves; TODO 1 done | 5 |
| | a checkpoint at the end of every changing request; no writes during a request (TODO 2; section 6) | 5 |
| 2026-12-25 | the owner sweep replaced by `releaseorphans()`; `F_FULLFSYNC` on macOS | 5 |
| | the space map as a copy-on-write tree, a record per block (TODO 32) | 6 |
| | each fresh block written once per checkpoint (TODO 34) | 6 |
| | production-size benchmarks; crum budget 64 MB, low-water 98 (TODO 33; section 7) | 6 |
| | one node per block and reaping by node decided (section 5); the reaper by node built (TODO 35) | 6 |
| 2026-12-26 | the fan-out by bytes, loaves kept (TODO 36a) | 6 |
| | cutting in bulk, recombining POOMs by V, writing only what changed (TODO 39) | 6 |
| | one node per block, the apex in its father's record, slabs, variable-length text; the file's free tail cut (TODO 36b) | 7 |
| | small POOMs inline in their orgl crums (TODO 41) | 8 |
| | contiguous allocation measured and deferred; the block size 2 KB (TODO 37) | 8 |
| 2026-12-27 | the byte order of `enf.enf` fixed (little-endian) on every host (TODO 16) | 8 |
| | 64-bit humbers and digits decided, with a small 32-bit build (section 10) | 8 |
| 2026-12-29 | 64-bit humbers, digits and block numbers; the digit width in the slot; unassigned pointers counted by the file's size (TODO 42; section 10) | 9 |
| | content outside the trees, in segment files; text crums hold extents; the segment table; GRANTEXTLENGTH gone (TODO 43, 46; section 11) | 10 |
| | the request log: a changing request logged and synced instead of checkpointed; checkpoints every 10,000 requests, 64 MiB of log, 5 idle seconds, at exit, for memory; the slot records the last logged request (TODO 4; section 13) | 11 |
| 2026-12-31 | backups of a live store: a random store id in the slot; `backend -b`, `-V`, SIGUSR1 (TODO 48; section 14) | 12 |
| 2026-12-31 | the store's node in the slot, chosen when the store is made (`store.node`, TODO 65; `docs/history/protocol.md`) | 13 |
| 2026-12-31 | block sizes 1, 2, 4 and 8 KB, every test passing at each; `make check-all` at 1 and 8 KB (TODO 29; section 15) | 13 |
| 2026-12-31 | imports and uploads logged by the stream address of their bytes instead of a checkpoint each; the log's format 2 (TODO 64; section 16) | 13 |

## 2. Earlier forms of today's mechanisms

What each part of `docs/storage.md` section 2 replaced, collected from
the notes that used to stand in it.

* **Names.**  Until TODO 36b the packed sons of an upper crum were a
  **loaf**, and several loaves could share a block (section 5); the word
  survives in function and type names (`uniqueoutloaf()`, `inloaf()`,
  `typediskloafptr`).
* **Block size**: 1024 bytes until TODO 37's measurements (section 7,
  "The block size, chosen again"), 2048 since.
* **Crum budget**: `memory.crum_budget` was 3,000,000 bytes and
  `memory.crum_low_water` 50 until TODO 33 (section 7).
* **Byte order** (TODO 16): until then the slot and the space-map blocks
  were raw structures in host byte order, and a file from a host of the
  other order was refused, its magic number not matching.  Little-endian
  was chosen because it is what the file already was on every host we use
  (arm64, x86-64, i386), so format 8 did not change.
* **Layout of `enf.enf`.**  Format 6 packed several loaves into a block
  and kept a 16-byte record per block in the map (so a leaf covered 63
  blocks); format 5 kept the map as a chain of blocks rewritten whole at
  each checkpoint (about 10 bytes per block in use, and
  `spacecheckpointed()` walked the whole table: a cost per checkpoint that
  grew with the file); format 4 and earlier had a free-block bitmap in
  blocks 2..51, which capped the file at about 400 MB, rewritten in place
  at each checkpoint.
* **The roots** were loaves at fixed blocks, rewritten in place one after
  the other, so a crash between the two left a new granfilade with an old
  spanfilade; then apex loaves named by the slot, until TODO 36b.  An apex
  had a loaf of its own, `isapex` set, which the orgl crum and the slot
  pointed at, and `fetchorglgr()` read it.
* **Loaves in a block** (until TODO 36b): a block had a 6-byte header
  (version, loaf count), the owner, then loaves one after another, each
  with a 3-byte length, found by walking the block (`findinsideloaf()`); a
  disk pointer was a block and an inside number; `partialdiskalloc()`
  (`src/multiloaf.c`) packed each loaf into a fresh block of its owner
  with room, from in-memory tables of partly filled blocks bucketed by
  free space; and the space map kept each block's loaf count, dead-loaf
  mask and live bytes.  The unit of death was a loaf, and a block was
  freed only when all its loaves were dead, so one live loaf kept a block
  of dead ones (`NEW-diskspace.c:space-leaks`), and a large block filled
  with small loaves hit `MAXLOAVESPERBLOCK`
  (`NEW-multiloaf.c:loaves-per-block`).  A text crum was 863 bytes at
  1 KB blocks with the loaf header.
* **The fan-out** was by counts until TODO 36a -- 6 sons for an upper crum
  (`MAXUCINLOAF`), 4 for a POOM or spanfilade leaf (`MAX2DBCINLOAF`), one
  bottom crum per granfilade leaf (`MAXBCINLOAF`) -- and a loaf that did
  not fit anyway was refused with `gerror()` (TODO 17).
* **Writing.**  The loaf refcounts of the original were removed in format
  3; they tracked the sharing of sons between the old and new copy of a
  father, and both their bookkeeping and their freeing were buggy.  Until
  TODO 34 `writeloaf()` wrote the whole block again for every loaf packed
  into it.  Until TODO 2 the grim reaper wrote modified crums out at any
  point in a request, and the daemon checkpointed when no client was
  connected.
* **Orphans.**  Until 2026-12-25 an **owner sweep** released them: the
  editing paths only marked the owner dirty, and at each checkpoint
  `sweepdirtyowners()` walked each dirty owner's whole tree on disk and
  killed the loaves it did not reach -- a cost per checkpoint of the size
  of the documents edited, which made a session of edits quadratic once
  every request checkpointed (section 6).
* **Crum memory.**  Until TODO 36b every crum was its own `malloc()`
  block, freed crums went onto per-size free queues for reuse, and every
  text crum carried a `GRANTEXTLENGTH` array (863 bytes at 1 KB); before
  that, crums came from arenas of our own, which hid use-after-free bugs
  from AddressSanitizer and limited pools to 32 bits.
* **The reaper.**  Until TODO 35 it was a clock over every crum
  (`grimreaper`, the list through `nextcrum` / `prevcrum`, now `allcrums`
  and kept for the consistency checks) that aged crums (`age`, gone) and
  climbed to the apex and scanned all brothers at each one (section 5).
  The reserved state was the age value 0xff, and the aging made crums
  permanently reserved after 254 passes; `reserve()` / `unreserve()` were
  `rejuvinate()`.  The reserved-father rule protected the sons `inloaf()`
  had read while it created the rest: each new son could run the reaper,
  which freed them, and the father lost sons.  The reaper's writing of
  crums during requests, before TODO 2, is what found that.
* **Requests.**  An output error used to `longjmp()` out of the handler,
  leaving a request half done with its change in memory; now `xuputc()`
  leaves it in the stream's error flag (section 2.10).

## 3. The loaf design (decided 2026-12-23)

Decided with the user (2026-12-23; TODO item 1, done and removed).  The goal: an abort at any
point -- an internal error, a crash, a power failure -- loses at most the
work since the last checkpoint, and the file always opens to exactly that
checkpoint.  This is what makes "fail fast" affordable (with TODO 2-4): rather
than unwinding a half-done request, the server aborts and restarts from a
consistent state.  The list below is the loaf design as decided then and
built; section 5 (2026-12-25, built with TODO 36b on 2026-12-26)
replaced loaves with one node per block, which keeps its principles --
copy-on-write, two slots, one owner per block, a committed block never
written -- and drops the parts about loaves, packing and compaction.

* **Two header slots**, as today, each naming the roots, the space map
  and the free list, with a checksum.  Opening reads the newer valid
  slot and never scans the whole file.
* **The roots are loaves**, as today.
* **A committed block is never written** (done in increment 3).  New
  loaves go only into fresh blocks.
* **One owner per block**: each block holds loaves of one owner -- a
  document (its address, humber-encoded in the block header) or a marker
  for the granfilade or the spanfilade.  This is what makes the owner
  sweep and compaction (TODO 28) local: they can work on one document's
  blocks without scanning the file.
* **Space accounting replaces the bitmap, the partial-free table and the
  refcounts**: per block, its state (free, committed, fresh), live bytes,
  live loaves and owner.
* **Rewrites are tracked exactly**: the old loaf of a rewritten crum dies
  at one hook, where a crum gets a new loaf (done: `spacekillloaf()`).
  Everything else -- loaves freed by deletion or rebalancing -- was to be
  found by an **owner sweep** (walk one owner's tree and release the
  loaves it does not reach); it turned out that only two editing paths
  orphan loaves, and they now release them where they happen
  (`releaseorphans()`, section 2.7).
* **Packing is kept, but only into fresh blocks**: partly filled fresh
  blocks stay available for more loaves until the checkpoint.
* **Dead loaves are released only after the next checkpoint** is durable
  (a loaf in a block that is still fresh can go at once, since no
  checkpoint knows it; done that way in increment 3).
* **The space map and the free list are saved at each checkpoint**, copy-
  on-write like everything else, so the accounting survives a restart
  and the slot names a consistent set.
* **No static disk-size cap**: the bitmap's fixed size goes with the
  bitmap; the device's limits (and the 32-bit humbers, while they last)
  enforce themselves.
* **Every checkpoint**: write the new blocks, `fsync()`, write the other
  slot, `fsync()`.  Short reads and writes are errors.

Why not keep the refcounts and the bitmap: the refcounts were the only
record of sharing, but with no sharing except "father's old and new copy
share unmodified sons" (which copy-on-write handles without counts), they
added a disk write per change and a source of bugs.  The bitmap and the
partial table are rewritten in place, which a crash can tear and which
cannot express "free only after the next checkpoint"; the space map can.

### 3.1 Later stages, as planned then

* **Compaction** (TODO 28) was planned to repack the subtrees with the
  most dead space into fresh blocks.  One node per block (section 5)
  makes it unnecessary for dead space, which then goes away with the
  node's block; what is left is underfilled nodes, which recombine
  handles, and perhaps later clustering a document's blocks.
* **Block size per file** (TODO 29): chosen when `enf.enf` is made,
  recorded in the slot and checked at open (as today, but variable
  between files).  Larger blocks suit SSDs, which care more about write
  size than locality, and raise the largest loaf, and with it the fan-out
  (by bytes since TODO 36a).  It is a
  compile-time setting until the arrays sized by `NUMBYTESINLOAF` go; the
  static assertions in `headers/diskformat.h` already tie the derived
  sizes to `XU_BLOCKSIZE`.
* **A request log with replay** (TODO 4; design in
  `docs/design/protocol-2.md` section 4): append each successful
  changing request to a log and `fsync()` before replying; recovery is the
  last checkpoint plus replay.  Then checkpoints can be rare again, and
  the reaper may write modified crums at any time (to fresh blocks).
  Replay must be deterministic, so it also needs the consistency checks
  kept on.

* **Large data** (TODO 42-49, `docs/design/large-data.md`): 64-bit humbers, and
  all content moved out of the granfilade into append-only segment files
  that the granfilade's bottom crums point into by stream address.

## 4. The migration, increment by increment

Each increment leaves `make check` passing and the file format
consistent, and each is verified by crash injection (section 4 of
`docs/storage.md`).  The
format version (`ENFFORMAT`) changes whenever the file format does; old
files are refused, not converted (there are no other users of this code).

1. **One header for the disk-format sizes** (done):
   `headers/diskformat.h`, with static assertions tying the block size,
   loaf size, header sizes and fan-out together, so that changing
   `XU_BLOCKSIZE` fails to compile rather than writing a broken file.
2. **The refcounts removed** (done, format 3): `changerefcount()`,
   `changeunterrefcount()` and their bugs went; old loaves were simply
   left (never freed) until increment 3.
3. **Block states, fresh-only packing, release of dead loaves** (done):
   `src/diskspace.c` (section 2.7).  The partial-free table is no longer
   saved or read; block 52 stays reserved.  Every crash point of
   `engine-crash.txt` now recovers the last checkpoint.
3a. **Block owners** (done, format 4): each block records its owner in
   its header (section 2.4) and holds only that owner's loaves.  Text
   crums shrank to 863 bytes to make room for the longest owner.  Still
   missing from the design: the leaks of section 2.7.
4. **The saved space map** (done, format 5): the table of increment 3,
   extended to every block, written to new blocks at each checkpoint and
   named by the slot; the free list is implicit (the blocks below the
   high-water mark it does not list).  It replaced the bitmap, and with it
   the disk-size cap and the in-place write of blocks 2..51.  Opening
   reads it instead of scanning, and a restart no longer forgets dead
   loaves.  Since format 6 (TODO 32) it is a tree of map blocks of which a
   checkpoint rewrites only what changed (section 2.7).
5. **`fsync()` and short-I/O checks** (done): `writecheckpoint()`
   `fsync()`s before and after the slot, and short reads and writes are
   errors (the `Fixed:` notes in `src/disk.c`; then still REVIEW notes (REVIEW notes in `actuallyreadrawloaf()`,
   `actuallywriteloaf()`, `readallocinfo()`, `writeallocinfo()`).
6. **A reachability sweep under `CHECK_DISK`**: walk every tree from the
   roots, collect the live loaves, and compare with the space accounting
   (and later an offline `fsck`).  This checks increments 3 and 4 in every
   test run (done: `checktreesondisk()`, which also requires that no
   live loaf is unreached).

7. **One node per block and the apex in its father's record** (done,
   format 7, TODO 36b), in four increments that each kept `make check`
   passing: (A) variable-length text crums in memory; (B) a slab per node
   read from disk, replacing the per-size free queues; (C) one node per
   block, disk pointers as block numbers, the space map a bit per block,
   `src/multiloaf.c` gone (the apexes still in blocks of their own); (D)
   the apex in its father's record, the slot a whole block carrying the
   root records.  Then the free tail of the file cut after each durable
   checkpoint.  `engine-crash.txt` was regenerated at C and at D, so that
   every write of each crashed checkpoint has a crash point.
8. **Small POOMs inline in their orgl crums** (done, format 8, TODO 41):
   section 2.4.  `engine-crash.txt` regenerated, with scenarios for the
   checkpoints that move a POOM into a block and back.

Then TODO 2, a checkpoint per request (done, section 6), and TODO 3
(auditing error statuses), TODO 4 (the request log) and TODO 28
(compaction), in the order of `docs/PLAN.md`.

## 5. One node per block, and reaping by node (decided 2026-12-25)

Decided with the user on 2026-12-25, after TODO 2 and TODO 32 had
measured the loaf design.  Packing crums into loaves and loaves into
blocks is two levels of clustering, and it multiplies the cost of
updates:

* **Dead space is pinned.**  A block is freed only when all its loaves
  are dead, so one live loaf keeps a block of dead ones
  (`NEW-diskspace.c:space-leaks`).  `enf.enf` reached 24 MB for 320 KB of
  text (section 6).
* **Writes were amplified.**  `writeloaf()` wrote the whole fresh block
  again for every loaf packed into it: about 50 block writes per insert,
  229 per checkpoint late in a long session (fixed by TODO 34: each
  block is now written once per checkpoint, section 2.5).
* **Bookkeeping is per loaf.**  Loaf counts, dead-loaf masks, live bytes,
  inside numbers and the partial allocator (`src/multiloaf.c`) are what
  made the space map large (TODO 32) and compaction necessary (TODO 28).

A committed block is never rewritten because loaves in it died: deaths
are recorded only in the space map.

**The design: the sons of an upper crum fill exactly one block** (a
copy-on-write B-tree, as in LMDB or btrfs).  A block dies exactly when its
node is rewritten, so dead space goes away with no compaction.

* **Blocks stay fixed-size** (`XU_BLOCKSIZE`; perhaps chosen per file,
  TODO 29).  Free space is then one state per block, with no
  fragmentation between blocks.
* **A disk pointer is a block number.**  Inside numbers,
  `findinsideloaf()`, tombstones, `partialdiskalloc()` and its tables go.
  Each new node takes a fresh block from `diskalloc()`.
* **A block is a header and one node**: the owner (kept for `CHECK_DISK`
  and locality), then isapex, height, enftype and the son count, then the
  sons encoded as today's loaf sons (`varpackloafinto()`).
* **Fan-out by bytes, not by son count** (done, TODO 36a; section 2.4).
  `toomanysons()` and `roomforson()` (`src/genf.c`) compare the packed
  size of a crum's sons with the payload; recombine merges two brothers
  when they fit together within a fill target of 75%, so that splits and
  merges do not alternate.  A son's packed size changes when its tumblers
  do (a width that gains a digit), so a node can overflow without gaining
  a son: rather than keeping each crum's size up to date at every place
  that changes a tumbler, the size is computed when needed and
  `fitsubtree()` splits what has grown before a checkpoint writes it.
  With typical sons of 20 to 40 bytes, a 1 KB block holds about 25 to 45
  of them instead of 4 to 6, and the trees are much shallower (10,000
  bottom crums: 2 to 3 levels instead of about 5 -- in practice far more,
  section 7, since one-son peels made degenerate trees).
* **The apex lives in its father's record**: a POOM's apex (height, wid,
  dsp, son block) in its orgl crum in the granfilade, the granfilade and
  spanfilade apexes in the checkpoint slot.  Otherwise every document
  would pay a block for a single crum, and every path one more write.
* **Space accounting per block**: state (free, fresh, committed) and
  owner.  `spacekillloaf()` becomes "kill block"; `releaseorphans()`
  kills blocks.
* **Arrays sized by son count** (`d2dbcarray`, `ducarray` in
  `headers/coredisk.h`, recombine's `sons[]`): done with TODO 36a -- the
  loaf buffer (`typediskloaf`) is a block of bytes, recombine's and the
  2D split's arrays are allocated, and `MAXSONSINLOAF` (the payload over
  the smallest son) only bounds what is read from `enf.enf`.
* **Limits**: a node with one son must fit, which caps a tumbler at about
  a fifth of the payload -- far above today's limits.  Done with TODO 36a:
  such a son is refused as a limit when it is split (`xu_fail(XU_ELIMIT)`,
  `splitcrumtofit()`), replacing the refusal in `varpackloaf()` (TODO
  17).  A text crum must still fit alone (`GRANTEXTLENGTH`), but
  granfilade leaves hold many text crums (`MAXBCINLOAF` = 1 is gone).
  Text could also be split to fill a block (not done).  Text is already
  variable-length on disk; in memory each
  text crum carries a fixed `GRANTEXTLENGTH` array until the slab per node
  (with one node per block) makes it variable-length too.
* **Space overhead**: the tail of each block (less than one son) and the
  fill factor -- B-trees under random inserts settle near 70% full -- so
  roughly 1.3 to 1.5 times the live bytes, bounded, where the loaf design's
  growth is not.  (With loaves kept, TODO 36a: 26 MB for 16.4 MB of
  text after the medium load, 27 MB after its edits.  Measured after TODO
  36b: no dead space at all, but a small document's POOM takes a whole
  block, so the medium set is 1.57 times its text at 1 KB and 2.6 at
  4 KB; after TODO 41, which keeps small POOMs in their orgl crums, 1.31
  and 1.54; section 7.)

**The reaper by node** (TODO 35, done 2026-12-25; section 2.8).  Until
then `grimlyreap()` (`src/credel.c`) was a clock over every crum, bottom
crums included.  At each one `isreapable()` climbed to the apex
(`weakfindfather()` walks the left brothers: depth × fan-out) and scanned
all the crum's brothers, and it did so once for each member of a family,
so a pass cost the square of the fan-out per family; a family whose sons
had sons in memory could not go, so trees were freed one level per lap.
With fan-out 4 to 6 and a 3 MB budget this was 9 to 12% of the CPU of a
long session with the syncs, and about half of it without them (section
2.11: 4.0 s of 8.3 s; 1.4 million families freed and read back, at 36
crums looked at each); at 64 MB with a low-water mark of 50, one reap
paused for 0.6 s.  With fan-out 35 to 140 and a production budget of
millions of crums, one reap to the low-water mark would have paused for
seconds.  Decided with the user and built:

* **The unit is a node** -- a father's set of sons, one loaf today and
  one block later; for a POOM apex, the whole orgl -- with a reference
  bit (set when `findleftson()` or `getleftson()` descends into it), a
  count of its sons that have something in memory below them, and links
  on the candidate list, all kept in the father.  The per-crum `age` is
  gone, and `rejuvinate()` became `unreserve()`.
* **A node is reapable** when the count is 0 and it is unmodified and not
  reserved: an O(1) test; the pinned-tree and reserved-son tests run only
  while something is reserved, which between requests nothing is.  The
  candidates are in clock order (second chance), not strict LRU, which
  would cost a relink on every descent; freeing one decrements its
  father's count, which becomes a candidate at 0.  A reap costs the nodes
  it frees, whatever the fan-out and the memory size: the long session's
  reaping fell from 3 to 5 s to under 0.1 s (section 7).
* **Memory, done with TODO 36b**: a node's crums allocated as one slab,
  so freeing a node is one `free()` (replacing the per-crum `malloc()`
  and the size queues), and text in memory variable-length (every text
  crum carried an 863-byte array); `crumbytesinuse` counts slabs (section
  2.8).
* With TODO 4 the reaper may run in the middle of a request again; a
  modified node is then written to a fresh block before it is freed, and
  the tests for pins and reservations start to matter.

**Sizes.**  Tests keep small sizes, which exercise splitting and reaping
(a 16 KB crum budget, 2 KB blocks); the production-size benchmarks
(section 7) are the baselines.  From them the crum budget became 64 MB
and the low-water mark 98%, and the block size 2 KB once one node per
block (TODO 36b) and the measurements of TODO 37 had settled what a
checkpoint's writes cost.  They are re-run after each change
to allocation or layout (TODO 35, 36a, 36b, 37), since each moves the
best sizes.

**SSDs.**  An SSD never overwrites in place: it programs NAND pages (4 to
16 KB) and erases much larger erase blocks, remapping every write in its
flash translation layer.  So a write smaller than the drive's write unit
costs a whole unit, and an erase block holding data that dies at
different times must have its live pages copied out before it is erased.
For a copy-on-write tree that means: a block size matching the device's
write unit (likely 4 KB, perhaps 8 to 16 KB on QLC drives -- smaller
blocks save no wear, larger ones write more per update, while depth falls
only logarithmically; measured once (section 7), to be measured again
after TODO 36b); few file-system pages dirtied per checkpoint -- either
blocks of a page each, or each checkpoint's blocks written contiguously
(TODO 37; measured in section 7: since the translation layer already
groups a checkpoint's pages by time, contiguity saves partial pages, and
without a cleaner it costs free space); and fewer syncs, since each one flushes the drive's cache --
group commit (TODO 4) is the main lever for both wall time and wear.
Torn writes need nothing new: blocks go to fresh places, and the slot has
a checksum and is written after a sync.

**Every update reaches the root**, and not only because of copy-on-write
(a node rewritten elsewhere must be pointed to by a rewritten father):
an upper crum holds the sum of its sons' widths, so an insert or delete
changes every ancestor anyway.  The path is rewritten once per checkpoint,
shared by all the changes in it, and with a fan-out of about 35 each tree
is 2 or 3 levels deep, so a checkpoint writes only a few blocks per tree;
the sync, not the path, is the cost (TODO 4).  A mapping table from node
numbers to places (as in the Bw-tree) would stop the address change at
one entry, but not the width changes, so it is not planned.

**Stages** (TODO 33 to 36, in the order of `docs/PLAN.md`): each fresh block
written once per checkpoint (done); production-size benchmarks (done); the reaper by
node, before the fan-out grows (done); fan-out by bytes with loaves kept (done); then,
in one step and one format change (format 7), the apex in its father's
record and one node per block, with the slab per node and
variable-length text (done, TODO 36b: section 2 describes it, the
measurements are in section 7); then each checkpoint's blocks allocated
contiguously (TODO 37: measured and deferred, section 7).  Fan-out by
bytes comes before the layout change so that the balancing change -- in
the code where most of the crashes fixed so far were -- lands while the
disk layout is unchanged.

## 6. A checkpoint per request: what it cost (TODO 2, 32, 34)

**Cost** (measured 2026-12-24 with `DEBUG=none CHECK=none`, 32-bit words,
on macOS/APFS with plain `fsync()`, which does not force the drive's
cache -- before `F_FULLFSYNC`, below; a backend
session of N inserts of 40 characters at random places in one document,
each followed by a retrieval):

| N | before (time, `enf.enf`) | after (time, `enf.enf`) |
|---|---|---|
| 2,000 | 0.35 s, 0.2 MB | 1.0 s, 0.8 MB |
| 3,000 | 30 s, -- | 2.3 s, 2.2 MB |
| 5,000 | more than 60 s | 8.5 s, 7.3 MB |
| 8,000 | -- | 49 s, 22.6 MB |

At 2,000 inserts the block writes went from 1,480 (one write-out at QUIT)
to about 100,000 loaf writes (about 50 per insert: the paths of the
granfilade, spanfilade and POOM from the change up to the apex, each loaf
packed into a fresh block that is rewritten as loaves are added), plus
about 5 space-map blocks and the slot per checkpoint, and two `fsync()`s.
Before TODO 2 the default budget was exceeded at about 3,000 inserts, with
every crum modified and so nothing reapable: each allocation then scanned
the whole crum list ten times, and the session effectively stalled; that
is gone.  What grows now:

* **The file**: dead loaves are freed only with their whole block, and
  every checkpoint leaves a few live loaves in each block it writes, so
  `enf.enf` grows much faster than the text (22.6 MB for 320 KB of text);
  compaction (TODO 28) or rarer checkpoints (TODO 4) are needed.
* **The owner sweep** (section 2) walked the whole tree of every owner
  an edit orphaned loaves in, at every checkpoint: 41,700 of the 44,300
  block reads at 2,000 inserts, 56% of the time at 8,000.  Replaced by
  `releaseorphans()`, whose cost is what is deleted.
* **The reaper's clock scan** after every request over the budget (12%):
  now once per many requests (`memory.crum_low_water`).
* **The space map** was rewritten whole at each checkpoint, and
  `spacecheckpointed()` walked the whole space table: with the file
  growing as above, this was what was still superlinear.  Since TODO 32
  a checkpoint rewrites only the map blocks that changed (below).

With `F_FULLFSYNC` (since 2026-12-25; `syncenffile()`, `src/diskalloc.c`,
which on macOS makes the drive flush its cache, as `fsync()` does not) and
both fixes above, the same sessions take (wall time; CPU time, user + sys,
in brackets; the replies are identical to those of the code before):

| N | with the owner sweep | without it |
|---|---|---|
| 2,000 | 23.0 s (4.2 s) | 21.5 s (3.0 s) |
| 5,000 | 67.5 s (20.0 s) | 60.2 s (14.6 s) |
| 8,000 | -- | 117 s (40 s), `enf.enf` 24 MB |

Most of the wall time is now the two full syncs per changing request
(about 12 ms here).

**The incremental space map** (TODO 32, 2026-12-25; same sessions and
machine, `tools/bench-inserts.py`, now `tools/bench.py`'s long session):

| N | before: time (CPU) | map blocks written | after: time (CPU) | map blocks written |
|---|---|---|---|---|
| 2,000 | 22.3 s (4.0 s) | 12,791 | 22.9 s (2.8 s) | -- |
| 5,000 | 67.2 s (21.7 s) | 258,622 | 62.0 s (14.5 s) | -- |
| 8,000 | 119 s (45 s) | 1,252,275 | 110 s (36 s) | 141,515 |

Before, the last checkpoints of the 8,000 wrote about 155 map blocks
(158 KB) each, 1.27 GB over the session, and `writecheckpoint()` took 20
s of the CPU time (encoding the map 12 s, `spacecheckpointed()` 3 s, the
rest its checksum and freeing the old map).  After, a checkpoint changes
32 entries on average (69 at the end) spread over 15-26 leaves, and
writes 17.7 map blocks on average; the map code is about 2% of the
samples late in the session, down from 10% (the syncs are two thirds).
What remains:

* **The loaf writes**: 1.84 million block writes for the 8,000 inserts,
  229 per checkpoint -- a fresh block is written again each time a loaf
  is packed into it, so a block of a dozen small loaves is written a
  dozen times in one checkpoint.  Done by TODO 34 (below).
* **The reaper's scans** (`isreapable()`, about 9% of the samples; gone
  with TODO 35, section 5).
* **The file** still grows faster than the text (TODO 28), and the
  syncs dominate the wall time (TODO 4).

**Each fresh block written once** (TODO 34, 2026-12-25; same sessions and
machine, `tools/bench-inserts.py` (now `tools/bench.py`'s long session),
block writes counted by ad-hoc
instrumentation; section 2.5):

| N | before: time (CPU) | block writes (per checkpoint) | after: time (CPU) | block writes (per checkpoint) |
|---|---|---|---|---|
| 2,000 | 22.1 s (3.7 s) | 107,452 (54) | 24.2 s (2.8 s) | 10,087 (5.0) |
| 5,000 | 66.2 s (19.0 s) | 609,796 (122) | 60.9 s (12.7 s) | 33,831 (6.8) |
| 8,000 | 119 s (42 s) | 1,836,937 (230) | 120 s (31 s) | 77,262 (9.7) |

The writes of a checkpoint are now the blocks it changed (loaves and
space map) and the slot: 24 times fewer at 8,000 inserts, and a quarter
of the CPU time.  The wall time does not change: it is the two full syncs
per request (TODO 4); and `enf.enf` is the same size (TODO 28, 36).

## 7. Production-size benchmarks, 2026-12-25 to 2026-12-29 (TODO 33 to 42, 37)

The workloads and how to run them are in section 2.11.  These are the
results as each step was measured, in order.

**The crum budget** (1 KB blocks; low-water mark 50, the default before
these benchmarks; CPU seconds, the longest reap, peak RSS):

| budget | medium load | medium edit | medium read-cold: block reads | long: CPU (of which reaping) | long: reaps, longest | long: RSS |
|---|---|---|---|---|---|---|
| 3 MB | 2.0 s | 3.0 s, 0.6 ms, 19 MB | 101,352 | 8.3 s (4.0 s) | 410, 22 ms | 13 MB |
| 16 MB | 2.1 s | 3.3 s, 4.1 ms, 34 MB | 57,618 | 8.9 s (4.5 s) | 63, 131 ms | 28 MB |
| 64 MB | 2.2 s | 2.9 s, 19.6 ms, 82 MB | 22,415 | 7.3 s (3.2 s) | 10, 597 ms | 80 MB |
| 256 MB | 2.1 s | 2.9 s, 0, 108 MB | 22,415 | 4.1 s (0.2 s) | 1, 220 ms | 278 MB |

* The medium database's crums take 63 MB when all are in memory after
  the load (four times the text: every text crum carries a
  `GRANTEXTLENGTH` array), 88 MB after the edits.  From 64 MB on, reads
  only fill the cache: uniform reads miss 4.5 times less than at 3 MB.
  The misses cost little time here because the operating system's cache
  serves them; on a cold disk they would not.
* Many small documents make shallow trees, and reaping them is cheap: at
  most 20 ms per reap, under 3% of the editing time (in the short read
  sessions at 3 MB, up to a fifth of their 0.4 s).  One long document is the
  bad case: its POOM is read back and reaped at every request (churn),
  1.4 million families at 3 MB, about 3 microseconds and 36 crums looked
  at each, half of the CPU time.  Only a budget that holds the whole
  document (256 MB) removed it, until TODO 35 (below).
* **The low-water mark** sets the length of a reap, not the total
  (long session, total reap time and longest reap):

  | budget | 50% | 90% | 98% |
  |---|---|---|---|
  | 16 MB | 4.5 s, 131 ms | 4.5 s, 35 ms | 4.4 s, 11 ms |
  | 64 MB | 3.2 s, 597 ms | 3.2 s, 198 ms | 2.9 s, 47 ms |
  | 256 MB | 0.2 s, 220 ms | 0.1 s, 122 ms | 0.1 s, 82 ms |

* A reap runs before the reply is sent (`dorequest()`), so its pause
  delays the reply of the request that crossed the budget.  Moving it
  after the reply (TODO 38) was measured on 2026-12-26, after TODO 35 and
  36b, and dropped as not worth it (1 KB blocks, low-water 98, medium and
  long): at the default 64 MB no workload reaps at all (the medium
  database now takes 27 to 48 MB of crums); at 16 MB a request that reaps
  spends 50 to 80 microseconds on it on average, at most 0.83 ms (the
  load); at 3 MB 4 to 6 microseconds, at most 74.  About 1% of the
  requests reap, against 10 to 12 ms for the syncs of a changing request.
  TODO 4 reworks the end of a request anyway.

**The block size** (medium, 64 MB; 4 KB against 1 KB): the load reads
37,452 blocks instead of 55,811 and writes 3.4 blocks per checkpoint
instead of 4.7, for slightly more CPU (2.5 s against 2.2 s), but
`enf.enf` is 1.7 times larger (56 MB against 33 MB: with loaves, a 4 KB
block keeps more dead loaves alive), and the medium edit and long
sessions abort: a fresh block is chosen for a loaf by its free space
alone, so small loaves in a 4 KB block pass `MAXLOAVESPERBLOCK` (the
REVIEW note in `partialdiskalloc()`, `src/multiloaf.c`).  The block size
is to be chosen again once TODO 36b has changed what a block holds.
(Since TODO 36a the sessions run at 4 KB; the cutting code's cost,
quadratic in the fan-out, made the edits slow there -- 12 s of CPU against
3.8 at 1 KB -- until TODO 39: 2.0 s against 1.4; below.  The block size
stays 1 KB for now.)

**The syncs** (small and long, 3 MB and 64 MB, `--sync`): the long session
takes 107 to 110 s of wall time instead of 7 to 8 s, and 30 s of CPU
instead of 7 to 8 s (the syncs' system time; the reaper's measured time
also grows, from 4.0 to 10.0 s at 3 MB, presumably the processor slowing
down around each sync); the small load takes 17 s instead of 0.2 s.
Fewer checkpoints (TODO 4) are what reduces this.

**The defaults** chosen from these with the user: `memory.crum_budget` 64
MB and `memory.crum_low_water` 98; `XU_BLOCKSIZE` stays 1 KB.  The
baselines for TODO 35 and 36 (1 KB blocks, 64 MB, low-water 98):

| workload | requests | CPU s | reap s | reaps | longest reap | p99 request | block reads | writes per checkpoint | peak crums | RSS | `enf.enf` |
|---|---|---|---|---|---|---|---|---|---|---|---|
| medium load | 35,200 | 2.1 | 0 | 0 | -- | 0.41 ms | 55,811 | 4.7 | 62.6 MB | 75 MB | 33.2 MB |
| medium edit | 11,293 | 2.9 | 0.02 | 21 | 11.6 ms | 0.84 ms | 76,192 | 9.7 | 64.0 MB | 83 MB | 68.7 MB |
| medium read-hot | 21,625 | 0.2 | 0 | 0 | -- | 0.02 ms | 12,481 | -- | 21.9 MB | 32 MB | 33.2 MB |
| medium read-cold | 22,000 | 0.3 | 0 | 0 | -- | 0.02 ms | 22,415 | -- | 35.8 MB | 47 MB | 33.2 MB |
| medium links | 6,120 | 0.2 | 0 | 0 | -- | 0.41 ms | 14,389 | -- | 26.2 MB | 36 MB | 33.2 MB |
| long (8,000 inserts) | 16,002 | 6.9 | 2.86 | 215 | 38.7 ms | 4.25 ms | 84,449 | 9.1 | 64.2 MB | 80 MB | 24.8 MB |

What TODO 35 and 36 should show against them: the long session's reap
time (the churn) and the longest reap; `enf.enf` (33 MB for 16.4 MB of
text after the load, 69 MB after 11,000 small edits: the file grows
faster than the text, `NEW-diskspace.c:space-leaks`); peak crums (the
fixed text arrays); block reads and writes (the fan-out).

**After TODO 35 (reaping by node)**, measured the same way on 2026-12-25
(3, 16 and 64 MB, low-water 98; before and after):

| workload | budget | CPU s | reap s | longest reap | p99 request | block reads |
|---|---|---|---|---|---|---|
| long | 3 MB | 9.9 / 3.9 | 5.32 / 0.03 | 9.6 / 0.1 ms | 5.42 / 1.50 ms | 95,421 / 90,814 |
| long | 16 MB | 8.8 / 4.2 | 4.35 / 0.07 | 11.0 / 0.2 ms | 7.43 / 1.74 ms | 88,171 / 87,879 |
| long | 64 MB | 6.9 / 4.1 | 2.90 / 0.09 | 38.6 / 0.7 ms | 4.35 / 1.63 ms | 84,449 / 84,112 |
| medium edit | 3 MB | 3.3 / 3.2 | 0.09 / 0.03 | 0.2 / 0.1 ms | 0.86 / 0.91 ms | 83,450 / 98,117 |
| medium edit | 16 MB | 3.1 / 2.9 | 0.06 / 0.03 | 1.8 / 0.2 ms | 0.89 / 0.79 ms | 75,412 / 79,702 |
| medium edit | 64 MB | 2.9 / 2.9 | 0.02 / 0.01 | 11.8 / 1.1 ms | 0.82 / 0.81 ms | 76,192 / 76,904 |
| medium read-cold | 3 MB | 0.4 / 0.3 | 0.08 / 0.01 | 0.2 / 0.0 ms | 0.05 / 0.02 ms | 96,396 / 95,760 |
| medium links | 3 MB | 0.2 / 0.2 | 0.02 / 0.00 | 0.7 / 0.1 ms | 0.39 / 0.44 ms | 22,459 / 25,309 |

* The churn is gone: the long session reaps in 0.03 to 0.09 s instead of
  3 to 5 s, at most 0.7 ms per reap instead of 39 ms, and its CPU time no
  longer depends on the budget (about 4 s at every size).  The reap of
  one request now costs the nodes it frees.
* The other workloads reaped little before and still do; the load, the
  reads and the memory figures are unchanged, and at the default 64 MB
  so are the block reads.  With small budgets the editing and link
  sessions read up to 18% more blocks (medium edit at 3 MB): the clock
  over nodes keeps a slightly different set than the old clock over
  crums -- recency is now set only by descending into a node, and a
  father whose sons are freed waits a lap.  A smaller cost than the
  reaping it replaces; to be looked at again with TODO 36's fan-out.
* `enf.enf` after the medium edit session at 3 MB grew from 76.9 to
  80.4 MB, at 16 MB it shrank from 74.9 to 69.4 MB, and at 64 MB it is
  unchanged: the loaf layout's leaks (`NEW-diskspace.c:space-leaks`)
  depend on which loaves are rewritten while their blocks are still
  fresh, which the cache contents change.  TODO 36b removes them.
* The per-node data adds 24 to 32 bytes to each upper crum (64-bit
  addresses: 400 to 424 bytes with 32-bit words, 664 to 696 with 64-bit
  ones); peak crum memory is within 1% of before.

**After TODO 36a (fan-out by bytes)**, measured the same way on 2026-12-26
(low-water 98; before / after; CPU seconds, p99 request time, block reads,
blocks written per checkpoint, `enf.enf` MB):

| workload | block | budget | CPU s | p99 ms | block reads | writes/ckpt | `enf.enf` |
|---|---|---|---|---|---|---|---|
| medium load | 1 KB | 64 MB | 2.1 / 2.8 | 0.40 / 0.21 | 55,811 / 15,279 | 4.7 / 6.9 | 33.2 / 26.3 |
| medium edit | 1 KB | 3 MB | 3.2 / 3.6 | 0.88 / 2.39 | 98,117 / 48,222 | 11.4 / 9.5 | 80.4 / 26.5 |
| medium edit | 1 KB | 16 MB | 2.9 / 3.7 | 0.80 / 2.49 | 79,702 / 44,061 | 9.7 / 9.6 | 69.4 / 26.7 |
| medium edit | 1 KB | 64 MB | 3.0 / 3.8 | 0.90 / 2.51 | 76,904 / 42,673 | 9.7 / 9.6 | 68.7 / 27.2 |
| medium read-cold | 1 KB | 3 MB | 0.3 / 0.4 | 0.02 / 0.03 | 95,760 / 77,649 | -- | 33.8 / 25.6 |
| medium read-cold | 1 KB | 64 MB | 0.3 / 0.3 | 0.02 / 0.02 | 22,415 / 17,433 | -- | 33.2 / 26.3 |
| medium links | 1 KB | 3 MB | 0.2 / 0.1 | 0.45 / 0.04 | 25,309 / 15,544 | -- | 33.8 / 25.6 |
| long | 1 KB | 3 MB | 3.9 / 1.6 | 1.52 / 0.32 | 90,814 / 43,029 | 9.2 / 7.1 | 24.9 / 8.2 |
| long | 1 KB | 64 MB | 4.0 / 1.6 | 1.60 / 0.31 | 84,112 / 42,533 | 9.1 / 7.1 | 24.7 / 8.1 |
| medium load | 4 KB | 64 MB | 2.4 / 3.9 | 0.47 / 0.28 | 37,773 / 8,150 | 3.4 / 3.9 | 55.8 / 42.7 |
| medium edit | 4 KB | 64 MB | abort / 12.2 | abort / 13.2 | abort / 16,206 | abort / 4.4 | abort / 44.0 |
| long | 4 KB | 64 MB | abort / 9.3 | abort / 7.0 | abort / 0 | abort / 9.3 | abort / 1.1 |

The trees (`tools/bench.py report`, the shape of the trees in memory at
the end of a session; heights of the granfilade / spanfilade / tallest
POOM, mean sons per node):

* **Before, the trees were degenerate**: the 2D split peeled off one son
  at a time, so after the medium edit session the spanfilade was 53 to 78
  levels high and the long session's POOM 185 to 195, with 1.0 to 1.4
  sons per upper crum; the granfilade, one bottom crum per leaf, 8 or 9.
  After: 4 / 4 / 1 to 3 for the medium sessions at 1 KB (3 / 3 / 1 to 2
  at 4 KB), with 43 to 47 sons per upper granfilade crum, 15 to 16 per
  upper and 17 to 24 per leaf spanfilade crum at 1 KB (about 200, 40 and
  70 to 100 at 4 KB).
* **Block reads** fell by half or more in the load, editing, link and
  long sessions and by about 20% in the read sessions at 1 KB (at 4 KB
  with a 16 MB budget the reads went up, from 10,293 to 12,226 in
  read-hot): fewer, fuller nodes.  **The 18%
  more reads with small budgets after TODO 35** (medium edit at 3 MB,
  above) are gone with them: 48,222 instead of 98,117 (83,450 before TODO
  35), so no tuning of the reaper's clock is needed.
* **`enf.enf`** shrank: 26 MB for 16.4 MB of text after the load (33
  before), 27 MB after the edits (69 to 80: the loaf layout's dead space,
  `NEW-diskspace.c:space-leaks`, has far fewer loaves to pin); the long
  session's 8 MB (25).  With 4 KB blocks 43 to 44 MB, and the medium edit
  and long sessions no longer abort (fewer, larger loaves per block:
  `NEW-multiloaf.c:loaves-per-block` is not reached).
* **Writes per checkpoint** are about the same (a node is bigger, but
  paths are shorter); the load writes 6.9 instead of 4.7 at 1 KB.
* **CPU**: the long session takes 1.6 s instead of 4.0; the medium load
  2.8 instead of 2.1 and the medium edits 3.8 instead of 3.0, with the
  edits' p99 at 2.5 ms instead of 0.9 (and 12 s, 13 ms at 4 KB).  The
  cost is the cutting code (TODO 39): it moves the sons beyond a cut one
  at a time, each followed by `setwispupwards()`, which is quadratic in
  the fan-out per level.  Two cubic cases were removed while measuring
  (the room test for every uncle in `peelsoncorrectly()`, the sizes of
  every pair of brothers in `recombineseq()`: 8.6 s and 4.2 s).
* **Fragmented POOMs**: each cut splits the crum it passes through at every
  level, and `insertnd()` recombines only after a split, so the long
  session's POOM (8,000 inserts at random places) is 23 levels high with
  about 2 bottom crums per leaf and 1.1 sons per upper crum (190 levels
  before).  Recombining after every insert made it 3 levels high, 42 sons
  per leaf and `enf.enf` 1.1 MB, but took 22 s of CPU instead of 1.3:
  deferred to TODO 39 (cut in bulk, then recombine; done, below).
* Crum memory: the medium edit session peaks at 29 MB instead of 64 at a
  64 MB budget (fewer upper crums); the load's 50 MB instead of 63.

**After TODO 39 (cut in bulk, recombine by V, write only what changed)**,
measured the same way on 2026-12-26 (low-water 98; before / after; CPU
seconds, p99 request time, block reads, blocks written per checkpoint,
`enf.enf` MB, height of the tallest POOM):

| workload | block | budget | CPU s | p99 ms | block reads | writes/ckpt | `enf.enf` | POOM height |
|---|---|---|---|---|---|---|---|---|
| medium edit | 1 KB | 3 MB | 3.8 / 1.5 | 2.60 / 0.33 | 48,222 / 42,781 | 9.5 / 6.1 | 26.5 / 26.7 | 3 / 3 |
| medium edit | 1 KB | 64 MB | 4.0 / 1.4 | 2.67 / 0.30 | 42,673 / 31,833 | 9.6 / 6.2 | 27.2 / 27.3 | 3 / 3 |
| medium edit | 4 KB | 3 MB | 11.5 / 2.1 | 12.40 / 0.44 | 19,547 / 18,425 | 4.4 / 3.6 | 41.0 / 41.2 | 2 / 2 |
| medium edit | 4 KB | 64 MB | 12.8 / 2.0 | 13.84 / 0.47 | 16,206 / 15,381 | 4.4 / 3.8 | 44.0 / 44.1 | 2 / 2 |
| long | 1 KB | 3 MB | 1.7 / 1.2 | 0.34 / 0.22 | 43,029 / 30,764 | 7.1 / 5.6 | 8.2 / 1.4 | 23 / 4 |
| long | 1 KB | 64 MB | 1.7 / 1.1 | 0.34 / 0.17 | 42,533 / 4,046 | 7.1 / 5.7 | 8.1 / 1.0 | 23 / 3 |
| long | 4 KB | 3 MB | 10.2 / 2.2 | 7.72 / 1.01 | 0 / 127 | 9.4 / 3.6 | 1.1 / 1.3 | 3 / 3 |
| long | 4 KB | 64 MB | 9.7 / 1.9 | 7.26 / 0.31 | 0 / 0 | 9.4 / 3.7 | 1.1 / 0.9 | 3 / 2 |

The medium load, read and link sessions are unchanged (within 0.1 s of
CPU and 1% of block reads; they edit little).  Three changes, measured
in turn on the long session (1 KB, 64 MB):

* **Cutting in bulk**: a cut through an upper crum moves the sons beyond
  it to one new brother in one pass (`cutcrumnd()`, `transfersons()`;
  `docs/algorithms.md` section 3.4) instead of one at a time with a
  `setwispupwards()` each, and a POOM is recombined after every insert.
  With that alone the medium edits took 1.9 s instead of 4.0, but the
  long session 5.0 s instead of 1.7, writing 45 blocks per checkpoint
  instead of 7: its POOM was 4 levels high (from 23), but each insert cut
  3 leaves at 1 KB and 12 at 4 KB, and recombine merged as many pairs.
* **Write only what changed**: `setwispnd()` and four other places marked
  every son whose displacement they shifted modified, so the checkpoint
  rewrote (and first read in) each son's own sons, although the
  displacement is recorded in the father's loaf; they now mark the father
  (`docs/algorithms.md` section 3.1).  An insert in the middle of the
  long session's document rewrote some 33 POOM leaves at 4 KB.  Block
  reads 94,000 -> 36,000, writes per checkpoint 45 -> 24.
* **Recombining POOMs by V**: the diagonal order (V + I) with any pair
  merged made merged POOM crums overlap in V, which is why a cut passed
  through several crums per level; `recombinepm()` merges only
  neighbours in V (`docs/algorithms.md` section 3.3), so a cut passes
  through one crum per level: per insert one cut and about one merge.
  With all three, the numbers in the table.

* **The trees**: the long session's POOM is 3 levels high at 1 KB with
  21 to 24 sons per node (23 levels and 1.1 to 2 before), 2 at 4 KB with
  about 120; the medium edit POOMs stay at 2 to 3 levels.  With a 3 MB
  budget the long POOM is 4 levels high, 13 to 16 sons per node:
  recombine merges only crums whose sons are in memory, and reaped
  fragments stay.
* **CPU** is below what it was before TODO 36a everywhere it was
  measured: medium edits 1.4 s (2.9 before 36a, 4.0 after), p99 0.30 ms
  (0.84, 2.67); at 4 KB 2.0 s and 0.47 ms instead of 12.8 s and 13.8 ms,
  so the block size no longer costs the edits much (TODO 36).  What is
  left in the long session at 4 KB is mostly the checkpoint (packing the
  modified nodes, `fitsubtree()`'s sizes) and recombine's sizes of the
  modified sons, each proportional to the fan-out.
* **Writes** per checkpoint fell by a third or more, **block reads** in
  the long session tenfold at 64 MB, and its `enf.enf` from 8 MB to 1:
  fewer, fuller nodes.

**After TODO 36b (one node per block, the apex in its father's record,
slabs, variable-length text)**, measured the same way on 2026-12-26
(low-water 98; before / after; CPU seconds, p99 request time, block reads,
blocks written per checkpoint, peak crum memory MB, peak RSS MB,
`enf.enf` MB):

| workload | block | budget | CPU s | p99 ms | block reads | writes/ckpt | crums | RSS | `enf.enf` |
|---|---|---|---|---|---|---|---|---|---|
| medium load | 1 KB | 64 MB | 2.8 / 2.8 | 0.20 / 0.22 | 14,371 / 0 | 6.8 / 9.4 | 50.5 / 48.7 | 61.4 / 55.3 | 26.4 / 25.7 |
| medium edit | 1 KB | 3 MB | 1.4 / 1.5 | 0.30 / 0.35 | 42,781 / 34,273 | 6.1 / 9.5 | 3.4 / 3.4 | 13.1 / 11.2 | 26.7 / 26.7 |
| medium edit | 1 KB | 64 MB | 1.4 / 1.5 | 0.30 / 0.32 | 31,833 / 4,346 | 6.2 / 9.5 | 28.7 / 27.3 | 38.3 / 34.1 | 27.3 / 26.4 |
| medium read-cold | 1 KB | 3 MB | 0.4 / 0.4 | 0.03 / 0.03 | 77,725 / 77,770 | -- | 3.1 / 3.1 | 10.8 / 7.6 | 25.6 / 25.7 |
| long | 1 KB | 3 MB | 1.2 / 1.3 | 0.21 / 0.23 | 30,764 / 38,412 | 5.6 / 10.1 | 3.4 / 3.4 | 7.9 / 13.0 | 1.4 / 1.8 |
| long | 1 KB | 64 MB | 1.1 / 1.2 | 0.17 / 0.20 | 4,046 / 0 | 5.7 / 9.6 | 8.5 / 8.7 | 12.6 / 12.6 | 1.0 / 1.1 |
| medium load | 4 KB | 64 MB | 3.9 / 4.6 | 0.29 / 0.26 | 8,104 / 0 | 3.9 / 6.6 | 58.0 / 35.6 | 74.4 / 42.4 | 42.8 / 42.5 |
| medium edit | 4 KB | 64 MB | 2.0 / 1.8 | 0.47 / 0.44 | 15,381 / 3,533 | 3.8 / 7.0 | 39.2 / 26.3 | 52.1 / 34.0 | 44.1 / 42.9 |
| medium edit | 8 KB | 64 MB | 3.2 / 2.7 | 0.91 / 0.71 | 12,729 / 3,383 | 3.3 / 6.2 | 60.9 / 33.7 | 83.5 / 43.5 | 70.4 / 68.2 |
| long | 4 KB | 64 MB | 1.8 / 2.0 | 0.28 / 0.31 | 0 / 0 | 3.7 / 6.1 | 8.0 / 8.2 | 13.2 / 13.3 | 0.9 / 0.9 |

With 2 KB blocks (new): medium load 3.4 s, 29.8 MB; medium edit at 64 MB
1.5 s, 3,735 reads, 7.3 writes per checkpoint, 30.3 MB.

* **`enf.enf` is the live data**: after the medium load and edit sessions
  every block of the file holds a live node or a page of the space map
  (1 KB: 25,780 node blocks and 5 map blocks in 26.4 MB; 4 KB: 10,464 and
  1 in 42.9 MB); after the long session, 99% (4 KB: 96%, the free blocks
  below the last one in use).  Nothing is dead and nothing needs
  compaction.  The size did not shrink much from TODO 36a, whose medium
  sessions left few dead loaves, but it no longer depends on the order of
  rewrites and the cache contents (with loaves the medium edit file grew
  or shrank with the crum budget, section 7 after TODO 35).
* **Small documents cost a block each**: a document's POOM of a single
  leaf takes a whole block.  The medium set's 4,201 POOM blocks (2,200
  documents and 2,000 links) are 6% full at 1 KB (4.3 MB of 25.7) and 1%
  at 4 KB (17 MB of 42.5); the granfilade's text leaves are 82% and 68%
  full.  So the file is 1.57 times the text at 1 KB, 1.8 at 2 KB, 2.6 at
  4 KB and 4.1 at 8 KB.  TODO 41 keeps such POOMs in their orgl crums
  (done, below).
* **Block reads** fell where documents are opened: an apex is made from
  its record without a read, so the medium edit session reads 4,346 blocks
  at 64 MB instead of 31,833, and the load and the long session read none.
  With a 3 MB budget, the long session reads 25% more (the reaper frees
  nodes whose sons are then read back one block each, where several small
  loaves shared a block).
* **Writes per checkpoint** rose by about half (medium edit 6.2 -> 9.5 at
  1 KB, long session 5.7 -> 9.6): small nodes no longer share a block, so a
  checkpoint writes a block per node on each modified path (granfilade,
  spanfilade, POOM) plus the map and the slot.  The bytes are about the
  same; TODO 37 makes them one sequential write.
* **CPU** is unchanged at 1 KB and lower at 4 and 8 KB for the edits.  The
  checkpoint takes 31% (long, 4 KB) to 71% (medium edit, 1 KB) of the
  request time, nearly all of it writing the blocks (0.35 to 0.85 s per
  session without the syncs); `fitsubtree()` takes 0.05 to 0.14 s, 3 to 7%
  of the CPU, so folding the size check into packing (`docs/NOTES.md`,
  TODO 39 question 2) is not worth it now.
* **Memory**: peak crum memory is 4 to 5% lower at 1 KB and a third to
  a half lower at 4 and 8 KB: text crums no longer carry a
  `GRANTEXTLENGTH` array, which grew with the block size (at 1 KB most
  text crums of the benchmarks are nearly full anyway).  Peak RSS is lower at
  64 MB, but higher with a 3 MB budget (long session 13 MB, was 8): slabs
  of many sizes fragment the heap more than the per-size queues did.
* The crum budget (64 MB, low-water 98%) and the block size (1 KB) stay
  the defaults, decided with the user: 1 KB gives the smallest file and the
  least CPU on loading, and the case for larger blocks comes back after
  TODO 37 and TODO 41.

**After TODO 41 (small POOMs inline)**, measured the same way on
2026-12-26 (low-water 98; before / after; CPU seconds, p99 request time,
block reads, blocks written per checkpoint, peak crum memory MB, peak RSS
MB, `enf.enf` MB):

| workload | block | budget | CPU s | p99 ms | block reads | writes/ckpt | crums | RSS | `enf.enf` |
|---|---|---|---|---|---|---|---|---|---|
| medium load | 1 KB | 64 MB | 2.8 / 2.8 | 0.22 / 0.22 | 0 / 0 | 9.4 / 8.3 | 47.6 / 47.9 | 53.9 / 54.3 | 25.7 / 21.5 |
| medium edit | 1 KB | 3 MB | 1.5 / 1.5 | 0.32 / 0.33 | 34,875 / 30,653 | 9.5 / 8.9 | 3.3 / 3.4 | 11.2 / 11.1 | 26.7 / 22.8 |
| medium edit | 1 KB | 64 MB | 1.5 / 1.5 | 0.32 / 0.31 | 4,346 / 3,019 | 9.5 / 9.0 | 27.3 / 27.4 | 34.0 / 34.0 | 26.4 / 22.5 |
| medium read-cold | 1 KB | 3 MB | 0.4 / 0.4 | 0.03 / 0.03 | 77,860 / 57,840 | -- | 3.1 / 3.1 | 7.4 / 7.4 | 25.7 / 21.5 |
| medium links | 1 KB | 3 MB | 0.1 / 0.1 | 0.04 / 0.04 | 15,699 / 10,635 | -- | 3.1 / 3.1 | 9.2 / 9.2 | 25.7 / 21.5 |
| long | 1 KB | 3 MB | 1.3 / 1.3 | 0.23 / 0.24 | 40,762 / 40,450 | 10.1 / 9.6 | 3.4 / 3.4 | 13.8 / 13.8 | 1.8 / 1.8 |
| long | 1 KB | 64 MB | 1.2 / 1.2 | 0.19 / 0.20 | 0 / 0 | 9.6 / 9.4 | 8.4 / 8.4 | 12.4 / 12.5 | 1.1 / 1.1 |
| medium load | 2 KB | 64 MB | 3.5 / 3.3 | 0.23 / 0.23 | 0 / 0 | 7.3 / 6.2 | 38.6 / 38.9 | 45.4 / 45.6 | 29.8 / 21.2 |
| medium edit | 2 KB | 64 MB | 1.5 / 1.5 | 0.33 / 0.33 | 3,735 / 2,442 | 7.3 / 6.6 | 24.2 / 24.4 | 31.9 / 32.2 | 30.3 / 21.9 |
| medium load | 4 KB | 64 MB | 4.4 / 4.2 | 0.24 / 0.23 | 0 / 0 | 6.6 / 5.5 | 35.0 / 35.3 | 41.8 / 42.1 | 42.5 / 25.3 |
| medium edit | 4 KB | 64 MB | 1.8 / 1.7 | 0.44 / 0.43 | 3,533 / 2,240 | 7.0 / 6.2 | 26.2 / 26.4 | 34.2 / 34.4 | 42.9 / 25.8 |
| long | 4 KB | 64 MB | 1.9 / 2.0 | 0.30 / 0.32 | 0 / 0 | 6.1 / 5.8 | 7.9 / 7.9 | 13.0 / 13.2 | 0.9 / 0.9 |
| medium load | 8 KB | 64 MB | 6.4 / 6.0 | 0.41 / 0.38 | 0 / 0 | 6.0 / 5.0 | 33.2 / 33.5 | 42.4 / 42.7 | 67.9 / 33.4 |
| medium edit | 8 KB | 64 MB | 2.7 / 2.7 | 0.72 / 0.71 | 3,383 / 2,090 | 6.2 / 5.4 | 33.6 / 33.8 | 43.6 / 44.0 | 68.2 / 33.9 |
| long | 8 KB | 64 MB | 3.0 / 3.0 | 0.45 / 0.45 | 0 / 0 | 6.0 / 5.1 | 7.9 / 7.9 | 14.2 / 14.6 | 1.0 / 0.9 |

* **`enf.enf`** after the medium load is 1.31 times the text at 1 KB,
  1.29 at 2 KB, 1.54 at 4 KB and 2.04 at 8 KB (1.57, 1.82, 2.59 and 4.14
  before): it shrank by about 4,200 blocks at every block size (4.2 MB
  at 1 KB, 34.5 MB at 8 KB), the 4,201 POOM blocks of the medium set
  (section 7 after TODO 36b), whose POOMs are now inline.  The file no longer
  grows faster with the block size until 2 KB; what remains at 4 and 8 KB
  is not yet broken down (`docs/NOTES.md` note 12).
* **Writes per checkpoint** fell by 0.5 to 1.1 blocks (the medium load
  9.4 -> 8.3 at 1 KB, 6.0 -> 5.0 at 8 KB): an edit of a small document no
  longer writes its POOM's block, and an edit of a large one no longer
  writes its apex node's block.  The long session's document is one
  large POOM, so it gains least (9.6 -> 9.4).
* **Block reads** fell by 15 to 45% where documents are opened (medium
  links at 3 MB 15,699 -> 10,635, read-cold 77,860 -> 57,840, medium edit
  at 64 MB 4,346 -> 3,019): a small POOM comes with its granfilade leaf.
* **CPU, request times and crum memory** are unchanged (within noise;
  crum memory 0.1 to 0.4 MB higher, the inline nodes).  Peak RSS with a
  3 MB budget varies by a few MB between runs, as after TODO 36b (note 8).
* **The limit**: with an eighth of `SONSPAYLOAD` instead of a quarter
  (115 bytes at 1 KB) the results are nearly the same -- `enf.enf` 21.6 MB
  after the load at 1 KB, 23.0 after the edits (21.5, 22.5), and 0.1 to
  0.4 more writes per checkpoint -- since the medium set's POOMs are mostly
  under 100 bytes; a quarter was kept.
* **The defaults**, decided with the user: the limit stays a quarter and
  the block size 1 KB.  The file no longer argues against 2 KB (the same
  size, 27% fewer blocks written per checkpoint, fewer reads), but 1 KB
  has the least CPU (long session 1.2 s against 1.9) and the fewest bytes
  written per checkpoint (9 KB against 13); the block size is chosen again
  after TODO 37, which makes a checkpoint one sequential write.  (It was,
  below: 2 KB.)

**Where each checkpoint's blocks go (TODO 37)**, measured on 2026-12-26
(64 MB budget, without the syncs; the crum budget does not change the
layout).  `diskalloc()` takes the lowest free block, so every block a
checkpoint frees is refilled by the next one, wherever it is:

* **Scattered**: a checkpoint writes 1.1 to 1.9 blocks per run of
  consecutive numbers at every block size; almost none is one run (0 to
  0.5%; 5.6% in the medium load at 8 KB).  In the medium edits at 1 KB a
  checkpoint's 12.8 blocks are in 10.7 runs spread over 13,700 of the
  file's 21,900 blocks, the gaps between them evenly spread from 1 to
  16,000 blocks: no locality at any scale.
* **Dense**: after a checkpoint 0.1 to 3% of the file is free (more in the
  long session, whose file is small), in stretches of 1 to 3 blocks; the
  longest at the end of any session is 7.

A prototype (kept unmerged on the branch
`todo-37-run-allocator-prototype`, not run through the tests) took each
checkpoint's blocks as a run: in the first free stretch of at least G
blocks, else at the end of the file, continuing in another stretch when
one ran out, and reusing at once the run's blocks that died before the
checkpoint.  The medium edits:

| medium edit | KB/ckpt | runs/ckpt | 4 KB pages/ckpt | 16 KB pages/ckpt | `enf.enf` |
|---|---|---|---|---|---|
| 1 KB, lowest free | 12.8 | 10.7 | 10.9 | 9.1 | 1.0 |
| 1 KB, runs, G = 2 | 13.5 | 5.9 | -- | -- | 1.5 |
| 1 KB, runs, G = 4 | 12.8 | 3.1 | 5.4 | 3.5 | 2.0 |
| 1 KB, runs, G = 8 | 12.6 | 1.7 | 4.4 | 2.4 | 2.9 |
| 1 KB, runs, G = 16 | 13.1 | 1.1 | -- | -- | 4.7 |
| 1 KB, runs, G = most of the last 8 | 12.5 | 1.1 | -- | -- | 5.5 |
| 1 KB, always at the end | 11.8 | 1.0 | -- | -- | 17.4 |
| 2 KB, lowest free | 15.3 | 7.1 | 7.4 | 6.7 | 1.0 |
| 4 KB, lowest free | 29.2 | 6.7 | 7.3 | 6.6 | 1.2 |
| 4 KB, runs, G = 8 | 29.2 | 1.2 | 7.3 | 2.7 | 3.9 |

(`enf.enf` at the end, as a multiple of 1 KB with the lowest free block,
21,933 blocks; pages are the distinct 4 KB and 16 KB pages of the file
among the blocks written.)  The small, medium-load and long sessions have
the same shape.

* **The file grows**: each halving of the runs per checkpoint costs about
  half the file again, all of it free -- in stretches shorter than G, so
  no run starts in them.  Free space that no checkpoint uses is not given
  back to the drive either (no TRIM), so to an SSD it is live data.
* **Why**: block lifetimes vary within a checkpoint.  Of the blocks freed
  in the medium edits, 65% of upper nodes' and space-map blocks but only
  5% of leaves' die at the next checkpoint or the one after; the rest
  live on, with a long tail.  So a run never dies whole: what survives
  breaks it into short holes.  Separating them (leaves in a run of their
  own, `disk.alloc_split` in the prototype) did not help: the same file
  for the same G, and two runs per checkpoint -- a third of the upper
  nodes outlive the next checkpoint too.  Free space could only be kept
  in long stretches by a **cleaner** that moves the live blocks out of
  mostly empty regions (the segment cleaning of log-structured file
  systems), or the file could punch holes for free stretches so the drive
  learns of them; both are larger changes.
* **What contiguity buys**: an SSD's translation layer maps pages one by
  one and writes them in the order they come, so a checkpoint's pages land
  together in flash whatever their block numbers.  What the numbers decide
  is how many file-system pages a checkpoint dirties: with 1 KB blocks
  each scattered block costs a 4 KB page, so runs halve the 4 KB pages
  written (10.9 to 5.4 at G = 4); with 4 KB blocks, already a page each,
  runs change nothing there.  2 KB blocks with the lowest free block cut
  them by a third (7.4) at no cost in size.
* **Decided with the user**: the allocator stays as it is; TODO 37 stays
  open, for a cleaner or hole punching.

**The block size, chosen again** (the same runs, lowest free block):

| | 1 KB | 2 KB | 4 KB | 8 KB |
|---|---|---|---|---|
| medium edit: 4 KB pages / KB written per checkpoint | 10.9 / 12.8 | 7.4 / 15.3 | 7.3 / 29.2 | 6.5 / 51.7 |
| medium edit: CPU s, block reads | 1.70, 3,019 | 1.57, 2,442 | 1.89, 2,240 | 2.67, 2,090 |
| medium load: CPU s | 3.24 | 3.68 | 4.45 | 6.26 |
| long: CPU s | 1.30 | 1.99 | 2.20 | 3.01 |
| medium read-cold: block reads | 15,502 | 9,442 | 6,016 | 4,011 |
| `enf.enf` after the medium edits, MB | 22.5 | 21.9 | 25.8 | 33.9 |

Decided with the user: **2 KB**.  It writes a third fewer 4 KB pages per
checkpoint than 1 KB, reads 19 to 39% fewer blocks and makes the smallest
file, for 14% more CPU in the load and 53% in the long single-document
session (1.3 s against 2.0 for 8,000 inserts); 4 KB writes no fewer
pages than 2 KB, with a larger file and more CPU.

**The figures of 2026-12-27**, before TODO 42 (commit e20f7e7; macOS on Apple
silicon, APFS; 32-bit words, `DEBUG=none CHECK=none`, 2 KB blocks,
low-water mark 98; `tools/bench.py run --sizes small,medium,long
--budgets 3,64 --blocks 2048`):

| workload | budget | requests | CPU s | reaps (longest) | p99 ms | block reads | writes/ckpt | peak crums MB | RSS MB | `enf.enf` MB |
|---|---|---|---|---|---|---|---|---|---|---|
| medium load | 64 MB | 35,200 | 3.7 | 0 | 0.28 | 0 | 6.2 | 38.9 | 45.9 | 21.2 |
| medium edit | 64 MB | 11,293 | 1.7 | 0 | 0.36 | 2,442 | 6.6 | 24.4 | 32.1 | 21.9 |
| medium read-hot | 64 MB | 21,625 | 0.7 | 0 | 0.03 | 5,384 | -- | 21.5 | 28.4 | 21.2 |
| medium read-cold | 64 MB | 22,000 | 0.7 | 0 | 0.03 | 9,442 | -- | 32.4 | 40.5 | 21.2 |
| medium links | 64 MB | 6,120 | 0.2 | 0 | 0.06 | 3,808 | -- | 24.5 | 31.8 | 21.2 |
| long | 64 MB | 16,002 | 2.0 | 0 | 0.38 | 0 | 7.0 | 8.1 | 12.4 | 1.0 |
| medium load | 3 MB | 35,200 | 7.0 | 1,949 (0.2 ms) | 4.50 | 8,484 | 6.2 | 3.2 | 16.2 | 21.2 |
| medium edit | 3 MB | 11,293 | 1.6 | 3,903 (0.1 ms) | 0.32 | 16,661 | 6.4 | 3.2 | 12.4 | 22.0 |
| medium read-cold | 3 MB | 22,000 | 0.9 | 5,452 (0.1 ms) | 0.08 | 46,313 | -- | 3.1 | 20.7 | 21.2 |
| long | 3 MB | 16,002 | 2.2 | 2,879 (0.2 ms) | 0.48 | 42,867 | 7.0 | 5.0 | 20.4 | 1.7 |

* **At the default budget nothing is reaped**: the medium database takes
  22 to 39 MB of crums.  With 3 MB every workload reaps, at most 0.2 ms at
  a time, and reads several times as many blocks.
* **`enf.enf`** after the medium load is 1.29 times the text (21.2 MB for
  16.4 MB), and about the same after the edits: every block holds a live
  node or a page of the space map but for a few free ones (7 to 11 at the
  end of a session).
* **Writes**: a checkpoint writes 6 to 8 blocks (the path of each modified
  tree, the changed map pages and the slot), 13 to 16 KB, in 4 to 7 runs
  of consecutive block numbers (section 2.6).
* **The trees**: the granfilade and spanfilade are 3 levels high (about
  110 sons per upper granfilade node; 26 to 29 per upper and 36 to 48 per
  leaf spanfilade node); the long session's POOM is 3 levels high with 45 to 50
  sons per node, the medium documents' POOMs 1 to 3 (most inline in their
  orgl crums).
* **Peak RSS with a 3 MB budget** is 12 to 21 MB, several times crum
  memory: slabs of many sizes, freed and read back as the reaper churns,
  fragment the heap (`docs/NOTES.md`).
* **The syncs**: as in section 2.11.

The figures of the ordinary 64-bit build that replaced these, and of the
small build, follow (TODO 42, section 10 here).

**The figures of 2026-12-29**, before TODO 43 (commit 89e6b5f; macOS on Apple
silicon, APFS; the ordinary build -- 64-bit words and digits --
`DEBUG=none CHECK=none`, 2 KB blocks, low-water mark 98; `tools/bench.py
run --sizes small,medium,long --budgets 3,64 --blocks 2048`, and the same
with `--word-bits 32` for the small build):

| workload | budget | requests | CPU s | reaps (longest) | p99 ms | block reads | writes/ckpt | peak crums MB | RSS MB | `enf.enf` MB |
|---|---|---|---|---|---|---|---|---|---|---|
| medium load | 64 MB | 35,201 | 3.9 | 0 | 0.29 | 0 | 6.2 | 52.9 | 63.9 | 21.2 |
| medium edit | 64 MB | 11,294 | 1.7 | 0 | 0.36 | 2,447 | 6.6 | 37.6 | 47.4 | 22.0 |
| medium read-hot | 64 MB | 21,626 | 0.7 | 0 | 0.03 | 5,343 | -- | 28.7 | 36.9 | 21.2 |
| medium read-cold | 64 MB | 22,001 | 0.7 | 0 | 0.03 | 9,395 | -- | 41.2 | 51.8 | 21.2 |
| medium links | 64 MB | 6,121 | 0.2 | 0 | 0.04 | 3,777 | -- | 36.2 | 45.3 | 21.2 |
| long | 64 MB | 16,003 | 1.9 | 0 | 0.34 | 0 | 7.1 | 13.3 | 19.2 | 1.1 |
| medium load | 3 MB | 35,201 | 3.9 | 3,055 (0.0 ms) | 0.28 | 9,229 | 6.2 | 3.2 | 13.6 | 21.2 |
| medium edit | 3 MB | 11,294 | 1.7 | 5,955 (0.1 ms) | 0.36 | 19,376 | 6.5 | 4.5 | 12.6 | 22.2 |
| medium read-cold | 3 MB | 22,001 | 0.9 | 9,317 (0.1 ms) | 0.05 | 48,692 | -- | 3.2 | 11.1 | 21.2 |
| long | 3 MB | 16,003 | 2.0 | 4,253 (0.1 ms) | 0.41 | 75,616 | 7.3 | 5.4 | 21.6 | 2.5 |

The small build (`WORD_BITS=32`), where it differs: peak crums with 64 MB
38.9 MB (medium load), 24.9 (edit), 21.6 (read-hot), 32.5 (read-cold),
24.6 (links), 8.1 (long); block reads with 3 MB 17,664 (medium edit),
46,764 (read-cold), 42,430 (long), and the long session's `enf.enf` 1.7
MB; CPU time, writes and the size of `enf.enf` otherwise the same.

* **At 64 MB nothing is reaped**: the medium database takes 29 to 53 MB
  of crums.  The default budget is 128 MB (decided 2026-12-29), so that it
  keeps room for twice that in the ordinary build.  64-bit digits make a tumbler 144 bytes instead of
  80, and every crum holds four, so crum memory is 26 to 64% larger than
  in the small build (22 to 39 MB) -- the text in the granfilade's crums,
  which does not grow, keeps it below the 60 to 70% of the crums
  themselves.  With 3 MB every workload reaps, at most 0.1 ms at a time,
  and reads several times as many blocks.
* **Larger crums cost reads at a small budget**: 10% more block reads in
  the medium edits than the small build, 78% more in the long session,
  whose POOM, reaped and read back, has leaves of 13 sons on average
  instead of 25 (48 with 64 MB), and whose `enf.enf` ends 2.5 MB instead of
  1.7.
* **`enf.enf`** after the medium load is 1.29 times the text (21.2 MB for
  16.4 MB) in both builds -- values below 2^31 keep their humbers -- and
  about the same after the edits: every block holds a live node or a page
  of the space map but for a few free ones (7 to 16 at the end of a
  session).
* **Writes**: a checkpoint writes 6 to 8 blocks (the path of each modified
  tree, the changed map pages and the slot), 13 to 17 KB, in 4 to 7 runs
  of consecutive block numbers (section 2.6) -- as many as with 32-bit
  digits, since an unassigned pointer counts 5 bytes, not 9 (section 2.4).
* **The trees**: the granfilade and spanfilade are 3 levels high (about
  105 sons per upper granfilade node; 28 to 31 per upper and 33 to 41 per
  leaf spanfilade node); the long session's POOM is 3 levels high with 41
  to 48 sons per node, the medium documents' POOMs 1 to 3 (most inline in
  their orgl crums).
* **Peak RSS with a 3 MB budget** is 11 to 22 MB, several times crum
  memory: slabs of many sizes, freed and read back as the reaper churns,
  fragment the heap (`docs/NOTES.md`).

The figures with content in segment files that replaced these are in
section 2.11 (TODO 43, section 11 here).

## 8. Crash injection: earlier forms

The writes of the three crashed checkpoints of `engine-crash.txt` (with
the normal space map; with `mapgeometry 2 2`), which the scenarios cut at
every point (section 4 of `docs/storage.md`), as the layout changed:

| Until | Writes | With the tiny map |
|---|---|---|
| TODO 34 (a block written again for each loaf packed into it) | 7, 12, 8 | 19, 21, 17 |
| TODO 36b, increment C (loaves) | 4, 5, 4 | 16, 14, 13 |
| TODO 36b, increment D (the apexes in blocks of their own) | 6, 8, 6 | 16, 22, 16 |
| TODO 41 (every POOM in a block of its own) | 4, 5, 4 | 8, 12, 8 |

Before TODO 2, `crash N` cut off the write-out of a restart, after
several edits; the scenarios were the same otherwise.

Before increment 3, every crash point that cut a checkpoint in the middle
failed when the file was reopened and edited: the crash had appended a
loaf to a committed, partly filled block, while the free-space table read
back still described the block without it, so the next allocation in
that block found less room than the table promised and aborted
("expression negative in findandallocateinsidediskblocknumber").  With
increment 3 all crash points pass.

## 9. Settled since: compaction, and notes

**Compaction (TODO 28, superseded by one node per block).**  The item as
it stood, kept as the record of the loaf design:

> Storage management, stage 2 (after items 2-4): incremental compaction.
> Propagate storage use up the trees like widths -- for each node, its
> subtree's live bytes and the bytes of the blocks they occupy -- so that
> waste is known per document, per subtree and for the global trees;
> repack the subtrees with the most waste into fresh blocks (descending
> from the root), triggered by a waste threshold so that the cost is
> amortized over the edits that caused it, at times chosen to bound
> delays.  Repacking clusters by document, then account, lays a subtree
> out in tree order (locality in memory) and may leave slack (a fill
> factor) so later inserts write fewer blocks.  Attributing a shared
> block's dead space to its subtrees needs measuring first.

With one node per block (TODO 36b) dead space goes away with its node's
block, and underfilled nodes are recombine's job; what may remain is
clustering a document's blocks.

**Folding the size check into packing** (`docs/NOTES.md` open question 2,
from TODO 39): settled with TODO 36b -- no, not now.  Measured after it,
`fitsubtree()` took 0.05 to 0.14 s of a session (3 to 7% of the CPU),
while the checkpoint's time is nearly all the writing of its blocks
(`docs/NOTES.md` note 7).  Worth revisiting if the fan-out grows a lot
(larger blocks) and the writes get cheaper (TODO 37).

**Reads with a small budget after TODO 36b** (`docs/NOTES.md` note 9):
the long session with a 3 MB budget read 25% more blocks after TODO 36b
(38,412 instead of 30,764): the reaper frees nodes whose sons are read
back a block each, where several small loaves used to share a block.  At
64 MB it reads none.

## 10. 64-bit humbers and digits (TODO 42, decided 2026-12-27, built 2026-12-29)

The first step of the large-data work (`docs/design/large-data.md`).
Moved from that design when it was built: the limits as they were, the
decisions it used, and its section 3.1 with the measurements, as written
on 2026-12-27 (its section numbers are the design's: 3.1.1 is the
measurements in 10.3 here); then what was decided while building it.

### 10.1 The limits before TODO 42

**Humbers are 31 bits.**  A humber (`src/tumbleari.c`) is one byte for a
value below 128, else a byte 128 + k followed by k - 1 bytes of the value,
most significant first.  The scheme was meant for "galactic" numbers --
the tag allows k up to 127 -- but `humberput()` refuses anything above
`INT32_MAX` (`xu_fail(XU_ELIMIT)`), and `MAXPACKEDHUMBER` is 5
(`headers/diskformat.h`).  Block numbers in nodes, tumbler digits,
widths, counts and lengths all go through humbers.  In memory a digit is
`UINT` (`tdigit`, `headers/common.h`), so a `WORD_BITS=64` build can
compute with larger values but cannot store them.  (The decoder,
`functionintof()`, accepts five-byte values up to 2^32 - 2, more than the
encoder writes; whether every reader range-checks what it decodes from a
corrupt file has not been checked.)

**Blocks: 2^31.**  Besides the humbers in nodes, the checkpoint slot
(`highwater`, `maproot`) and the space-map blocks (`first`, child
pointers) hold block numbers as signed 32-bit fields
(`headers/coredisk.h`); `diskalloc()` refuses block 2^31
(`src/diskalloc.c`).  At 2 KB blocks that is 4 TiB.  File offsets are
`off_t` throughout (`src/disk.c`, `src/diskspace.c`).  Before that limit
comes memory: about three bits per block in core (`diskalloc.c`'s in-use
bits; `diskspace.c`'s listed and fresh bits), 768 MB at 2^31 blocks, and a
linear search for the lowest free block.

### 10.2 The decisions it used (large-data.md section 2)

1. **Humbers go to 64 bits** -- the practical limit today, as 31 bits was
   in the 1980s.  Tumbler digits become 64-bit, and ordinary builds 64-bit
   everywhere; a small build keeps 32 bits (decision 9).  Using humbers (packed tumblers)
   directly in memory is an option to explore later (TODO 9), not part of
   this step.
7. **Block numbers go to 64 bits** too: in nodes (humbers), in the slot
   and in the space map.
9. **A small build** (agreed 2026-12-27).  Ordinary builds are
   64-bit everywhere (`INT`, digits, addresses).  A "small" build keeps
   32-bit `INT`, addresses *and* tumbler digits, for its memory (section
   3.1.1: 26 to 64% less crum memory); it is then a format of its own --
   the digit width recorded in the slot like `PLACES`, a store opened only
   by a build with the same width -- with today's limits (2^31 blocks and
   widths, stream addresses of 32 bits: 4 GB of content), a larger value
   refused as `XU_ELIMIT`.  It needs distinct types for digits, block
   numbers, stream addresses and counts instead of `INT` everywhere (worth
   having anyway), and keeps today's test matrix (both word sizes, `make
   check32`), whose second word size has found real bugs.  A small build
   with 32-bit `INT` but 64-bit digits would read the same format but
   save almost nothing (section 3.1.1).

### 10.3 The design (large-data.md section 3.1)

The encoding needs no new tag: a value of 2^31 or more takes 128 + k with
k up to 9.  Values below 2^31 keep their present encoding, so typical
nodes do not grow.  What changes:

* `MAXPACKEDHUMBER` 5 -> 9, hence `MAXPACKEDTUMBLER` 90 -> 162 bytes with
  16 places, `MAXBLOCKOWNERBYTES` and `SONPTRBYTES` with it.  At 2 KB
  blocks the largest node shrinks by about 72 bytes (worst-case bounds,
  not typical use); the static assertions of `headers/diskformat.h` check
  the arithmetic.  The FEBE reader's numbers (`get2fe.c`) need 64-bit
  overflow checks.
* `tdigit` becomes 64 bits always: a tumbler grows from about 76 to about
  140 bytes in memory (`headers/config.h`: 12 + 4 * NPLACES with 32-bit
  digits), and every crum holds four of them, so crum memory grows by a
  quarter to two thirds (measured: section 3.1.1).  That makes
  variable-length tumblers in memory (TODO 9) more attractive.
* The slot's and the space map's block-number fields become 64-bit
  (decision 7).
* `SONPTRBYTES`, the size at which the fan-out counts a disk pointer not
  yet assigned, should follow the file, not the format: no block number
  can exceed the high-water mark plus what one checkpoint writes, so the
  bound is the humber length of that, 5 bytes until the file passes 2^31
  blocks.  At a fixed 9 bytes a checkpoint writes about 15% more blocks
  (section 3.1.1).
* Stream addresses (section 3.2) need the full range from the start.

##### 3.1.1 Measurements (2026-12-27)

Four builds of `master` as of 93fd0c3 (before TODO 16, which does not
touch these paths) plus the bug notes, patched in a
scratch copy: **today** (32-bit `INT` and digits, 5-byte humbers);
**d64** (`tdigit` `uint64_t`, still 32-bit `INT`); **d64h9** (d64 with
`MAXPACKEDHUMBER` 9, so all the worst-case bounds of section 3.1 apply);
**w64h9** (`WORD_BITS=64`, so 64-bit `INT` and digits, with
`MAXPACKEDHUMBER` 9).  `humberput()` still refused values above 2^31 - 1
in all of them, and the workloads use none, so the encodings themselves
are unchanged: only memory and the bounds differ.  `tools/bench.py run
--sizes small,medium,long --budgets 3,64 --blocks 2048` (section 2.11 of
`docs/storage.md` describes the workloads), without syncs, on the same
kind of machine as there; every reply was checked.  64-bit digits made
five compiler warnings (`tumble.c` twice, `put.c`, `test.c` twice): few
places depend on the digit width.

Sizes in memory (bytes, 16 places, 2 KB blocks):

| build | tumbler | upper crum | GRAN bottom | 2D bottom | apex record | `SONSPAYLOAD` | `GRANTEXTLENGTH` |
|---|---|---|---|---|---|---|---|
| today | 80 | 424 | 408 | 456 | 352 | 1950 | 1893 |
| d64 | 144 | 680 | 664 | 776 | 608 | 1950 | 1893 |
| d64h9 | 144 | 680 | 664 | 776 | 608 | 1878 | 1821 |
| w64h9 | 144 | 688 | 664 | 776 | 616 | 1878 | 1821 |

Every crum carries four tumblers, because `typewid` is sized for two
dimensions; a granfilade crum uses two, so 288 of its 664 bytes would be
unused.  A one-dimensional crum type would save that whatever the digit
width -- estimated at about 7 MB of the 52.7 MB of the medium load below
(some 24,000 of its 41,000 crums are in the granfilade).

Peak crum memory with a 64 MB budget (everything stays in memory):

| workload | today | d64 | d64h9 | w64h9 |
|---|---|---|---|---|
| medium load | 38.9 MB | 52.7 (+35%) | 52.7 | 52.9 |
| medium edit | 24.4 | 36.8 (+51%) | 37.4 | 37.6 |
| medium read-hot | 21.5 | 28.3 (+32%) | 28.6 | 28.7 |
| medium read-cold | 32.4 | 40.8 (+26%) | 41.1 | 41.3 |
| medium links | 24.5 | 35.7 (+46%) | 36.1 | 36.3 |
| long | 8.1 | 13.3 (+64%) | 13.3 | 13.3 |

The growth is below the 60 to 70% of the crums because crum memory also
holds the text, which does not grow; with content out of the trees (TODO
43) the full growth applies to what is left (which is much less).

With a 3 MB budget the larger crums mean more block reads: medium edit
16,661 (today), 19,395 (d64), 21,371 (d64h9); the long session 42,867,
71,711, 65,785.

Blocks written per checkpoint: unchanged by d64; with the 9-byte bounds
medium edit 6.6 -> 7.6 and the long session 7.0 -> 7.5, at both budgets,
because the fan-out counts every unassigned disk pointer at 9 bytes
instead of 5 (`SONPTRBYTES`), 10 to 20% of a typical upper son, so upper
nodes split sooner.  Hence the bound by the high-water mark above.

Unchanged within noise: the size of `enf.enf` (+0.5% at most), CPU time.
64-bit `INT` on top of 64-bit digits (w64h9 against d64h9) costs nothing
measurable.

### 10.4 Decided while building it (2026-12-29)

* **The build settings**: `WORD_BITS` stays, defaulting to 64 (the
  ordinary build); `WORD_BITS=32` is the small build, with any pointer
  width (it cannot require 32-bit addresses: macOS cannot link them).
  `check-all` runs `check` (64) and `WORD_BITS=32 check`; `check32` and
  `check-be` still build both word sizes.
* **The limit for numbers**: the humber codec (`humber64put()`,
  `humber64get()`) takes the whole 64-bit range, but digits, widths, counts
  and FEBE numbers stay bounded by `XU_INT_MAX` (2^63 - 1; 2^31 - 1 in the
  small build), so the signed `INT` arithmetic and the validators'
  invariant are unchanged.  Digits up to 2^64 - 1 would have needed
  unsigned handling wherever a digit passes through an `INT`.
* **Distinct types**: only block numbers got one for now
  (`typediskloafptrdigit`, on the parameters and variables of the block
  cache, the disk I/O and the space accounting); stream addresses come
  with TODO 43, and counts stay `INT`, which has the width of a digit in
  both builds.
* **The slot**: the high-water mark and the map root became signed
  64-bit, the unused two bytes hold the digit width; the header grew from
  48 to 56 bytes.  The space map's first block and children became signed
  64-bit too, so an index block's fan-out halved (509 to 254 at 2 KB).
  `XU_BLOCK_MAX` bounds block numbers: 2^31 - 1 in the small build, and in
  the ordinary one 2^63 divided by the block size, so that a block's
  offset fits a 64-bit `off_t`.
* **`SONPTRBYTES` by the high-water mark**: `sonptrbytes()`, the humber
  length of twice the high-water mark plus 2^31 (at least 5 bytes), fixed
  at opening and after each checkpoint -- the inline-POOM decision, made
  before a POOM's sons are written and again when they are packed, needs
  the estimate not to change in between.  Measured: the blocks written per
  checkpoint are those of 32-bit digits (medium edit 6.6, long 7.1), where
  the fixed 9 bytes of section 10.3 wrote 7.6 and 7.5.
* **The two notes it fixed**: a client could make the 64-bit build keep a
  digit of 2^31 or more, which the checkpoint then refused (an abort); and
  `tumblerincrement()` refused only a digit that wrapped around the
  `tdigit`, not one above `XU_INT_MAX`.
* **The default sizes, revisited**: 2 KB blocks kept; the crum budget
  raised from 64 MB to 128 MB, since the medium load's 52.9 MB in the
  ordinary build left little room under 64 MB (decided with the user).
* **Measured** (`docs/storage.md` 2.11, 2026-12-29): crum memory in the
  ordinary build 26 to 64% above the small build's, as section 10.3
  measured; `enf.enf` and CPU time unchanged; with a 3 MB budget 10% more
  block reads in the medium edits and 78% more in the long session.

## 11. Content outside the trees (TODO 43, 46, decided 2026-12-27, built 2026-12-29)

The second step of the large-data work (`docs/design/large-data.md`).
Moved from that design when it was built: how text was stored, the
decisions it used and its section 3.2, as written on 2026-12-27; then
what was decided while building it.

### 11.1 Text in the granfilade, before TODO 43

**Text lives in the granfilade.**  A granfilade bottom crum (`GRANTEXT`)
holds at most `GRANTEXTLENGTH` bytes (`headers/diskformat.h`: 1,821 at
2 KB blocks), derived from the largest node, so the fan-out, the block
size and the largest text chunk depend on each other.  A FEBE text
element is limited to the same size (`src/get2fe.c`).  `inserttextgr()`
(`src/granf2.c`) makes one bottom crum per element (or extends the last
one, `insert.c`), so a long text costs about one granfilade block per
1.9 KB, held in crum memory and the block cache while in use.  The POOM
does not grow with text size: one insert gets one I-span, one POOM entry.
Only `insert.c`, `credel.c`, `granf2.c`, `context.c`, `corediskin.c`,
`corediskout.c` and `test.c` touch the text bytes.

**Content is bytes.**  FEBE's text is 8-bit clean (`docs/protocol.md`
section 1), so any bytes can be stored; there are no content types to
tell UTF-8 text from binary data (TODO 46).

### 11.2 The decisions it used (large-data.md section 2)

2. **All content moves out of the trees** into one conceptual,
   append-only byte stream.  Granfilade bottom crums point into it.
3. **The atom is the byte.**  V-positions, I-addresses and widths count
   bytes, for text (UTF-8) and binary alike.
4. **The stream lives in external files** (segments), not in a region of
   `enf.enf`.

### 11.3 The design (large-data.md section 3.2)

**Extent crums.**  A text bottom crum becomes an extent crum: its
`cdsp` and `cwid` give the I-span as now, and instead of the bytes it
holds one value, the **stream address** where they start (a humber).  A
leaf entry is then about 15 to 25 bytes whatever the length of the
content, so:

* `GRANTEXTLENGTH`, the per-element limit of FEBE and the coupling of
  fan-out, block size and text chunk all go;
* an insert that continues the previous one both in I-space and in the
  stream widens the existing crum instead of adding one.  Estimate for
  the medium benchmark (`docs/storage.md` 2.11: 16.4 MB in inserts of 800
  characters): about 8,600 text crums today, nearly a block each; with
  extents about 2,000 entries (one per document, if each document's
  inserts are contiguous in the stream), some 50 to 100 blocks;
* importing a file is one segment, one granfilade leaf, one POOM leaf
  (inline in the orgl crum, TODO 41: no block) and one spanfilade entry;
* small edits cost about what they cost now -- the path to the root is
  still rewritten, copy on write -- plus a small append; crum memory no
  longer holds text, and reads go through the operating system's page
  cache (or `mmap`, which suits immutable files).

The POOM and the spanfilade do not change: neither holds content.  The
granfilade still maps I-addresses to orgls and to content.

**Why it fits.**  The I-space already behaves as an append-only stream:
a document's text I-addresses are allocated contiguously and never
reused, and deleting text changes only POOMs.  So the stream is never
rewritten for editing, and needs no garbage collection.

**Stream addresses, not file positions.**  Leaves hold conceptual stream
addresses.  A **segment table** maps a range of stream addresses to a
segment file and an offset in it; nothing else knows about files.  The
address space can be sparse -- each segment may get a range of its own,
2^63 leaves room -- and segments can be moved, merged, compressed or put
on another device by changing the table alone, never the trees.  The
table must scale to many segments (every import is one), so it is a
persistent, copy-on-write structure of blocks in `enf.enf`, committed by
the checkpoint like the trees, not a list in the slot.

**Segments.**  One **active** segment takes the appends of ordinary
inserts; it is **sealed** at some size or age, and a sealed segment never
changes.  An import becomes a sealed segment of its own: a local file by
`clonefile()` (APFS) or `FICLONE` (Linux) -- instant, copy on write --
or a copy where cloning is impossible; a remote upload by streaming it
into a fresh segment file.

**Crash safety.**  The checkpoint records the committed length of the
active segment (and the table, which names the sealed ones).  A
checkpoint writes the stream data and the nodes, syncs both, then writes
the slot, so content is durable before anything refers to it.  Bytes
past the committed length (from a request that failed, or a crash) are
overwritten by the next append.  A segment file that the committed table
does not name (an import or upload interrupted before its checkpoint) is
an orphan, removed when the store is opened.  On macOS `F_FULLFSYNC`
(`syncenffile()`, `src/diskalloc.c`) flushes the whole drive cache, so
an `fsync()` of the segment followed by the existing full sync of
`enf.enf` should add no barrier (not measured); on Linux each file's
sync flushes on its own.

### 11.4 Decided while building it (2026-12-29)

* **Stages**, reviewed by the user after the second: text items of any
  length (no format change); segment files and extents (format 10); the
  segment table and the orphans; crash injection; docs and benchmarks.
* **The segment table**: a radix tree keyed by segment number, the
  stream address shifted right by 32 (the shift recorded in the slot),
  in the space map's block format and with its copy-on-write scheme.
  Considered: a shift of 40 (1 TiB per segment), which the user found
  too coarse -- small segment files and ad-hoc imports would waste
  address space, and a large import must fit; a B-tree of explicit ranges,
  a new tree type; and a third one-dimensional enfilade beside the
  granfilade and spanfilade, which would give exact ranges with the
  enfilade code.  The shift is only the map's granularity: a large file
  takes consecutive entries (each names a file and an offset in it), a
  small one wastes only address numbers (2^31 ranges of 4 GiB).  Decided
  with the user: the radix tree, shift 32.
* **The active segment is not in the table**: its file is its number,
  its bytes start at 0, and the slot has its committed length, so a store
  whose first segment is not full has no table, and the table changes
  only when a segment is sealed.  (A first version put it in the table:
  every new store then had a table block, which moved every block number
  the disk tests know.)
* **Committed length and appends** (decided with the user): the active
  segment and its committed length in the slot; bytes appended at once,
  in the request's change phase, and cut off at opening if no checkpoint
  committed them -- not buffered until the checkpoint, which would keep
  text in memory.
* **Stream addresses of 64 bits in both builds** (decided with the user):
  decision 9 had 32 in the small build, which would limit its whole store
  to 2 GiB of content and make the segment split differ by build.
* **The wire** (decided with the user): `GRANTEXTLENGTH` went; a text item
  is bounded only by its request (`MAXREQUESTSIZE`, 1 MiB), and the code-3
  failure for a long item with it.  Streaming large uploads and replies
  stays with TODO 45 and 15.
* **Retrieval** reads with `pread()` through the page cache, not `mmap`,
  which a truncated file turns into SIGBUS.
* **TODO 46** (bytes as atoms) needed nothing more: FEBE was already
  8-bit clean, and content types stay set aside.
* **Crash injection** for the segments got a counter of its own
  (`segcrash`), so that the existing crash scenarios keep their numbering.
* **Measured** (`docs/storage.md` 2.11, 2026-12-29): `enf.enf` after the
  medium load 1.2 MB instead of 21.2 (the text, 16.4 MB, in the segments);
  crum memory 12 to 32 MB instead of 29 to 53; block reads of retrieval
  five to thirty times fewer; 4.1 blocks per checkpoint in the load
  instead of 6.2.

## 12. Local imports (TODO 45, decided 2026-12-27, built 2026-12-29)

The third step of the large-data work (`docs/design/large-data.md`);
what is built is described in `docs/storage.md` 2.12 and
`docs/protocol.md` (Imports).  Moved from that design when it was built:
its decision and its plan, as written on 2026-12-27; then what was
decided while building it.

### 12.1 The decision and the plan (large-data.md sections 2 and 3.2)

**Decision 5: imported content is cloned or copied** into Xanadu's own
directory.  Maintainers can reach those files; end users cannot.  A
user's file is never referenced in place: editing it would break
permanence.  A specific import may become a segment file of its own.

**The plan** (section 3.2): an import becomes a sealed segment of its own
-- a file cloned by `clonefile()` (APFS) or `FICLONE` (Linux), or copied,
or a remote upload streamed into a fresh file -- named by consecutive
table entries if it is larger than a segment's range; and the orphan
sweep at opening already removes the file of an import whose checkpoint
never came.  Remote uploads were split off as TODO 61 (2026-12-29),
since they need the daemon's per-connection buffers (TODO 15).

### 12.2 Decided while building it (2026-12-29)

With the user:

* **How an import is invoked.**  Letting a client name any file the
  server can read would let it read `enf.enf`, the segment files or the
  system's files, so a client names a file only in an **import
  directory** the operator sets (`import.directory`; without it the
  requests are refused), by a plain name, a regular file, not through a
  link.  Two FEBE requests: IMPORT into a document open for writing, at a
  V-address, like INSERT (its reply gives the bytes, which the client
  does not know); IMPORTDOCUMENT into a new document, like
  CREATENEWDOCUMENT.  And a command, `backend -i FILE`, that imports any
  file the operator names into a new document outside a session.  (Other
  choices considered: only an offline tool, or xumain only.)
* **Small files are appended** to the active segment, as INSERT's text
  is; only a file of 500 MiB or more (`import.append_max`) gets segments
  of its own.  One that does not fit in the room left in the active
  segment gets segments of its own too, whatever its size, so that the
  read phase never has to seal a segment (rather than splitting it, as
  INSERT does, whose seal could not be undone in the read phase).
* **Failures come in the read phase**: the bytes are put in place before
  anything persistent changes, where no checkpoint names them, so an
  unreadable file or a full disk refuses the request (code 1 or 3)
  instead of aborting the backend.

By the implementer:

* An import's own segments take the numbers after the active segment,
  which is sealed even if it is not full or empty (segment numbers are
  plentiful: 2^31 at the default range); the next number is active.  All
  of an import's segments are ranges of its one file, at their offsets.
* An empty file is refused (code 1).  A file that has become shorter
  since it was opened is imported as it is; one that has become longer
  is cut to the length it had.
* A clone keeps the file's mode, perhaps read-only, and segment files are
  opened for writing, so the clone is made writable (`chmod()`); where
  that fails, the file is copied.
* For the operations reference to show every failure, `test.import_fault`
  injects the errors a test cannot otherwise cause (an open or read that
  fails, a full disk).
* Found on the way: `enf.enf` was not locked, so two processes could
  open one store -- easier, with `backend -i` -- and damage it.  Fixed
  the same day at the user's request: `initenffile()` takes an exclusive
  `flock()`, and a second process exits with a message
  (`docs/storage.md` 2.3).

## 13. The request log (TODO 4, designed 2026-12-27, built 2026-12-29)

What is built is described in `docs/storage.md` 2.10 and 2.13 and
`docs/protocol.md` section 2; the design as written, and the decisions
made with the user while building it, are in `docs/history/protocol.md`
(The request log).  Before it, every changing request ended with a
checkpoint (TODO 2, section 6).

### 13.1 A checkpoint at the end of every changing request (`docs/storage.md` 2.10 until then)

`dorequest()` (`src/xuerror.c`), which every front end calls (`be.c`,
`bed.c`, `xumain.c`, and `engine_test`), reads and runs a request, with
its reply collected in memory (`docs/protocol.md` section 2), and then:

1. if the request changed something -- the granfilade or spanfilade apex
   is modified (`enfiladesmodified()`): `ivemodified()` marks every crum
   up to its apex, and a POOM apex's father is its orgl crum in the
   granfilade -- makes a checkpoint (`requestcheckpoint()` ->
   `checkpointenfilades()`: the appended content first, section 2.12,
   then the nodes, the space map, the segment table and the slot); only
   then does it write the reply to the
   client stream, so a reply means the change is durable;
2. releases the orgls the request pinned;
3. frees crum memory down to the budget (`reaptobudget()`, section 2.8),
   before the front end flushes the reply: the reaps are too short to be
   worth moving (`docs/history/storage.md` section 7, after the
   crum-budget table).

A request that fails in its read phase changes nothing on disk; the
crum memory it read in is reaped like any other (`docs/protocol.md`
section 3).

A request that changes nothing writes nothing.  Nothing is written while
a request runs: `xu_runrequest()` sets `diskwritesforbidden`, and
`diskwritehook()` aborts a write then -- every test runs with that check.
Under `CHECK_DISK` each checkpoint also checks that no crum in memory is
left modified (`checknothingmodified()`).  A new `enf.enf` is checkpointed
at once (`initmagicktricks()`), so between requests nothing is ever
modified, and closing the file writes nothing.

A request is never left half-done with its change in memory: an output
error does not `longjmp()` out of the handler (`xuputc()` leaves it in the
stream's error flag; the front end drops the client after the request),
and the daemon's `longjmp()` for a client gone while its request is read
happens before any change (if anything is modified there, it is an
internal error).  A request that fails after it has started changing
things aborts; the restart opens the last checkpoint.

**Cost**: the two full syncs of each changing request (7 to 12 ms on the
development machine, macOS on APFS with `F_FULLFSYNC`; measured
2026-12-25), and an insert's sync of its segment, are nearly all of its
wall time; without them a checkpoint writes 4 to 6 blocks (section
2.11).  The request log
(TODO 4, `docs/design/protocol-2.md`) is to make checkpoints rare.

### 13.2 The last figures with a checkpoint per request (`docs/storage.md` 2.11 until then)

**The figures** (2026-12-29, commit 29b2355; macOS on Apple
silicon, APFS; the ordinary build, `DEBUG=none CHECK=none`, 2 KB blocks,
low-water mark 98; `tools/bench.py run --sizes small,medium,long
--budgets 3,64,128 --blocks 2048`, and with `--word-bits 32 --budgets 3,64`
for the small build).  With 128 MB, the default budget, every figure is
that of 64 MB: nothing is reaped.

| workload | budget | requests | CPU s | reaps (longest) | p99 ms | block reads | writes/ckpt | peak crums MB | RSS MB | `enf.enf` MB | segments MB |
|---|---|---|---|---|---|---|---|---|---|---|---|
| medium load | 64 MB | 35,201 | 3.3 | 0 | 0.24 | 0 | 4.1 | 24.0 | 31.2 | 1.2 | 16.4 |
| medium edit | 64 MB | 11,294 | 1.5 | 0 | 0.38 | 453 | 6.2 | 31.7 | 40.4 | 2.1 | 16.6 |
| medium read-hot | 64 MB | 21,626 | 0.4 | 0 | 0.03 | 331 | -- | 12.0 | 17.2 | 1.2 | 16.4 |
| medium read-cold | 64 MB | 22,001 | 0.4 | 0 | 0.03 | 331 | -- | 12.7 | 18.2 | 1.2 | 16.4 |
| medium links | 64 MB | 6,121 | 0.1 | 0 | 0.04 | 574 | -- | 24.0 | 31.0 | 1.2 | 16.4 |
| long | 64 MB | 16,003 | 2.0 | 0 | 0.42 | 0 | 4.8 | 12.7 | 18.4 | 0.7 | 0.3 |
| medium load | 3 MB | 35,201 | 3.3 | 1,934 (0.1 ms) | 0.24 | 1,390 | 4.1 | 4.1 | 23.7 | 1.2 | 16.4 |
| medium edit | 3 MB | 11,294 | 1.5 | 4,838 (0.1 ms) | 0.38 | 7,918 | 6.1 | 4.6 | 17.5 | 2.3 | 16.6 |
| medium read-cold | 3 MB | 22,001 | 0.5 | 4,557 (0.0 ms) | 0.03 | 3,526 | -- | 3.0 | 11.1 | 1.2 | 16.4 |
| long | 3 MB | 16,003 | 2.1 | 4,188 (0.2 ms) | 0.50 | 64,929 | 4.9 | 5.1 | 26.2 | 2.1 | 0.3 |

The small build (`WORD_BITS=32`), where it differs: peak crums with 64 MB
14.6 MB (medium load), 19.3 (edit), 7.3 (read-hot), 7.7 (read-cold), 14.6
(links), 7.6 (long); block reads with 3 MB 6,697 (medium edit), 2,765
(read-cold), 32,733 (long).

* **The content is in the segments**: 16.4 MB of text after the medium
  load, the text itself, and `enf.enf` holds only the trees, 1.2 MB -- it
  was 21.2 MB with the text in the granfilade.  A granfilade leaf holds
  about 20 extents and orgl crums instead of one or two text crums of up
  to 1,821 bytes, so the granfilade is a tenth of what it was, and the
  reads are of the trees, not of text: 331 block reads for 22,000
  retrievals, five to thirty times fewer than with the text in the nodes.
* **Crum memory** is the trees, chiefly the POOMs: 12 to 32 MB in the
  ordinary build (they took 29 to 53 MB with the text), 7 to 19 MB in the
  small one.  So nothing is reaped at 64 MB; with 3 MB every workload
  reaps, at most 0.2 ms at a time.  The long session is one document whose
  POOM of 16,000 pieces is all its memory: unchanged by content in the
  segments, and with 3 MB it reads its POOM back again and again (64,929
  blocks; 32,733 in the small build).
* **Writes**: a checkpoint writes 4 to 6 blocks (the path of each modified
  tree, the changed map pages and the slot), 8 to 12 KB, and appends the
  inserted text to the active segment; a medium load that wrote 6.2 blocks
  per checkpoint writes 4.1.
* **`enf.enf`** after the edits is about twice as large as after the load
  (2.1 MB): the edits' versions and links add POOMs and spanfilade entries;
  the segments grow only by the text inserted.
* **The trees**: the granfilade and spanfilade are 3 levels high (about
  83 sons per upper granfilade node, 20 per leaf; 31 per upper and 34 per
  leaf spanfilade node); the long session's POOM is 3 levels high, the
  medium documents' POOMs 1 to 3 (most inline in their orgl crums).
* **Peak RSS with a 3 MB budget** is 11 to 26 MB, several times crum
  memory: slabs of many sizes, freed and read back as the reaper churns,
  fragment the heap (`docs/NOTES.md`).
* **The syncs** (measured 2026-12-25 with 1 KB blocks, `--sync`): the long
  session took 107 to 110 s of wall time instead of 7 to 8 s, and the
  small load 17 s instead of 0.2 s.

### 13.3 Measured while building it

* **Syncs and wall time** (2026-12-29, with the syncs; `--sync --sizes
  small,long --long-n 2000 --budgets 128 --blocks 2048`): before the log,
  9.0 ms of wall time per changing request in the small load (16.8 s), 9.6
  in the small edit (8.5 s), 8.7 in the long session (20.7 s), the
  checkpoint nearly all of it (16.2 of the load's 16.8 s); with the log,
  5.3, 5.8 and 6.2 ms (8.9, 4.9 and 12.4 s), one sync per changing
  request.  With the log built and `log.checkpoint_requests=1` (a
  checkpoint per request again): 2.75, 2.57 and 3.00 syncs and 11.2, 9.9
  and 11.4 ms per changing request.  The target, a quarter as many syncs,
  is not reached by the log alone: one per changing request is the floor
  for one client.
* **The recombine regression** (2026-12-29, the long benchmark without
  syncs, 8,000 inserts): 139 us per insert with a checkpoint per request,
  556 us with one every 1,000 requests -- the recombines skipped only
  unmodified brothers, and crums now stay modified until a checkpoint, so
  each insert re-examined every node changed since the last one.  Noted
  first, then fixed the same day at the user's request: a crum records the
  request that last changed it (`crumchanged()`), and an insert takes
  140, 142 and 137 us with a checkpoint every 1, 1,000 and 10,000
  requests.  Before the fix the production figures had the long session
  at 4.9 s of CPU, p99 1.2 ms (64 MB).
* **The triggers' defaults** (10,000 requests, 64 MiB, 5 seconds, 1 MiB
  per record) were proposed from these figures and chosen by the user:
  a checkpoint costs about 9 ms of syncs, so at 10,000 requests it adds
  next to nothing per request, and replay costs a fraction of a
  millisecond of CPU per request, so a recovery replays at most a few
  seconds of requests.

## 14. Backups (TODO 48, decided and built 2026-12-31)

The design as it stood in `docs/design/large-data.md` (section 4, issue
6, 2026-12-27): "a consistent copy is a slot, the blocks it names, the
sealed segments and the active segment up to its committed length.
Sealed segments never change, so incremental backup is simple."  TODO 48
added: "a tool or a request to make one".  What is built is described in
`docs/storage.md` 2.14.

**Decisions** (with the user, 2026-12-31):

1. **A signal, not a request**: the daemon backs up on SIGUSR1 into
   `backup.directory`.  A FEBE request (BACKUP NAME into
   `backup.directory`, as IMPORT takes `import.directory`) was the other
   candidate; with no authentication yet (TODO 54) any client could have
   filled the disk, and a signal can be sent only by the daemon's owner.
   Offline, `backend -b DEST [-p PREV]` for a store not in use.
2. **Steps in the event loop**, a bounded amount copied after each round
   of requests -- single-threaded, deterministic and crash-testable --
   rather than a background thread (the engine's first, harder to restart
   in-process).
3. **A sparse copy of one checkpoint** -- its blocks at their block
   numbers, holes between, the slot written last, no request log, a
   checkpoint at the start so that the copy includes every request
   answered before it -- rather than the whole file plus the log tail
   (pinning the log too, for a copy newer only by its own duration), or a
   compacted file (every child pointer, map and table rewritten).  The
   checkpoint's blocks are pinned against reuse while the copy runs.
4. **A store id and a manifest** for incremental backups: a random
   128-bit id in every slot (format 12) and `backup.manifest` (store id,
   checkpoint, each file's number, length, sealed or active).  A manifest
   of checksums without an id would have read every sealed segment on
   every backup; updating one backup directory in place would have kept
   one generation only.
5. **Names by time**: `YYYYMMDDTHHMMSSZ-N` (UTC, checkpoint number); the
   newest complete backup of the same store in the directory is the
   previous one.  Old backups are never deleted by Xanadu.
6. **Hard links** for the sealed files the previous backup has (else a
   clone, else a copy): instant on any POSIX file system; safe because
   sealed files are never written, and the active segment's file is
   never shared.
7. **Failures**: a failed backup removes its partial copy; one left by a
   crash is removed by the next backup in the directory; a SIGUSR1 during
   a backup is ignored (not queued).
8. **Verification** by `backend -V DIR`, read-only, with the sweep of
   every tree; restore by copying a backup into a new store directory.
9. **A restored store takes a new id** (found while testing): a backup
   marks its copied slot, and opening a store from it gives the store a
   new random id.  Otherwise the restored store, whose history departs
   from the original's, could hard-link a file of the original's later
   backups with the same number and length but other bytes.  For the same
   reason PREV is the backup with the latest checkpoint of the store, not
   the one with the greatest name (names were compared as strings, and
   `-10` sorted before `-9` within one second).  Checksums of the linked
   files were the alternative (a read of every new sealed file per
   backup).

## 15. Block size per file (TODO 29, 2026-12-31)

The block size was already a compile-time setting (`make BLOCKSIZE=N`,
its own build directory), recorded in the checkpoint slot and checked at
open; only 2 KB passed the tests.  Surveyed on 2026-12-31 (`make check`
at each size):

* **512 bytes** did not compile: an orgl crum with its POOM inline (two
  packed tumblers of up to 162 bytes, a byte and a quarter of the node)
  needs 410 bytes, and a node holds 342.  Without the inline POOM it
  needs 325, so 512 would have worked only with an inline budget of
  about 17 bytes.  Decided with the user: 1 KB is the smallest.
* **16 KB and more** did not compile: a space-map leaf would span more
  blocks than the slot's 16-bit geometry fields hold.  Decided with the
  user: 8 KB is the largest (no format change).
* **At 1, 4 and 8 KB** only test bounds tied to 2 KB failed: two
  `disk.txt` scenarios used the 2 KB space map's largest fanout (253;
  126 at 1 KB); the `crum_max` scenario of `engine.txt` fitted its trees
  in a few wide nodes at 8 KB, where the small retrieval needed as much
  memory as the whole (now nodes of at most 16 sons); the segment-table
  scenario of `engine-disk.txt` needed more than 63 records for two
  leaves (255 at 8 KB); a `ptrbytesfor` case used 2^50, one past
  `XU_BLOCK_MAX` at 8 KB; the daemon's backup sessions used
  `backup.step_bytes=2048`, below its minimum of one block at 4 and 8 KB
  (decided with the user: the tests use 8192, the setting is unchanged).
  No bug in the code.
* `make check-all` runs `make check` at 1 and 8 KB too (decided with the
  user).
* `tools/bench.py` had parsed every session as incomplete since TODO 65
  (the handshake answer carries the default account); fixed on the way.

The figures of `docs/storage.md` 2.11 until then (2 KB blocks only):

**The current figures** (2026-12-29, commit 5218df7; macOS on Apple
silicon, APFS; the ordinary build (the default, `DEBUG=none CHECK=none`, `-O1 -g`), 2 KB blocks,
low-water mark 98, the request log's default triggers; `tools/bench.py run
--sizes small,medium,long --budgets 3,64,128 --blocks 2048`, and with
`--word-bits 32 --budgets 3,64` for the small build).  With 128 MB, the
default budget, every figure is that of 64 MB: nothing is reaped.
"ckpts" is the number of checkpoints in the session, the one at its end
included; "writes/ckpt" the blocks they wrote, divided among them.

| workload | budget | requests | ckpts | CPU s | reaps (longest) | p99 ms | block reads | writes/ckpt | peak crums MB | RSS MB | `enf.enf` MB | segments MB |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| medium load | 64 MB | 35,201 | 5 | 1.7 | 0 | 0.11 | 0 | 153 | 22.3 | 32.7 | 1.6 | 16.4 |
| medium edit | 64 MB | 11,294 | 1 | 0.8 | 0 | 0.20 | 450 | 854 | 31.4 | 42.3 | 2.9 | 16.6 |
| medium read-hot | 64 MB | 21,626 | 0 | 0.4 | 0 | 0.02 | 331 | -- | 12.0 | 17.0 | 1.6 | 16.4 |
| medium read-cold | 64 MB | 22,001 | 0 | 0.4 | 0 | 0.02 | 331 | -- | 12.7 | 18.0 | 1.6 | 16.4 |
| medium links | 64 MB | 6,121 | 0 | 0.1 | 0 | 0.04 | 566 | -- | 24.0 | 31.0 | 1.6 | 16.4 |
| long | 64 MB | 16,003 | 3 | 1.3 | 0 | 0.23 | 0 | 111 | 12.7 | 19.3 | 0.7 | 0.3 |
| medium load | 3 MB | 35,201 | 61 | 1.8 | 1,825 (1.9 ms) | 0.11 | 1,656 | 85 | 4.1 | 17.4 | 1.4 | 16.4 |
| medium edit | 3 MB | 11,294 | 266 | 0.9 | 4,714 (1.2 ms) | 0.81 | 8,217 | 73 | 3.4 | 13.4 | 2.3 | 16.6 |
| medium read-cold | 3 MB | 22,001 | 0 | 0.5 | 4,583 (0.0 ms) | 0.03 | 4,614 | -- | 3.1 | 9.7 | 1.4 | 16.4 |
| long | 3 MB | 16,003 | 74 | 1.4 | 5,062 (1.1 ms) | 0.29 | 86,239 | 131 | 5.2 | 18.6 | 3.5 | 0.3 |

## 16. Imports and uploads logged by stream address (TODO 64, 2026-12-31)

**Before**: from the request log (TODO 4, section 13) until then, an
import (IMPORT, IMPORTDOCUMENT, TODO 45) and an upload (UPLOAD,
UPLOADDOCUMENT, TODO 61) was checkpointed at the end of its request
rather than logged (`reqlogforcecheckpoint()` in each handler): the
record holds the request's bytes, and an import's file may have changed or
gone by a replay, an upload's body is not in the request; and opening
the store cut the active segment to its committed length and removed the
segment files no checkpoint named *before* the replay, so the bytes the
import had put in the segments would have been gone.  It mattered only if
imports or uploads were frequent: a checkpoint is two full syncs and the
nodes changed since the last one.

**Decided with the user** (2026-12-31):

* The record: a flag (`LOGIMPORT`) and, after the account and base, the
  stream address and length of the bytes, 64 bits each; the request's
  bytes as framed, without an upload's body.  Fields present only with the
  flag (rather than in every record).  The log's format went from 1 to 2.
* The order: the bytes synced through the drive's cache (`F_FULLFSYNC` on
  macOS) before the record is written, so that a record whose bytes are
  missing or short at a replay means a damaged store, which stops the
  backend.  The alternative -- a plain `fsync()` of the segment, the
  record synced with the round, and a record without its bytes taken as
  never answered, like a torn record -- costs one full sync less, but
  could silently drop an answered request on real damage.
* Imports get the same treatment as uploads (the bytes are in the segments
  either way; `backend -i` and xumain still checkpoint: they are not FEBE
  requests).
* `make check-be` and `make check32` both run for it, though only the
  log's format changed, not `enf.enf`'s.

**Built**: the cut of the active segment and the removal of orphan files
moved from `segopen()` to after the replay (`segreplayed()`): the
replayed inserts write their bytes again where they were, an import's
are taken where it put them (`segreattach()`, which checks that the
replay put the segments in the same state), and what is left beyond --
appends and files of requests never answered -- goes then.

## 17. A granfilade leaf's slab sized for what its sons own (2026-12-31)

**Before**: from slabs (TODO 36b) until then, `varunpackloaf()` gave a
granfilade leaf's slab room besides its crums for an apex record per son
(`slabextra()`), and at least a block -- room once for a text crum's
text, shorter than the block, or an orgl crum's record.  Since TODO 43 a
text crum owns nothing (an extent), so a leaf of text extents left all of
it unused (about 12 KB for 20 extents, as much again as its crums,
counted against `memory.crum_budget`), and in a leaf of orgl crums the
records used up the room, so each inline POOM node (TODO 41) got an
allocation of its own.  A bug fixed when the user asked (it was PLAN's
first line).

**Decided with the user**: a first pass over the packed leaf
(`leafextra()`) adds up its orgl crums' records and inline nodes before
the slab is allocated -- rather than slabs of crums only with each record
and node on its own, or a bound from the node's length.  The test bound
is a `crummemory` figure per word size, which holds with AddressSanitizer
too (every crum on its own, no slab room left over), and a `leafslabs`
step checks that every leaf in memory fills its slab exactly.

**Measured** (2 KB, master b7e5959 against the fix, back to back): no
change in CPU.  With 64 MB the peak crum memory of the medium edit,
read-hot, read-cold and links fell by 1.1 to 1.2 MB (31.4 to 30.3, 12.0
to 10.8, 12.7 to 11.5, 24.0 to 22.8); the load and the long session, which
read no nodes from disk at 64 MB, did not change.  With 3 MB
the same budget holds more nodes, so the modified crums fill it later:
the medium edit checkpointed 215 times instead of 266, and in between the
reaper freed more of the unmodified nodes -- 9,950 block reads instead of
8,209, a peak of 4.3 MB instead of 3.4 (the peak comes just before a
checkpoint for memory); the medium load 51 checkpoints instead of 61 and
1,478 block reads instead of 1,656.

The figures of `docs/storage.md` 2.11 until then:

**The figures** (2026-12-31, commit 54b5112; macOS on Apple
silicon, APFS; the ordinary build (the default, `DEBUG=none CHECK=none`,
`-O1 -g`), low-water mark 98, the request log's default triggers;
`tools/bench.py run --sizes small,medium,long --budgets 3,64 --blocks
1024,2048,4096,8192`; the 2 KB long session at 3 MB run again, its first
run having had one reap of 32 ms).  With 128 MB, the default budget,
every figure is that of 64 MB: nothing is reaped.  "ckpts" is the number
of checkpoints in the session, the one at its end included;
"writes/ckpt" the blocks they wrote, divided among them.  At 2 KB, the
default block size:

| workload | budget | requests | ckpts | CPU s | reaps (longest) | p99 ms | block reads | writes/ckpt | peak crums MB | RSS MB | `enf.enf` MB | segments MB |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| medium load | 64 MB | 35,201 | 5 | 1.9 | 0 | 0.12 | 0 | 153 | 22.3 | 32.8 | 1.6 | 16.4 |
| medium edit | 64 MB | 11,294 | 1 | 0.8 | 0 | 0.22 | 450 | 853 | 31.4 | 42.7 | 2.9 | 16.6 |
| medium read-hot | 64 MB | 21,626 | 0 | 0.4 | 0 | 0.02 | 331 | -- | 12.0 | 17.2 | 1.6 | 16.4 |
| medium read-cold | 64 MB | 22,001 | 0 | 0.4 | 0 | 0.03 | 331 | -- | 12.7 | 18.1 | 1.6 | 16.4 |
| medium links | 64 MB | 6,121 | 0 | 0.1 | 0 | 0.04 | 566 | -- | 24.0 | 31.0 | 1.6 | 16.4 |
| long | 64 MB | 16,003 | 3 | 1.5 | 0 | 0.30 | 0 | 111 | 12.7 | 19.3 | 0.7 | 0.3 |
| medium load | 3 MB | 35,201 | 61 | 1.9 | 1,825 (2.2 ms) | 0.13 | 1,656 | 85 | 4.1 | 22.4 | 1.4 | 16.4 |
| medium edit | 3 MB | 11,294 | 266 | 1.0 | 4,702 (1.6 ms) | 0.90 | 8,209 | 73 | 3.4 | 15.6 | 2.3 | 16.6 |
| medium read-cold | 3 MB | 22,001 | 0 | 0.5 | 4,583 (0.0 ms) | 0.03 | 4,614 | -- | 3.1 | 10.5 | 1.4 | 16.4 |
| long | 3 MB | 16,003 | 74 | 1.5 | 5,062 (1.6 ms) | 0.34 | 86,239 | 131 | 5.2 | 22.7 | 3.5 | 0.3 |

**At each block size** (the same runs):

| | 1 KB | 2 KB | 4 KB | 8 KB |
|---|---|---|---|---|
| medium load, CPU s (64 MB) | 1.5 | 1.9 | 2.0 | 2.8 |
| medium edit, CPU s / p99 ms (64 MB) | 0.7 / 0.18 | 0.8 / 0.22 | 1.3 / 0.41 | 1.8 / 0.88 |
| long, CPU s (64 MB / 3 MB) | 0.8 / 0.9 | 1.5 / 1.5 | 1.5 / 2.2 | 2.4 / 2.4 |
| medium edit, 3 MB: checkpoints, block reads | 163, 31,074 | 266, 8,209 | 469, 4,081 | 799, 113 |
| medium read-cold, block reads (3 MB / 64 MB) | 10,074 / 727 | 4,614 / 331 | 157 / 157 | 77 / 77 |
| medium edit, 64 MB: blocks written by its checkpoint | 1,949 | 853 | 407 | 206 |
| `enf.enf` after the medium edits, MB (64 MB) | 3.3 | 2.9 | 2.8 | 2.9 |
| peak RSS, medium edit, MB (64 MB / 3 MB) | 43.0 / 13.1 | 42.7 / 15.6 | 41.8 / 15.6 | 42.5 / 23.0 |
| medium edit, 3 MB: 4 KB pages / KB written per checkpoint | 134.8 / 169 | 69.3 / 148 | 38.9 / 156 | 22.3 / 179 |
| tree heights after the medium edits: granfilade / spanfilade / tallest POOM (64 MB) | 3 / 4 / 3 | 3 / 3 / 2 | 2 / 3 / 2 | 2 / 2 / 2 |

The block size sets the fan-out: wider nodes make shallower trees, fewer
blocks to read and write (each larger), and more CPU per edit.  1 KB
takes the least CPU and 8 KB the most, because several walks over all
the sons of a node, on each node along the path of an edit, grow with
the fan-out faster than the trees get shallower (TODO 69).  With 3 MB,
larger blocks check memory more often (a node read brings more crums)
and read far fewer blocks; with 64 MB the reads come from the operating
system's cache and cost little.  `enf.enf` is about the same size at
every block size.  2 KB stays the default: 4 KB, one block per page of
most file systems and SSDs, costs 30 to 60% more CPU in the edits until
the walks of TODO 69 are cheaper.
The small build (`WORD_BITS=32`, 2 KB blocks; 2026-12-29, commit
5218df7), where it differs: peak crums with 64 MB
13.6 MB (medium load), 19.1 (edit), 7.3 (read-hot), 7.7 (read-cold), 14.5
(links), 7.6 (long); with 3 MB checkpoints 32 (medium load), 126 (edit),
37 (long), and block reads 7,637 (medium edit), 3,473 (read-cold), 36,107
(long).

## 18. Per-son walks (TODO 69, 2026-12-31)

TODO 71 had measured tumbler handling at two thirds to four fifths of an
edit's CPU (`docs/history/tumblers.md` (the TODO 71 study)).  TODO 69 made the per-son walks
fewer and cheaper without changing the representation, one remedy per
commit, each measured (`tools/bench.py run --sizes long,medium --budgets
64 --blocks 1024,2048,4096,8192`, best of two runs, and the long session
with 30,000 inserts; CPU seconds at 1 / 2 / 4 / 8 KB):

| | long, 8,000 | long, 30,000 | medium edit | medium load |
|---|---|---|---|---|
| master d51f3ff | 0.76 / 1.28 / 1.33 / 2.08 | 3.63 / 6.92 / 17.84 / 11.03 | 0.60 / 0.79 / 1.11 / 1.67 | 1.48 / 1.87 / 1.98 / 2.64 |
| a merge no longer refits every son of the merged crum | 0.67 / 0.84 / 1.35 / 2.02 | 2.62 / 3.58 / 5.81 / 10.10 | 0.57 / 0.77 / 1.12 / 1.60 | 1.47 / 1.86 / 1.98 / 2.63 |
| `tumblermin()`/`tumblermax()` without self-copies | 0.64 / 0.86 / 1.37 / 2.02 | 2.74 / 3.71 / 6.04 / 10.33 | 0.58 / 0.77 / 1.14 / 1.65 | 1.48 / 1.88 / 2.00 / 2.66 |
| a digit count in the tumbler | 0.58 / 0.78 / 1.22 / 1.79 | 2.48 / 3.38 / 5.45 / 9.38 | 0.54 / 0.72 / 1.04 / 1.49 | 1.46 / 1.80 / 1.88 / 2.41 |
| `absadd()` in place | 0.58 / 0.77 / 1.19 / 1.63 | 2.47 / 3.26 / 5.16 / 8.48 | 0.52 / 0.67 / 0.96 / 1.35 | 1.37 / 1.68 / 1.77 / 2.22 |
| a 2D crum keeps its `sonsbytes()` | 0.55 / 0.71 / 1.09 / 1.43 | 2.25 / 2.95 / 4.67 / 7.59 | 0.50 / 0.64 / 0.90 / 1.26 | 1.35 / 1.65 / 1.73 / 2.15 |

The first was the long session's anomaly at 4 KB: `eatbrossubtreend()`
called `setwisp()` on every son of the merged crum, each walking its own
sons, 16, 45 and 64% of the CPU at 1, 2 and 4 KB, for nothing (a son's
wisp is relative to its own sons, which a merge does not move).  It also
read those sons in when they had been reaped, so that recombine could
merge them later: with a 3 MB budget the long session at 2 KB read 86,239
blocks and left a 3.5 MB `enf.enf`, and reads 3,134 and leaves 6.9 MB
since (`docs/NOTES.md` note 1).  An `absadd()` in place first called
`memmove()`, `memcpy()` and `memset()` for the digit or two it moves and
saved nothing (the calls were 18% of the samples); with loops it saves 3
to 10%.  The `tumblermin()`/`tumblermax()` change is within the noise.

The figures of `docs/storage.md` 2.11 until then:

**The current figures** (2026-12-31, commit d39de3a; macOS on Apple
silicon, APFS; the ordinary build (the default, `DEBUG=none CHECK=none`,
`-O1 -g`), low-water mark 98, the request log's default triggers;
`tools/bench.py run --sizes small,medium,long --budgets 3,64 --blocks
1024,2048,4096,8192`).  With 128 MB, the default budget,
every figure is that of 64 MB: nothing is reaped.  "ckpts" is the number
of checkpoints in the session, the one at its end included;
"writes/ckpt" the blocks they wrote, divided among them.  At 2 KB, the
default block size:

| workload | budget | requests | ckpts | CPU s | reaps (longest) | p99 ms | block reads | writes/ckpt | peak crums MB | RSS MB | `enf.enf` MB | segments MB |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| medium load | 64 MB | 35,201 | 5 | 1.9 | 0 | 0.11 | 0 | 153 | 22.3 | 32.8 | 1.6 | 16.4 |
| medium edit | 64 MB | 11,294 | 1 | 0.8 | 0 | 0.20 | 450 | 853 | 30.3 | 41.3 | 2.9 | 16.6 |
| medium read-hot | 64 MB | 21,626 | 0 | 0.4 | 0 | 0.02 | 331 | -- | 10.8 | 16.1 | 1.6 | 16.4 |
| medium read-cold | 64 MB | 22,001 | 0 | 0.4 | 0 | 0.03 | 331 | -- | 11.5 | 17.0 | 1.6 | 16.4 |
| medium links | 64 MB | 6,121 | 0 | 0.1 | 0 | 0.05 | 566 | -- | 22.8 | 29.9 | 1.6 | 16.4 |
| long | 64 MB | 16,003 | 3 | 1.3 | 0 | 0.22 | 0 | 111 | 12.7 | 19.3 | 0.7 | 0.3 |
| medium load | 3 MB | 35,201 | 51 | 1.9 | 1,585 (2.0 ms) | 0.11 | 1,478 | 91 | 3.5 | 17.2 | 1.3 | 16.4 |
| medium edit | 3 MB | 11,294 | 215 | 0.9 | 4,446 (1.0 ms) | 0.89 | 9,950 | 86 | 4.3 | 13.0 | 2.5 | 16.6 |
| medium read-cold | 3 MB | 22,001 | 0 | 0.5 | 3,936 (0.0 ms) | 0.03 | 4,603 | -- | 3.0 | 8.9 | 1.3 | 16.4 |
| long | 3 MB | 16,003 | 74 | 1.4 | 5,062 (1.3 ms) | 0.30 | 86,239 | 131 | 5.2 | 20.8 | 3.5 | 0.3 |

**At each block size** (the same runs):

| | 1 KB | 2 KB | 4 KB | 8 KB |
|---|---|---|---|---|
| medium load, CPU s (64 MB) | 1.5 | 1.9 | 2.0 | 2.6 |
| medium edit, CPU s / p99 ms (64 MB) | 0.6 / 0.17 | 0.8 / 0.20 | 1.1 / 0.35 | 1.6 / 0.75 |
| long, CPU s (64 MB / 3 MB) | 0.8 / 0.9 | 1.3 / 1.4 | 1.4 / 1.9 | 2.0 / 2.2 |
| medium edit, 3 MB: checkpoints, block reads | 142, 29,519 | 215, 9,950 | 384, 4,035 | 668, 113 |
| medium read-cold, block reads (3 MB / 64 MB) | 9,815 / 727 | 4,603 / 331 | 157 / 157 | 77 / 77 |
| medium edit, 64 MB: blocks written by its checkpoint | 1,949 | 853 | 407 | 206 |
| `enf.enf` after the medium edits, MB (64 MB) | 3.3 | 2.9 | 2.8 | 2.9 |
| peak RSS, medium edit, MB (64 MB / 3 MB) | 41.5 / 12.2 | 41.3 / 13.0 | 41.8 / 16.5 | 42.3 / 12.3 |
| medium edit, 3 MB: 4 KB pages / KB written per checkpoint | 146.0 / 184 | 80.5 / 175 | 45.0 / 180 | 25.5 / 204 |
| tree heights after the medium edits: granfilade / spanfilade / tallest POOM (64 MB) | 3 / 4 / 3 | 3 / 3 / 2 | 2 / 3 / 2 | 2 / 2 / 2 |

The block size sets the fan-out: wider nodes make shallower trees, fewer
blocks to read and write (each larger), and more CPU per edit.  1 KB
takes the least CPU and 8 KB the most, because several walks over all
the sons of a node, on each node along the path of an edit, grow with
the fan-out faster than the trees get shallower (TODO 69).  With 3 MB,
larger blocks check memory more often (a node read brings more crums)
and read far fewer blocks; with 64 MB the reads come from the operating
system's cache and cost little.  `enf.enf` is about the same size at
every block size.  2 KB stays the default: 4 KB, one block per page of
most file systems and SSDs, costs about 40% more CPU in the edits until
the walks of TODO 69 are cheaper.
The small build (`WORD_BITS=32`, 2 KB blocks; the same date and commit,
`--word-bits 32 --blocks 2048`), where it differs: peak crums with 64 MB
13.6 MB (medium load), 18.4 (edit), 6.7 (read-hot), 7.1 (read-cold), 13.9
(links), 7.6 (long); with 3 MB checkpoints 26 (medium load), 106 (edit),
37 (long), and block reads 6,893 (medium edit), 2,880 (read-cold), 36,107
(long).

## 19. Editing by descent (TODO 67, 2026-12-31 to 2027-01-01)

Until then an insert opened its gap in a POOM by cutting it
(`docs/algorithms.md` 3.4) at the insertion point and at the start of the
next subspace, and the POOM was recombined after every insert to merge
the halves the cuts left.  Since, the gap is opened by descent
(`docs/algorithms.md` 3.5), and the insertion that follows refits only as
far up as something changed; then deletions, which had cut at the start
and end of the span, worked by descent too (a deletion touches 235 sons
at 2 KB in the medium edit, 927 when it cut).  The figures of
`docs/storage.md` 2.11 were measured after the inserts (commit 5d42f27)
and again after the deletions; between the two only the medium edit
changed (CPU at 1 / 2 / 4 / 8 KB, 64 MB, 0.41 / 0.53 / 0.73 / 0.99 s,
then 0.38 / 0.47 / 0.68 / 0.94; with 3 MB at 2 KB 7,304 block reads and
a 2.5 MB `enf.enf`, then 7,186 and 2.4).  Then (2027-01-01) the inserts'
remaining walks were made cheaper (the last three rows of the table),
and the figures measured again (commit 3a179cf); the medium edit's and
load's CPU and the long session's changed, the rest within the noise.
Last the rearrangements were cut by descent (`docs/history/algorithms.md`
section 5), and the figures measured once more (commit 67c5ffd): the
medium edit's CPU again, and its 99th percentile, 0.11 / 0.15 / 0.21 /
0.49 ms at 1 / 2 / 4 / 8 KB before, 0.05 / 0.08 / 0.16 / 0.41 after (the
rearrangements were its slowest requests).  Measured in two steps (`tools/bench.py run
--sizes long,medium --budgets 64 --blocks 1024,2048,4096,8192`, and the
long session with 30,000 inserts; CPU seconds at 1 / 2 / 4 / 8 KB, and
sons touched per insert in the long session at 2 KB, from the work
counters of `docs/storage.md` 2.11):

| | long, 8,000 | long, 30,000 (2 / 4 KB) | medium edit | medium load | sons per insert |
|---|---|---|---|---|---|
| master 8b9fcc0 (cutting) | 0.56 / 0.72 / 1.11 / 1.50 | 3.01 / 4.77 | 0.50 / 0.65 / 0.93 / 1.29 | 1.37 / 1.64 / 1.74 / 2.15 | 2,020 |
| the gap by descent | 0.35 / 0.43 / 0.60 / 0.86 | 1.69 / 2.49 | 0.43 / 0.55 / 0.79 / 1.04 | 1.35 / 1.66 / 1.72 / 2.15 | 781 |
| no refit of every level on the way back up | 0.33 / 0.40 / 0.56 / 0.82 | 1.61 / 2.36 | 0.41 / 0.52 / 0.73 / 0.99 | 1.29 / 1.55 / 1.65 / 2.02 | 714 |
| deletions by descent too (commit 12990c8) | 0.33 / 0.40 / 0.55 / 0.81 | | 0.37 / 0.47 / 0.68 / 0.92 | 1.29 / 1.56 / 1.66 / 2.11 | 714 |
| an insert's wisps refitted by growth; its gap does not size the leaf | 0.28 / 0.34 / 0.43 / 0.60 | 1.35 / 1.87 | 0.35 / 0.45 / 0.64 / 0.85 | 1.24 / 1.48 / 1.56 / 1.92 | 407 |
| the walk compares sons with knives relative to the node | 0.27 / 0.32 / 0.41 / 0.55 | 1.26 / 1.71 | 0.35 / 0.44 / 0.63 / 0.84 | 1.26 / 1.48 / 1.57 / 1.94 | 407 |
| the insertion compares relative to the node too (commit 3a179cf) | 0.25 / 0.30 / 0.36 / 0.47 | 1.21 / 1.56 | 0.34 / 0.43 / 0.60 / 0.81 | 1.22 / 1.42 / 1.54 / 1.95 | 407 |
| rearrangements cut by descent in one pass (commit b9a62e2) | | | 0.31 / 0.39 / 0.55 / 0.75 | 1.21 / 1.44 / 1.53 / 1.91 | 407 |

With a 3 MB budget the long session at 2 KB read 3,014 blocks and left a
6.7 MB `enf.enf` (the cuts' fragments whose brothers had been reaped were
never merged, `docs/NOTES.md` note 1); since, it reads none and leaves
0.6 MB.

Where the CPU of an insert went before (`docs/NOTES.md` note 2 until
then):

**Where the CPU of an insert went.**  Checkpoints are rare (the request
log, TODO 4) and under 1% of the CPU.  In the long session with 30,000
inserts (64 MB, no syncs; profiled with macOS's `sample` on 2026-12-31,
after TODO 69), at 2 / 4 KB blocks: the inserts' cuts (`makecutsnd()`)
48 / 51% of the CPU -- `setwispupwards()` after each cut 25 / 28%,
`whereoncrum()` on every son 16 / 17% (a POOM's sons are not in V order,
so every one is tested against the knives), `cutcrumnd()` 12 / 11% --
and `recombinepm()` 15 / 17%; `sonsbytes()` is 8 / 10% (kept per crum).
Each is proportional to the fan-out.  Fewer walks are TODO 67 (edits by
descent, or one `setwispupwards()` per crum after all its cuts); a
2D crum's sons kept in V order would let a cut or a search stop at the
first son past it.

`docs/NOTES.md` note 1 until then:

**Reaped fragments are never merged.**  `recombinepm()` and
`recombinend()` (`src/recombine.c`) merge only crums whose sons are in
memory (`ishouldbother()` refuses a size of -1).  Under a small crum
budget the brothers of a cut's fragments are often reaped, so the
fragments stay: at the end of the long benchmark (`tools/bench.py run
--sizes long`; 2026-12-31, after TODO 69) the POOM's leaves in memory
have 4.5 sons on average with a 3 MB budget against 22.8 with 64 MB at
1 KB blocks, and 6.7 against 48.3 at 2 KB (4 and 3 levels at 2 KB;
`docs/storage.md` section 2.11).  Until TODO 69 a merge refitted every
son of the merged crum, which read their sons in as a side effect, so
more fragments were merged later: at 2 KB, 3 MB, the session read
86,239 blocks, reaped 176,317 nodes and left a 3.5 MB `enf.enf` (11.2
sons a leaf); now 3,134 blocks, 7,407 nodes and 6.9 MB.  Reading the
sons in to merge would cost block reads now and save nodes, reads and
writes later; a policy decision.  (The `fanout-fragmented-poom` scenario in
`tests/unit/data/engine.txt` sets a large budget because of this.)

The figures of `docs/storage.md` 2.11 until then:

**The current figures** (2026-12-31, commit 1bf4426, after TODO 69;
macOS on Apple silicon, APFS; the ordinary build (the default,
`DEBUG=none CHECK=none`, `-O1 -g`), low-water mark 98, the request log's
default triggers; `tools/bench.py run --sizes small,medium,long --budgets
3,64 --blocks 1024,2048,4096,8192`).  With 128 MB, the default budget,
every figure is that of 64 MB: nothing is reaped.  "ckpts" is the number
of checkpoints in the session, the one at its end included;
"writes/ckpt" the blocks they wrote, divided among them.  At 2 KB, the
default block size:

| workload | budget | requests | ckpts | CPU s | reaps (longest) | p99 ms | block reads | writes/ckpt | peak crums MB | RSS MB | `enf.enf` MB | segments MB |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| medium load | 64 MB | 35,201 | 5 | 1.6 | 0 | 0.08 | 0 | 153 | 21.3 | 30.5 | 1.6 | 16.4 |
| medium edit | 64 MB | 11,294 | 1 | 0.6 | 0 | 0.16 | 450 | 853 | 28.8 | 38.7 | 2.9 | 16.6 |
| medium read-hot | 64 MB | 21,626 | 0 | 0.4 | 0 | 0.02 | 331 | -- | 10.3 | 15.8 | 1.6 | 16.4 |
| medium read-cold | 64 MB | 22,001 | 0 | 0.4 | 0 | 0.02 | 331 | -- | 11.0 | 16.8 | 1.6 | 16.4 |
| medium links | 64 MB | 6,121 | 0 | 0.1 | 0 | 0.05 | 566 | -- | 21.7 | 29.4 | 1.6 | 16.4 |
| long | 64 MB | 16,003 | 3 | 0.7 | 0 | 0.10 | 0 | 111 | 12.1 | 17.1 | 0.7 | 0.3 |
| medium load | 3 MB | 35,201 | 45 | 1.7 | 1,457 (2.9 ms) | 0.09 | 1,338 | 97 | 4.5 | 17.9 | 1.4 | 16.4 |
| medium edit | 3 MB | 11,294 | 192 | 0.8 | 3,963 (1.0 ms) | 0.72 | 7,366 | 88 | 3.7 | 12.2 | 2.6 | 16.6 |
| medium read-cold | 3 MB | 22,001 | 0 | 0.5 | 3,703 (0.0 ms) | 0.03 | 4,674 | -- | 3.0 | 9.2 | 1.4 | 16.4 |
| long | 3 MB | 16,003 | 59 | 0.8 | 842 (1.2 ms) | 0.11 | 3,014 | 177 | 3.1 | 14.9 | 6.7 | 0.3 |

**At each block size** (the same runs):

| | 1 KB | 2 KB | 4 KB | 8 KB |
|---|---|---|---|---|
| medium load, CPU s (64 MB) | 1.4 | 1.6 | 1.7 | 2.1 |
| medium edit, CPU s / p99 ms (64 MB) | 0.5 / 0.11 | 0.6 / 0.16 | 0.9 / 0.27 | 1.3 / 0.61 |
| long, CPU s (64 MB / 3 MB) | 0.6 / 0.6 | 0.7 / 0.8 | 1.1 / 1.2 | 1.4 / 1.7 |
| long, 3 MB: block reads, `enf.enf` MB | 3,933, 4.4 | 3,014, 6.7 | 360, 3.5 | 0, 0.9 |
| medium edit, 3 MB: checkpoints, block reads | 128, 15,705 | 192, 7,366 | 358, 3,962 | 619, 113 |
| medium read-cold, block reads (3 MB / 64 MB) | 9,557 / 727 | 4,674 / 331 | 157 / 157 | 77 / 77 |
| medium edit, 64 MB: blocks written by its checkpoint | 1,949 | 853 | 407 | 206 |
| `enf.enf` after the medium edits, MB (64 MB) | 3.3 | 2.9 | 2.8 | 2.9 |
| peak RSS, medium edit, MB (64 MB / 3 MB) | 39.0 / 11.8 | 38.7 / 12.2 | 39.1 / 11.6 | 39.7 / 12.7 |
| medium edit, 3 MB: 4 KB pages / KB written per checkpoint | 157.9 / 211 | 81.6 / 179 | 47.4 / 189 | 26.6 / 213 |
| tree heights after the medium edits: granfilade / spanfilade / tallest POOM (64 MB) | 3 / 4 / 3 | 3 / 3 / 2 | 2 / 3 / 2 | 2 / 2 / 2 |

The block size sets the fan-out: wider nodes make shallower trees, fewer
blocks to read and write (each larger), and more CPU per edit.  1 KB
takes the least CPU and 8 KB the most: the walks over all the sons of a
node, on each node along the path of an edit -- the cuts' `whereoncrum()`
on every son and `setwispupwards()` after each cut, about half of an
insert's CPU (`docs/NOTES.md` note 2) -- grow with the fan-out faster
than the trees get shallower.  With 3 MB, larger blocks check memory
more often (a node read brings more crums) and read far fewer blocks;
with 64 MB the reads come from the operating system's cache and cost
little.  `enf.enf` is about the same size at every block size with
64 MB; with 3 MB the long session's depends on how many of the cuts'
fragments recombine finds in memory to merge (`docs/NOTES.md` note 1).
2 KB stays the default: 4 KB, one block per page of most file systems
and SSDs, costs 40 to 60% more CPU in the edits (best of two runs:
medium edit 0.90 s against 0.64, long 1.09 against 0.71; the medium load
5% more).
The small build (`WORD_BITS=32`, 2 KB blocks; the same date and commit,
`--word-bits 32 --blocks 2048`), where it differs: peak crums with 64 MB
12.1 MB (medium load), 16.3 (edit), 5.9 (read-hot), 6.3 (read-cold), 12.4
(links), 6.8 (long); with 3 MB checkpoints 22 (medium load), 81 (edit),
29 (long), and block reads 5,911 (medium edit), 2,486 (read-cold), 1,421
(long).

## 20. Tumblers inline in two widths (TODO 9, 2027-01-01)

TODO 9 replaced the fixed tumbler (a digit count and 16 digits of 64
bits, 136 bytes) by an inline form of two widths: 20 digits of 32 bits,
or 10 of 64 bits when one needs it, 88 bytes (`docs/tumblers.md`
section 1; the design study and the measurements behind the choice in
`docs/history/tumblers.md`).  Crum memory fell by about 30% in every
session (medium edit 28.8 to 20.0 MB, load 21.3 to 14.8, long 12.0 to
8.2, at 2 KB with 64 MB), and CPU by 0 to 15%, most at 4 and 8 KB
(medium edit 0.39 / 0.54 / 0.75 s at 2 / 4 / 8 KB to 0.37 / 0.47 /
0.64; long 0.30 / 0.36 / 0.48 to 0.27 / 0.32 / 0.41).  With 3 MB, more
crums fit the budget: the medium edit at 2 KB made 126 checkpoints
instead of 195.  The small build lost its advantage: its tumblers are
the ordinary build's.  The figures of `docs/storage.md` 2.11 before it
(`tools/bench.py run --sizes small,medium,long --budgets 3,64 --blocks
1024,2048,4096,8192`):

The figures (2027-01-01, commit 67c5ffd, after editing by
descent (TODO 67); macOS on Apple silicon, APFS; the ordinary build (the
default, `DEBUG=none CHECK=none`, `-O1 -g`), low-water mark 98, the
request log's default triggers; `tools/bench.py run --sizes
small,medium,long --budgets 3,64 --blocks 1024,2048,4096,8192`).  With
128 MB, the default budget, every figure is that of 64 MB: nothing is
reaped.  "ckpts" is the number of checkpoints in the session, the one at
its end included; "writes/ckpt" the blocks they wrote, divided among
them.  At 2 KB, the default block size:

| workload | budget | requests | ckpts | CPU s | reaps (longest) | p99 ms | block reads | writes/ckpt | peak crums MB | RSS MB | `enf.enf` MB | segments MB |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| medium load | 64 MB | 35,201 | 5 | 1.4 | 0 | 0.07 | 0 | 153 | 21.3 | 30.7 | 1.6 | 16.4 |
| medium edit | 64 MB | 11,294 | 1 | 0.4 | 0 | 0.08 | 450 | 845 | 28.8 | 38.8 | 2.9 | 16.6 |
| medium read-hot | 64 MB | 21,626 | 0 | 0.4 | 0 | 0.02 | 331 | -- | 10.3 | 15.8 | 1.6 | 16.4 |
| medium read-cold | 64 MB | 22,001 | 0 | 0.4 | 0 | 0.02 | 331 | -- | 11.0 | 16.8 | 1.6 | 16.4 |
| medium links | 64 MB | 6,121 | 0 | 0.1 | 0 | 0.04 | 566 | -- | 21.7 | 29.3 | 1.6 | 16.4 |
| long | 64 MB | 16,003 | 3 | 0.3 | 0 | 0.06 | 0 | 81 | 12.0 | 16.5 | 0.5 | 0.3 |
| medium load | 3 MB | 35,201 | 45 | 1.5 | 1,457 (2.3 ms) | 0.07 | 1,338 | 97 | 4.5 | 17.6 | 1.4 | 16.4 |
| medium edit | 3 MB | 11,294 | 195 | 0.6 | 4,012 (0.9 ms) | 0.70 | 7,080 | 86 | 3.6 | 12.5 | 2.3 | 16.6 |
| medium read-cold | 3 MB | 22,001 | 0 | 0.5 | 3,703 (0.0 ms) | 0.03 | 4,674 | -- | 3.0 | 8.9 | 1.4 | 16.4 |
| long | 3 MB | 16,003 | 89 | 0.4 | 1,616 (1.1 ms) | 0.07 | 0 | 58 | 3.1 | 10.5 | 0.6 | 0.3 |

**At each block size** (the same runs):

| | 1 KB | 2 KB | 4 KB | 8 KB |
|---|---|---|---|---|
| medium load, CPU s (64 MB) | 1.2 | 1.4 | 1.6 | 1.9 |
| medium edit, CPU s / p99 ms (64 MB) | 0.3 / 0.05 | 0.4 / 0.08 | 0.5 / 0.16 | 0.7 / 0.41 |
| long, CPU s (64 MB / 3 MB) | 0.3 / 0.3 | 0.3 / 0.4 | 0.4 / 0.5 | 0.5 / 0.8 |
| long, 3 MB: block reads, `enf.enf` MB | 1,586, 0.7 | 0, 0.6 | 0, 0.6 | 0, 0.7 |
| medium edit, 3 MB: checkpoints, block reads | 132, 13,941 | 195, 7,080 | 371, 3,904 | 620, 113 |
| medium read-cold, block reads (3 MB / 64 MB) | 9,557 / 727 | 4,674 / 331 | 157 / 157 | 77 / 77 |
| medium edit, 64 MB: blocks written by its checkpoint | 1,917 | 845 | 408 | 207 |
| `enf.enf` after the medium edits, MB (64 MB) | 3.3 | 2.9 | 2.8 | 2.9 |
| peak RSS, medium edit, MB (64 MB / 3 MB) | 38.8 / 11.7 | 38.8 / 12.5 | 39.0 / 11.0 | 39.7 / 12.2 |
| medium edit, 3 MB: 4 KB pages / KB written per checkpoint | 143.2 / 181 | 79.9 / 175 | 46.8 / 187 | 26.7 / 214 |
| tree heights after the medium edits: granfilade / spanfilade / tallest POOM (64 MB) | 3 / 4 / 3 | 3 / 3 / 2 | 2 / 3 / 2 | 2 / 2 / 2 |

The block size sets the fan-out: wider nodes make shallower trees, fewer
blocks to read and write (each larger), and more CPU per edit.  1 KB
takes the least CPU and 8 KB the most: the walks over all the sons of a
node, on each node along the path of an edit -- an insert classifies
every son of the nodes on its path, shifts those after it and sizes the
leaf it adds to by a walk over its sons (`docs/NOTES.md` note 2); a
rearrangement refits the pieces it cuts (`docs/algorithms.md` 3.4) --
grow with the fan-out faster than the trees get shallower.  With 3 MB, larger blocks check memory more often
(a node read brings more crums) and read far fewer blocks; with 64 MB the
reads come from the operating system's cache and cost little.
`enf.enf` is about the same size at every block size; the long session's
POOM, which inserts no longer fragment, stays compact under a small
budget too (0.6 MB at 2 KB with 3 MB).  2 KB stays the default: 4 KB, one
block per page of most file systems and SSDs, costs 20 to 40% more CPU in
the edits (best of two runs: medium edit 0.55 s against 0.39, long 0.36
against 0.30; the medium load 6% more).
The small build (`WORD_BITS=32`, 2 KB blocks; the same date and commit,
`--word-bits 32 --blocks 2048`), where it differs: peak crums with 64 MB
12.1 MB (medium load), 16.3 (edit), 5.9 (read-hot), 6.3 (read-cold), 12.4
(links), 6.7 (long); with 3 MB checkpoints 22 (medium load), 82 (edit),
33 (long), and block reads 5,843 (medium edit), 2,486 (read-cold), 48
(long).

## 21. The I-side walks relative to the node (TODO 70, 2027-01-01)

TODO 70's CPU part made the granfilade's sequential walks and the 2-D
retrievals compare relative to the node (`docs/tumblers.md` section 4,
`docs/algorithms.md` section 5.1; the measurements in
`docs/history/tumblers.md`): the same trees, the same block reads, less
CPU in the load and the reads.  Request time (the stats file's run time,
best of two runs, 64 MB) at 1 / 2 / 4 / 8 KB: the medium load 0.51 /
0.78 / 0.80 / 1.13 s to 0.41 / 0.56 / 0.55 / 0.75; read-hot 0.23 / 0.29
/ 0.37 / 0.34 to 0.17 / 0.19 / 0.21 / 0.20; the edit 0.19 / 0.28 / 0.41
/ 0.59 to 0.17 / 0.23 / 0.33 / 0.52; links 0.05 / 0.07 / 0.08 / 0.08 to
0.04 / 0.04 / 0.05 / 0.05; long 0.14 / 0.18 / 0.23 / 0.33 to 0.13 / 0.16
/ 0.21 / 0.29.  The figures of `docs/storage.md` 2.11 before it
(`tools/bench.py run --sizes small,medium,long --budgets 3,64 --blocks
1024,2048,4096,8192`):

The figures (2027-01-01, commit e086d62, after the inline
tumblers of TODO 9: 88 bytes each, 20 places; macOS on Apple silicon,
APFS; the ordinary build (the default, `DEBUG=none CHECK=none`, `-O1 -g`),
low-water mark 98, the request log's default triggers; `tools/bench.py
run --sizes small,medium,long --budgets 3,64 --blocks
1024,2048,4096,8192`).  With 128 MB, the default budget, every figure is
that of 64 MB: nothing is reaped.  "ckpts" is the number of checkpoints
in the session, the one at its end included; "writes/ckpt" the blocks
they wrote, divided among them.  At 2 KB, the default block size:

| workload | budget | requests | ckpts | CPU s | reaps (longest) | p99 ms | block reads | writes/ckpt | peak crums MB | RSS MB | `enf.enf` MB | segments MB |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| medium load | 64 MB | 35,201 | 5 | 1.5 | 0 | 0.06 | 0 | 152 | 14.8 | 24.7 | 1.6 | 16.4 |
| medium edit | 64 MB | 11,294 | 1 | 0.4 | 0 | 0.09 | 447 | 823 | 20.0 | 30.5 | 2.9 | 16.6 |
| medium read-hot | 64 MB | 21,626 | 0 | 0.4 | 0 | 0.02 | 330 | -- | 7.2 | 12.0 | 1.6 | 16.4 |
| medium read-cold | 64 MB | 22,001 | 0 | 0.4 | 0 | 0.02 | 330 | -- | 7.8 | 12.6 | 1.6 | 16.4 |
| medium links | 64 MB | 6,121 | 0 | 0.1 | 0 | 0.05 | 562 | -- | 15.2 | 21.1 | 1.6 | 16.4 |
| long | 64 MB | 16,003 | 3 | 0.3 | 0 | 0.05 | 0 | 80 | 8.2 | 14.7 | 0.5 | 0.3 |
| medium load | 3 MB | 35,201 | 32 | 1.5 | 12,337 (1.5 ms) | 0.07 | 1,448 | 130 | 3.3 | 16.1 | 1.4 | 16.4 |
| medium edit | 3 MB | 11,294 | 126 | 0.5 | 16,335 (1.7 ms) | 0.84 | 7,346 | 122 | 3.9 | 13.0 | 2.3 | 16.6 |
| medium read-cold | 3 MB | 22,001 | 0 | 0.5 | 27,735 (0.0 ms) | 0.03 | 3,483 | -- | 3.0 | 8.4 | 1.4 | 16.4 |
| long | 3 MB | 16,003 | 50 | 0.3 | 2,399 (1.3 ms) | 0.05 | 9 | 79 | 3.1 | 12.5 | 0.6 | 0.3 |

**At each block size** (the same runs):

| | 1 KB | 2 KB | 4 KB | 8 KB |
|---|---|---|---|---|
| medium load, CPU s (64 MB) | 1.2 | 1.5 | 1.4 | 1.8 |
| medium edit, CPU s / p99 ms (64 MB) | 0.3 / 0.05 | 0.4 / 0.09 | 0.5 / 0.13 | 0.6 / 0.33 |
| long, CPU s (64 MB / 3 MB) | 0.2 / 0.3 | 0.3 / 0.3 | 0.3 / 0.4 | 0.4 / 0.6 |
| long, 3 MB: block reads, `enf.enf` MB | 1,276, 0.7 | 9, 0.6 | 0, 0.6 | 0, 0.7 |
| medium edit, 3 MB: checkpoints, block reads | 79, 11,292 | 126, 7,346 | 218, 3,512 | 385, 115 |
| medium read-cold, block reads (3 MB / 64 MB) | 7,479 / 671 | 3,483 / 330 | 154 / 154 | 76 / 76 |
| medium edit, 64 MB: blocks written by its checkpoint | 1780 | 823 | 406 | 214 |
| `enf.enf` after the medium edits, MB (64 MB) | 3.0 | 2.9 | 2.8 | 2.9 |
| peak RSS, medium edit, MB (64 MB / 3 MB) | 30.3 / 11.3 | 30.5 / 13.0 | 31.5 / 14.7 | 32.5 / 12.2 |
| medium edit, 3 MB: 4 KB pages / KB written per checkpoint | 183.5 / 243 | 111.6 / 246 | 65.6 / 262 | 35.7 / 285 |
| tree heights after the medium edits: granfilade / spanfilade / tallest POOM (64 MB) | 3 / 4 / 3 | 3 / 3 / 2 | 2 / 3 / 2 | 2 / 2 / 2 |
