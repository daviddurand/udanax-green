# Large data: 64-bit humbers and content outside the trees

A design discussion (2026-12-27), not yet scheduled: what limits the size
of what `enf.enf` can hold, and the two architectural changes that would
lift those limits -- 64-bit humbers, and moving all content (text and,
later, binary data) out of the granfilade into an append-only byte stream
kept in separate files.  The decisions taken so far are in section 2; the
work is in `docs/TODO.md` (items 42 to 49, and notes added to items 4,
9, 15, 26, 29 and 37); `docs/PLAN.md` does not schedule it yet.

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
(`docs/protocol.md` 4.2, TODO 26 and 50) makes text 8-bit clean.

**One file.**  `enf.enf` cannot be split over files or devices, and free
blocks inside it are not given back to the file system (TODO 37 mentions
hole punching).

## 2. Decisions (2026-12-27)

1. **Humbers go to 64 bits** -- the practical limit today, as 31 bits was
   in the 1980s.  Tumbler digits become 64-bit in every build (the format
   no longer depends on `WORD_BITS`).  Using humbers (packed tumblers)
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
  digits), and a POOM or spanfilade crum holds four of them, so crum
  memory per 2D crum grows noticeably -- to be measured.  That makes
  variable-length tumblers in memory (TODO 9) more attractive.
* The slot's and the space map's block-number fields become 64-bit (or
  the 2^31-block limit is kept for `enf.enf` alone, which, without the
  content, holds only trees -- to decide when it is done).
* Stream addresses (section 3.2) need the full range from the start.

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
   injection (`docs/storage.md` section 5) for every step of an import
   and of a segment rewrite.
4. **Integrity**: checksums per frame or per segment (zstd frames carry
   them); verification as a segment rewrite.  Deduplication by content
   hash is possible later without touching Xanadu identity, which is the
   I-address, not the bytes.
5. **Deleting content from a permanent store** (legal takedowns, privacy
   requests): with external segments, bytes can be blanked by rewriting a
   segment, leaving I-space, POOMs and links intact; retrieving them then
   fails.  A policy question.
6. **Backup and copying a live store**: a consistent copy is a slot, the
   blocks it names, the sealed segments and the active segment up to its
   committed length.  Sealed segments never change, so incremental backup
   is simple.
7. **Bytes put work on clients**: a client must not cut a UTF-8 sequence,
   and the backend cannot check that for binary content.  Open: an
   optional per-document "this is UTF-8" flag, or no type information in
   the backend at all.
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
