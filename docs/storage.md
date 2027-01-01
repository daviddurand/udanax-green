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

The in-core state of all of this -- the crums, the block cache, the
blocks in use, the space map, the segment table, the request log -- is in
one struct, `xu` (`headers/engine.h`), with a part per source file
(`xu.crum` for `src/credel.c`, `xu.cache`, `xu.alloc`, `xu.space`,
`xu.seg`, `xu.log`, ...); variables are named here with their part.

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
  `XU_BLOCKSIZE` bytes (1, 2, 4 or 8 KB, default 2 KB;
  `headers/diskformat.h`).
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
from which an import or an upload gets segments of its own (section
2.12); `upload.max` (default 68,719,476,736 bytes, 64 GiB; 0: refused)
bounds an upload's body.
`log.checkpoint_requests` (default 10,000), `log.checkpoint_bytes`
(64 MiB), `log.checkpoint_idle` (5 seconds) and `log.record_max` (1 MiB)
say when a checkpoint comes instead of a record in the request log
(section 2.13).  Two
settings are for benchmarks
(section 2.11): `disk.unsafe_nosync` skips the syncs of each checkpoint
and of the request log,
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
and checked when the file is opened: a store made with another is
refused (the backend stops, naming both configurations).

**Block sizes.**  1, 2, 4 and 8 KB (default 2 KB; a static assertion in
`headers/diskformat.h`).  The block size sets the largest node, so the
fan-out of the trees and how many records a space-map or segment-table
block holds; it bounds no text (section 2.12).  Below 1 KB an orgl crum
with its POOM inline (two packed tumblers of up to 162 bytes each, a
byte, and a quarter of the node) does not fit a node: 410 bytes against
342 at 512.
Above 8 KB a space-map leaf spans more blocks than the slot's 16-bit
geometry fields hold (section 2.3).  Every test passes at each size;
`make check-all` runs `make check` at 1 KB and 8 KB as well as at the
default: small blocks stress the disk code (more block boundaries,
deeper trees, more splits), large ones the wide nodes.

**The ordinary and the small build.**  `WORD_BITS=64` (the default) makes
`INT` and tumbler digits 64 bits: digits, widths, counts and block numbers
go up to `XU_INT_MAX`, 2^63 - 1 (block numbers to `XU_BLOCK_MAX`, so that
a block's offset fits a 64-bit `off_t`; a tumbler keeps its digits in 32
bits unless one needs more, `docs/tumblers.md` section 1).
`WORD_BITS=32`, the small build, keeps them 32 bits, with the limits of
2^31 - 1; its tumblers are those of the ordinary build, so it takes the
same crum memory (section 2.11).  The two write the same encodings -- the slots and the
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
(section 2.12), and `enf.log` the request log (section 2.13).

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
number (`ENFMAGIC`, "XUG1"), the format (`ENFFORMAT` = 13), a 64-bit
sequence number, the block size, the number of tumbler places, the
high-water mark and the space map's root block (signed 64-bit), the
map's level and geometry (section 2.7), the number of bytes of root
records, the digit width (`XU_WORD_BITS`: 64, or 32 for the small build),
the active segment and its committed length (signed 64-bit), the
segments' shift (32) and the segment table's level and root block
(section 2.12), the sequence number of the last logged request it
includes (section 2.13), the **store id** (16 random bytes from
`/dev/urandom`, chosen when the store is made and copied into every slot:
it tells one store's backups from another's, section 2.14), the flags
(`SLOTBACKUPCOPY`: written by a backup into its copy; 0 in a store's own
checkpoints), and an FNV-1a checksum of the fixed fields and the records
-- 112 bytes
(`slotchecksum()` in
`src/diskalloc.c`); then the records: the store's **node** (`packnode()`:
a tumbler packed as `tumblerfixedtoptr()` writes it), and the apex
records of the granfilade and the spanfilade (`packroot()`: a byte, 0 if
there is none yet, else 1 and the record as `hputapex()` packs it).
With very long tumblers and small blocks the records might not fit;
that is checked before a checkpoint writes anything and refused as a
limit (`xu_fail(XU_ELIMIT)`).

The node is chosen when the store is made (`initheader()`): the setting
`store.node`, 1.1 if it is not given -- one field of an I-address,
1 to `NPLACES` - 9 non-zero digits (`isvalidnode()`,
`docs/tumblers.md` 7.1), so that an atom of a version of a version of a
document of its default account still fits.  It never changes: every
address the store makes is under it, starting with its **default
account** NODE.0.1, which a new store makes at once
(`createdefaultaccount()`, `src/entexit.c`) and which is the account of
`backend`'s session, of `backend -i` and of xumain and the one the
handshake names (`docs/protocol.md` section 1).  Opening an existing
store with a `store.node` that names another node is refused
(`checkstorenode()`: a message and exit status 1, before anything is
written); without `store.node` it opens with its own.  A slot whose node
is not one is corrupt.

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
in the checkpoint slot (`xu.alloc.granfroot`, `xu.alloc.spanfroot`, section 2.3).  So a
document does not pay a block for a single crum, and opening one reads
nothing until its sons are needed.

**Small POOMs are inline**: a POOM apex's own node -- its sons, packed as
`packnode()` packs a node but without the owner -- is kept in the apex
record in its orgl crum, in place of the son block, when the record with
the node takes at most `INLINEAPEXBYTES` (`headers/diskformat.h`): a
quarter of `SONSPAYLOAD`, 482 bytes (226 with 1 KB blocks, 994 with 4 KB).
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
`MAXNODEBYTES` = 1,937 bytes (the block less the longest owner,
`MAXBLOCKOWNERBYTES` = 111 with 20 tumbler places: a packed tumbler takes
at most `MAXPACKEDTUMBLER` = 110 bytes, its length, exponent and 20
digits below 2^32 of at most 5 bytes each -- a larger digit takes up to
`MAXPACKEDHUMBER` = 9 bytes, but a tumbler with one holds only 10,
`docs/tumblers.md` section 1).  A text crum is its tumblers and an extent of at most 19 bytes,
whatever the length of its text (section 2.12), so the block size limits
no text.  These are worst-case bounds: a value below 2^31 takes the same humber as with 32-bit
digits, so typical nodes do not grow.

