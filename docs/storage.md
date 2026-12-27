# Storage: the disk file, crum memory and the migration plan

This document is for a programmer who is about to work on the disk store
(`enf.enf`) or on crum memory.  It describes how storage works today, the
design we are moving to, and the order in which we get there, with the
reasons for each choice.  The planned work itself is tracked in
`docs/TODO.md` (items 1, 2, 4, 28 and 29) and `docs/PLAN.md`; the
remaining bugs are in `docs/KNOWN_BUGS.md`.  How the enfilades themselves
work is in `docs/algorithms.md`; tumblers are in `docs/tumblers.md`.

Function and file names refer to the sources at the time of writing.
Where something is inferred rather than read in the code, the text says
so.

## 1. Vocabulary

* **Crum** -- a node of an enfilade (a B-tree-like tree, see
  `docs/algorithms.md`).  An *upper crum* (`typecuc`) has sons; a *bottom
  crum* (`typecbc`, `type2dcbc`) holds data: text or an orgl pointer in
  the granfilade, a mapping entry in a POOM or the spanfilade.
* **Apex** (*fullcrum*) -- the root crum of an enfilade.
* **Orgl** -- the POOM of one document, link, account or node, hanging
  from a bottom crum of the granfilade (`typegranorgl`), which holds its
  apex record.  The granfilade and spanfilade themselves are written to
  disk as if they were orgls; their apex records are in the checkpoint
  slot.
* **Node** -- the sons of one upper crum, as stored on disk: one node per
  block (TODO 36b).  An upper crum's `sonorigin` names its node's block; a
  crum whose sons are not in memory has `leftson == NULL` and a valid
  `sonorigin`.  (Until TODO 36b the packed sons were a **loaf**, and
  several loaves could share a block; the word survives in function and
  type names: `uniqueoutloaf()`, `inloaf()`, `typediskloafptr`.)
* **Apex record** -- an apex as its father records it (`typeapexrecord`):
  its height, wid, dsp and the block of its sons -- or, for a small POOM,
  its sons' node itself, **inline** (TODO 41).  An apex has no block of
  its own.
* **Block** -- the unit of I/O and allocation in `enf.enf`,
  `XU_BLOCKSIZE` bytes (2048 since TODO 37's measurements, 1024 before;
  `headers/diskformat.h`).
* **Disk pointer** (`typediskloafptr`) -- a block number.
* **Humber** -- the variable-length integer encoding used inside nodes
  (`src/tumbleari.c`).  It holds at most 32 bits.
* **Checkpoint** -- a consistent state of the whole store, named by one of
  the two checkpoint slots at the start of the file.

## 2. How storage works today

### 2.1 Configuration

Run-time settings live in `src/settings.c` (the table) and
`headers/settings.h`.  Each has a built-in default; `./xanadu.toml` (or
the file given with `-c FILE`) changes some, and `-o KEY=VALUE` options
(repeatable) change them again; `-o help` prints them all as TOML.  An
unknown key, a value of the wrong type or out of range stops the program.
The storage-related settings are `memory.crum_budget` (default 64,000,000
bytes; 3,000,000 until TODO 33), `memory.crum_low_water` (default 98;
50 until TODO 33) and `memory.crum_max` (default 0, no limit); see
section 2.8.  Two settings are for benchmarks (section 2.11):
`disk.unsafe_nosync` skips the syncs of each checkpoint, and `stats.file`
writes per-request counters.  Two are for tests: `test.max_sons` also splits
a crum with more sons than that, and `test.inline_bytes` lowers the size up
to which a POOM's apex node is inline (section 2.4).

Settings that change the format of `enf.enf` are compile-time, so that a
file can never be opened by a build that would misread it:
`XU_BLOCKSIZE` (`headers/diskformat.h`; `make BLOCKSIZE=N`), `PLACES` / `XU_TUMBLER_PLACES`
(digits per tumbler), `WORD_BITS` and `ADDRESS_BITS` (`headers/config.h`,
the Makefile).  The block size and the number of tumbler places are
recorded in every checkpoint slot and checked when the file is opened.
The word size does not change the format (the slots and the space-map
blocks use fixed-width fields, everything else is humbers), but with
`WORD_BITS=64` a value of 2^31 or more cannot be stored.

