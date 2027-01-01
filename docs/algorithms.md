# The algorithms: enfilades and the operations on them

This document explains how the backend stores documents and links and how
each request works, for a programmer joining the project.  It builds on
`docs/tumblers.md`, which defines tumblers, I-space and V-space, the kinds
of tumbler (I-address, V-position, displacement, span key) and their
arithmetic; read that first.  The disk side (nodes in blocks, checkpoints, the grim
reaper) is in `docs/storage.md`; how the algorithms came to be as they are
is in `docs/history/algorithms.md`.

Function and file names refer to the sources at the time of writing.
Where the code has a known bug, the text describes the intended
behaviour, says how the code deviates and names the REVIEW note (the full
list is `docs/KNOWN_BUGS.md`).  Where something is inferred rather than
certain, the text says so.

Throughout, `D` stands for the document `1.1.0.1.0.1` (the first document
of the default account `1.1.0.1`), so `D.0.1.5` is `1.1.0.1.0.1.0.1.5`,
the fifth character ever inserted into `D`.  The examples were checked by
running them through `engine_test` (`tests/unit/`).

## 1. The three enfilades

An *enfilade* is the original Xanadu name for a balanced tree in which
every node carries a *width* (`cwid`) and a *displacement* (`cdsp`), so
that a node's position is found by adding displacements on the way down
rather than being stored.  That is what makes editing cheap: moving a
subtree means changing one displacement, not renumbering everything in
it.  The backend has three kinds (`cenftype`):

| Enfilade | Type | Dimensions | Maps | One per |
|---|---|---|---|---|
| granfilade | `GRAN` | 1: `WIDTH` | I-address -> what is stored there: text, or an orgl | backend |
| POOM | `POOM` | 2: `I`, `V` | V-positions of a document <-> the I-addresses shown there | orgl (document, link, account, node) |
| spanfilade | `SPAN` | 2: `ORGLRANGE`, `SPANRANGE` | which documents and link ends refer to which I-spans | backend |

* The **granfilade** (`granf`) is the store of everything permanent,
  ordered by I-address.  Its bottom crums hold either text (`GRANTEXT`: an
  extent, the stream address and length of bytes at consecutive
  I-addresses, which are in the segment files, `docs/storage.md` 2.12) or
  an *orgl* (`GRANORGL`): the POOM of the document, link, account or node
  at that address.  Text is never changed or deleted once it is here.
* A **POOM** ("permutation matrix") is one document's current
  arrangement.  Each bottom crum is a run of atoms that are consecutive in
  both spaces: "V-positions `v .. v+n` show the atoms `i .. i+n`".  Drawn
  with I across and V down, each bottom crum is a short diagonal segment;
  editing moves segments in V and never touches I.  A link is an orgl too:
  its POOM holds its endsets at `1.1` (from), `2.1` (to) and `3.1`
  (three) (`setlinkvsas()`).
* The **spanfilade** (`spanf`) is the index that answers "who refers to
  this content?".  Each bottom crum says "the orgl with span key `k`
  refers to the I-span `s`": `ORGLRANGE` is a span key (`prefixtumbler()`
  of the referring orgl's address with a span type: `DOCISPAN` = 4 for a
  document's content, `LINKFROMSPAN` = 1, `LINKTOSPAN` = 2,
  `LINKTHREESPAN` = 3 for the ends of a link), with width 0;
  `SPANRANGE` is the I-span.  It only grows: deleting text from a document
  does not remove its entries (so FINDDOCSCONTAINING also reports
  documents that contained the content once; whether that was intended is
  not recorded).

Every bottom crum of a POOM or the spanfilade also carries a `homedoc`
(`type2dbottomcruminfo`): in the spanfilade, the referring document; in a
POOM, the document the content was taken from when it was copied by
V-spec (zero when it came as I-spans, as inserted text does).  In a
link's POOM it records which document each endset piece lives in.

The granfilade and spanfilade are reached through `xu.enf.granf` and
`xu.enf.spanf` (the engine's state, `headers/engine.h`); a POOM through `findorgl()` (`src/granf1.c`), which looks the
address up in the granfilade (`fetchorglgr()`, reading the POOM from disk
if needed) and pins it for the rest of the request.

## 2. Crums, widths and displacements

A crum (`headers/enf.h`) has a height (0 for a bottom crum), `cwid` and
`cdsp` (one tumbler per dimension: a `typewid` holds two), and links to
its family: `leftbroorfather` (the left brother, or the father for the
leftmost son, flagged by `isleftmost`), `rightbro`, and for upper crums
`leftson` and `numberofsons`.  The apex (`isapex`) is the root.
`setwisp()` (`src/wisp.c`) recomputes a crum's wid (and dsp) from its
sons; `setwispupwards()` repeats that up the tree while something
changes.

### 2.1 One dimension: the granfilade

In the granfilade the displacement is not stored (`cdsp` stays zero).  A
crum's position is the sum of the widths of everything to its left in
tree order, accumulated on the way down (`findcbcseq()` in
`src/retrie.c`: `offset += cwid` for each left brother passed).  An upper
crum's width is the sum of its sons' widths (`setwidseq()`).

A bottom crum's width is the distance from its own address to the next
bottom crum's, gap included; the last bottom crum has width 0, so the
apex's width is the address of the last bottom crum (`insertseq()` in
`src/insert.c` maintains this).  Example, a fresh `enf.enf` after creating
`D` and typing 11 characters:

| Bottom crum | Address | `cwid` |
|---|---|---|
| (empty, `GRANNULL`) | `0` | `1.1.0.1` |
| account | `1.1.0.1` | `0.0.0.0.0.1` |
| `D` (orgl) | `1.1.0.1.0.1` | `0.0.0.0.0.0.0.1.1` |
| text "hello world" | `D.0.1.1` | `0` (last) |

