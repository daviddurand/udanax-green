# Large data: 64-bit humbers and content outside the trees

A design (2026-12-27): what limits the size of what `enf.enf` can hold,
and the two architectural changes that lift those limits -- 64-bit
humbers, and moving all content (text and, later, binary data) out of the
granfilade into an append-only byte stream kept in separate files.  The
first, 64-bit humbers (TODO 42), is built: `docs/storage.md` and
`docs/tumblers.md` describe it, and its design, the decisions it used and
its measurements moved to `docs/history/storage.md` section 10.  The
decisions taken so far are in section 2; the remaining work is in
`docs/TODO.md` (items 43 to 49, and notes added to items 4, 9, 15, 29, 37
and 50), scheduled in `docs/PLAN.md`.

How storage works today is in `docs/storage.md`, tumblers in
`docs/tumblers.md`, the enfilades in `docs/algorithms.md`.  File and line
references are to `master` at the time of writing; estimates are marked
as such.

## 1. The limits today

**Numbers are 64 bits** (TODO 42, built): humbers, tumbler digits, widths
and block numbers go up to 2^63 - 1 in the ordinary build, 2^31 - 1 in the
small one (`docs/storage.md` 2.1; the limits before, the design and its
measurements are in `docs/history/storage.md` section 10).  Before the
block-number limit comes memory: about three bits per block in core
(`diskalloc.c`'s in-use bits; `diskspace.c`'s listed and fresh bits), 768
MB at 2^31 blocks, and a linear search for the lowest free block.

**Content per document: `XU_INT_MAX` bytes, ever.**  Text I-addresses
within a document, V-positions and widths are tumbler digits.  I-space is
never reused, so this caps the text ever inserted into one document, not
its current length: 2^63 - 1 bytes in the ordinary build, 2^31 - 1 in the
small one, where it is the limit a large document meets first.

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

**One file.**  `enf.enf` cannot be split over files or devices, and free
blocks inside it are not given back to the file system (TODO 37 mentions
hole punching).

## 2. Decisions (2026-12-27)

1. **Humbers go to 64 bits** -- built (TODO 42; `docs/history/storage.md`
   section 10.2).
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
7. **Block numbers go to 64 bits** -- built (TODO 42).
8. **Set aside for now**: content types (a per-document "this is UTF-8"
   flag or anything like it, TODO 46) and the tools and policies for
   deleting content from the segment store (TODO 47).
9. **A small build** (agreed 2026-12-27) -- built (TODO 42): 32-bit
   `INT` and digits, its own format; stream addresses of 32 bits there
   (4 GB of content), a larger value refused as `XU_ELIMIT`.

## 3. The design

### 3.1 64-bit humbers

Built (TODO 42): `docs/storage.md` 2.1, 2.3, 2.4 and 2.7,
`docs/tumblers.md`; the design and its measurements are in
`docs/history/storage.md` section 10.  What remains for the later steps:
stream addresses (section 3.2) need the full range from the start, and
granfilade crums carry two tumblers they do not use (every crum is sized
for two dimensions: 288 of a 664-byte granfilade bottom crum), so a
one-dimensional crum type would win back some of the 26 to 64% more crum
memory that 64-bit digits cost (`docs/storage.md` 2.11).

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

1. **The protocol comes first.**  Protocol 2's text is 8-bit clean
   (built); large imports need uploads streamed into a
   segment without holding them in memory, although the planned daemon
   runs a request only when its whole frame is there (TODO 15); large
   retrievals need streamed replies.  (Numbers are 64 bits: TODO 42.)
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
   tests.
9. **The request log** (TODO 4): a logged insert or import should name
   its content by stream address instead of carrying the bytes, so that a
   large import is not written twice; the segment is synced before the
   log entry.  Streamed uploads also need the daemon's per-client,
   non-blocking I/O (TODO 15).
10. **`enf.enf` gets much smaller** without the content, which changes the
   trade-offs measured for contiguous allocation (TODO 37) and the block
   size (TODO 29): re-measure after TODO 43.

## 5. Order (draft)

64-bit humbers (TODO 42, built); streaming in the protocol;
content outside the trees (TODO 43), with the segment table, the orphan
sweep and crash injection; 8-bit content (TODO 46) then falls out;
imports (TODO 45); segment rewrites -- sealing, compression, merging,
moving, verification (TODO 44); backup (TODO 48) and deletion policy
(TODO 47) when wanted; large-scale tests (TODO 49) alongside each step.