**Byte order** (TODO 16): the file is the same on every host.  The only
fixed-width binary fields are the checkpoint slot's header (section 2.3)
and the space-map block's header and an index block's children (section
2.7); they are little-endian, and their fields in `headers/coredisk.h` are
byte arrays, read and written only with `diskget16/32/64()`,
`diskput16/32/64()` and the signed `diskgeti32()` / `diskputi32()`, byte
by byte, so a field cannot be used without a conversion.  The slot is
decoded into a `typecheckpoint` (`readslot()`) and packed from one
(`slotpack()`, `src/diskalloc.c`).  The checksums are over the bytes as
they are on disk.  Everything else -- nodes, apex records, packed tumblers
-- is humbers, most significant byte first, and bytes (text, the leaves'
bitmaps).  Little-endian was chosen because it is what the file already was
on every host we use (arm64, x86-64, i386), so format 8 did not change; on
those hosts the conversions compile to plain loads and stores.  (Until
TODO 16 the slot and the map blocks were raw structures in host byte order;
a file from a host of the other order was refused, its magic number not
matching.)  Tested by the `bytes` operation of the disk unit tests
(scenario `map-byte-order`: the fields at their offsets) and by
`make check-be`, the whole suite on a big-endian s390x Linux in Docker,
emulated (slow; run when the disk format changes).

### 2.2 Layout of enf.enf

| Blocks | Contents |
|---|---|
| 0, 1 | checkpoint slots (`typecheckpointslot`, `headers/coredisk.h`) |
| 2 .. (`FIRSTDATABLOCK`) | one node per block, and the blocks of the space map |

Format 7 (TODO 36b) has no fixed area besides the slots.  The slot names
the root of the space map (section 2.7), a tree of map blocks
(`typespacemapblock`) with a bit for each block that holds a node.  Every
block below the slot's high-water mark that the map does not list, and
that is not a map block, is free.  Free blocks at the end of the file are
cut off after each checkpoint (`trimfile()`, section 2.7).  (Format 6
packed several loaves into a block and kept a 16-byte record per block in
the map; format 5 kept the map as a chain of blocks rewritten whole at
each checkpoint; format 4 and earlier had a free-block bitmap in blocks
2..51, which capped the file at about 400 MB, rewritten in place at each
checkpoint.)

The apexes of the granfilade and the spanfilade are recorded in the slot
itself, a POOM's apex in its orgl crum in the granfilade, and a small
POOM's apex node there too (section 2.4).
(The roots used to be loaves at fixed blocks, rewritten in place one after
the other, so a crash between the two left a new granfilade with an old
spanfilade; then apex loaves named by the slot, until TODO 36b.)

### 2.3 Checkpoint slots

A slot is a whole block of little-endian fields (section 2.1): a magic number (`ENFMAGIC`, "XUG1"), the format
(`ENFFORMAT` = 8), a 64-bit sequence number, the block size, the number of
tumbler places, the high-water mark, the space map's root block, its level
and the map's geometry (section 2.7), the number of bytes of root records
and an FNV-1a checksum of the fixed fields and the records
(`slotchecksum()` in `src/diskalloc.c`); then the apex records of the
granfilade and the spanfilade (`packroot()`: a byte, 0 if there is none
yet, else 1 and the record as `hputapex()` packs it).  With very long
tumblers and small blocks the two records might not fit; that is checked
before a checkpoint writes anything and refused as a limit
(`xu_fail(XU_ELIMIT)`).

`readcheckpoint()` reads both slots (`readslot()`).  A slot is valid if
its magic, format and checksum are right; the valid one with the higher
sequence number wins.  A file with no valid slot is refused (`gerror()`),
and so is one made with another block size or `PLACES`.  A new file is
made only when `enf.enf` does not exist (`initenffile()`); an existing
file is never re-initialized, because that would silently discard
everything in it.

`writecheckpoint()` writes slot number `sequence & 1`, so consecutive
checkpoints alternate between the slots and the previous checkpoint stays
intact while the next one is written.

Why two slots and a checksum: a crash can tear the write of a slot, or
the disk can reorder it.  With two slots, a torn new slot fails its
checksum and the old one is used.

### 2.4 Blocks and nodes

**One node per block** (TODO 36b): every block of a tree holds the sons
of one upper crum, packed by `packnode()` (`src/corediskout.c`):

    owner             kind byte: granfilade, spanfilade or document;
                      for a document, its address as a packed tumbler
    height            humber: the height of the sons
    enftype           humber: GRAN, POOM or SPAN
    numberofsons      humber
    for each son:
        cdsp          one packed tumbler per dimension (1 for GRAN, 2 otherwise)
        cwid          likewise
        upper son:    the block of its sons (a humber)
        bottom son:   GRAN: infotype, then text length and bytes,
                            or the orgl's apex record
                      POOM/SPAN: the homedoc tumbler

The rest of the block is zero.  A disk pointer is the block number; a
rewritten node always goes to a new block, so a block dies exactly when
its node is rewritten or deleted, and dead space goes with its block.