`0 + 1.1.0.1 = 1.1.0.1`, `1.1.0.1 + 0.0.0.0.0.1 = 1.1.0.1.0.1` and so on
(`docs/tumblers.md` section 4).  A lookup (`retrievecrums()`) descends to
the bottom crum whose interval holds the address; the caller then checks
whether the crum *starts* there (`fetchorglgr()` compares the found
offset with the address).

### 2.2 Two dimensions: POOMs and the spanfilade

In the 2D enfilades every crum's displacement is relative to its father,
and a father is the bounding box of its sons (`setwispnd()`):

* the father's `cdsp` moves to the sons' minimum corner (per dimension,
  the smallest son `cdsp`), and the sons' `cdsp`s are reduced by the same
  amount, so that the smallest is zero;
* the father's `cwid` is, per dimension, the largest `cdsp + cwid` of its
  sons.

A crum's absolute position, its *grasp*, is the father's grasp plus its
`cdsp`; its *reach* is grasp plus `cwid` (`prologuend()`).  The apex's own
`cdsp` is absolute (its father's grasp is zero), so the apex of a POOM
gives the document's whole V extent: RETRIEVEDOCVSPAN returns the apex's
`cdsp.dsas[V]` and `cwid.dsas[V]` (`retrievevspanpm()`).

Sibling order carries no meaning in a 2D enfilade -- a new bottom crum is
adopted as the leftmost son -- and searches visit every son whose box
qualifies.  (Splitting and recombining order sons "diagonally", by
`cdsp[0] + cdsp[1]`; that adds an I-displacement to a V-displacement,
which `docs/tumblers.md` would call invalid, but it is only a heuristic
for grouping, not a position.)

Example: `D` after inserting "hello world" at `1.1` and then "big " at
`1.7` (text "hello big world"):

| Crum | `cdsp` (I, V) | `cwid` (I, V) | Means |
|---|---|---|---|
| apex | `D.0.1.1`, `1.1` | `0.0.0.0.0.0.0.0.15`, `0.15` | the whole box |
| A | `0`, `0` | `0.0.0.0.0.0.0.0.6`, `0.6` | V `1.1..1.6` = I `D.0.1.1..D.0.1.6` ("hello ") |
| C | `0.0.0.0.0.0.0.0.11`, `0.6` | `0.0.0.0.0.0.0.0.4`, `0.4` | V `1.7..1.10` = I `D.0.1.12..D.0.1.15` ("big ") |
| B | `0.0.0.0.0.0.0.0.6`, `0.10` | `0.0.0.0.0.0.0.0.5`, `0.5` | V `1.11..1.15` = I `D.0.1.7..D.0.1.11` ("world") |

Each bottom crum has equal I and V counts (`docs/tumblers.md` section 3,
the POOM invariant), which is what lets the code convert between the two
dimensions with `tumblerintdiff()`.

### 2.3 Where is an address relative to a crum?

`whereoncrum(crum, offset, address, index)` compares an address with the
crum's interval `[grasp, reach)` in one dimension and answers
`TOMYLEFT`, `ONMYLEFTBORDER` (= grasp), `THRUME` (strictly inside),
`ONMYRIGHTBORDER` (= reach) or `TOMYRIGHT`.  Every search and every cut
is built on it, but the walks over a node's sons do not call it on each
son: they make the address relative to the node once and compare it with
the sons' own displacements (`whereonson()`: the edits, the 2-D
retrievals' `sonqualifies2d()`), or, in the granfilade, whose sons lie
end to end, with the running sum of their widths (`findsonseq()`,
`findpreviousisagr()`, `findcbcinspanseq()`, which also stops at the
first son past the span) -- the same answers on short operands instead
of absolute addresses (`docs/tumblers.md` section 4; TODO 70).  A search result is a *context* (`typecontext`,
`src/context.c`): a copy of a bottom crum's widths and info with its
absolute position (`totaloffset`), so the caller does not hold pointers
into a tree the reaper may change (between requests, or mid-request if
it ever runs there again).

## 3. Tree maintenance

### 3.1 Fan-out

A crum's sons are stored on disk as one node, which fills one block, so
the fan-out is by bytes (`headers/diskformat.h`):
a crum has too many sons when their packed size -- what `packnode()` would
write for them -- exceeds `SONSPAYLOAD`, the largest node less its header
(1,950 bytes with 2 KB blocks).  `sonsbytes()` (`src/genf.c`) adds up
`packedsonsize()` (`src/corediskout.c`) over the sons: each son's
displacement and width tumblers, then an upper crum's disk pointer or a
bottom crum's info (text, an orgl's apex record, a home document).  A
disk pointer is assigned only when its crum is written, so it counts at
the most a pointer assigned before the next checkpoint can take
(`sonptrbytes()`: 5 bytes until the file has 2^30 blocks;
`docs/storage.md` 2.4).  `toomanysons()` and `roomforson()` decide by
it; typical sons take 15 to 40 bytes, so a 2 KB block holds about 50 to 130
of them, and a granfilade leaf holds as many text and orgl crums as fit.

