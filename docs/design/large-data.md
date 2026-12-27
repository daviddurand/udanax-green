# Large data: 64-bit humbers and content outside the trees

A design (2026-12-27), not yet scheduled: what limits the size
of what `enf.enf` can hold, and the two architectural changes that would
lift those limits -- 64-bit humbers, and moving all content (text and,
later, binary data) out of the granfilade into an append-only byte stream
kept in separate files.  The decisions taken so far are in section 2; the
work is in `docs/TODO.md` (items 42 to 49, and notes added to items 4,
9, 15, 26, 29 and 37); measurements of 64-bit digits are in section
3.1.1; `docs/PLAN.md` does not schedule it yet.

How storage works today is in `docs/storage.md`, tumblers in
`docs/tumblers.md`, the enfilades in `docs/algorithms.md`.  File and line
references are to `master` at the time of writing; estimates are marked
as such.

## 1. The limits today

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

**Content per document: about 2^31 bytes, ever.**  Text I-addresses
within a document, V-positions and widths are tumbler digits, so they are
humbers too.  I-space is never reused, so this caps the text ever
inserted into one document, not its current length.  This is the limit a
large document meets first, long before the file's.

**Text lives in the granfilade.**  A granfilade bottom crum (`GRANTEXT`)
holds at most `GRANTEXTLENGTH` bytes (`headers/diskformat.h`: 1,893 at
2 KB blocks), derived from the largest node, so the fan-out, the block
size and the largest text chunk depend on each other.  A FEBE text
element is limited to the same size (`src/get2fe.c`).  `inserttextgr()`
(`src/granf2.c`) makes one bottom crum per element (or extends the last
one, `insert.c`), so a long text costs about one granfilade block per
1.9 KB, held in crum memory and the block cache while in use.  The POOM
does not grow with text size: one insert gets one I-span, one POOM entry.
Only `insert.c`, `credel.c`, `granf2.c`, `context.c`, `corediskin.c`,
`corediskout.c` and `test.c` touch the text bytes.

**Content is 7-bit text.**  FEBE strips bit 7 (`REVIEW` note at
`src/get2fe.c:40`); there is no binary content.  Protocol 2
(`docs/design/protocol-2.md` section 2, TODO 26 and 50) makes text 8-bit clean.

**One file.**  `enf.enf` cannot be split over files or devices, and free
blocks inside it are not given back to the file system (TODO 37 mentions
hole punching).

## 2. Decisions (2026-12-27)

1. **Humbers go to 64 bits** -- the practical limit today, as 31 bits was
   in the 1980s.  Tumbler digits become 64-bit, and ordinary builds 64-bit
   everywhere; a small build keeps 32 bits (decision 9).  Using humbers (packed tumblers)
   directly in memory is an option to explore later (TODO 9), not part of
   this step.
2. **All content moves out of the trees** into one conceptual,
   append-only byte stream.  Granfilade bottom crums point into it.
3. **The atom is the byte.**  V-positions, I-addresses and widths count
   bytes, for text (UTF-8) and binary alike.
4. **The stream lives in external files** (segments), not in a region of
   `enf.enf`.
5. **Imported content is cloned or copied** into Xanadu's own directory.
   Maintainers can reach those files; end users cannot.  A user's file is
   never referenced in place: editing it would break permanence.  A
   specific import may become a segment file of its own.
6. **Order:** 64-bit humbers, then content outside the trees, then 8-bit
   content -- with the protocol and the other issues of section 4 fitted
   in (section 5).
7. **Block numbers go to 64 bits** too: in nodes (humbers), in the slot
   and in the space map.
8. **Set aside for now**: content types (a per-document "this is UTF-8"
   flag or anything like it, TODO 46) and the tools and policies for
   deleting content from the segment store (TODO 47).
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

## 3. The design

### 3.1 64-bit humbers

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

#### 3.1.1 Measurements (2026-12-27)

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

### 3.2 Content outside the trees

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

### 3.3 Compression and other segment rewrites

Segment boundaries are arbitrary, so segment files can be compressed
where that pays, invisibly to the trees, because leaves hold
uncompressed stream addresses.

* **Random access needs a framed format.**  An extent can start
  anywhere, so a segment is compressed as independent frames (64 KB to
  1 MB) with a seek table -- e.g. zstd's seekable format.  A read
  decompresses one frame; a small cache of decompressed frames serves
  locality.
* **Compress on sealing, never the active segment,** in the background,
  and only if a sample compresses (JPEG, zip and video do not).  The
  segment table records each segment's codec.  `mmap` serves only plain
  segments.
* **File systems that compress** (APFS, btrfs, ZFS) give it for free and
  keep the sharing of a cloned import, which our own compression would
  lose; our own is the portable choice.

Compressing, merging small segments, moving a segment to another device
and verifying it are all one operation: write the new file, sync it and
its directory, switch the table entry at the next checkpoint, delete the
old file only after that checkpoint is committed.  It should be designed
once.

## 4. Issues to settle

1. **The protocol comes first.**  8-bit content needs protocol 2's
   8-bit clean text (TODO 50); large imports need uploads streamed into a
   segment without holding them in memory, although the planned daemon
   runs a request only when its whole frame is there (TODO 15); large
   retrievals need streamed replies; numbers need 64 bits.
2. **The segment table's structure** (section 3.2): which tree, how it
   is found from the slot, how it is checked.
3. **Orphans and crash windows**: the sweep at opening, and crash
   injection (`docs/storage.md` section 4) for every step of an import
   and of a segment rewrite.
4. **Integrity**: checksums per frame or per segment (zstd frames carry
   them); verification as a segment rewrite.  Deduplication by content
   hash is possible later without touching Xanadu identity, which is the
   I-address, not the bytes.
5. **Deleting content from a permanent store** (legal takedowns, privacy
   requests): with external segments, bytes can be blanked by rewriting a
   segment, leaving I-space, POOMs and links intact; retrieving them then
   fails.  A policy question, set aside for now (decision 8).
6. **Backup and copying a live store**: a consistent copy is a slot, the
   blocks it names, the sealed segments and the active segment up to its
   committed length.  Sealed segments never change, so incremental backup
   is simple.
7. **Bytes put work on clients**: a client must not cut a UTF-8 sequence,
   and the backend cannot check that for binary content.  An optional
   per-document "this is UTF-8" flag, or any other content type, is set
   aside for now (decision 8).
8. **Testing at scale**: sparse segment files, synthetic imports of
   several gigabytes (`tools/bench.py`), widths above 2^32 in the unit
   tests once humbers are 64-bit.
9. **The request log** (TODO 4): a logged insert or import should name
   its content by stream address instead of carrying the bytes, so that a
   large import is not written twice; the segment is synced before the
   log entry.  Streamed uploads also need the daemon's per-client,
   non-blocking I/O (TODO 15).
10. **`enf.enf` gets much smaller** without the content, which changes the
   trade-offs measured for contiguous allocation (TODO 37) and the block
   size (TODO 29): re-measure after TODO 43.

## 5. Order (draft)

64-bit humbers (TODO 42); protocol 2 (TODO 26, 50) and streaming;
content outside the trees (TODO 43), with the segment table, the orphan
sweep and crash injection; 8-bit content (TODO 46) then falls out;
imports (TODO 45); segment rewrites -- sealing, compression, merging,
moving, verification (TODO 44); backup (TODO 48) and deletion policy
(TODO 47) when wanted; large-scale tests (TODO 49) alongside each step.