The **owner** (format 4) is computed when a node is written
(`crumowner()`: climb to the apex; a POOM's owner is the document whose
orgl crum is the apex's father, its address the sum of that crum's and its
ancestors' granfilade displacements); under `CHECK_DISK` every node read
is checked against its crum's owner (`checkblockowner()`), and the sweep
checks the owner of every block it reaches.

**An apex has no block of its own**: its father records it
(`typeapexrecord`, `headers/enf.h`) -- a POOM's apex in its orgl crum in
the granfilade, packed where the orgl's disk pointer used to be, as its
height, dsp and wid tumblers and the block of its sons (`hputapex()`,
`hgetapex()`); the granfilade's and the spanfilade's in the checkpoint slot
(`granfroot`, `spanfroot`, section 2.3).  So a document does not pay a
block for a single crum, and opening one reads nothing until its sons are
needed.  (Until TODO 36b an apex had a loaf of its own, `isapex` set,
which the orgl crum and the slot pointed at.)

**Small POOMs are inline** (TODO 41, format 8): a POOM apex's own node --
its sons, packed as `packnode()` packs a node but without the owner -- is
kept in the apex record in its orgl crum, in place of the son block, when
the record with the node takes at most `INLINEAPEXBYTES`
(`headers/diskformat.h`): a quarter of `SONSPAYLOAD`, 231 bytes with 1 KB
blocks, 1,000 with 4 KB.  On disk the record then ends with a 0 (no block
is 0), the node's length and the node (`hputapex()`, `hgetapex()`).  So a
document or link whose POOM is one small leaf -- most of them -- costs no
block, and a taller POOM whose apex node is small (a few sons) keeps that
node inline, a block less per document and a block less written by each
checkpoint that edits it.  The limit bounds what an orgl crum takes in its
granfilade leaf, which still holds at least four of them; an orgl crum
with its POOM inline fits a node whatever its address (a static
assertion).  The decision is made each time the apex node is written
(`uniqueoutloaf()`, `inlinenodesize()`): it is rewritten anyway, copy on
write, so a POOM moves into a block of its own when it grows and back
inline when it shrinks at no extra cost, and needs no hysteresis.  It is
counted as the fan-out counts (`sonsbytes()`: disk pointers at their
longest), so `packedsonsize()` knows the granfilade leaf's size before
anything is written.  The granfilade's and spanfilade's root records in
the slot are never inline.  The setting `test.inline_bytes` lowers the
limit for tests (1: never inline).  Measured with a limit of an eighth
too (section 2.11): nearly the same.

Limits: a node must fit any block, whatever the length of its owner:
`MAXNODEBYTES` = 933 bytes with 1 KB blocks and 16 tumbler places (the
block less the longest owner, `MAXBLOCKOWNERBYTES` = 91).  A text crum of
`GRANTEXTLENGTH` bytes (869, derived from the largest node, so it grows
with the block size; 863 with the loaf header, before TODO 36b) must fit
alone.

**The fan-out is by bytes** (TODO 36a; `headers/diskformat.h`,
`docs/algorithms.md` section 3.1): a crum has too many sons when their
packed size exceeds `SONSPAYLOAD`, the largest node less its header (926
bytes), counting each disk pointer at its longest since it is assigned
only when its crum is written.  Typical sons take 20 to 40 bytes, so a
1 KB block holds 25 to 45 of them, and a granfilade leaf holds as many
text and orgl crums as fit.  The size is computed when needed
(`sonsbytes()`), not kept in the crum, and before a checkpoint writes the
trees `fitsubtree()` splits every modified crum that has grown too big
without gaining a son (a width with one more digit, text appended), so
every node fits by construction; `CHECK_DISK` compares the computed size
with what was packed.  A split moves half of the sons' bytes to a new
brother; two brothers are merged only within a fill target of 75%
(`MERGEFILLPERCENT`), so that splits and merges do not alternate.  A
single son too big for a node (very long tumblers) is refused as a limit,
`xu_fail(XU_ELIMIT)`, which aborts the request since it has changed
something; the per-request checkpoint keeps the file as it was.  Until
TODO 36a the limits were counts -- 6 sons for an upper crum
(`MAXUCINLOAF`), 4 for a POOM or spanfilade leaf (`MAX2DBCINLOAF`), one
bottom crum per granfilade leaf (`MAXBCINLOAF`) -- and a loaf that did not
fit anyway was refused with `gerror()` (TODO 17).  The setting
`test.max_sons` (default 0, none) also splits a crum with more sons than
that; `make check` runs the engine tests a second time with 4, so that
their small documents build trees of several levels.  The effect on the
benchmarks is in section 2.11.

**Until TODO 36b** a block held several **loaves**: a 6-byte header
(version, loaf count), the owner, then loaves one after another, each with
a 3-byte length, found by walking the block (`findinsideloaf()`); a disk
pointer was a block and an inside number, `partialdiskalloc()`
(`src/multiloaf.c`) packed each loaf into a fresh block of its owner with
room, and the space map kept each block's loaf count, dead-loaf mask and
live bytes.  A block was freed only when all its loaves were dead, so one
live loaf kept a block of dead ones (`NEW-diskspace.c:space-leaks`), and a
large block filled with small loaves hit `MAXLOAVESPERBLOCK`
(`NEW-multiloaf.c:loaves-per-block`).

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
garbage exactly.  (The loaf refcounts that the original kept were removed
in format 3; they tracked the sharing of sons between the old and new copy
of a father, and both their bookkeeping and their freeing were buggy.)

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
unwritten (`diskfree()` -> `forgetdirtyblock()`).  (Until TODO 34
`writeloaf()` wrote the whole block again for every loaf packed into it.)

`writeenfilades()` frees every crum it writes (`loaffree()`,
`orglfree()`); it is used where everything is to be read back from disk
(`diskflush()`, a test operation).  The checkpoint at the end of a request
(section 2.10) writes the same way -- `checkpointenfilades()`,
`keepwritesubtree()` -- but keeps the crums in memory, unmodified, so that
the next request finds them cached; both share `writeapex()` and
`uniqueoutloaf()`.  Nothing else writes crums: the grim reaper used to
write modified crums out at any point in a request (section 2.8); since
TODO 2 it only frees crums that are already written.

### 2.6 Allocating space

`diskalloc()` (`src/diskalloc.c`) takes the lowest free block, or grows
the file by one.  Which blocks are in use is a bit per block below the
high-water mark, in memory only (built from the space map at opening), so
there is no size limit but the device's (and 2^31 blocks).  Each new node
takes a block of its own from it (`writenewnode()`).  (Until TODO 36b
`partialdiskalloc()` packed small loaves into fresh blocks of their owner,
from in-memory tables of partly filled blocks, bucketed by free space.)
So a checkpoint's blocks are scattered over the whole file: in the
medium edits with 1 KB blocks, 13 blocks in 11 runs spread over 60% of
it.  Taking them as
one contiguous run instead (TODO 37) was measured and deferred: without a
cleaner it costs two to five times the file (section 2.11, "Where each
checkpoint's blocks go").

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

Killing a block that holds no node, or killing one twice, aborts.  (Until
TODO 36b the unit of death was a loaf: a dead-loaf mask per block, and a
block freed only when all its loaves were dead.)

**The space map** (format 6, since TODO 32; a bit per block since format
7) is the listed bits, saved at each checkpoint: a radix tree of map
blocks (`typespacemapblock`, `headers/coredisk.h`; `spacemapwrite()`,
`spacemapread()` in `src/diskspace.c`).  A **leaf** covers a fixed range
of block numbers -- 8096 with 1 KB blocks -- with a bit per block: it holds
a node of the checkpoint.  An **index block** has up to 253 children (4-byte little-endian block numbers), the
blocks of the nodes below covering its range in order (or none: nothing
listed there).  The slot names the root, its level and the geometry
(blocks per leaf, children per index block); the root's level is the
lowest that covers the highest block listed, so 8096 blocks (8 MB) take one
leaf, 2 million (2 GB) a root over 253 leaves.  Each map block carries an
FNV-1a checksum, its level and the first block it covers.  Dead blocks are
left out -- the new checkpoint does not use them, and they are freed once
it is durable.  Opening reads the map, and nothing else of the file is
scanned.  (Format 6 had a 16-byte record per block -- its loaves, live
bytes and dead-loaf mask -- so a leaf covered 63 blocks.)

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

A checkpoint is now:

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
   high-water mark (TODO 36b).  Safe: nothing the durable checkpoint uses
   is there; after a crash before the next slot, the slot's high-water mark
   is above the end of the file and the blocks between are free (the file
   grows again when they are allocated).

Nothing the last checkpoint uses is written, and nothing it uses is freed
before the next slot is durable, so a crash at any point opens the last
checkpoint intact -- with no leak either: blocks allocated since then are
free in its map.  (Until TODO 32 the map was rewritten whole at each
checkpoint, about 10 bytes per block in use, and `spacecheckpointed()`
walked the whole table: a cost per checkpoint that grew with the file.)

Checkpoints happen at the end of every request that changed something
(section 2.10) and when a new `enf.enf` has been initialized.  Closing the
file -- a clean exit (`diskexit()`, after QUIT), the daemon's SIGINT
handler and its quit-after-request -- writes nothing; the daemon no longer
checkpoints when no client is connected.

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
not.)  Until 2026-12-25 an **owner sweep** did this: those paths only
marked the owner dirty, and at each checkpoint `sweepdirtyowners()` walked
each dirty owner's whole tree on disk and killed the loaves it did not
reach -- a cost per checkpoint of the size of the documents edited, which
made a session of edits quadratic once every request checkpointed
(section 2.10).

An inline apex node (section 2.4) owns no block: nothing is killed when a
POOM moves in or out of its orgl crum, and `levelpush()` gives the apex's
new son `DISKPTRNULL` rather than the apex's `DISKPTRINLINE`.

Under `CHECK_DISK` every checkpoint of the engine (`checkpointenfilades()`,
`diskflush()`) also walks *all* the trees on disk (`checktreesondisk()` ->
`sweepdisk()`, through inline apex nodes too), starting from the root records: each block reached must
hold a node of the checkpoint, of the right owner, and be reached only
once -- and every listed block must be reached -- so every test checks that
`releaseorphans()` missed nothing.  The test ops `orphans N` and `owners
N` count the node blocks no tree reaches and the owners of the node
blocks, and `pooms INLINE BLOCK` the POOMs whose apex node is inline and
those whose apex node is in a block.

Nothing leaks: a block dies with its node, so repeated rewrites of a small
document use no more blocks (`engine-disk.txt`, `disk-space-is-reused`),
and after the production-size benchmarks every block of `enf.enf` holds a
live node or a page of the space map (section 2.11).  (With loaves, one
live loaf kept a block of dead ones: `NEW-diskspace.c:space-leaks`, fixed
by TODO 36b.)

### 2.8 Crum memory and the grim reaper

Crum memory comes in **slabs** (TODO 36b; `ealloc()` / `efree()` in
`src/credel.c`): a slab is one `malloc()` block holding one or more
crums, each preceded by a `HEADER` that names its slab, and the slab
counts the crums in it not yet freed; the last one freed frees the slab.
`inloaf()` (`varunpackloaf()`) reads a node's sons into one slab sized for
them (`slabopen()`, `slabclose()`): the crums at its front, their text and
apex records after them, so freeing a node that is as it was read -- what
the reaper does -- is one `free()`.  Crums that move to another node (a
split, a merge) keep their slab alive; crums made otherwise are on their
own (a `malloc()` block whose `HEADER` names no slab but its size), and so
is what a crum owns when the crum did not fit its node's slab.  A text crum's text (`typegrantext`) is a pointer to exactly
its length -- in its node's slab, or its own allocation
(`crumtextset()`, `crumtextappend()`) -- where every text crum used to
carry a `GRANTEXTLENGTH` array (863 bytes); an orgl crum's apex record
(`crumapexrecord()`) likewise, and an inline apex node in it
(`crumapexsetinline()`; when the leaf's slab has no room left, its own
allocation).  Built with AddressSanitizer every crum
is on its own, so ASan sees each one freed.  (Until TODO 36b
every crum was its own block, and freed crums went onto per-size free
queues for reuse; crums came from arenas of our own before that, which
hid use-after-free bugs from AddressSanitizer and limited pools to 32
bits.)  Request-scoped memory (`talloc()` in `src/task.c`) is plain
`malloc()` and is not counted.

`crumbytesinuse` counts the slabs (whole, while any crum in them lives)
and the texts and apex records outside them.  During a request it only grows: `ealloc()` never reaps (TODO 2),
and beyond `memory.crum_max` (if set) the request fails with
`xu_fail(XU_ELIMIT)` -- an abort once the request has changed something,
which the per-request checkpoint makes safe.  After each request, and
after its checkpoint, if crum memory exceeds `memory.crum_budget`,
`reaptobudget()` calls `grimlyreap()` until it is within
`memory.crum_low_water` percent of the budget (default 98) or nothing
more can be reaped.  The total time spent reaping hardly depends on the
low-water mark, but the length of one reap does (it frees the budget
times (100 - low water) percent): 98 keeps each pause short (section
2.11).
Every crum is unmodified then, so reaping only frees memory; a write to
`enf.enf` while the reaper runs (or while a request runs) aborts
(`diskwritesforbidden`, checked in `diskwritehook()`).  The budget is
thus the size of the cache kept between requests, not a limit.

The **grim reaper** works by node (TODO 35, `src/credel.c`).  A *node* is
the sons of an upper crum -- `loaffree()` frees them, `findleftson()`
reads them back -- or, for a POOM apex, the whole orgl, which
`orglfree()` frees and `fetchorglgr()` reads back.  Its data lives in the
father (`typecuc`): `busysons` counts the sons that have something in
memory below them (sons of their own, or for an orgl crum of the
granfilade its orgl: `crumhasnode()`), and a node may be freed only when
that count is 0, since freeing a son would free what is below it.  Those
nodes are the *candidates*, on a circular list (`nodenext` / `nodeprev`);
freeing one lowers its father's count, which may make the father a
candidate in turn, so a tree is freed from the bottom up.  The
granfilade and spanfilade apexes are never freed, only their sons.

* **The counts** are kept where sons come and go: `adopt()`,
  `disownnomodify()` and `transferloaf()` (`src/genf.c`), the merges of
  two brothers in `src/recombine.c` (`nodemerge()`), `inorgl()` and
  `orglfree()`; `freecrum()` takes a freed node off the list.  Under
  `CHECK_ALLOC`, `checkreapernodes()` recounts them all and checks the
  list before and after each `reaptobudget()`.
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
  reserved father is freed.  (It protected the sons `inloaf()` had read
  while it created the rest: `findleftson()` reserves the father, and
  each new son could run the reaper, which freed them, and the father
  lost sons.)

Until TODO 35 the reaper was a clock over every crum (`grimreaper`, the
list through `nextcrum` / `prevcrum`, now `allcrums` and kept for the
consistency checks) that aged crums (`age`, gone) and climbed to the
apex and scanned all brothers at each one; the cost and the gain are in
section 2.11.

**Reserved** is a flag (`reserve()`, `unreserve()`, formerly
`rejuvinate()`).  A request reserves what it must not lose while it
allocates: `findorgl()` (`src/granf1.c`) pins every orgl it returns with
`pinorgl()` (`src/task.c`), which reserves the apex, and the reaper
leaves every node of a reserved orgl alone; `tfree()` at the end of the
request calls `unpinorgls()`.  Insertion code reserves the crums it is
working next to.  (The reserved state used to be the age value 0xff, and
the reaper's aging made crums permanently reserved after 254 passes.)
Since the reaper no longer runs during a request, pins and reservations
protect nothing at the moment; they stay for TODO 4, which lets the
reaper run mid-request again.

Small budgets are for tests: `make check` runs `engine.txt` and
`engine-edit.txt` a second time with `memory.crum_budget=16384`, which
makes the reaper free nearly everything after each request, so that the
next request reads it back.  (Before TODO 2 the reaper also wrote crums
out during requests; that found it freeing sons while they were being
read, above.)

### 2.9 Reading crums in

`findleftson()` (`src/genf.c`) reads a crum's sons on demand: if
`leftson` is NULL and `sonorigin` is valid, `inloaf()` reads the node's
block (`readnodeblock()`, which skips the owner) and `varunpackloaf()`
creates the son crums in one slab, unmodified, with their own
`sonorigin`s.  An inline apex node (`DISKPTRINLINE`) is unpacked from the
apex record in the orgl crum, without a read; that record lives as long as
the POOM is in memory, since the granfilade leaf holding it cannot be
reaped before (section 2.8).  `fetchorglgr()` makes an orgl's apex with `inorgl()` when
its POOM is not in memory -- from the apex record in its orgl crum,
without reading anything (TODO 36b; it used to read the apex loaf).  At
start-up, `initkluge()` makes the two apexes from the records in the
checkpoint slot.

Blocks are read through a small write-through cache (`src/cashedisk.c`):
301 slots, direct-mapped by block number.  `diskfree()` drops a freed
block from it.

### 2.10 A checkpoint at the end of every editing request (TODO 2)

`dorequest()` (`src/xuerror.c`), which every front end calls (`be.c`,
`bed.c`, `xumain.c`, and `engine_test`), runs a request and then:

1. if the request changed something -- the granfilade or spanfilade apex
   is modified (`enfiladesmodified()`): `ivemodified()` marks every crum
   up to its apex, and a POOM apex's father is its orgl crum in the
   granfilade -- makes a checkpoint (`requestcheckpoint()` ->
   `checkpointenfilades()`), before the front end sends the reply, so a
   reply means the change is durable;
2. releases the orgls the request pinned;
3. frees crum memory down to the budget (`reaptobudget()`, section 2.8),
   still before the reply: the reaps are too short to be worth moving
   (section 2.11).

A request that changes nothing writes nothing.  Nothing is written while
a request runs: `xu_runrequest()` sets `diskwritesforbidden`, and
`diskwritehook()` aborts a write then -- every test runs with that check.
Under `CHECK_DISK` each checkpoint also checks that no crum in memory is
left modified (`checknothingmodified()`).  A new `enf.enf` is checkpointed
at once (`initmagicktricks()`), so between requests nothing is ever
modified, and closing the file writes nothing.

A request is never left half-done with its change in memory: an output
error no longer `longjmp()`s out of the handler (`xuputc()` leaves it in
the stream's error flag; the front end drops the client after the
request), and the daemon's `longjmp()` for a client gone while its request
is read happens before any change (if anything is modified there, it is an
internal error).  A request that fails after it has started changing
things aborts; the restart opens the last checkpoint.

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
* **The owner sweep** (section 2.7) walked the whole tree of every owner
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
  with TODO 35, section 3.2).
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

### 2.11 Production-size benchmarks (TODO 33)

Measured 2026-12-25 on the same machine as section 2.10 (macOS, APFS),
32-bit words, `DEBUG=none CHECK=none`, with `tools/bench.py`.

**How to run them.**  `tools/bench.py run` builds the timing backend for
each block size (`make DEBUG=none CHECK=none BLOCKSIZE=N`), runs the
suite for each crum budget and appends the results to
`bench-results.json`; `tools/bench.py report FILE` prints them as Markdown.
Options choose the sizes, budgets and block sizes (`--sizes`,
`--budgets` in MB, `--blocks`), the long session's length (`--long-n`),
other settings (`--set memory.crum_low_water=90`), and whether to keep the
syncs (`--sync`); the whole default sweep (3 sizes, 4 budgets, 2 block
sizes) takes about five minutes.  The docstring of the script describes the
workloads in full.

**Instrumentation.**  Two run-time settings, both off by default:
`stats.file = "PATH"` makes `dorequest()` write one line per request --
the microseconds it ran, of its checkpoint and of the reap after it; the
block reads (misses of the block cache) and writes, and the syncs; the
nodes the reaper's clock looked at and those it freed (before TODO 35:
crums looked at and families freed); peak and
final crum memory -- and a summary at exit with the totals, the longest
reap and request, peak crum memory, the peak RSS and the CPU time
(`src/stats.c`; the counters are always compiled, and with no file cost a
test per request).  Since TODO 37 each line also says where the blocks
the request wrote went -- how many (nodes and space-map pages), in how
many runs of consecutive numbers, over what span, and in how many 4 KB
and 16 KB pages of the file -- and how much of the file is free, in how
many stretches; the summary adds histograms of the runs, of the gaps
between them and of the free stretches (`# layout`).  `disk.unsafe_nosync = true` skips the syncs: they take
7 to 11 ms per changing request here, which would make production-size
runs take hours and hide the engine's own costs.  Unless stated
otherwise the numbers below are without the syncs.

