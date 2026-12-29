# Storage: the disk file and crum memory

This document is for a programmer who is about to work on the disk store
(`enf.enf` and the segment files that hold the content) or on crum
memory.  It describes how storage works, with
short notes on why it is that way (section 3).  How it got there -- the
designs it replaced, the migration, the measurements of each step -- is in
`docs/history/storage.md`; planned work is in `docs/TODO.md` and
`docs/PLAN.md`, designs for it in `docs/design/`, and the remaining bugs
in `docs/KNOWN_BUGS.md`.  How the enfilades themselves work is in
`docs/algorithms.md`; tumblers are in `docs/tumblers.md`.

Function and file names refer to the sources at the time of writing.
Where something is inferred rather than read in the code, the text says
so.  Sizes are given for the default configuration (2 KB blocks, 16
tumbler places) unless stated otherwise.

## 1. Vocabulary

* **Crum** -- a node of an enfilade (a B-tree-like tree, see
  `docs/algorithms.md`).  An *upper crum* (`typecuc`) has sons; a *bottom
  crum* (`typecbc`, `type2dcbc`) holds data: a text extent or an orgl
  pointer in the granfilade, a mapping entry in a POOM or the spanfilade.
* **Apex** (*fullcrum*) -- the root crum of an enfilade.
* **Orgl** -- the POOM of one document, link, account or node, hanging
  from a bottom crum of the granfilade (`typegranorgl`), which holds its
  apex record.  The granfilade and spanfilade themselves are written to
  disk as if they were orgls; their apex records are in the checkpoint
  slot.
* **Node** -- the sons of one upper crum, as stored on disk: one node per
  block.  An upper crum's `sonorigin` names its node's block; a crum whose
  sons are not in memory has `leftson == NULL` and a valid `sonorigin`.
  Function and type names still call a node a **loaf** (`uniqueoutloaf()`,
  `inloaf()`, `typediskloafptr`): before one node per block, several
  loaves could share a block (`docs/history/storage.md`).
* **Apex record** -- an apex as its father records it (`typeapexrecord`):
  its height, wid, dsp and the block of its sons -- or, for a small POOM,
  its sons' node itself, **inline**.  An apex has no block of its own.
* **Block** -- the unit of I/O and allocation in `enf.enf`,
  `XU_BLOCKSIZE` bytes (2048; `headers/diskformat.h`).
* **Disk pointer** (`typediskloafptr`) -- a block number
  (`typediskloafptrdigit`, at most `XU_BLOCK_MAX`: 2^31 - 1 in the small
  build, 2^63 divided by the block size in the ordinary one).
* **Humber** -- the variable-length integer encoding used inside nodes
  (`src/tumbleari.c`): 1 to 9 bytes, for any value below 2^64; the engine
  stores values up to `XU_INT_MAX`.
* **Checkpoint** -- a consistent state of the whole store, named by one of
  the two checkpoint slots at the start of the file.
* **Segment** -- a file of content beside `enf.enf` (section 2.12): the
  bytes of the text inserted, in the order they came.  One, the **active**
  segment, takes the appends; a full one is **sealed** and never changes.
* **Stream address** (`typestreamaddr`, 64 bits in every build) -- where a
  byte of content is: its segment's number times 2^32 (the store's
  segment size) plus its offset in the segment.
* **Extent** -- what a granfilade text crum holds: the stream address of
  its first byte and its length.  The bytes are in a segment, never in a
  node or in crum memory.

## 2. How storage works

### 2.1 Configuration

Run-time settings live in `src/settings.c` (the table) and
`headers/settings.h`.  Each has a built-in default; `./xanadu.toml` (or
the file given with `-c FILE`) changes some, and `-o KEY=VALUE` options
(repeatable) change them again; `-o help` prints them all as TOML.  An
unknown key, a value of the wrong type or out of range stops the program.
The storage-related settings are `memory.crum_budget` (default 128,000,000
bytes), `memory.crum_low_water` (default 98) and `memory.crum_max`
(default 0, no limit); see section 2.8.  `import.directory` (default
empty: none) is the directory IMPORT and IMPORTDOCUMENT take files from,
and `import.append_max` (default 524,288,000 bytes, 500 MiB) the size
from which an import gets segments of its own (section 2.12).  Two
settings are for benchmarks
(section 2.11): `disk.unsafe_nosync` skips the syncs of each checkpoint,
and `stats.file` writes per-request counters.  Five are for tests:
`test.max_sons` also splits a crum with more sons than that,
`test.inline_bytes` lowers the size up to which a POOM's apex node is
inline (section 2.4), `test.segment_shift` makes a new store's
segments smaller than 4 GiB, `test.import_copy` copies an import that
would be cloned, and `test.import_fault` makes an import fail as if its
file could not be opened or read, or the disk were full (section 2.12).

Settings that change the format of `enf.enf` are compile-time, so that a
file can never be opened by a build that would misread it:
`XU_BLOCKSIZE` (`headers/diskformat.h`; `make BLOCKSIZE=N`), `PLACES` /
`XU_TUMBLER_PLACES` (digits per tumbler), `WORD_BITS` and `ADDRESS_BITS`
(`headers/config.h`, the Makefile).  The block size, the number of
tumbler places and the digit width are recorded in every checkpoint slot
and checked when the file is opened.