**The fan-out is by bytes** (`headers/diskformat.h`; how the trees are
balanced is in `docs/algorithms.md` section 3): a crum has too many sons
when their packed size exceeds `SONSPAYLOAD`, the largest node less its
header (1,930 bytes).  A disk pointer not yet assigned -- it is assigned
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
`xu_fail(XU_ELIMIT)`, an internal error since the request has changed
something (`docs/protocol.md` section 3); the per-request checkpoint keeps the file as it was.  The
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
whose apex record is `xu.alloc.granfroot` or `xu.alloc.spanfroot`, which the next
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
(`diskflush()`, a test operation).  The checkpoint between requests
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
   crums, and in `xu.alloc.granfroot` and `xu.alloc.spanfroot`);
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

Checkpoints happen between requests, when the request log's triggers say
(sections 2.10 and 2.13), after the replay at opening, and when a new
`enf.enf` has been initialized.  A clean exit (`diskexit()`, after QUIT;
the daemon stopped by SIGINT or SIGTERM) checkpoints what the log holds,
as does the daemon on SIGHUP and SIGTSTP (`docs/protocol.md` section 2);
closing the file writes nothing.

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
the reaper does -- is one `free()`.  The slab holds exactly that: for a
granfilade leaf a first pass over the packed node adds up the apex
records of its orgl crums and their inline nodes (`leafextra()` in
`src/corediskin.c`), and a leaf of text crums gets no room besides its
crums.  Crums that move to another node (a
split, a merge) keep their slab alive; crums made otherwise are on their
own (a `malloc()` block whose `HEADER` names no slab but its size), and so
is what a crum owns when it is not read with its node: an orgl
crum's apex record (`crumapexrecord()`), and an inline apex node in it
(`crumapexsetinline()`) that a checkpoint writes in place of a block.
A text crum owns nothing: it holds an extent (section
2.12), and its text is never in crum memory.  Built with AddressSanitizer every crum is on
its own, so ASan sees each one freed.  Request-scoped memory (`talloc()`
in `src/task.c`) is plain `malloc()` and is not counted.

`xu.crum.crumbytesinuse` counts the slabs (whole, while any crum in them lives)
and the apex records and inline nodes outside them.  During a request it only
grows: `ealloc()` never reaps, and beyond `memory.crum_max` (if set) the
request fails with `xu_fail(XU_ELIMIT)` -- an internal error once the request has
changed something, which the request log makes safe (the request is not
logged; the restart replays the ones before it).  After
each request, once it is durable, if crum memory exceeds
`memory.crum_budget`, `reaptobudget()` calls `grimlyreap()` until it is
within `memory.crum_low_water` percent of the budget (default 98) or
nothing more can be reaped.  The total time spent reaping hardly depends
on the low-water mark, but the length of one reap does (it frees the
budget times (100 - low water) percent): 98 keeps each pause short.
The reaper frees only unmodified crums (`isreapable()`), so reaping only
frees memory; crums the logged requests changed stay until a checkpoint,
and when they keep crum memory over the budget `dorequest()` checkpoints
and reaps again (section 2.13).  A write to `enf.enf` while the reaper
runs (or while a request runs) aborts (`xu.disk.diskwritesforbidden`, checked in
`diskwritehook()`).  The budget is thus the size of the cache kept
between requests, not a limit.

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
  `xu.crum.allcrums`, is kept for the consistency checks.)
* **The order is a clock**: descending into a node (`findleftson()`,
  `getleftson()`) sets its reference bit; the reaper's hand goes round
  the candidates, clears a set bit and passes on (a second chance), and
  frees the first node whose bit is clear.  A node that becomes a
  candidate joins just behind the hand.  Two laps without a node to free
  end the reap.  (Strict LRU would move a node on every descent.)
* **The test is O(1)** between requests: a node is freed if its owner is
  neither modified nor reserved.  Only while something is reserved
  (`xu.crum.reservnumber`, never between requests today) does the reaper also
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
they stay for a reaper that runs mid-request again (one that writes
modified crums between checkpoints, not scheduled: section 2.13).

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

### 2.10 Durability: the request log and the checkpoints

`dorequest()` (`src/xuerror.c`), which every front end calls (`be.c`,
`bed.c`, `xumain.c`, and `engine_test`), reads and runs a request, with
its reply collected in memory (`docs/protocol.md` section 2), and then:

1. if the request changed something (`xu_requestchanged()`: every change
   goes through `ivemodified()`, which counts it and marks every crum up
   to its apex -- a POOM apex's father is its orgl crum in the
   granfilade), makes it durable (`reqlogcommit()`, section 2.13):
   appends it to the request log and syncs the log, or, when a
   checkpoint is due or the request cannot be logged, makes a checkpoint
   (`checkpointenfilades()`: the appended content first, section 2.12,
   then the nodes, the space map, the segment table and the slot); only
   then does it write the reply to the client stream, so a reply means
   the change is durable;
2. releases the orgls the request pinned;
3. frees crum memory down to the budget (`reaptobudget()`, section 2.8),
   before the front end flushes the reply: the reaps are too short to be
   worth moving (`docs/history/storage.md` section 7, after the
   crum-budget table).  The reaper frees only unmodified crums, so if
   modified ones keep crum memory over the budget it checkpoints and
   reaps again (`reqlogmemory()`).

A request that fails in its read phase changes nothing (`dorequest()`
checks: an internal error if `xu_requestchanged()`); the crum memory it
read in is reaped like any other (`docs/protocol.md` section 3).  A
refused request that changed something is an internal error too.