A son's size changes wherever its tumblers do -- a width that gains a
digit, a displacement moved by an edit, a text crum's extent widened --
which happens in many places, and a crum can grow too big without gaining
a son.  A POOM or spanfilade crum keeps its sons' size once computed
(`keptsonsbytes`) and forgets it whenever it is marked modified
(`ivemodified()`: every change to a son is a change to its father's node,
so it marks the father) or gains or loses a son (`adopt()`,
`disownnomodify()`); a size computed with another `sonptrbytes()` is
recomputed.  The balancing asks for it many times per edit (each pair of
brothers `recombinepm()` looks at, `toomanysons()` after each insert and
cut).  The granfilade computes it every time (an orgl crum's size depends
on its POOM's state).  Under `CHECK_ENF` every kept size used is compared
with a recomputation.  The balancing code (below) splits where sons are
added; before a checkpoint writes the trees, `fitsubtree()`
(`src/split.c`) recomputes each modified crum's size and splits it if it
has grown too big, so every node fits by construction, whatever was kept.
Under `CHECK_DISK`, `checksonsbytes()` compares `packedsonsize()` with what
was actually packed.  A single son too big for a node -- possible only
with very long tumblers -- cannot be split: it is refused as a limit (`xu_fail(XU_ELIMIT)`),
which, coming after the request has changed something, is an internal
error (`docs/protocol.md` section 3).

For the tests, the setting `test.max_sons` also splits a crum with more
than that many sons, so that the tests' small documents build trees of
several levels; `make check` runs the engine tests a second time with 4.

Every change marks the crum and its ancestors modified (`ivemodified()`);
see `docs/storage.md` for what that means on disk.  For an upper crum,
modified means that the checkpoint rewrites its sons' node, so a change
to a crum's displacement or width alone -- recorded in its father's node
-- marks the father, not the crum (`setwispnd()`, `expandcrumleftward()`,
`editdownpm()`, `rearrangend()`, `fixdspsofbroschildren()`), so that a
cut, merge or gap does not rewrite a node for each son of the crums it
touches.

### 3.2 Splitting and levelpush

After an insertion, `splitcrumupwards()` (`src/split.c`) walks up from the
father while a crum has too many sons:

* at the apex, `splitfullcrum()` makes the tree one level taller with
  `levelpush()` (`src/genf.c`) -- a new crum takes over all the apex's sons
  and becomes its only son -- and splits that crum.  This is the only way
  the tree grows in height.
* below it, `splitcrumtofit()` splits the crum until it, and the brothers
  split off it, fit.  One split moves about half of the sons' bytes to a
  new right brother: `splitcrumseq()` (granfilade) the rightmost sons;
  `splitcrumnd()` (POOM, spanfilade) the sons with the largest V
  displacement (POOM) or diagonal (spanfilade, `cdsp[0] + cdsp[1]`).  The
  new brother gets the father's displacement, so the moved sons' own
  displacements stay valid, and `setwispupwards()` then fits both to their
  sons.  Splitting in halves keeps the trees shallow; peeling off one son at a
time, as the original did, made degenerate trees (`docs/history/algorithms.md`).

### 3.3 Recombining and levelpull

After deletions and rearrangements, and after an insertion into a POOM
or the spanfilade that split something or made the tree taller (once
for all the pieces a request inserts: `insertnd()` says whether one is
due, and `insertpm()` and `insertspanf()` recombine after their last
piece), `recombine()` (`src/recombine.c`) merges thin siblings, by
bytes and within a fill target: two crums are merged only if their sons
together take at most `MERGEFILLPERCENT` (75%) of the payload
(`MERGEPAYLOAD`, `mergefits()`), so that a merged crum has room to grow
before it splits again and the two halves of a split are not merged back
at once:

* granfilade (`recombineseq()`, for crums of height 3 or more): two
  adjacent sons whose sons fit together are merged
  (`eatbrossubtreeseq()`); otherwise, if the left one is less than half
  full, it takes over its brother's leftmost sons up to the target
  (`takeovernephewsseq()`).
* spanfilade (`recombinend()`, height 2 or more): the sons are sorted
  diagonally (`getorderedsons()`, a shell sort on `cdsp[0] + cdsp[1]`),
  and every pair whose sons fit together (`ishouldbother()`) is merged
  (`eatbrossubtreend()`), re-expressing the moved grandsons' displacements
  relative to their new father (`fixdspsofbroschildren()`); the grandsons'
  own wisps, relative to their sons, do not change, and the merged crum is
  fitted to them once.  The sons'
  sizes are computed for the pairs looked at and updated as they merge.
* POOM (`recombinepm()`, height 2 or more): the sons are sorted
  by V displacement, and each is merged (as above) only with its
  neighbour in V, which may then take the next one too.  A POOM's bottom
  crums never overlap in V (a document maps each V-address once), and
  splitting (`splitcrumnd()`, by V) and cutting (section 3.4) divide sons
  by V, so merging only neighbours keeps the crums of each level apart in
  V, and a cut passes through one crum per level.  (Merging in the
  diagonal order, as the spanfilade does, made POOM crums span wide,
  overlapping V ranges -- in a document edited at random places I grows
  with time and V does not -- so each cut split several crums per level;
  `docs/history/algorithms.md`.)  The price: a POOM's crums are grouped
  by V only, so a lookup by I may visit more of them (`docs/NOTES.md`,
  note 5).  An insert opens its gap by descent (section 3.5), which
  keeps the levels apart in V too.

In all three, a pair of unmodified brothers is skipped: it is as it was
when it was last looked at, and a size costs the crum's sons.  A POOM is
recombined after every deletion, which thins crums out, and every
rearrangement, whose cuts leave fragments (section 3.4), so they are
merged at once; an insert cuts nothing (section 3.5), so a POOM, like the
spanfilade, is recombined after an insertion only when it split
something.
A request that inserts many pieces (a COPY of many spans, a
CREATENEWVERSION of a fragmented document) recombines once after the
last: every crum it has modified counts as modified until the request
ends, so a recombine per piece would look at all the earlier ones again
(quadratic in the pieces; TODO 58).
Under a small crum budget, fragments whose brothers' sons have been
reaped stay unmerged (the long benchmark's POOM at 3 MB: 4 levels, 13 to
16 sons per node, against 3 levels and 21 to 24 at 64 MB).

Only crums whose sons are in memory are merged, and reserved crums never
are.  `levelpull()`, which should make the tree shorter again when the
apex has a single son, is an empty function: trees never lose height,
except that `deletend()` resets an emptied apex to the shape of a new,
empty enfilade.

The partial takeover in the 2D case (`takeovernephewsnd()` ->
`takenephewnd()`) is not reached from `recombinend()`: `ishouldbother()`
only accepts pairs whose sons fit together, and for those
`takeovernephewsnd()` always merges completely (a trace over all the
engine tests: 367 merges, no takeovers, measured when the fan-out was
still by count).  Like
`newpeelcrumoffnd()`, it makes room in the new father before adopting the
nephew.

### 3.4 Cutting

A rearrangement moves whole sections, so first the tree is cut so that no
crum straddles a knife (`typeknives`: up to `MAXCUTS` = 4 V-positions);
then every son of the apex lies between two knives and moves by its
section's offset (section 5.5).  Only POOMs are cut.  The cut is made by
descent (TODO 67; `cutdownpm()`, `src/edit.c`), visiting only the crums a
knife passes through, as the other edits do (section 3.5):

* a bottom crum that a knife passes through (`THRUME`) is sliced in two
  by `slicecbcpm()` (`src/ndcuts.c`): both dimensions are cut at the same
  count, which the POOM invariant makes valid.  Example: crum A above
  (`V 1.1`, width `0.6`) cut at `1.4` becomes `(0, 0)` width `0.3` and
  `(0.0.0.0.0.0.0.0.3, 0.3)` width `0.3`.  Both pieces are then
  classified in turn (a crum several knives pass through is sliced at
  each).
* an upper crum that a knife passes through is cut below first, so that
  each of its sons lies between two knives, and is then split at each
  knife that passes through it, the last first: the sons beyond the knife
  move, as one batch, to a new right brother, which takes the crum's
  displacement so that theirs stay valid, and each piece is fitted to its
  sons once (`setwispnd()`).  The move is `transfersons()`
  (`src/genf.c`), one pass over the sons that keeps the reaper's per-node
  counts exact as `adopt()` and `disown()` do (each of those walks the
  brothers to find the father).

The crums above keep their extent, so they are not refitted.  Those that
gained sons (pieces or slices) are split after the moves if they are too
big (`splitcrumupwards()`; before the moves a level pushed at the apex
would have put sons of different sections under one crum); the pieces
are merged with their neighbours again by the `recombine()` that follows
(section 3.3).  Moving sons can lengthen their tumblers, re-expressed for
their new father, so a crum can end up too big without gaining a son; it
is split before it is written (`fitsubtree()`, section 3.1).

Deviation: `slicecbcpm()` sets every dimension's width to the cut count
measured in the cut's dimension, which is valid only when both dimensions
have equal one-story widths -- true for POOMs, the only enfilade that is
cut (the Fixed note in `ndcuts.c`).

### 3.5 Editing by descent

Inserts and deletions edit a POOM by descent (TODO 67), without cutting
it (section 3.4, which rearrangements do, by descent too):
`editbydescentpm()` (`src/edit.c`) goes down from the apex only through
the crums a knife passes through.  An edit is its knives
and an action for each section between them (`typedescent`,
`headers/enf.h`): the section stays, is shifted, or is freed.  At each
node on the way (`editdownpm()`) every son is classified against the
knives, the first knife first (`whereonson()`: each knife is made
relative to the node's grasp once, and compared with the sons' own
displacements, `docs/tumblers.md` section 4): one a knife passes
through is descended into, or, if it is a bottom crum, sliced at the
knife (`slicecbcpm()`), both pieces then classified in turn; any other
lies wholly in a section and gets its action as a whole -- a shift
changes its displacement only, its subtree untouched.  On the way back
up each node on the path is fitted to its sons once, and marked modified
(its node holds the shifted displacements): by growth when the edit only
moves sons forward and a son stays or the first knife passes through one
(an insert's gap: the node's displacement stays, and it widens to the
furthest reach of the sons that moved or grew, gathered on the way), by
a walk over its sons otherwise (`setwispnd()`).  A POOM's
levels are disjoint in V (section 3.3), so a knife passes through at most
one son of a node, and the path is at most one crum per level and knife.
No upper crum is split; the fathers of sliced bottom crums, which gained
a son, are split after the walk if they must be (`splitcrumupwards()`;
not during it, which would give the crums being walked new brothers) --
except in an insert's gap, whose leaf the insertion then adds to and
splits (a leaf left over-full otherwise is split before it is written,
`fitsubtree()`).

* **Insert** (`makegappm()`, `src/insertnd.c`): two knives, the insertion
  point and the start of the next subspace
  (`findaddressofsecondcutforinsert()`: `2.1` for text), so that what
  follows in other subspaces -- the links -- does not move; the section
  between them is shifted by the inserted width.  Nothing is left for
  `recombine()` to merge, so a POOM is recombined after an insert only
  if something was split (section 3.3).  Then `doinsertnd()` puts the
  new content into the gap (section 5.2).  It descends again, by V
  (`findsontoinsertundernd()`, comparing relative to each node's grasp
  too), and `insertcbcnd()` refits the crums above the new or extended
  bottom crum by growth (`growwispupwards()`: a 2D crum's least son
  displacement is zero and the new one's is not negative, so each crum
  above keeps its displacement and widens to its son's reach, up to the
  first that does not grow); `makeroomonleftnd()` keeps the wisps it
  widens consistent itself, so no other refit is needed.
* **Delete** (`deletend()`, `src/edit.c`): two knives, the start and the
  end of the span; the section between them is freed, and what follows
  moves back by the width.  A crum on the path that starts inside the
  span (or after it: the apex) starts after the deletion at the span's
  start (or the width earlier), and its sons and itself are re-expressed
  relative to that new grasp, so that no displacement becomes negative:
  a son in another subspace has a displacement one level up ("1.x"
  relative to a crum in the text), which absorbs a subtraction of "0.n"
  (`strongsub()`) but not the addition that `setwispnd()` would make to
  undo a negative minimum.  Only the apex can lose all its sons; it is
  then given the shape of a new, empty enfilade.  The crums the deletion
  thinned out are merged with their brothers (`recombine()`).

Per edit (64 MB; 2027-01-01): in the long benchmark (one document, 8,000
inserts at random places) an insert touches 407 sons (sons classified,
sons visited by `setwispnd()` and by `sonsbytes()`, displacements
shifted) at 2 KB blocks against 2,020 when its gap was cut, 1,039 against
5,163 at 8 KB; in the medium edit a deletion 235 against 927 at 2 KB,
491 against 1,932 at 8 KB (`docs/history/algorithms.md` section 5).
What remains is linear in the fan-out: every son of a node on the path is
classified (an insert's again by `findsontoinsertundernd()`), the sons
after the insertion point or the span shifted, and the leaf that gained
a son re-sized for the split test by a walk over its sons.  A crum's sons
are a linked list, so keeping them in V order would not allow a binary
search; below linear would take an array of sons per node, or V
displacements relative to the left brother (a shift in O(1), every
lookup a running sum).

## 4. Address allocation

New I-addresses come from `findisatoinsertgr()` (`src/granf2.c`), given a
*hint* (`makehint()`, `src/do2.c`): the kind of the parent (`NODE`,
`ACCOUNT`, `DOCUMENT`), the kind of the new thing (`ACCOUNT`, `DOCUMENT`,
`ATOM`), the atom type (`TEXTATOM` = 1, `LINKATOM` = 2) and the parent's
address.  The idea in both cases: find the last address in use under the
parent (`findpreviousisagr()`: the largest address below an upper bound),
and take the next one.  How the digits are laid out is in
`docs/tumblers.md` section 2.1.

**Atoms** (`findisatoinsertmolecule()`): the upper bound is
`parent.0.(atomtype+1)`, so the last address found is the last atom of
that type, or something before it.

* nothing under the document yet: `parent.0.atomtype.1`;
* text: one past the last character (`findlastisaincbcgr()` adds the
  text crum's length - 1 to its address): after "hello world" at
  `D.0.1.1`, the next text starts at `D.0.1.12`;
* links: `parent.0.2.1` if the last address is below `parent.0.2` (only
  text so far), else one past the last link: `D.0.2.1`, `D.0.2.2`, ...

Inserted text always gets fresh addresses at the end of the document's
text atoms, wherever it appears in V; that is what makes I-addresses
permanent and lets versions share content.

**Documents, versions, accounts and nodes**
(`findisatoinsertnonmolecule()`): with `depth` 1 when parent and child
are the same kind (a version under a document, a node under a node) and 2
otherwise (a document under an account), the upper bound is the parent
moved one place down (`tumblerincrement(parent, depth - 1, 1)`), the last
address below it is truncated to the parent's length + `depth` digits,
and incremented: at the child's level if something was there, otherwise
the first child is made at `depth` (so depth 2 leaves a `0` separator).

* CREATENEWDOCUMENT (`docreatenewdocument()`, hint `ACCOUNT, DOCUMENT`
  under the request's account): `1.1.0.1.0.1`, then `1.1.0.1.0.2`;
* CREATENEWVERSION of your own document (hint `DOCUMENT, DOCUMENT`):
  `1.1.0.1.0.1.1`, then `1.1.0.1.0.1.2`;
* CREATENODE_OR_ACCOUNT (hint `NODE, NODE` at the address asked for).

When a `NODE, NODE` hint's address has no entry in the granfilade, the
new orgl gets that address itself (`klugefindisatoinsertnonmolecule()`):
that is how CREATENODE_OR_ACCOUNT puts a node or account where it is
asked to.  A new `enf.enf` gets the default account `1.1.0.1` that way
(`createdefaultaccount()`, `src/entexit.c`).  Any other hint whose
address has no entry fails the request before anything changes
(`findisatoinsertgr()`): a document can be made only under an account
that exists -- in `backenddaemon`, whose clients may log in with any
account, CREATENODE_OR_ACCOUNT must make it first -- and only a document
that exists can be versioned.  Addresses that need more than `NPLACES`
digits abort the process (REVIEW note in `tumble.c`) instead of failing
the request.

CREATENEWVERSION of someone else's document behaves like
CREATENEWDOCUMENT, as `docreatenewversion()`'s comment intends: the
version goes under the requesting user's account (hint `ACCOUNT,
DOCUMENT` there), e.g. `1.1.0.2.0.2` for user `1.1.0.2` (scenario
`newversion-of-another-accounts-document`).

## 5. The operations

The request handlers (`src/fns.c`) parse the request and call a `do*`
function (`src/do1.c`, `src/do2.c`), most of which are `&&` chains of
smaller steps.  Specs from the client are V-specs (`typevspec`: a
document and V-spans) or I-spans; most operations first turn them into
I-spans (`specset2ispanset()`) or *sporgls* (`specset2sporglset()`,
`src/sporgl.c`: an I-span plus the document it was seen in).

### 5.1 Converting between V and I (permute)

`vspanset2ispanset()` and `ispan2vspanset()` (`src/orglinks.c`) both go
through `permute()` / `span2spanset()`: a 2D search of the POOM
restricted to the given span in one dimension (`retrieverestricted()` ->
`findcbcinarea2d()`, which descends into every crum whose box overlaps),
and for each bottom crum found, `context2span()` clips it to the
restriction and shifts the other dimension by the same count.  The
search puts the bottom crums' contexts on a list as it finds them, and
`retrieveinarea()` sorts it by the restriction's dimension
(`sortcontextlistnd()`, a stable merge sort: crums starting at the same
place come in the reverse of the order found), so a retrieval takes
O(c log c) for c crums beyond the descent.

Example, with the POOM of section 2.2: the V-span `1.5` width `0.4`
("o bi") meets A and C.  A gives `D.0.1.5` width `0.0.0.0.0.0.0.0.2`
(clipped at the left by 4), C gives `D.0.1.12` width
`0.0.0.0.0.0.0.0.2` (clipped at the right).

### 5.2 Insert text

INSERT (`doinsert()`) is "make new atoms, then copy them in":

1. `inserttextingranf()` -> `inserttextgr()`: allocate the I-addresses
   (section 4) and store the text in the granfilade (`insertseq()`).  If
   the bottom crum found is text with room (it is the document's last text
   crum, because the new addresses follow its last character),
   `fillupcbcseq()` appends to it; otherwise a new bottom crum is adopted
   as its right brother and the widths are fixed as in section 2.1.  The
   result is one I-span.
2. `docopy()` with that I-span (section 5.3).

Example: "big " into "hello world" at `1.7`.  Step 1 gives the I-span
`D.0.1.12` width `0.0.0.0.0.0.0.0.4` and appends the bytes to the
existing text crum.  Step 2, `insertpm()` -> `insertnd()` on the POOM:

* `makegappm()` opens a gap (section 3.5) at `1.7`, up to the start of
  the next subspace, `2.1` (`findaddressofsecondcutforinsert()`): it
  slices the single crum into A ("hello ") and B ("world") and moves B,
  which lies between the two knives, right by the new width: its V
  displacement goes from `0.6` to `0.10`.  Links (subspace 2) do not
  move.  (Nothing is done when inserting at or after the end.)
* `doinsertnd()` -> `insertmorend()` descends to height 1, widening crums
  to the left if the new content lies before them (`makeroomonleftnd()`,
  `expandcrumleftward()`), choosing the son whose box contains the new
  span (`findsontoinsertundernd()`); `insertcbcnd()` then either extends
  an existing bottom crum -- when the new content continues it in both I
  and V and has the same `homedoc` (`isanextensionnd()`), as when typing
  at the end -- or adopts a new one (C in the table of section 2.2), and
  splits upwards if needed.

The spanfilade gets "`D` refers to `D.0.1.12` width 4" (section 5.3);
since that continues the existing entry for `D.0.1.1` width 11 (same
span key, same `homedoc`), in this small example `isanextensionnd()`
extends the existing crum to width 15 instead of adding one.

APPEND (`doappend()` -> `appendpm()`) inserts at the end of the text
subspace (`findvsatoappend()`).

### 5.3 Copy

COPY (`docopy()`; "vcopy" in some Xanadu literature) puts existing
content into a document at a V-position, sharing it rather than
duplicating it:

1. `specset2ispanset()`: the specs as I-spans;
2. `insertpm()`: for each I-span, `insertnd()` at the V-position, then
   advance the V-position by its width.  The V width is made from the I
   width's count at the V-position's last level (`tumblerintdiff()`), so
   the I width must be one-story.  I-spans that come from V-specs are; an
   I-span the client gives (an `s` item) whose width is zero, negative or
   across levels makes COPY (and CREATELINK, for its endsets) fail before
   anything changes (`ispanwidthsok()`, `src/do1.c`);
3. `insertspanf(..., DOCISPAN)`: record in the spanfilade that this
   document now refers to each I-span.

Example (`engine-edit.txt`, scenario `copy`): "hello" (V `1.1` width
`0.5` of `1.1.0.1.0.1`) copied to the end of "say " in `1.1.0.1.0.2`
gives "say hello"; the new document's POOM maps `1.5..1.9` to
`1.1.0.1.0.1.0.1.1..5` -- no new atoms are made.

### 5.4 Delete

DELETEVSPAN (`dodeletevspan()` -> `deletend()`, `src/edit.c`) edits the
POOM by descent (section 3.5) with knives at the start and end of the
V-span: what lies inside the span is freed (`subtreefree()`), what
follows it moves back by the width, what precedes it is unchanged.  Then
`recombine()`.  Nothing is removed from the
granfilade or the spanfilade: the atoms keep their I-addresses and stay
reachable from other documents and versions.  Deleting a document's whole
content resets its POOM to an empty one.

Example: deleting `1.3` width `0.4` from "hello big world" leaves "hebig
world".

### 5.5 Rearrange

REARRANGE (`dorearrange()` -> `rearrangepm()` -> `rearrangend()`) takes
three or four cuts, all V-positions in one subspace
(`checkcuts()`; others make the request fail).  The cuts are sorted
(`sortknives()`), the tree is cut, and each apex son is moved by the
offset of the section it is in (`rearrangecutsectionnd()`: the number of
cuts at or before its start), computed by `makeoffsetsfor3or4cuts()`:

* **3 cuts** `c0 < c1 < c2`: swap `[c0, c1)` and `[c1, c2)`.  Section 1
  moves by `c2 - c1`, section 2 by `-(c1 - c0)`; the rest stays.
  "hello world" with cuts `1.1 1.7 1.12`: "hello " moves by `0.5` to
  `1.6`, "world" by `-0.6` to `1.1`: "worldhello ".
* **4 cuts** `c0 < c1 < c2 < c3`: swap `[c0, c1)` and `[c2, c3)`, keeping
  `[c1, c2)` between them.  Section 1 moves by `c3 - c1`, section 2 by
  `(c3 - c2) - (c1 - c0)`, section 3 by `-(c2 - c0)`.  "ABCDEFGHIJ" with
  cuts `1.2 1.4 1.7 1.10`: "BC" by `0.6`, "DEF" by `0.1`, "GHI" by `-0.5`:
  "AGHIDEFBCJ".

The offsets are V-displacements and may be negative; adding them relies
on the round-trip rules of `docs/tumblers.md` section 4.  Cuts past the
end of the text are accepted and leave a gap (TODO 27).  Only V moves;
I-addresses and the spanfilade are untouched.

### 5.6 Create a version

CREATENEWVERSION (`docreatenewversion()`) allocates the version's address
(section 4) and its empty POOM (`createorglgr()`), after looking up the
original (a version of a document that does not exist fails before
anything changes), and copies the original's content into it (`docopyinternal()`, like COPY without the
open check), one span of the original's V-span set at a time
(`retrievevspansetpm()`: one span per subspace, or per piece if there are
gaps), each to the same V-address -- text at `1.x`, link references at
`2.x`.  The version shares every atom with
the original, so SHOWRELATIONOF2VERSIONS and FINDDOCSCONTAINING relate
them.

A new document's address must leave 4 places for its content's
addresses (`doc.0.1.N`, `doc.0.2.N`) and the spanfilade keys, one digit
longer than `doc` and than each link's `doc.0.2.N`, in the places a
tumbler of its width holds (`tumblerplaces()`: `NWIDEPLACES` with a digit
of 2^32 or more): `createorglgr()` refuses a deeper one (code 2), so with 20 places (the default) a chain
of versions from 1.1.0.1.0.1 ends at the 10th, of 16 digits.  The
copy cannot fail once the version is made; if it does, that is an
internal error.

### 5.7 Retrieve

* RETRIEVEDOCVSPAN: the apex's V extent (section 2.2).
* RETRIEVEDOCVSPANSET (`retrievevspansetpm()`): walk the POOM
  (`walkorglonvpm()`), collecting the V-span of every crum whose V width
  is one-story, into a list sorted by V-address (`putvspaninlist()`),
  then merge every run of adjacent spans into one
  (`cleanupvspanlist()`): the walk meets the crums in tree order, not
  always in V-order, so the list can hold several pieces of one
  stretch.  A document with text and a link gives two
  spans: `1.1` width `0.11` and `2.1` width `0.1`.
* RETRIEVEV (`doretrievev()`): specs -> I-spans -> the granfilade's
  bottom crums overlapping each I-span (`ispan2vstuffset()`,
  `retrieveinspan()` -> `findcbcinspanseq()`) -> text clipped to the span
  (`context2vtext()`), or, for an orgl in the span (a link in the link
  subspace), its address.

### 5.8 Links

**CREATELINK** (`docreatelink()`):

1. allocate the link's address in the home document (`D.0.2.1`, ...)
   and create its orgl (`createorglingranf()` with a `LINKATOM` hint);
2. put a reference to the link into the home document's link subspace:
   the link's address as a one-unit I-span (`tumbler2spanset()`), copied
   (`docopy()`) to the end of the document's V extent or `2.1`, whichever
   is later (`findnextlinkvsa()`);
3. turn the from, to and three specs into sporgls;
4. insert them into the link's own POOM at `1.1`, `2.1` and `3.1`
   (`insertendsetsinorgl()`), each piece with its source document as
   `homedoc`, and each piece once (an end given as a V-spec of several
   spans is stored once per span);
5. record each end in the spanfilade under the link's address, with span
   type 1, 2 or 3 (`insertendsetsinspanf()`).

A link records content, not positions: its ends are I-spans (with the
document each piece was given in), so every answer below that is in
V-positions lists *every* place the content has in the document concerned
-- an end made on one copy of transcluded text is both copies.  The
semantics of the requests below are what
`tests/unit/data/engine-links.txt` checks.

**FOLLOWLINK** (`dofollowlink()`): read the link's POOM in V
`[end, end + 1)` (`link2sporglset()`) to get the end's I-spans with their
`homedoc`s, and turn them back into specs (`linksporglset2specset()`):
each piece as V-spans of its own document (consecutive pieces of one
document make one V-spec), or as an I-span if it was given as one.  An
empty end (a link without a three-end) is an empty set; a link that does
not exist fails.

**RETRIEVEENDSETS** (`retrieveendsetsfromspanf()`, `src/spanf1.c`): for
each of the three end types, the parts of the content asked about that
are in such an end of some link.  Each V-spec is converted to I-spans one
V-span at a time; each I-span is looked up in the spanfilade in that end
type's range (`endhits()`), and each hit is clipped to the I-span asked
about, converted back to V in the *query's* document and clipped to the
V-span asked about (the content may be elsewhere in the document too;
the most specific answer, since a query can always be broadened to the
whole document).  A
hit found from an I-span item stays an I-span.  Each set is one V-spec per
document, in the order the documents first appear, then the I-spans, with
spans sorted and merged (`addtospanset()`): a part in several links is
reported once.  Example (D1 = "hello world"; links from "hello", from
"world", to "h"): RETRIEVEENDSETS of D1 `1.2`+2 gives the from-set
`1.2`+2 and empty to- and three-sets.

**FINDLINKSFROMTOTHREE** (`findlinksfromtothreesp()`): for each of the
from, to and three specs given, turn them into sporgls and search the
spanfilade for entries whose `SPANRANGE` overlaps them and whose span key
(span type, then link address) lies in that end's range restricted to the
home set (`sporglset2linkset()`, `sporglset2linksetinrange()`): each I-span
of the home set, prefixed with the span type, or the whole span type
without a home set.  Behead the span key to get the link's address.  The
link sets are kept sorted by address, without duplicates (`onlinklist()`),
and intersected (`intersectlinksets()`), so the result is the links that
match every end given, in address order.
FINDNUMOFLINKSFROMTOTHREE counts them; FINDNEXTNLINKSFROMTOTHREE returns
the first N whose address is greater than the last link given (zero: from
the start), none for N <= 0 -- paging by address goes on even if the last
link is no longer in the result.

**FINDDOCSCONTAINING** (`finddocscontainingsp()`): search the spanfilade
for crums in the `DOCISPAN` range (span keys `4` to `5`) whose
`SPANRANGE` overlaps the given I-spans, and behead the span keys to get
document addresses, without duplicates, in the order the I-spans are
searched.  The specs become I-spans through `specset2ispanset()`, which
keeps the specset's order (I-span items copied, V-specs converted) and
leaves the caller's list alone.  The spanfilade only grows (TODO 31), so
documents that once contained the content are reported too.

### 5.9 SHOWRELATIONOF2VERSIONS

`doshowrelationof2versions()` answers "which parts of these two
specsets are the same content, and where is each part in each?" as a
list of span pairs (document 1 position, document 2 position, width),
`showrelationof2specsets()` in `src/correspond.c`:

1. cut each specset into *pieces* (`versionpieces()`): the V-spans asked
   about are merged per document (all the V-specs' spans sorted by
   document and V-position, then merged where they overlap or touch, in
   one pass), and each POOM bottom crum within them gives a piece -- a
   V-span and the I-span it shows, clipped to the V-span asked about.
   I-span items are ignored (there is no V-position to report for them);
   a document that cannot be read fails the request (the documents are
   required in the order of their first V-spec);
2. sort the pieces of both specsets together by I-start and sweep them
   (`sweeppieces()`): each specset keeps a list of the pieces met so far
   that may still overlap a later one; a piece is paired with each piece
   on the other specset's list whose I-span reaches past its start (it
   starts at or before it, so they overlap), and the others are dropped
   from that list, as no later piece starts before their end.  Each pair
   of overlapping pieces gives a pair: the common part of their I-spans
   (`spanintersection()`) at the matching offsets into the two V-spans
   (`pairofpieces()`).  Content that appears twice in a version is paired
   at both places;
3. sort the pairs by the second position (document, then V-position), then
   the first, and merge each pair into the one it continues in both
   documents (whose end is its start), so that content sequential in both
   is one pair.  The continuation of a pair is found in a table of the
   pairs sorted by their starts (documents, first position, second), by
   halving.  A pair of positions, one in each document, lies in at most
   one piece of each specset, so in at most one raw pair: a pair has at
   most one continuation, and that comes later in the order of the answer
   (it starts later in the second document).  So each pair that is not a
   continuation begins a pair of the answer and takes in its
   continuations one after another.

Example: "helloworld" copied into a second document and "-" inserted at
its `1.6` gives two pairs: `1.1 <-> 1.1` width 5 and `1.6 <-> 1.7` width 5
(positions written as `doc.0.vposition`, `docidandvstream2tumbler()`).
The version scenario in `engine-crash.txt` shows four pairs after a
rearrangement, an insert and a delete; `relation-with-repeated-piece` in
`engine-edit.txt` a piece at two places.

The cost is O(P log P + K log K) for P pieces and K raw pairs (with the
retrievals of step 1, O(c log c) each: section 5.1); the sweep examines
each piece of a list at most once beyond the pairs it gives.
`relation-fragmented` in `engine-links.txt` bounds the work
(`relationsteps`, a count of the pieces examined and continuations
looked up: at most 4 x (pieces + pairs)), and `tools/bench.py relation`
times versions of thousands of pieces (`docs/storage.md` 2.11).  It
compared every piece of one specset with every piece of the other, and
merged each pair by scanning all earlier ones: `docs/history/algorithms.md`
section 4.

## 6. Where to look

| Topic | Files |
|---|---|
| tumbler arithmetic | `src/tumble.c`, `src/tumbleari.c`, `docs/tumblers.md` |
| wid/dsp arithmetic | `src/wisp.c` |
| tree walking, adopt/disown, levelpush | `src/genf.c` |
| searches and contexts | `src/retrie.c`, `src/context.c` |
| granfilade | `src/insert.c`, `src/granf1.c`, `src/granf2.c` |
| 2D insert, edits by descent, cut, split, recombine | `src/insertnd.c`, `src/edit.c`, `src/makeroom.c`, `src/ndcuts.c`, `src/split.c`, `src/recombine.c` |
| delete, rearrange | `src/edit.c` |
| POOM operations, V/I conversion | `src/orglinks.c` |
| spanfilade, links | `src/spanf1.c`, `src/spanf2.c`, `src/sporgl.c` |
| request logic | `src/do1.c`, `src/do2.c`, `src/correspond.c`, `src/fns.c` |
| consistency checks | `src/test.c` (`asserttreeisok()`, under `CHECK_ENF`) |