**The ordinary and the small build.**  `WORD_BITS=64` (the default) makes
`INT` and tumbler digits 64 bits: digits, widths, counts and block numbers
go up to `XU_INT_MAX`, 2^63 - 1 (block numbers to `XU_BLOCK_MAX`, so that
a block's offset fits a 64-bit `off_t`).  `WORD_BITS=32`, the small build,
keeps them 32 bits, for less crum memory (section 2.11), with the limits
of 2^31 - 1.  The two write the same encodings -- the slots and the
space-map blocks use fixed-width 64-bit fields for block numbers whatever
the build, everything else is humbers -- but a file of the ordinary build
may hold values the small one cannot read, so the slot records the digit
width (`XU_WORD_BITS`) and each build opens only files of its own, like
the block size.  `ADDRESS_BITS` (the pointer width) does not change the
format.

**Byte order**: the file is the same on every host.  The only fixed-width
binary fields are the checkpoint slot's header (section 2.3) and the
space-map block's header and an index block's children (section 2.7);
they are little-endian, and their fields in `headers/coredisk.h` are byte
arrays, read and written only with `diskget16/32/64()`,
`diskput16/32/64()` and the signed `diskgeti64()` / `diskputi64()`, byte
by byte, so a field cannot be used without a conversion.  The slot is
decoded into a `typecheckpoint` (`readslot()`) and packed from one
(`slotpack()`, `src/diskalloc.c`).  The checksums are over the bytes as
they are on disk.  Everything else -- nodes, apex records, packed tumblers
-- is humbers, most significant byte first, and bytes (text, the leaves'
bitmaps).  Little-endian is what the hosts we use are (arm64, x86-64,
i386), so there the conversions compile to plain loads and stores.
Tested by the `bytes` operation of the disk unit tests (scenario
`map-byte-order`: the fields at their offsets) and by `make check-be`, the
whole suite on a big-endian s390x Linux in Docker, emulated (slow; run
when the disk format changes).

### 2.2 Layout of enf.enf

| Blocks | Contents |
|---|---|
| 0, 1 | checkpoint slots (`typecheckpointslot`, `headers/coredisk.h`) |
| 2 .. (`FIRSTDATABLOCK`) | one node per block, and the blocks of the space map and of the segment table |

Beside `enf.enf`, the directory `enf.seg/` holds the segment files
(section 2.12).

Format 10 has no fixed area besides the slots.  The slot names the root of
the space map (section 2.7), a tree of map blocks (`typespacemapblock`)
with a bit for each block that holds a node.  Every block below the
slot's high-water mark that the map does not list, and that is not a map
block or a block of the segment table (section 2.12), is free.  Free blocks at the end of the file are cut off after
each checkpoint (`trimfile()`, section 2.7).

The apexes of the granfilade and the spanfilade are recorded in the slot
itself, a POOM's apex in its orgl crum in the granfilade, and a small
POOM's apex node there too (section 2.4).

### 2.3 Checkpoint slots

A slot is a whole block of little-endian fields (section 2.1): a magic
number (`ENFMAGIC`, "XUG1"), the format (`ENFFORMAT` = 10), a 64-bit
sequence number, the block size, the number of tumbler places, the
high-water mark and the space map's root block (signed 64-bit), the
map's level and geometry (section 2.7), the number of bytes of root
records, the digit width (`XU_WORD_BITS`: 64, or 32 for the small build),
the active segment and its committed length (signed 64-bit), the
segments' shift (32) and the segment table's level and root block
(section 2.12), and an FNV-1a checksum of the fixed fields and the
records -- 84 bytes (`slotchecksum()` in
`src/diskalloc.c`); then the apex records of the granfilade and the
spanfilade (`packroot()`: a byte, 0 if there is none yet, else 1 and the
record as `hputapex()` packs it).  With very long tumblers and small
blocks the two records might not fit; that is checked before a checkpoint
writes anything and refused as a limit (`xu_fail(XU_ELIMIT)`).

`readcheckpoint()` reads both slots (`readslot()`).  A slot is valid if
its magic, format and checksum are right; the valid one with the higher
sequence number wins.  A file with no valid slot is refused (`gerror()`),
and so is one made with another block size, `PLACES` or digit width, or
whose high-water mark is beyond `XU_BLOCK_MAX` or map root beyond the
high-water mark.  A new file is
made only when `enf.enf` does not exist (`initenffile()`); an existing
file is never re-initialized, because that would silently discard
everything in it.  `initenffile()` takes an exclusive `flock()` on
`enf.enf` as it opens it, held while the process has it open, so only one
process uses a store at a time (its own free blocks, checkpoint sequence
and active segment would otherwise overwrite the other's, and each would
remove the other's new segment files as orphans): another one that tries
exits with "enf.enf is in use by another process" (status 1) before it
reads anything.

`writecheckpoint()` writes slot number `sequence & 1`, so consecutive
checkpoints alternate between the slots and the previous checkpoint stays
intact while the next one is written.

Why two slots and a checksum: a crash can tear the write of a slot, or
the disk can reorder it.  With two slots, a torn new slot fails its
checksum and the old one is used.

### 2.4 Blocks and nodes

**One node per block**: every block of a tree holds the sons of one upper
crum, packed by `packnode()` (`src/corediskout.c`):

    owner             kind byte: granfilade, spanfilade or document;
                      for a document, its address as a packed tumbler
    height            humber: the height of the sons
    enftype           humber: GRAN, POOM or SPAN
    numberofsons      humber
    for each son:
        cdsp          one packed tumbler per dimension (1 for GRAN, 2 otherwise)
        cwid          likewise
        upper son:    the block of its sons (a humber)
        bottom son:   GRAN: infotype, then the extent (stream address
                            and length, humbers), or the orgl's apex record
                      POOM/SPAN: the homedoc tumbler

The rest of the block is zero.  A disk pointer is the block number; a
rewritten node always goes to a new block, so a block dies exactly when
its node is rewritten or deleted, and dead space goes with its block.

The **owner** is computed when a node is written (`crumowner()`: climb to
the apex; a POOM's owner is the document whose orgl crum is the apex's
father, its address the sum of that crum's and its ancestors' granfilade
displacements); under `CHECK_DISK` every node read is checked against its
crum's owner (`checkblockowner()`), and the sweep checks the owner of
every block it reaches.

**An apex has no block of its own**: its father records it
(`typeapexrecord`, `headers/enf.h`) -- a POOM's apex in its orgl crum in
the granfilade, as its height, dsp and wid tumblers and the block of its
sons (`hputapex()`, `hgetapex()`); the granfilade's and the spanfilade's
in the checkpoint slot (`granfroot`, `spanfroot`, section 2.3).  So a
document does not pay a block for a single crum, and opening one reads
nothing until its sons are needed.

**Small POOMs are inline**: a POOM apex's own node -- its sons, packed as
`packnode()` packs a node but without the owner -- is kept in the apex
record in its orgl crum, in place of the son block, when the record with
the node takes at most `INLINEAPEXBYTES` (`headers/diskformat.h`): a
quarter of `SONSPAYLOAD`, 469 bytes (213 with 1 KB blocks, 981 with 4 KB).
On disk the record then ends with a 0 (no block is 0), the node's length
and the node (`hputapex()`, `hgetapex()`).  So a document or link whose
POOM is one small leaf -- most of them -- costs no block, and a taller
POOM whose apex node is small (a few sons) keeps that node inline, a block
less per document and a block less written by each checkpoint that edits
it.  The limit bounds what an orgl crum takes in its granfilade leaf,
which still holds at least four of them; an orgl crum with its POOM inline
fits a node whatever its address (a static assertion).  The decision is
made each time the apex node is written (`uniqueoutloaf()`,
`inlinenodesize()`): it is rewritten anyway, copy on write, so a POOM
moves into a block of its own when it grows and back inline when it
shrinks at no extra cost, and needs no hysteresis.  It is counted as the
fan-out counts (`sonsbytes()`: unassigned disk pointers at
`sonptrbytes()`), so
`packedsonsize()` knows the granfilade leaf's size before anything is
written.  The granfilade's and spanfilade's root records in the slot are
never inline.  The setting `test.inline_bytes` lowers the limit for tests
(1: never inline).

Limits: a node must fit any block, whatever the length of its owner:
`MAXNODEBYTES` = 1,885 bytes (the block less the longest owner,
`MAXBLOCKOWNERBYTES` = 163 with 16 tumbler places: a humber takes at most
`MAXPACKEDHUMBER` = 9 bytes, a packed tumbler at most `MAXPACKEDTUMBLER` =
162).  A text crum is its tumblers and an extent of at most 19 bytes,
whatever the length of its text (section 2.12), so the block size limits
no text.  These are worst-case bounds: a value below 2^31 takes the same humber as with 32-bit
digits, so typical nodes do not grow.

**The fan-out is by bytes** (`headers/diskformat.h`; how the trees are
balanced is in `docs/algorithms.md` section 3): a crum has too many sons
when their packed size exceeds `SONSPAYLOAD`, the largest node less its
header (1,878 bytes).  A disk pointer not yet assigned -- it is assigned
only when its crum is written -- counts `sonptrbytes()` bytes
(`src/diskalloc.c`): the humber length of twice the high-water mark plus
2^31, fixed at opening and after each checkpoint so that the estimates do
not change within a request and its checkpoint.  That is 5 bytes until the
file has 2^30 blocks: the bound follows the file, not the format (with the
9 bytes a block number can take, upper nodes split sooner and checkpoints
write about 15% more blocks).  A pointer assigned before the next
checkpoint stays below the bound unless one request and its checkpoint
allocate more blocks than the file has plus 2^31.  Typical sons take 15 to 40
bytes (in the medium benchmark, section 2.11: about 110 sons per upper
granfilade node, 26 to 29 per upper and 36 to 48 per leaf spanfilade
node).  Before a
checkpoint writes the trees, `fitsubtree()` splits every modified crum
that has grown too big without gaining a son (a width with one more
digit, text appended), so every node fits by construction; `CHECK_DISK`
compares the computed size with what was packed.  A single son too big
for a node (very long tumblers) is refused as a limit,
`xu_fail(XU_ELIMIT)`, which aborts the request since it has changed
something; the per-request checkpoint keeps the file as it was.  The
setting `test.max_sons` (default 0, none) also splits a crum with more
sons than that; `make check` runs the engine tests again with 4, so that
their small documents build trees of several levels.

### 2.5 Writing crums out

The flag `modified` on a crum means "the copy on disk is stale": for an
upper crum, its sons' node no longer matches its sons in memory; for a
bottom crum, its data changed (bottom crums are stored in their father's
node).  `ivemodified()` (`src/genf.c`) sets the flag on a crum and on
every ancestor, because a crum that gets a new block changes its father's
node, and so on up to the apex.  A POOM apex's `leftbroorfather` is its
granfilade bottom crum, so a change to a document also marks the path
through the granfilade.

Writing out (`subtreewriterecurs()`):

* an unmodified upper crum: its sons are simply freed from memory
  (`loaffree()`); its `sonorigin` is still right;
* a modified one: first its sons are written (recursively, and each
  orgl's POOM through `orglwritepart2()`), then its sons are packed into a
  **new** block (`uniqueoutloaf()` -> `packnode()`, `writenewnode()` in
  `src/disk.c`), `sonorigin` is pointed at it, the old block is killed
  (`spacekillblock()`) and the sons are freed.  A small POOM's apex node
  goes into its orgl crum's apex record instead (`crumapexsetinline()`;
  `sonorigin` is `DISKPTRINLINE`), and the granfilade leaf holding the
  orgl crum, modified too, is rewritten by the same checkpoint
  (section 2.4).

`orglwritepart2()` does the same for a whole orgl: writes the POOM's
subtree, then records the apex in the orgl crum's apex record
(`writeapex()`; the crum's `modified` flag stays set, so the granfilade
leaf holding it is rewritten too).  `writeenfilades()` writes the
granfilade and the spanfilade this way, through a temporary orgl crum
whose apex record is `granfroot` or `spanfroot`, which the next
checkpoint's slot records.

So the write path is copy-on-write: a rewritten node always gets a new
block, unmodified sons keep theirs, and the old block of a rewritten node
is referenced by nothing new.  No node is shared otherwise -- versions and
copies build new trees, they do not share subtrees -- so the old block is
garbage exactly, and no reference counts are needed (section 3).

A node is not written to the file when it is packed: `writenewnode()`
keeps the block in memory, in a table of **unwritten blocks** beside the
block cache (`writedirtyblock()` in `src/cashedisk.c`).  The next
checkpoint writes each of them once, in the order of the block numbers,
before anything else (`flushdirtyblocks()`, section 2.7).  Reads look in
that table before the cache, so a node just written can be read back (the
`CHECK_DISK` sweep).  Only fresh blocks are there, and only a checkpoint
writes nodes, so the table holds what one checkpoint writes; if the
process dies first, they are lost with no harm, being free in the last
checkpoint's map.  A fresh block killed before the flush is dropped
unwritten (`diskfree()` -> `forgetdirtyblock()`).

`writeenfilades()` frees every crum it writes (`loaffree()`,
`orglfree()`); it is used where everything is to be read back from disk
(`diskflush()`, a test operation).  The checkpoint at the end of a request
(section 2.10) writes the same way -- `checkpointenfilades()`,
`keepwritesubtree()` -- but keeps the crums in memory, unmodified, so that
the next request finds them cached; both share `writeapex()` and
`uniqueoutloaf()`.  Nothing else writes crums: the grim reaper only frees
crums that are already written (section 2.8).

### 2.6 Allocating space

`diskalloc()` (`src/diskalloc.c`) takes the lowest free block, or grows
the file by one.  Which blocks are in use is a bit per block below the
high-water mark, in memory only (built from the space map at opening), so
there is no size limit but the device's and `XU_BLOCK_MAX` (2^31 - 1
blocks in the small build, 4 TiB at 2 KB; in the ordinary one 2^63 bytes
of file); past it `diskalloc()` refuses (`xu_fail(XU_ELIMIT)`).  Long
before that comes memory: about three bits per block in core.  Each new node
takes a block of its own from it (`writenewnode()`).  So a checkpoint's
blocks are scattered over the whole file: in the medium edits (section
2.11) a checkpoint's 7.6 blocks are in 7.1 runs, spread over 6,600 of the
file's 10,700 blocks.  Taking them as one contiguous run instead (TODO 37)
was measured and deferred: without a cleaner it costs two to five times
the file (`docs/history/storage.md` section 7, "Where each checkpoint's
blocks go").

### 2.7 Space accounting and the space map

`src/diskspace.c` keeps, for each block below the high-water mark, a bit
for whether it holds a node of the next checkpoint (*listed*) and a bit
for whether it is **fresh** -- written since the last checkpoint, so
nothing the last checkpoint names is in it; a listed block that is not
fresh is **committed**: the last checkpoint may use it.  The owner of a
block is in the block itself (`blockowner()`), read only by the
`CHECK_DISK` sweep and the tests.

The rule that makes a crash harmless is: **a committed block is never
written.**  A node always goes into a new block, which `spacenewblock()`
marks fresh; the block itself is written at the next checkpoint (section
2.5).

When a node is rewritten or deleted, `spacekillblock()` marks its old
block dead:

* a fresh one is freed at once -- the last checkpoint does not know it, so
  nothing can need it again;
* a committed one only once the next checkpoint is durable, because until
  then the last checkpoint may still be the one that is opened after a
  crash: it goes on a list of dead blocks, which `spacecheckpointed()`, at
  the end of `writecheckpoint()`, frees; then the fresh blocks become
  committed.

Killing a block that holds no node, or killing one twice, aborts.

**The space map** is the listed bits, saved at each checkpoint: a radix
tree of map blocks (`typespacemapblock`, `headers/coredisk.h`;
`spacemapwrite()`, `spacemapread()` in `src/diskspace.c`).  A **leaf**
covers a fixed range of block numbers -- 16,256 with 2 KB blocks (32 MB of
file) -- with a bit per block: it holds a node of the checkpoint.  An
**index block** has up to 254 children (8-byte little-endian signed block
numbers), the blocks of the nodes below covering its range in order (or
none: nothing listed there).  The slot names the root, its level and the
geometry (blocks per leaf, children per index block); the root's level is
the lowest that covers the highest block listed, so a file of up to 32 MB
has a map of one leaf, one of up to 8 GB a root over at most 254 leaves,
and one of up to 2 TB three levels.  Each map block carries an FNV-1a
checksum, its level and the first block it covers (a 16-byte header; a
child or first block beyond `XU_BLOCK_MAX` is corrupt).  Dead blocks are left out -- the new checkpoint
does not use them, and they are freed once it is durable.  Opening reads
the map, and nothing else of the file is scanned.

The map is **copied on write**, like nodes, and a checkpoint costs what
changed, not the size of the file.  A **dirty list** holds the blocks
whose listed bit changed since the last checkpoint (new nodes, dead
committed blocks; a fresh block that died since is skipped, being in no
map).  A checkpoint rewrites, bottom up, only the leaves that hold a dirty
block and the index blocks above them, each into a newly allocated block
(a node that would list nothing is dropped, and its father lists nothing
there); if a dirty block is past the range of the root, new levels go on
top, with the old root as the first child.  The blocks of the copies
replaced are freed once the slot is durable, and `spacecheckpointed()`
visits only the dirty and dead blocks.  So the last checkpoint's map is
never written, as no other block it uses is.  Under `CHECK_DISK` each
checkpoint reads the whole map back and compares it with the bits
(`checkspacemap()`).

The geometry is the largest that fits a block unless a test chose
smaller for new files (`spacemapgeometry()`, the `mapgeometry L F` test
operation): with leaves of 2 blocks and 2 children, a file of a few
dozen blocks has a map 5 levels deep, so the tests reach every level.  A
reopened file keeps the geometry its slot records.

A checkpoint is:

1. `checkpointenfilades()` (or `writeenfilades()`): pack every modified
   node into a new block, in memory; record the apexes (in their orgl
   crums, and in `granfroot` and `spanfroot`);
2. `writecheckpoint()`: pack the two root records into the slot (refusing
   the request if they do not fit, before anything is written); write each
   new node's block once, in the order of their numbers
   (`flushdirtyblocks()`, section 2.5);
3. write the changed map blocks into newly allocated blocks (the lowest
   free ones; `spacemapwrite()`);
4. `fsync()`;
5. write the other checkpoint slot: the root records, the high-water mark,
   and the map's root, level and geometry;
6. `fsync()` (`F_FULLFSYNC` on macOS: `syncenffile()`);
7. `spacecheckpointed()`: free the map blocks replaced and the dead
   committed blocks, and commit the fresh ones;
8. `trimfile()`: cut the free blocks at the end of the file and lower the
   high-water mark.  Safe: nothing the durable checkpoint uses is there;
   after a crash before the next slot, the slot's high-water mark is above
   the end of the file and the blocks between are free (the file grows
   again when they are allocated).

Nothing the last checkpoint uses is written, and nothing it uses is freed
before the next slot is durable, so a crash at any point opens the last
checkpoint intact -- with no leak either: blocks allocated since then are
free in its map.

Checkpoints happen at the end of every request that changed something
(section 2.10) and when a new `enf.enf` has been initialized.  Closing the
file -- a clean exit (`diskexit()`, after QUIT), the daemon's SIGINT
handler and its quit-after-request -- writes nothing.

**Orphans** -- nodes that no tree reaches any more other than by a
rewrite -- come from two editing paths: a subtree freed by `deletend()`
and a brother freed by `recombine()` once its sons have moved to another
father.  Both call `releaseorphans()` (`src/disksweep.c`) on the upper
crum they free (bottom crums live in their father's node, which is
rewritten anyway): for a deleted subtree it kills the crum's block and
every block below it -- through the sons in memory, and where a crum's
sons are on disk by parsing their nodes without building crums -- and for
an emptied brother only its own block, the old copy of its sons.  The cost
is the size of what is deleted.  (Inserting and deleting text does grow
the file, but not by leaking: the granfilade keeps all content, deleted or
not.)

An inline apex node (section 2.4) owns no block: nothing is killed when a
POOM moves in or out of its orgl crum, and `levelpush()` gives the apex's
new son `DISKPTRNULL` rather than the apex's `DISKPTRINLINE`.

Under `CHECK_DISK` every checkpoint of the engine (`checkpointenfilades()`,
`diskflush()`) also walks *all* the trees on disk (`checktreesondisk()` ->
`sweepdisk()`, through inline apex nodes too), starting from the root
records: each block reached must hold a node of the checkpoint, of the
right owner, and be reached only once -- and every listed block must be
reached -- so every test checks that `releaseorphans()` missed nothing.
The test ops `orphans N` and `owners N` count the node blocks no tree
reaches and the owners of the node blocks, and `pooms INLINE BLOCK` the
POOMs whose apex node is inline and those whose apex node is in a block.

Nothing leaks: a block dies with its node, so repeated rewrites of a small
document use no more blocks (`engine-disk.txt`, `disk-space-is-reused`),
and after the production-size benchmarks every block of `enf.enf` holds a
live node or a page of the space map, apart from a few free blocks below
the last one in use (section 2.11).

### 2.8 Crum memory and the grim reaper

Crum memory comes in **slabs** (`ealloc()` / `efree()` in
`src/credel.c`): a slab is one `malloc()` block holding one or more
crums, each preceded by a `HEADER` that names its slab, and the slab
counts the crums in it not yet freed; the last one freed frees the slab.
`inloaf()` (`varunpackloaf()`) reads a node's sons into one slab sized for
them (`slabopen()`, `slabclose()`): the crums at its front, their apex
records and inline nodes after them, so freeing a node that is as it was read -- what
the reaper does -- is one `free()`.  Crums that move to another node (a
split, a merge) keep their slab alive; crums made otherwise are on their
own (a `malloc()` block whose `HEADER` names no slab but its size), and so
is what a crum owns when the crum did not fit its node's slab: an orgl
crum's apex record (`crumapexrecord()`), and an inline apex node in it
(`crumapexsetinline()`; when the leaf's slab has no room left, its own
allocation).  A text crum owns nothing: it holds an extent (section
2.12), and its text is never in crum memory.  Built with AddressSanitizer every crum is on
its own, so ASan sees each one freed.  Request-scoped memory (`talloc()`
in `src/task.c`) is plain `malloc()` and is not counted.

`crumbytesinuse` counts the slabs (whole, while any crum in them lives)
and the apex records and inline nodes outside them.  During a request it only
grows: `ealloc()` never reaps, and beyond `memory.crum_max` (if set) the
request fails with `xu_fail(XU_ELIMIT)` -- an abort once the request has
changed something, which the per-request checkpoint makes safe.  After
each request, and after its checkpoint, if crum memory exceeds
`memory.crum_budget`, `reaptobudget()` calls `grimlyreap()` until it is
within `memory.crum_low_water` percent of the budget (default 98) or
nothing more can be reaped.  The total time spent reaping hardly depends
on the low-water mark, but the length of one reap does (it frees the
budget times (100 - low water) percent): 98 keeps each pause short.
Every crum is unmodified then, so reaping only frees memory; a write to
`enf.enf` while the reaper runs (or while a request runs) aborts
(`diskwritesforbidden`, checked in `diskwritehook()`).  The budget is
thus the size of the cache kept between requests, not a limit.

The **grim reaper** works by node (`src/credel.c`).  A *node* is the sons
of an upper crum -- `loaffree()` frees them, `findleftson()` reads them
back -- or, for a POOM apex, the whole orgl, which `orglfree()` frees and
`fetchorglgr()` reads back.  Its data lives in the father (`typecuc`):
`busysons` counts the sons that have something in memory below them (sons
of their own, or for an orgl crum of the granfilade its orgl:
`crumhasnode()`), and a node may be freed only when that count is 0, since
freeing a son would free what is below it.  Those nodes are the
*candidates*, on a circular list (`nodenext` / `nodeprev`); freeing one
lowers its father's count, which may make the father a candidate in turn,
so a tree is freed from the bottom up.  The granfilade and spanfilade
apexes are never freed, only their sons.

* **The counts** are kept where sons come and go: `adopt()`,
  `disownnomodify()` and `transferloaf()` (`src/genf.c`), the merges of
  two brothers in `src/recombine.c` (`nodemerge()`), `inorgl()` and
  `orglfree()`; `freecrum()` takes a freed node off the list.  Under
  `CHECK_ALLOC`, `checkreapernodes()` recounts them all and checks the
  list before and after each `reaptobudget()`.  (The list of every crum,
  `allcrums`, is kept for the consistency checks.)
* **The order is a clock**: descending into a node (`findleftson()`,
  `getleftson()`) sets its reference bit; the reaper's hand goes round
  the candidates, clears a set bit and passes on (a second chance), and
  frees the first node whose bit is clear.  A node that becomes a
  candidate joins just behind the hand.  Two laps without a node to free
  end the reap.  (Strict LRU would move a node on every descent.)
* **The test is O(1)** between requests: a node is freed if its owner is
  neither modified nor reserved.  Only while something is reserved
  (`reservnumber`, never between requests today) does the reaper also
  climb to the apex for a pinned orgl, look at the orgl crum of a POOM
  apex and scan the sons for a reserved one.  So a reap costs the nodes
  it frees, whatever the fan-out and the memory size.
* **The reserved-father rule** is the owner test: nothing under a
  reserved father is freed, so that `findleftson()`, which reserves the
  father, does not lose the sons it has read while it creates the rest.

**Reserved** is a flag (`reserve()`, `unreserve()`).  A request reserves
what it must not lose while it allocates: `findorgl()` (`src/granf1.c`)
pins every orgl it returns with `pinorgl()` (`src/task.c`), which reserves
the apex, and the reaper leaves every node of a reserved orgl alone;
`tfree()` at the end of the request calls `unpinorgls()`.  Insertion code
reserves the crums it is working next to.  Since the reaper does not run
during a request, pins and reservations protect nothing at the moment;
they stay for TODO 4, which lets the reaper run mid-request again.

Small budgets are for tests: `make check` runs `engine.txt`,
`engine-edit.txt`, `engine-disk.txt` and `engine-links.txt` again with
`memory.crum_budget=16384` and `memory.crum_low_water=50`, which makes the
reaper free nearly everything after each request, so that the next
request reads it back.

### 2.9 Reading crums in

`findleftson()` (`src/genf.c`) reads a crum's sons on demand: if
`leftson` is NULL and `sonorigin` is valid, `inloaf()` reads the node's
block (`readnodeblock()`, which skips the owner) and `varunpackloaf()`
creates the son crums in one slab, unmodified, with their own
`sonorigin`s.  An inline apex node (`DISKPTRINLINE`) is unpacked from the
apex record in the orgl crum, without a read; that record lives as long as
the POOM is in memory, since the granfilade leaf holding it cannot be
reaped before (section 2.8).  `fetchorglgr()` makes an orgl's apex with
`inorgl()` when its POOM is not in memory -- from the apex record in its
orgl crum, without reading anything.  At start-up, `initkluge()` makes the
two apexes from the records in the checkpoint slot.

Every field is read through a reader that knows where the node ends
(`typepackreader`, `headers/common.h`: the end of the block, or of the
inline node; `packedhumber()`, `packedhumber64()` and `packedtumbler()`,
`src/tumbleari.c`).
A field that is not a humber `humberput()` writes, runs past the end or
is out of range -- a tumbler length that does not cover its exponent or
exceeds `MAXPACKEDTUMBLER`, a digit past its tumbler's length, more than
`NPLACES` digits, an exponent beyond `SHRT_MAX`, a son count beyond
`MAXSONSINLOAF`, a height or enftype that does not match the father, an
unknown infotype, an extent that names bytes no segment holds
(`segextentvalid()`, section 2.12), a son block that is a checkpoint slot
-- means a corrupt `enf.enf`: a `gerror()` that names
the field, e.g. "enf.enf: a corrupt node (son count): not a humber".  The
apex records in the checkpoint slot, the block owners, the sweep and
`releaseorphans()` (section 2.7) read with the same readers.

Blocks are read through a small write-through cache (`src/cashedisk.c`):
301 slots, direct-mapped by block number.  `diskfree()` drops a freed
block from it.

### 2.10 A checkpoint at the end of every changing request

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

### 2.11 Production-size benchmarks

`tools/bench.py` measures the engine on databases of production size.

**How to run them.**  `tools/bench.py run` builds the timing backend for
each block size (`make DEBUG=none CHECK=none WORD_BITS=W BLOCKSIZE=N`),
runs the suite for each crum budget and appends the results to
`bench-results.json`; `tools/bench.py report FILE` prints them as Markdown.
Options choose the sizes, budgets and block sizes (`--sizes`,
`--budgets` in MB, `--blocks`), the build (`--word-bits 64`, the default,
or 32 for the small build), the long session's length (`--long-n`),
other settings (`--set memory.crum_low_water=90`), and whether to keep the
syncs (`--sync`); the whole default sweep (3 sizes, 4 budgets, 2 block
sizes) takes about five minutes.  The docstring of the script describes the
workloads in full.  Re-run them after each change to allocation or layout,
and replace the table below; the series of earlier results is in
`docs/history/storage.md` section 7.

**Instrumentation.**  Two run-time settings, both off by default:
`stats.file = "PATH"` makes `dorequest()` write one line per request --
the microseconds it ran, of its checkpoint and of the reap after it; the
block reads (misses of the block cache) and writes, and the syncs; the
nodes the reaper's clock looked at and those it freed; peak and final crum
memory; where the blocks the request wrote went -- how many (nodes and
space-map pages), in how many runs of consecutive numbers, over what
span, and in how many 4 KB and 16 KB pages of the file -- and how much of
the file is free, in how many stretches -- and a summary at exit with the
totals, the longest reap and request, peak crum memory, the peak RSS, the
CPU time, histograms of the runs, of the gaps between them and of the free
stretches (`# layout`), and the shape of the trees in memory (`# trees`)
(`src/stats.c`; the counters are always compiled, and with no file cost a
test per request).  `disk.unsafe_nosync = true` skips the syncs: they
would make production-size runs take hours and hide the engine's own
costs.  The numbers below are without the syncs.

**Workloads.**  `small` is 200 documents of 4 KB, `medium` 2,000 documents
of 8 KB (16.4 MB of text), each with versions (one per ten documents,
each edited a little) and as many links as documents (from 20 characters
of one document to 20 of another).  A `load` session creates them (text
in inserts of 800 characters); then each workload runs in its own backend
on a copy of the loaded `enf.enf` and its segments, so it starts with a
cold cache: `edit`
(5 requests per document on documents chosen with a Zipf distribution,
s = 1.1: half inserts of 40 characters, deletes, rearranges, copies and
retrievals), `read-hot` (10 retrievals of 200 characters per document,
Zipf), `read-cold` (the same, uniform), `links` (follow each link and
retrieve its target, find the documents containing random spans, compare
each version with its original).  `long` is one document and 8,000 inserts
of 40 characters at random places, each retrieved.  Every reply is
checked.

**The current figures** (2026-12-29, commit 29b2355; macOS on Apple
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

### 2.12 Content in segment files

All content -- the bytes of inserted or imported text, which may be any bytes (UTF-8
text or binary data alike: the byte is the atom) -- is outside the trees,
in **segment files** in the directory `enf.seg/` beside `enf.enf`, named
by a number in 16 hex digits (`src/segment.c`, `headers/segment.h`).  The
granfilade still maps I-addresses to orgls and to content, but a text
crum holds an **extent** (`typegrantext`): the stream address of its first
byte and its length, two humbers in its node.  So no limit of a block
bounds a text, a long text costs one crum, and crum memory never holds
text.  The POOMs and the spanfilade do not change: neither holds content.

**Stream addresses**: segment *n* holds the stream addresses from *n* *
2^32 on (the shift, 32, is the store's, in the slot; a new store takes
it from the setting `test.segment_shift`, which tests lower to fill
segments quickly).  64 bits in both builds: they are not tumbler digits.
The I-space is already an append-only stream -- a document's text
I-addresses are allocated in order and never reused, and deleting text
changes only POOMs -- so the stream is never rewritten for editing.

**Appending**: `inserttextgr()` (`src/granf2.c`) appends each text item
to the **active** segment at once, in its request's change phase
(`segappend()`), past what the last checkpoint committed, and gives the
granfilade its extent (`insertseq()`, `src/insert.c`).  An extent that
continues the text crum before it both in I-space and in the stream
widens that crum instead of adding one (`segcontinues()`), so a document
typed in many requests is one extent, as long as no other document's text
comes between in the stream.  A full segment is **sealed** -- it never
changes again -- and the next number, in a new file, becomes the active
segment; an item is split at the boundary, since an extent never spans
segments.  A text item is bounded only by its request (`MAXREQUESTSIZE`,
10 MiB; `docs/protocol.md`).

**The segment table** maps each sealed segment to its file, the offset of
its first byte in it and its length.  It is a copy-on-write radix tree of
blocks in `enf.enf`, in the space map's block format (section 2.7):
leaves of 63 records of 32 bytes (2 KB blocks), index blocks of up to 254
children; the slot names its root and level.  A checkpoint rewrites only
the leaves that changed and their paths, into new blocks, and frees the old
ones once it is durable (`segtablewrite()`, `segtablecheckpointed()`);
`CHECK_DISK` reads it back after each checkpoint (`checksegtable()`).  The
active segment is not in the table -- its file is named by its number, its
bytes start at 0, and the slot has its committed length -- so a store
whose first segment is not full has no table, and the table changes only
when a segment is sealed.  Its file and offset let a segment be moved,
merged or compressed later by changing the table alone (TODO 44).

**The checkpoint** (section 2.10) first makes the appends durable: it
syncs every segment file with new bytes, then the directories of new
files (`segsync()`), before the nodes, the map and the table that refer
to them; then the slot records the active segment and its committed
length (`segcheckpoint()`).  A plain `fsync()` serves for the segments:
on macOS the `F_FULLFSYNC` of `enf.enf` that follows flushes the drive's
cache for both.  A file leaving the cache of open segment files (eight)
is synced before it is closed.

**Opening** (`segopen()`) reads the table, checks every segment's file
against it (a missing or short file means the store is damaged: stop),
cuts the active segment to its committed length -- the appends of a
request that did not commit -- and removes the segment files no
checkpoint names (a segment started by such a request).  An extent read
from a node must lie within a segment's bytes (`segextentvalid()`).

**Reading**: `context2vtext()` reads an extent's bytes with `pread()`,
through the operating system's page cache (`segread()`), into the
request's memory.

**Imports** (IMPORT, IMPORTDOCUMENT and `backend -i FILE`;
`docs/protocol.md`) take a whole file as one text item, without its bytes
passing through a request, so they are not bounded by `MAXREQUESTSIZE`:
only by the document's I-addresses (`XU_INT_MAX` bytes, 2^31 - 1 in the
small build).  In the request's read phase the file's bytes go into the
segment files where no checkpoint names them (`segimport()`,
`src/segment.c`; `src/import.c`): a file smaller than `import.append_max`
(500 MiB) is appended to the active segment, past its length, if it fits
in the room left there; any other is **cloned** -- `fclonefileat()` on
APFS, `FICLONE` on Linux: the clone shares the file's blocks,
copy-on-write, so later changes to the file never reach it -- or, where
the file system cannot (another device, no clones), **copied**, into a
new file for the segments after the active one.  A failure there -- the
file unreadable, the disk full -- refuses the request and takes the bytes
back: cut off the active segment, or the new file removed
(`segimportabandon()`); so does any later failure of the read phase
(`readphasecleanup()` calls `importdone()`).  In the change phase the
bytes become the segments' (`segimportcommit()`): the active segment's
length grows; or the active segment is sealed (even if not full, or
empty), the import's segments -- the next numbers, as many as its length
needs, each the range of the one file at its offset there -- go into the
table, sealed, and the segment after them is the active one.  The
granfilade gets one extent per segment the bytes are in
(`importtextgr()`): for a file up to a segment's range (4 GiB) one
granfilade entry, one POOM entry and one spanfilade entry.  The
checkpoint syncs the new file and `enf.seg/` as it does the appends; a
crash before it commits leaves bytes past the active segment's committed
length, cut off at opening, or a file no checkpoint names, removed there
as an orphan.

**Crash injection** (section 4): every append, clone or copy of an
import, sync of a segment file and sync of a directory is a crash point
(`segwritehook()`, `segwritelimit`).

## 3. Why it is this way

The design and how it was reached are in `docs/history/storage.md`
(sections 3 and 5); the reasons that still matter:

* **Crash safety makes failing fast affordable.**  An abort at any point
  -- an internal error, a crash, a power failure -- loses at most the work
  since the last checkpoint, and the file always opens to exactly that
  checkpoint.  So the server aborts and restarts from a consistent state
  rather than unwinding a half-done request (setjmp/longjmp with undo was
  rejected: every state change would need an undo, and an undo bug is
  silent corruption).
* **A copy-on-write B-tree, one node per block** (as in LMDB or btrfs).
  A block dies exactly when its node is rewritten, so dead space goes away
  with no compaction, and free space is one state per block.  Packing
  several nodes (loaves) into a block, as before, pinned dead space (one
  live loaf kept a block of dead ones), amplified writes and needed
  per-loaf bookkeeping and compaction.  Space overhead is bounded: the
  tail of each block and the fill factor (B-trees under random inserts
  settle near 70% full).
* **No reference counts.**  Nothing is shared but a father's old and new
  copies sharing unmodified sons, which copy-on-write handles without
  counts; the original's counts cost a write per change and were buggy.
* **A committed block is never written; dead blocks are freed only after
  the next checkpoint is durable; the space map is copied on write and
  named by the slot.**  An in-place bitmap or free table can be torn by a
  crash and cannot express "free only after the next checkpoint".
* **The apex lives in its father's record, and a small POOM's node
  inline.**  Otherwise every document would pay a block for a single crum
  (most documents and links have one small leaf), and every path one more
  write.
* **The fan-out is by bytes, and a node's size is computed when needed**,
  not kept up to date: a son's packed size changes wherever its tumblers
  do, so `fitsubtree()` splits what has grown before a checkpoint writes
  it (`docs/algorithms.md` section 3.1).
* **Every update reaches the root**, and not only because of
  copy-on-write: an upper crum holds the sum of its sons' widths, so an
  insert or delete changes every ancestor anyway.  The path is rewritten
  once per checkpoint, shared by all the changes in it, and with the trees
  2 or 3 levels deep a checkpoint writes a few blocks per tree; the sync,
  not the path, is the cost.  A mapping table from node numbers to places
  (as in the Bw-tree) would stop the address change at one entry, but not
  the width changes, so it is not planned.
* **SSDs.**  An SSD never overwrites in place: it programs pages (4 to
  16 KB) and erases much larger erase blocks, remapping every write, and
  groups a checkpoint's pages by time whatever their block numbers.  What
  matters is how many file-system pages a checkpoint dirties (2 KB blocks
  write a third fewer 4 KB pages than 1 KB; 4 KB no fewer than 2 KB, with a
  larger file and more CPU -- hence 2 KB) and how many syncs there are,
  since each one flushes the drive's cache: fewer checkpoints and group
  commit (TODO 4, 51) are the main lever for both wall time and wear.
  Contiguous allocation (TODO 37) would halve the pages at 1 KB but costs
  free space without a cleaner.  Torn writes need nothing new: blocks go
  to fresh places, and the slot has a checksum and is written after a
  sync.
* **The sizes** (crum budget 128 MB, low-water 98%, 2 KB blocks) come from
  the production-size benchmarks (section 2.11), decided with the user;
  tests keep small sizes, which exercise splitting and reaping.

## 4. How it is verified: crash injection

`diskwritehook()` (`src/disk.c`) is called before every write to
`enf.enf` -- the fresh blocks of nodes (each once, at the start of the
checkpoint: section 2.5), the space map's blocks and the slot.  When
`diskwritelimit` is 0 or more, that many more writes are done and the next
one ends the process at once with `_exit(diskcrashstatus)`, as a crash
would: nothing is flushed, no exit handlers run.

The unit tests drive it with the `crash N REQUEST` operation of
`engine_test` (`tests/unit/engine_test.c`): it runs the FEBE request with
the writes cut off after N blocks -- a crash in the checkpoint at the end
of that request -- and then ends the process (as `restart` does, if the
crash did not come).  The scenario then goes on in a new process that
opens the file again.  `tests/unit/data/engine-crash.txt` runs one
scenario for each of three editing requests and every N from 0 to 4
(their checkpoints take 3, 4 and 3 writes), and again, with a space map of
tiny pages (`mapgeometry 2 2`: its root at level 4, a few map blocks per
checkpoint), for every N from 0 to 8 (5, 8 and 5 writes), so that crashes
cut the writing of every level of the map.  The `crash-moving-poom`
scenarios cut the checkpoints that move the version's POOM out of its orgl
crum into a block and back (`test.inline_bytes=60`; 4 and 3 writes, 8 and
6 with the tiny map).  The steps:

1. write a document and a version of it, and reopen the file;
2. edit the version (a rearrangement, an insert, a delete, each a request
   with its own checkpoint), the crashed request being one of the three;
3. reopen and check, in one step (`febeoneof`), that the version is
   *exactly* as before the crashed request or, if all its writes were
   done, as after it -- through its V-span set, its text,
   SHOWRELATIONOF2VERSIONS against the original, and FINDDOCSCONTAINING
   for the inserted text, which tells the old state from the new and
   catches a granfilade and a spanfilade from different checkpoints;
4. go on editing, reopen, and check again: a space map that disagrees
   with the blocks shows up here, when blocks in use are handed out again.

The segment files have their own crash points (`segwritehook()`,
section 2.12): every append, sync of a segment file and sync of a
directory, cut by `segcrash N REQUEST` as `crash` cuts the writes to
`enf.enf`.  `engine-crash.txt` cuts every one of them in a first insert
into a new store (4 steps: the append, the file's sync, the syncs of
`enf.seg/` and of the store's directory) and in an insert that seals a
segment and starts the next (5: two appends, two files, the directory),
and every write to `enf.enf` of the latter's checkpoint (the segment
table's leaf among them); the store must open to the text before or
after the request, with the uncommitted appends cut off and the new
segment's file removed.  Opening's own steps -- cutting the active
segment, removing orphans -- are repeated by the next opening if a crash
interrupts them.

When a change to the disk format changes the writes of a checkpoint,
regenerate `engine-crash.txt` (`tools/testgen/gen_engine_crash.py`,
`NMAX` and `NMAXSMALL` covering the new counts) so that every write of
each crashed checkpoint has a crash point, and add scenarios for what the
change can tear.

`engine.txt` checks the rest of the request cycle: the number of
checkpoints each request makes (`checkpoints N`: one per changing request,
none for one that changes nothing), that a checkpoint writes no block
twice (`blockwrites`), that an edit survives a crash in the next request's
checkpoint without any restart, that a write during a request aborts
(`writeinrequest`), and that crum memory is trimmed to the budget between
requests (`crummemory`).

`tests/unit/data/disk.txt` and `engine-disk.txt` cover the space
accounting directly: the `markblocks` / `blocksgrown` operations bound how
much the file grows under repeated rewrites (`disk-space-is-reused`), and
`disk_test` has operations to write a node into a new block, read it back,
make a checkpoint, kill a node and check a block's state (`put`, `get`,
`checkpoint`, `kill`, `space`).