**Workloads.**  `small` is 200 documents of 4 KB, `medium` 2,000 documents
of 8 KB (16.4 MB of text), each with versions (one per ten documents,
each edited a little) and as many links as documents (from 20 characters
of one document to 20 of another).  A `load` session creates them (text
in inserts of 800 characters); then each workload runs in its own backend
on a copy of the loaded `enf.enf`, so it starts with a cold cache: `edit`
(5 requests per document on documents chosen with a Zipf distribution,
s = 1.1: half inserts of 40 characters, deletes, rearranges, copies and
retrievals), `read-hot` (10 retrievals of 200 characters per document,
Zipf), `read-cold` (the same, uniform), `links` (follow each link and
retrieve its target, find the documents containing random spans, compare
each version with its original).  `long` is the session of sections 2.10
and 2.5: 8,000 inserts of 40 characters at random places in one document,
each retrieved.  Every reply is checked.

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
  or shrank with the crum budget, section 2.11 after TODO 35).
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
  (section 2.11 after TODO 36b), whose POOMs are now inline.  The file no longer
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

## 3. The design we are moving to

Decided with the user (2026-12-23; TODO item 1, done and removed).  The goal: an abort at any
point -- an internal error, a crash, a power failure -- loses at most the
work since the last checkpoint, and the file always opens to exactly that
checkpoint.  This is what makes "fail fast" affordable (with TODO 2-4): rather
than unwinding a half-done request, the server aborts and restarts from a
consistent state.  The list below is the loaf design as decided then and
built; section 3.2 (2026-12-25, built with TODO 36b on 2026-12-26)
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