A request that changes nothing writes nothing.  Nothing is written to
`enf.enf` while a request runs: `xu_runrequest()` sets
`xu.disk.diskwritesforbidden`, and `diskwritehook()` aborts a write then -- every
test runs with that check.  Between checkpoints the crums that the logged
requests changed stay modified in memory; `enfiladesmodified()` (the
apexes' flags) says whether there are any, and a checkpoint writes them
all.  Under `CHECK_DISK` each checkpoint also checks that no crum in
memory is left modified (`checknothingmodified()`).  A new `enf.enf` is
checkpointed at once (`initmagicktricks()`), and closing the file writes
nothing: a clean exit checkpoints first (`diskexit()`).

A request is never left half-done with its change in memory: an output
error does not `longjmp()` out of the handler (`xuputc()` leaves it in the
stream's error flag; the front end drops the client after the request),
and the daemon's `longjmp()` for a client gone while its request is read
happens before any change (if anything has changed there, it is an
internal error).  A request that fails after it has started changing
things is an internal error: it is not in the log, and the restart --
in-process (`enginerestart()`, `docs/protocol.md` section 3), or the next
process after an abort -- opens the last checkpoint and replays the log.

**Cost**: the sync of the log is nearly all of a changing request's wall
time -- one full sync, about 5 ms on the development machine (macOS on
APFS, `F_FULLFSYNC`; measured 2026-12-29), against the two of a
checkpoint and an insert's sync of its segment, 9 to 11 ms -- and the
checkpoints, every 10,000 changing requests at the most, add little
(section 2.11).

### 2.11 Production-size benchmarks

`tools/bench.py` measures the engine on databases of production size.

**How to run them.**  `tools/bench.py run` builds the timing backend for
each block size (`make DEBUG=none CHECK=none WORD_BITS=W BLOCKSIZE=N`),
runs the suite for each crum budget and appends the results to
`bench-results.json`; `tools/bench.py report FILE` prints them as Markdown.
Options choose the sizes, budgets and block sizes (`--sizes`,
`--budgets` in MB, `--blocks`), the build (`--word-bits 64`, the default,
or 32 for the small build; `--places N`, the digits of a tumbler), the long session's length (`--long-n`),
other settings (`--set memory.crum_low_water=90`), whether to keep the
syncs (`--sync`), and whether to profile each session with macOS's
`sample` (`--profile DIR`; `tools/profile.py` summarizes the reports, by
function, line and category of tumbler work, `docs/history/tumblers.md` (the TODO 71 study)); the whole default sweep (3 sizes, 4 budgets, 2 block
sizes) takes about five minutes.  `tools/bench.py concurrent` measures the
daemon with several clients at once (`--clients 1,4,16`, `--requests` each,
its syncs kept; `--daemon PATH` or `--build-dir TREE` to measure another
build, such as a worktree of the previous commit), in well under a
minute.  `tools/bench.py relation` times SHOWRELATIONOF2VERSIONS of
fragmented versions of N pieces (`--pieces 1000,4000,16000`;
`--backend PATH` or `--build-dir TREE` as for `concurrent`).  The docstring of the script describes the workloads in full.  Re-run them after each change to allocation or layout,
and replace the tables below; the series of earlier results is in
`docs/history/storage.md` sections 7, 13.2, 15, 17, 18, 19 and 20.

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
stretches (`# layout`), the shape of the trees in memory (`# trees`) and the
sizes of the tumblers their crums hold (`# tumblers`: significant digits
by tree, field and level; `tools/tumblersizes.py` summarizes them), the
bytes of the nodes in memory as they are packed (`# nodebytes`: by tree,
son and field, with the nodes by how full they are; `tools/nodebytes.py`),
and for each request type the work its requests did (`# work`: the
edits' `whereoncrum()` calls, sons visited by `setwispnd()` and
`sonsbytes()`, displacements shifted, crums split, sliced and merged)
(`src/stats.c`; the counters are always compiled, and with no file cost a
test per request).  The measurement build (`make MEASURE=1`;
`tools/bench.py run --measure DIR`) adds the tumbler operations by call
site, with the digits they handle; `tools/editwork.py` summarizes them
(`docs/history/algorithms.md` section 5).  Its timings are not the
engine's.  Two columns, `ckpts` and `logged`, say whether the
request was checkpointed or logged, and the summary counts both;
`tools/bench.py` reports checkpoints, syncs and wall time per changing
request from them.  `disk.unsafe_nosync = true` skips the syncs: they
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

**The current figures** (2027-01-01, commit 85c1b48, after the I-side
walks made relative to the node, TODO 70; macOS on Apple silicon,
APFS; the ordinary build (the default, `DEBUG=none CHECK=none`, `-O1 -g`),
low-water mark 98, the request log's default triggers; `tools/bench.py
run --sizes small,medium,long --budgets 3,64 --blocks
1024,2048,4096,8192`).  With 128 MB, the default budget, every figure is
that of 64 MB: nothing is reaped.  "ckpts" is the number of checkpoints
in the session, the one at its end included; "writes/ckpt" the blocks
they wrote, divided among them.  At 2 KB, the default block size:

| workload | budget | requests | ckpts | CPU s | reaps (longest) | p99 ms | block reads | writes/ckpt | peak crums MB | RSS MB | `enf.enf` MB | segments MB |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| medium load | 64 MB | 35,201 | 5 | 1.2 | 0 | 0.05 | 0 | 152 | 14.8 | 24.5 | 1.6 | 16.4 |
| medium edit | 64 MB | 11,294 | 1 | 0.3 | 0 | 0.09 | 447 | 823 | 20.0 | 30.6 | 2.9 | 16.6 |
| medium read-hot | 64 MB | 21,626 | 0 | 0.3 | 0 | 0.01 | 330 | -- | 7.2 | 11.9 | 1.6 | 16.4 |
| medium read-cold | 64 MB | 22,001 | 0 | 0.3 | 0 | 0.01 | 330 | -- | 7.8 | 12.6 | 1.6 | 16.4 |
| medium links | 64 MB | 6,121 | 0 | 0.1 | 0 | 0.04 | 562 | -- | 15.2 | 21.2 | 1.6 | 16.4 |
| long | 64 MB | 16,003 | 3 | 0.3 | 0 | 0.05 | 0 | 80 | 8.2 | 14.7 | 0.5 | 0.3 |
| medium load | 3 MB | 35,201 | 32 | 1.3 | 12,337 (1.5 ms) | 0.06 | 1,448 | 130 | 3.3 | 16.0 | 1.4 | 16.4 |
| medium edit | 3 MB | 11,294 | 126 | 0.5 | 16,335 (1.6 ms) | 0.84 | 7,346 | 122 | 3.9 | 13.2 | 2.3 | 16.6 |
| medium read-cold | 3 MB | 22,001 | 0 | 0.4 | 27,735 (0.0 ms) | 0.03 | 3,483 | -- | 3.0 | 8.4 | 1.4 | 16.4 |
| long | 3 MB | 16,003 | 50 | 0.3 | 2,399 (1.3 ms) | 0.05 | 9 | 79 | 3.1 | 13.6 | 0.6 | 0.3 |

**At each block size** (the same runs):

| | 1 KB | 2 KB | 4 KB | 8 KB |
|---|---|---|---|---|
| medium load, CPU s (64 MB) | 1.1 | 1.2 | 1.2 | 1.4 |
| medium edit, CPU s / p99 ms (64 MB) | 0.3 / 0.05 | 0.3 / 0.09 | 0.4 / 0.14 | 0.6 / 0.38 |
| medium read-hot, CPU s (64 MB / 3 MB) | 0.3 / 0.3 | 0.3 / 0.3 | 0.3 / 0.4 | 0.3 / 0.4 |
| long, CPU s (64 MB / 3 MB) | 0.2 / 0.2 | 0.3 / 0.3 | 0.3 / 0.4 | 0.4 / 0.6 |
| long, 3 MB: block reads, `enf.enf` MB | 1,276, 0.7 | 9, 0.6 | 0, 0.6 | 0, 0.7 |
| medium edit, 3 MB: checkpoints, block reads | 79, 11,292 | 126, 7,346 | 218, 3,512 | 385, 115 |
| medium read-cold, block reads (3 MB / 64 MB) | 7,479 / 671 | 3,483 / 330 | 154 / 154 | 76 / 76 |
| medium edit, 64 MB: blocks written by its checkpoint | 1780 | 823 | 406 | 214 |
| `enf.enf` after the medium edits, MB (64 MB) | 3.0 | 2.9 | 2.8 | 2.9 |
| peak RSS, medium edit, MB (64 MB / 3 MB) | 30.4 / 11.4 | 30.6 / 13.2 | 31.3 / 12.2 | 32.3 / 16.3 |
| medium edit, 3 MB: 4 KB pages / KB written per checkpoint | 183.5 / 243 | 111.6 / 246 | 65.6 / 262 | 35.7 / 285 |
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
budget too (0.6 MB at 2 KB with 3 MB).  2 KB stays the default (decided with
the user, 2027-01-01): 4 KB, one block per page of most file systems and
SSDs, reads 7 to 20 times fewer blocks when memory is short and costs
the same in the load and the reads, but 30 to 45% more CPU in the edits,
whose walks in V grow with the fan-out (request time, best of two runs:
the medium edit 0.33 s against 0.23, long 0.21 against 0.16).
The small build (`WORD_BITS=32`, 2 KB blocks; 2027-01-01, commit
e086d62, `--word-bits 32 --blocks 2048`) holds the same tumblers (32-bit digits,
20 places) and so takes the same crum memory as the ordinary build --
peak crums with 64 MB 14.7 MB (medium load), 19.9 (edit), 7.2
(read-hot), 7.7 (read-cold), 15.1 (links), 8.2 (long) -- and about the
same CPU (medium edit 0.35 s, load 1.41); what remains of it is its
32-bit `INT` and block numbers and digits below 2^31.

* **Syncs and wall time** (with the syncs, `--sync --sizes small,long
  --long-n 2000 --budgets 128`, and the same with
  `--set log.checkpoint_requests=1`, a checkpoint per changing request as
  before the log): one sync per changing request instead of 2.57 to 3.00
  (two for the checkpoint, one more for an insert's segment), and 5.3 to
  6.2 ms of wall time per changing request instead of 9.9 to 11.4 ms; the
  small load took 8.9 s instead of 18.8, the small edit 4.9 s instead of
  8.4, the long session (4,000 requests) 12.4 s instead of 22.7.  The sync
  of the log is nearly all that is left for one client; with several,
  group commit shares it (next).
* **Concurrent clients** (`tools/bench.py concurrent --clients 1,4,16
  --requests 200 --docs 2`, the daemon's timing build with its syncs, each
  client running the `edit` mix on its own two documents in a closed loop;
  2026-12-30, commit 10a1895 against 21f6d13, two runs each, back to back;
  macOS, APFS): with group commit the daemon did 215 to 238 requests/s
  with 1 client, 380 to 440 with 4 and 980 to 1,060 with 16, against 180
  to 235 whatever the number of clients before, when every changing
  request cost a sync (about 5 ms).  Log syncs per changing request: 1.0,
  0.57 and 0.15 (6.7 changes a sync); median latency with 16 clients
  13 to 14 ms instead of 67 to 73, p99 31 to 194 ms (macOS's occasional
  sync stalls, 100 to 750 ms, show in both).  The figures vary by 20 to
  30% between runs.
* **SHOWRELATIONOF2VERSIONS of fragmented versions** (`tools/bench.py
  relation` and its setup, 2026-12-31, commits c72dd0f and 9a6d56b
  against master 2104b80; one-byte
  pieces, run time of the request): with N = 1,000, 4,000 and 16,000
  pieces, D with S (N pairs) took 2.0, 8.6 and 37 ms (33, 481 and 7,810
  before), D with its version (one pair) 1.6, 6.9 and 32 ms (96, 1,520
  and 31,279), D with the edited version (N/2 pairs) 2.3, 9.8 and 45 ms
  (164, 2,637 and 50,685): linear in N where it was quadratic
  (`docs/algorithms.md` 5.9).  Setting the documents up, COPY of the N
  spans took 37, 122 and 538 ms (47, 485 and 6,426 before) and
  CREATENEWVERSION of D 23, 107 and 504 ms (48, 537 and 7,193): one
  recombine per request instead of one per piece (`docs/algorithms.md`
  3.3), and the retrievals' contexts sorted once (5.1).
* **Checkpoints are rare**: with 64 MB a whole workload makes one to five
  (the count trigger every 10,000 changing requests and the one at
  exit), each writing every node the workload changed -- 100 to 850
  blocks -- instead of 4 to 6 per request.  With 3 MB the memory trigger
  checkpoints whenever modified crums fill the budget: every 40 (the
  medium edit) to 525 (the medium load) changing requests.
* **CPU**: the medium load and edit take 1.9 and 0.8 s instead of 3.3 and
  1.5, the long session 1.3 s instead of 2.0 (no checkpoint per request;
  recombine looks only at what the request changed, `crumchanged()`,
  although crums stay modified until a checkpoint).
* **The content is in the segments**: 16.4 MB of text after the medium
  load, and `enf.enf` holds only the trees, 1.6 MB (1.2 MB with a
  checkpoint per request: the last checkpoint writes every node changed
  since the one before to fresh blocks, and the old copies are freed only
  once it is durable, so the file's tail, where the new ones go, cannot be
  cut until the next).  A granfilade leaf holds about 20 extents and orgl
  crums, and the reads are of the trees, not of text: 331 block reads for
  22,000 retrievals.
* **Crum memory** is the trees, chiefly the POOMs: 11 to 30 MB in the
  ordinary build, 7 to 18 MB in the small one, the same as with a
  checkpoint per request -- modified crums are as large as written ones --
  so nothing is reaped at 64 MB; with 3 MB every workload reaps, at most
  2 ms at a time (a reap often follows a checkpoint for memory, which
  makes many nodes reapable at once).  The long session is one document
  whose POOM of 16,000 pieces is all its memory: with 3 MB it reads its
  POOM back again and again (86,239 blocks; 36,107 in the small build), and
  its `enf.enf` is 3.5 MB, the old copies of the checkpoints' many nodes
  freed only after each.
* **`enf.enf`** after the edits is about twice as large as after the load
  (2.9 MB): the edits' versions and links add POOMs and spanfilade
  entries; the segments grow only by the text inserted.
* **The trees**: the granfilade and spanfilade are 3 levels high; the
  long session's POOM is 3 levels high, the medium documents' POOMs 1 to 3
  (most inline in their orgl crums).
* **Peak RSS with a 3 MB budget** is 9 to 21 MB at 2 KB, several times crum
  memory: slabs of many sizes, freed and read back as the reaper churns,
  fragment the heap (`docs/NOTES.md` note 8).

**Large-scale tests.**  `make large` (`tools/large.py`, not part of `make
check`) runs scenarios of several gigabytes and many documents on the
timing build, without the syncs: imports by clone of a sparse file of 16
GiB (four segment ranges) into a new document and into the middle of
another, with retrievals, a version, a link, a transclusion and
FINDDOCSCONTAINING across the segment boundaries, then a kill and the log
replayed (A); an import by copy of 4 GiB (B); uploads of 4 GiB through the
daemon, and one byte over `upload.max` refused (C); 100,000 documents of
512 bytes, a version of every tenth and a link per ten, all in the request
log, killed and replayed -- at a quarter of the size, at the whole with a
crum budget of 4 GB (nothing checkpointed for memory) and with the default
budget (D); 10,000 versions of one document, compared with it, and a chain
of versions of versions to the tumbler's limit (E); 100,000 inserts of 40
bytes into one document, each retrieved (F); the small build's limit, a
document of 2^31 - 2 bytes (G); and retrievals of more than 2 GiB from one
extent through the daemon and `backend` (H).  Every reply is checked, and the content byte for byte at
markers placed either side of every boundary.  `TIER=small` (4 GiB files,
20,000 documents) runs in a minute; `make large-linux` runs it with gcc in
the Linux container, where the file system cannot clone and imports are
copied.  Pass/fail bounds, about three times the figures below, catch
scaling regressions; the tool's docstring lists them.

The current figures (2026-12-31, commit 9fcfa41; macOS on Apple silicon,
APFS; the medium tier):

| scenario | requests | time | peak crums MB | `enf.enf` MB | segments | other |
|---|---|---|---|---|---|---|
| A import by clone, 16 GiB | 156 | 0.5 ms per import | 0.04 | 0.02 | 34.4 GB, 0.4 MB on disk | reopen with replay 0.7 ms |
| B import by copy, 4 GiB | 28 | 0.86 s (0.21 s/GiB) | 0.01 | 0.02 | 4.3 GB | |
| C uploads, 4 GiB | 28 | 1.2 s each (0.29 s/GiB) | 0.02 | 0.02 | 8.6 GB | over `upload.max`: refused in 0.5 s |
| D 25,000 documents | 117,502 | 33 us per request | 125 | 5.8 | 12.8 MB | replay 46 us per record (57,489) |
| D 100,000 documents | 470,002 | 37 us per request | 500 | 24.1 | 51.3 MB | replay 54 us per record (229,987): 12.5 s |
| D 100,000, budget 128 MB | 470,002 | 43 us per request | 150 | 30.4 | 51.3 MB | 9 checkpoints forced by memory |
| E 10,000 versions | 70,023 | 24 us per request | 62 | 3.8 | 61 KB | chain refused at depth 6 (code 2) |
| F 100,000 inserts | 200,003 | 82 us per request first, 163 last | 131 | 16.2 | 4 MB | peak RSS 444 MB |

* **Size costs nothing per byte**: a clone, an IMPORT into the middle of
  a document, retrievals across segment boundaries, versions, links and
  transclusions of content beyond 2^32 all take what they take for a few
  bytes; the trees hold one entry per segment the content is in.  A copy
  or an upload is bound by the disk: 0.2 to 0.3 s per GiB here, 0.6 and
  1.2 s in the Linux container.
* **Crum memory per document** is about 5 KB for a document of 512 bytes
  with its share of versions and links (orgl, POOM, granfilade and
  spanfilade entries), so 100,000 documents need 500 MB of crums; with
  the default budget of 128 MB the modified crums fill it and memory
  forces a checkpoint whenever they do (9 in 470,000 requests), and
  little is left in the log.
* **Replay** costs about 1.5 times the request did (46 to 54 us per
  record, against 33 to 37 per request including the read-only ones),
  and grows by a sixth from 25,000 to 100,000 documents: 12.5 s for
  230,000 records.
* **The long session** slows down as its one POOM grows, from 82 to
  163 us per request over 100,000 inserts (200,000 pieces): roughly
  logarithmic, nothing quadratic.
* **Retrievals of more than 2 GiB** (H; commit 959f5fb): 2^31 - 1 and
  2^31 + 16 bytes through the daemon and through `backend`, in about 40 s
  each with the check of the whole reply.  Reads and writes go to the
  kernel in pieces of at most `IOMAX` (1 GiB, `headers/common.h`): macOS
  refuses a count above INT_MAX.  A reply is held whole in memory
  (streamed replies are not built: `docs/design/large-data.md` section 4).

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

**Opening** (`segopen()`) reads the table and checks every segment's file
against it (a missing or short file means the store is damaged: stop).
Once the request log is replayed (section 2.13), `segreplayed()` cuts the
active segment to its length -- the appends of requests that were never
answered -- and removes the segment files no segment names (a segment
started by such a request, an import's own file); not before, since a
logged import's bytes lie past the committed length or in a file no
checkpoint names.  An extent read
from a node must lie within a segment's bytes (`segextentvalid()`).

**Reading**: `context2vtext()` reads an extent's bytes with `pread()`,
through the operating system's page cache (`segread()`), into the
request's memory.

**Imports** (IMPORT, IMPORTDOCUMENT and `backend -i FILE`;
`docs/protocol.md`) take a whole file as one text item, without its bytes
passing through a request, and **uploads** (UPLOAD, UPLOADDOCUMENT) a
request's body, which has arrived in a staging file,
`enf.seg/upload.<connection>`; so neither is bounded by `MAXREQUESTSIZE`:
only by the document's I-addresses and V-positions (`XU_INT_MAX` - 1 bytes in a new
document, whose content starts at 1.1: 2^31 - 2 in the small build).  In the request's read phase the file's bytes go into the
segment files where no checkpoint names them (`segimport()`,
`src/segment.c`; `src/import.c`): a file smaller than `import.append_max`
(500 MiB) is appended to the active segment, past its length, if it fits
in the room left there; any other is **cloned** -- `fclonefileat()` on
APFS, `FICLONE` on Linux: the clone shares the file's blocks,
copy-on-write, so later changes to the file never reach it -- or, where
the file system cannot (another device, no clones), **copied**, into a
new file for the segments after the active one -- an upload's staging
file is instead **renamed** to be that file.  A failure there -- the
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
as an orphan, as is an upload's staging file.  An import that is logged
rather than checkpointed (section 2.13) has its bytes synced before its
record, and a crash after the record leaves them where the replay takes
them.

**Crash injection** (section 4): every append, clone or copy of an
import, sync of a segment file and of a directory, and the full sync of
a logged import's bytes before its record (section 2.13), is a crash point
(`segwritehook()`, `segwritelimit`).

### 2.13 The request log

A changing request is made durable by a record in the request log,
`enf.log` beside `enf.enf` (`src/reqlog.c`, `headers/reqlog.h`), synced
before its reply is sent; a checkpoint comes only now and then, and
opening the store replays the records the last checkpoint does not
include.

**Group commit**: the daemon syncs the log once per round of requests
(`docs/protocol.md` section 2).  A round runs at most one whole request
per connection; each changing one is appended unsynced
(`reqlogdefersync()`), then one sync (`reqlogsync()`) makes them all
durable, and only then are the round's replies written.  A checkpoint
inside a round (a trigger, memory) includes the
records appended before it.  A crash between the appends and the sync can
leave any of the round's records torn or missing, in any order, since
their writes reach the disk in no set order; replay stops at the first
that is short or fails its checksum, so it loses or replays only requests
whose replies were never sent.  `backend`, with one client, syncs each
record (a round of one).  There is no commit delay: under load the
requests that arrive while a round runs and syncs make up the next.

**The file**: a header of four little-endian 32-bit fields -- the magic
number "XULG", the log's format (2), `ENFFORMAT` and the FEBE protocol
(2) -- then the records.  A record is a 32-bit length (of the whole
record), a 64-bit sequence number, the connection (32 bits), a byte of
flags (`LOGOPENVERSION`: an OPEN that made a version; `LOGIMPORT`: an
import), a byte saying whether there is a base address; the account and,
if any, the base address the request ran with, as packed tumblers (as in
a node); for an import, the 64-bit stream address and length of its
bytes; a 32-bit length and the request's bytes as the client framed them
(without the "LENGTH:" prefix, and without an upload's body); and an
FNV-1a 64 checksum of the bytes before it.
Sequence numbers go up by one per record and never restart.

**What is logged**: every request that changed something and succeeded
(`reqlogcommit()`, from `dorequest()`).  Read-only requests change
nothing, a failed one fails before it changes anything (or is an
internal error), and
an OPEN is logged only when it made a new version: its bert entry is not
persistent.  XACCOUNT and BASE change only the session; each record
carries the account and base its request ran with instead.

**Imports and uploads** (IMPORT, IMPORTDOCUMENT, UPLOAD, UPLOADDOCUMENT)
are logged by where their bytes are: the file or the body is not in the
request, and may have changed or gone by a replay, but its bytes are in
the segment files already (section 2.12), past the active segment's
committed length or in a file of their own.  `importtextgr()` records
their stream address and length (`reqlogimport()`), and before the record
is written `segimportsync()` makes them durable -- the file they are in,
any other segment file with new bytes, the names of new files and
directories -- through the drive's cache (`F_FULLFSYNC` on macOS), since
the record must not reach the disk before them.  An import thus costs a
full sync of its bytes besides the log's (in the daemon, its own: group
commit shares the log's sync, not this one).  Its replay opens no file
and reads no body: `importopen()` and `uploadopen()` take the record's
length, and `importstore()` re-attaches the bytes (`segreattach()`) --
which must be where the import put them, the replay having brought the
segments to the same state: appended at the active segment's length, or
in the file after the active segment -- and the request goes on as it
did, sealing segments and adding the table's records
(`segimportcommit()`).  A record whose bytes are not there (the file
missing or short) means the store is damaged: they were durable before
the record was written; the backend stops (`gerror()`).

**Checkpoints instead of a record**: the request is checkpointed rather
than logged when a checkpoint is due anyway -- it is the
`log.checkpoint_requests`th changing request since the last checkpoint
(default 10,000), or its record would take the log past
`log.checkpoint_bytes` (64 MiB) -- or when it must be: it is longer than
`log.record_max` (1 MiB; its text would be written twice, into the log
and into a segment), `backend -i` or a
request of xumain (neither is a FEBE request).  Between requests,
`backend` and the daemon checkpoint after `log.checkpoint_idle` seconds
(5) without a request (`reqlogidle()`), the daemon when its last client
has gone, both at a clean exit, and `dorequest()` when modified crums
keep crum memory over its budget (`reqlogmemory()`; the reaper frees
only unmodified crums).  The defaults were chosen from the benchmarks
(section 2.11): a checkpoint costs two full syncs, about 9 ms, so at
10,000 requests it adds next to nothing to each, and replaying 10,000
requests takes a few seconds.

**The slot** records the sequence number of the last logged request a
checkpoint includes (section 2.3).  Once the checkpoint is durable the
log is cut back to its header, without a sync: the next record's sync
makes the cut durable too, and if a crash brings old records back their
numbers are at most the slot's, and they are skipped.

**Recovery** (`reqlogopen()`, the end of `initmagicktricks()`): the
store is opened at its last checkpoint and the records after the slot's
number are replayed in order, through the
request handlers, in **replay mode**: no reply (the output goes to
`/dev/null`), no checkpoint per request (only for memory, as in
`dorequest()`), and no bert: every document counts as open
(`checkforopen()`), an OPEN in the log makes its version (its flag says
it did; COPYIF decided that from bert, which is gone after a crash), a
CLOSE does nothing.  The task runs with the record's account and base
(`isthisusersdocument()` asks the account of the request being run).
Each replayed request must succeed and change something; otherwise, as
for a gap in the numbers, the backend stops (`gerror()`).  A record that
is short or has a bad checksum ends the log: it was being appended when
the process died, its sync had not returned, so its request was never
answered, and it is dropped.  An insert's text is written to the segment
again by its replay, at the same stream addresses (the appends are
deterministic), and an import's bytes are taken where they are (above).
Then what lies beyond the segments -- the active segment past its
length, files no segment names: the bytes of requests never answered --
is cut off or removed (`segreplayed()`, section 2.12), a checkpoint is
made, and the log is cut back to its header.

**Determinism**: a replay must do exactly what the requests did: the
addresses it allocates, the segments' appends, the trees' shapes may not
depend on pointer values, uninitialized memory or what the reaper has
freed.  `make check` runs the edit, version, link and operation scenarios
again with the whole session in the log and every restart a crash
(`XU_TEST_RESTART=kill`), so that every check after a restart is of what
the replay rebuilt, and `engine-log.txt` replays sessions into an empty
store (section 4).

**Versions**: the log holds protocol bytes, so it is replayed only by a
backend of the same log format, `ENFFORMAT` and protocol.  A log of
another version with records still to replay stops the backend with a
message (run that version to checkpoint them); an empty one, or one
whose records the last checkpoint includes, is started afresh.  A clean
exit always leaves nothing to replay.  xumain cannot replay (its request
handlers prompt for their arguments): it refuses a store with records to
replay; run `backend` on it first.

**Crash injection**: each append has three crash points
(`logwritelimit`, as `segwritelimit`; the setting `test.log_write_limit`
for the servers): before it, after half of the record (a torn record) and
after the whole record; each sync has two, before and after it (section
4).

**Not built**: letting the reaper write modified crums to fresh blocks
between checkpoints, so that memory never forces a checkpoint (not
scheduled).

### 2.14 Backups

A consistent copy of a store is one checkpoint: its slot, the blocks it
names (the nodes, the space map, the segment table) and the bytes of the
segment files its segments use -- the sealed segments, which never
change, and the active segment up to its committed length
(`src/backup.c`).  A backup starts between requests with a checkpoint
(`reqlogcheckpointnow()`), and takes note of it: the slot as on disk, the
blocks in use (`diskinusecopy()`) and the segment files with the bytes
of each that the segments use (`segfileranges()`).  Then it copies, in
steps, while requests go on; nothing it reads is written meanwhile:

* a committed block is never written (section 2.7), and the blocks of
  the noted checkpoint that later checkpoints free -- dead nodes, old map
  and table blocks -- are **pinned**: `diskfree()` leaves them in use
  (`backupdefer()`), so they are not reused, until the backup ends and
  frees them.  The pin is in memory only;
* sealed segments never change, and the active segment's file only
  grows past the committed length (a cut, by an abandoned import or at
  opening, goes back to a later checkpoint's length, never below).

**The copy** is a store directory: `enf.enf` with the checkpoint's
blocks at their block numbers and holes between (a sparse file where the
file system has them), its slot in its place and the other slot empty;
`enf.seg/` with the files, each **cloned** where the file system can
(`segclonefile()`, as for imports, section 2.12) and cut to the bytes
the checkpoint uses, otherwise **copied**; no request log (the checkpoint
includes every request answered before the backup started); and
`backup.manifest`, a text file: the manifest's version, the store id, the
format, digit width, tumbler places and block size, the checkpoint's
number and high-water mark, a line per segment file (its number, its
length, `sealed` or `active`) and `end`.  An **incremental** backup is
given an earlier one (PREV) of the same store (its manifest's store id;
a restored store has a new one, below):
each file sealed both there and here, with the same length, is
**hard-linked** to PREV's (or cloned or copied if the link fails: another
device).  Every backup directory is a complete store on its own; a
sealed file is never written again, so sharing it is safe -- the active
segment's file, which a store restored from a backup appends to, is
never shared.

**Commit**: the copy is made in `DEST.partial`; the blocks and the files
are synced as they are written, then `enf.enf` is cut to its high-water
mark and synced, the manifest written and synced, `enf.seg/` synced; the
slot, marked `SLOTBACKUPCOPY` (its checksum recomputed), is written last
and synced; then the directory is synced and renamed
to `DEST`, and the rename synced.  So a copy cut off anywhere has no valid
slot (opening refuses it) or still has the `.partial` name, and is never
taken for a backup.  A failure (a full disk, an unreadable file) is
reported to stderr and removes the partial copy (only the names a backup
makes: an unexpected file keeps the directory); the live store is only
read, so it is not affected.  A restart in-process (`enginerestart()`) or a
stop of the daemon abandons a backup (its partial copy removed); a crash
of the process leaves the partial copy, removed by the daemon's next
backup.

**Steps**: `backupstep()` copies about `backup.step_bytes` bytes (8 MiB;
a clone or a link counts as a block) and returns.  The daemon runs one
step after each round of requests (`docs/protocol.md` section 2), and
does not wait in `poll()` while a backup runs, so clients are served
between steps; `backend -b` runs the steps one after another.

**Starting one**: `backend -b DEST [-p PREV]` backs up a store no other
process has open (it takes the flock, opening and replaying the store as
any program does); the daemon on SIGUSR1, into `backup.directory`,
naming the backup `YYYYMMDDTHHMMSSZ-N` (the time in UTC and the
checkpoint's number) and taking as PREV the complete backup there of the
same store with the latest checkpoint (a store's checkpoint numbers only
grow); it first removes the
`*.partial` directories there.  A second SIGUSR1 while a backup runs is
ignored.  Old backups are never deleted: rotating them is the operator's
job.

**Verifying** (`backend -V DIR`, `backupverify()`) opens the copy where
it lies and writes nothing (`diskreadonly()`, `segreadtable()`: no
replay, no cut of the active segment, no orphans removed, no log made):
the manifest must be complete and of this build; the slot must be marked
as a backup's and be the manifest's checkpoint of the manifest's store, `enf.enf` as long as its
high-water mark; the space map and the segment table are read back and
checked (`checkspacemap()`, `checksegtable()`), every tree on disk is
swept (`sweepdisk()`: every node in a block of the map, none shared, no
block of the map unreached, every extent within the segments), and the
segment files must be those the segments use, each of the length the
manifest gives.  It prints `OK` or what is wrong (exit status 0 or 1); a
damaged `enf.enf` may stop it as opening would (`gerror()`).  Segment
bytes are not checksummed (TODO 44, verification).

**Restoring** is copying a backup directory into place and starting a
program there: it opens the checkpoint, sees the slot's mark and gives the
store a **new id**, with a checkpoint at once (`diskrestored()`; it says
so on stderr), makes a new request log, and goes on.  The new id is what
keeps backups right: from the restore on, the store's history differs
from the original's, whose later backups have segment files of the same
numbers and lengths with other bytes in them, and with the old id a
backup of the restored store could hard-link one.  So a restored store's
first backup is a full one.  It keeps its **node** (section 2.3): the
node is in the slot the backup copies, and every address in the store is
under it.  A store copied by hand (while no program
has it open) keeps its id: back such copies up into different
directories.

**Crash injection** (section 4): every write, link, clone, sync and
rename of a backup is a crash point (`backupwritelimit`,
`test.backup_write_limit`); `test.backup_fault` makes one fail as on a
full disk, and `test.backup_copy` copies instead of cloning.

## 3. Why it is this way

The design and how it was reached are in `docs/history/storage.md`
(sections 3 and 5); the reasons that still matter:

* **Crash safety makes failing fast affordable.**  A failure at any
  point -- an internal error, a crash, a power failure -- loses at most
  the work since the last checkpoint and the logged requests, and the
  file always opens to exactly that state.  So after an internal error
  the server discards everything in memory and opens the store again
  (in-process, keeping its connections: `docs/protocol.md` section 3)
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
  since each one flushes the drive's cache: the request log (one sync per
  changing request instead of two or three, section 2.13) and group
  commit (one per round of the daemon's requests) are the main lever for
  both wall time and wear.
  Contiguous allocation (TODO 37) would halve the pages at 1 KB but costs
  free space without a cleaner.  Torn writes need nothing new: blocks go
  to fresh places, and the slot has a checksum and is written after a
  sync.
* **The log holds requests, not pages.**  A record is the request as the
  client sent it, a few dozen bytes more than its text, and a replay runs
  it again; the trees stay copy-on-write, written only by checkpoints,
  each of which is consistent on its own.  A log of the changed blocks
  would write each block twice and still need the checkpoints.  The price
  is that replay must be deterministic (section 2.13), and that the log
  is in the protocol's format (a new version replays only its own).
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
opens the file again.  (`engine_test` makes a checkpoint for every
changing request unless a scenario sets `log.checkpoint_requests`, so
that each request's checkpoint can be cut.)
`tests/unit/data/engine-crash.txt` runs one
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

The request log has its own crash points (section 2.13): before each
append, after half of the record, after all of it and after its sync,
cut by `logcrash N REQUESTS`; `kill` ends a process as a crash after its
last reply would, with no checkpoint.  `tests/unit/data/engine-log.txt`
cuts every step of an append after a logged request -- the store must
open with the first request replayed and the second one there exactly
when its whole record reached the file -- and every write of a
checkpoint that follows two logged requests (they are always replayed,
the third request is there exactly when the checkpoint completed); it
also replays every kind of changing request after a kill, twice in a
row, replays a session into an empty store (`dropstore`: `enf.enf` and
the segments removed, the log kept), with small segments too, checks
the triggers (`logged N`, `idle SECONDS`), that imports are logged and
replay right after their file changed or went (appended, in files of their
own, several, by a restart in-process), that an import cut off at every
step before its record is answered -- the syncs of its bytes, the
record's append -- is absent with its bytes cut off or its file removed,
and present from its whole record on, that a logged import whose bytes are
gone stops the replay, the account and base of each
record, and OPENs that make a version.  `make check` also replays the
edit, version, link and operation scenarios from the log (section 2.13,
Determinism), and the protocol tests (`tests/protocol/`) kill a real
`backend` and `backenddaemon` after their replies and check that the next
one replays the requests, and kill them at every point of a scripted
session, after each reply and during each request, checking that what
recovers is the state after the answered requests (or one more), never
anything between (`data/recover.txt`, uploads among the requests).

Backups have their own crash points (section 2.14): every write,
link, clone, sync and rename on the copy (`test.backup_write_limit`; `test.backup_fault`
makes the Nth fail as on a full disk).  `tests/unit/data/engine-backup.txt`
cuts every one of them in a full and in an incremental backup (with
`test.backup_copy`, so that the count does not depend on the file
system): the store reopens with its state, a later backup works, and the
destination either does not exist or verifies, with no `.partial` taken for
a backup (`crashed`); it fails each in turn (nothing left behind, the
store unaffected); and it checks that a copy made one block per step, with
deletes, inserts, rearrangements, versions and checkpoints between the
steps, reads back exactly its checkpoint (`enter`: a new process in the
copy) while the pinned blocks are not lost, that sealed files are linked,
that a restored store takes a new id, that a backup after logged imports
holds them (its checkpoint includes every logged request), and that a
restart in-process abandons a backup.  `tests/protocol/data/backup.txt` backs up a running
daemon on SIGUSR1 while other clients are served, links from the previous
backup, removes a stale `.partial`, and abandons a backup at SIGINT and
SIGTERM.

`tests/unit/data/engine-restart.txt` restarts the engine in-process
(`reload`: as after an internal error) after logged requests, which are
replayed with the session's opens kept, and injects internal errors
(`test.internal_error`, `test.internal_error_at`) into a request: at a
change (the first, a later one), once it is durable, after its reply and
at the first write of its checkpoint -- each answered with code 7 and the
store as the answered requests left it, or with its reply and the store
holding it -- and checks the limit (`restart.max`) and that without
restarts an internal error aborts.  Every restart frees all crum memory
(`crumfreeall()` checks that none is left), and `make sanitize` runs the
cases under AddressSanitizer.  `tests/protocol/data/restart.txt` does the
same against `backend` and the daemon: the other connections, their opens
and an upload arriving carry on.

When a change to the disk format changes the writes of a checkpoint,
regenerate `engine-crash.txt` (`tools/testgen/gen_engine_crash.py`,
`NMAX` and `NMAXSMALL` covering the new counts) so that every write of
each crashed checkpoint has a crash point, and add scenarios for what the
change can tear.

`engine.txt` checks the rest of the request cycle: the number of
checkpoints each request makes (`checkpoints N`: one per changing request
with `log.checkpoint_requests=1`, none for one that changes nothing), that a checkpoint writes no block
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
