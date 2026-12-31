# Large data: 64-bit humbers and content outside the trees

A design (2026-12-27): what limits the size of what `enf.enf` can hold,
and the two architectural changes that lift those limits -- 64-bit
humbers, and moving all content (text and, later, binary data) out of the
granfilade into an append-only byte stream kept in separate files.  The
first three steps are built: 64-bit humbers (TODO 42), content outside
the trees, in segment files, with the byte as the atom (TODO 43, 46),
and local imports (TODO 45).  `docs/storage.md` (2.12 for the segments
and imports), `docs/protocol.md` and `docs/tumblers.md` describe them;
their designs, the decisions they used and their measurements moved to
`docs/history/storage.md` sections 10 to 12.  The decisions taken so far
are in section 2; the remaining work is in `docs/TODO.md` (items 44, 47,
48 and 61, and notes added to items 4, 9, 15, 29, 37 and 50),
scheduled in `docs/PLAN.md`; the large-scale tests (TODO 49) are built:
`make large`, `docs/storage.md` 2.11.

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

**Content is in segment files** (TODO 43, built): a text crum holds an
extent, the bytes are appended to segment files beside `enf.enf`, and no
block or node size limits a text (`docs/storage.md` 2.12).  A text item
is bounded by its request (10 MiB), a local file's import (TODO 45,
built) only by its document's I-addresses; remote uploads and large
retrievals need streaming (section 4, item 1).

**Content is bytes** (TODO 46, closed with 43): FEBE's text is 8-bit clean
(`docs/protocol.md` section 1), and the segments store any bytes; there
are no content types to tell UTF-8 text from binary data (decision 8).

**One file.**  `enf.enf` cannot be split over files or devices, and free
blocks inside it are not given back to the file system (TODO 37 mentions
hole punching).

## 2. Decisions (2026-12-27)

1. **Humbers go to 64 bits** -- built (TODO 42; `docs/history/storage.md`
   section 10.2).
2. **All content moves out of the trees** -- built (TODO 43;
   `docs/history/storage.md` section 11.2).
3. **The atom is the byte** -- built (TODO 46).
4. **The stream lives in external files** (segments) -- built (TODO 43).
5. **Imported content is cloned or copied** into Xanadu's own directory
   -- built (TODO 45; `docs/history/storage.md` section 12.1).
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

Built (TODO 43): `docs/storage.md` 2.12; the design is in
`docs/history/storage.md` section 11.  What remains for the later steps:
sealed segments never change, so they can be compressed, merged, moved
or verified by changing the segment table alone (section 3.3, TODO 44);
local imports are built (TODO 45; `docs/history/storage.md` section 12),
and so are remote uploads, streamed to disk and stored in the same way
(TODO 61; `docs/protocol.md` section 1).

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
   and uploads stream their text to disk as it arrives (built:
   `docs/protocol.md` section 1, Uploads); large retrievals need streamed
   replies.  (Numbers are 64 bits: TODO 42.)
2. **The segment table's structure** -- settled (TODO 43): a radix tree
   in the space map's block format, its root in the slot
   (`docs/storage.md` 2.12).
3. **Orphans and crash windows**: the sweep at opening and crash
   injection for appends and sealing are built (TODO 43); an import's
   steps are crash points too (TODO 45); every step of a segment rewrite
   needs its own.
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
8. **Testing at scale** -- built (TODO 49): `make large`
   (`tools/large.py`; `docs/storage.md` 2.11) imports and uploads sparse
   files of several gigabytes, makes many documents and versions; widths
   above 2^32 are in the unit tests.
9. **The request log** (built: `docs/storage.md` 2.13): an import, and
   a request longer than `log.record_max`, is checkpointed rather than
   logged, so that its content is not written twice; so is an upload.
   Logging an upload with its content named by stream address, the
   segment synced before the log entry, is TODO 64.
10. **`enf.enf` got much smaller** without the content (1.2 MB instead of
   21.2 after the medium load, `docs/storage.md` 2.11), which changes the
   trade-offs measured for contiguous allocation (TODO 37) and the block
   size (TODO 29): to be re-measured.

## 5. Order (draft)

64-bit humbers (TODO 42, built); streaming in the protocol;
content outside the trees (TODO 43, built), with the segment table, the
orphan sweep and crash injection; 8-bit content (TODO 46, built) fell out;
local imports (TODO 45, built); streamed uploads (TODO 61, built); segment rewrites -- sealing, compression, merging,
moving, verification (TODO 44); backup (TODO 48) and deletion policy
(TODO 47) when wanted; the large-scale tests (TODO 49, built) re-run
alongside each step.