### 3.1 Later stages

* **Compaction** (TODO 28) was planned to repack the subtrees with the
  most dead space into fresh blocks.  One node per block (section 3.2)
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
* **A request log with replay** (TODO 4; design in `docs/protocol.md`
  4.4): append each successful
  changing request to a log and `fsync()` before replying; recovery is the
  last checkpoint plus replay.  Then checkpoints can be rare again, and
  the reaper may write modified crums at any time (to fresh blocks).
  Replay must be deterministic, so it also needs the consistency checks
  kept on.

* **Large data** (TODO 42-49, `docs/large-data.md`): 64-bit humbers, and
  all content moved out of the granfilade into append-only segment files
  that the granfilade's bottom crums point into by stream address.

### 3.2 One node per block, and reaping by node

Decided with the user on 2026-12-25, after TODO 2 and TODO 32 had
measured the loaf design.  Packing crums into loaves and loaves into
blocks is two levels of clustering, and it multiplies the cost of
updates:

* **Dead space is pinned.**  A block is freed only when all its loaves
  are dead, so one live loaf keeps a block of dead ones
  (`NEW-diskspace.c:space-leaks`).  `enf.enf` reached 24 MB for 320 KB of
  text (section 2.10).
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
  section 2.11, since one-son peels made degenerate trees).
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
  and 1.54; section 2.11.)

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
  reaping fell from 3 to 5 s to under 0.1 s (section 2.11).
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
(section 2.11) are the baselines.  From them the crum budget became 64 MB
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
only logarithmically; measured once (section 2.11), to be measured again
after TODO 36b); few file-system pages dirtied per checkpoint -- either
blocks of a page each, or each checkpoint's blocks written contiguously
(TODO 37; measured in section 2.11: since the translation layer already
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
measurements are in section 2.11); then each checkpoint's blocks allocated
contiguously (TODO 37: measured and deferred, section 2.11).  Fan-out by
bytes comes before the layout change so that the balancing change -- in
the code where most of the crashes fixed so far were -- lands while the
disk layout is unchanged.

## 4. The migration, stage by stage

Each increment leaves `make check` passing and the file format
consistent, and each is verified by crash injection (section 5).  The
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
5. **`fsync()` and short-I/O checks**: `writecheckpoint()` already
   `fsync()`s before and after the slot; what remains is to treat short
   reads and writes as errors (REVIEW notes in `actuallyreadrawloaf()`,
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

Then TODO 2, a checkpoint per request (done, section 2.10), and TODO 3
(auditing error statuses), TODO 4 (the request log) and TODO 28
(compaction), in the order of `docs/PLAN.md`.

## 5. How each step is verified: crash injection

`diskwritehook()` (`src/disk.c`) is called before every write to
`enf.enf` -- the fresh blocks of loaves (each once, at the start of the
checkpoint: section 2.5), the space map's blocks and the slot.  When `diskwritelimit` is
0 or more, that many more writes are done and the next one ends the
process at once with `_exit(diskcrashstatus)`, as a crash would: nothing
is flushed, no exit handlers run.

The unit tests drive it with the `crash N REQUEST` operation of
`engine_test` (`tests/unit/engine_test.c`): it runs the FEBE request with
the writes cut off after N blocks -- a crash in the checkpoint at the end
of that request -- and then ends the process (as `restart` does, if the
crash did not come).  The scenario then goes on in a new process that
opens the file again.  `tests/unit/data/engine-crash.txt` (since TODO 2)
runs one scenario for each of three editing requests and every N from 0
to 4 (their checkpoints take 3, 4 and 3 writes), and again, with a
space map of tiny pages (`mapgeometry 2 2`: its root at level 4, a few
map blocks per checkpoint), for every N from 0 to 8 (5, 8 and 5
writes), so that crashes cut the writing of every level of the map.
The `crash-moving-poom` scenarios (TODO 41) cut the checkpoints that move
the version's POOM out of its orgl crum into a block and back
(`test.inline_bytes=60`; 4 and 3 writes, 8 and 6 with the tiny map).
(With the POOM in a block of its own, until TODO 41: 4, 5 and 4, and 8,
12 and 8 with the tiny map.)
(With loaves, until TODO 36b: 4, 5 and 4, and 16, 14 and 13 with the tiny
map; with the apexes in blocks of their own, for one increment, 6, 8 and
6, and 16, 22 and 16.)
(Until TODO 34 a block was written again for each loaf packed into it,
and the checkpoints took 7, 12 and 8 writes, 19, 21 and 17 with the tiny
map.)  The steps:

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

`engine.txt` checks the rest of TODO 2: the number of checkpoints each
request makes (`checkpoints N`: one per changing request, none for one
that changes nothing), that a checkpoint writes no block twice
(`blockwrites`, TODO 34), that an edit survives a crash in the next
request's checkpoint without any restart, that a write during a request
aborts (`writeinrequest`), and that crum memory is trimmed to the budget
between requests (`crummemory`).

(Before TODO 2, `crash N` cut off the write-out of a restart, after
several edits; the scenarios were the same otherwise.)

Before increment 3, every crash point that cut a checkpoint in the middle
failed at step 5: the crash had appended a loaf to a committed, partly
filled block, while the free-space table read back still described the
block without it, so the next allocation in that block found less room
than the table promised and aborted ("expression negative in
findandallocateinsidediskblocknumber").  With increment 3 all crash
points pass.

Each later increment adds scenarios here, and `tests/unit/data/
disk.txt` / `engine-disk.txt` cover the space accounting directly: the
`markblocks` / `blocksgrown` operations bound how much the file grows
under repeated rewrites (`disk-space-is-reused`), and `disk_test` has
operations to write a node into a new block, read it back, make a
checkpoint, kill a node and check a block's state (`put`, `get`,
`checkpoint`, `kill`, `space`).
