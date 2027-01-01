# Algorithms: history

How the tree maintenance of `docs/algorithms.md` came to be as it is: what
it replaced and why.  Nothing here describes the current code; where it
disagrees with `docs/algorithms.md`, that document is right.  The
measurements quoted are in `docs/history/storage.md` section 7.  TODO
numbers are those of `docs/TODO.md` (a done item is deleted there; the
git history keeps its text).

## 1. The fan-out by count (until TODO 36a, 2026-12-26)

The original limits were counts: 6 sons for an upper crum
(`MAXUCINLOAF`), 4 for a POOM or spanfilade leaf (`MAX2DBCINLOAF`), and 1
bottom crum per granfilade leaf (`MAXBCINLOAF`), so that a text crum of
`GRANTEXTLENGTH` bytes would fit.  With several loaves packed into a
block, a loaf that did not fit anyway was refused with `gerror()` (TODO
17).  TODO 36a made the fan-out by bytes, as a step towards one node per
block (TODO 36b).

Under the count limits:

* **The 2D split peeled off one son** -- the one with the largest key --
  into a new brother of its own (`peelcrumoffnd()`).  That made
  degenerate trees: the father stayed full and split again at the next
  insert, and the grandfather filled with one-son crums; the benchmarks
  found POOMs 190 levels high after 8,000 inserts, and a spanfilade 78
  levels high, with 1.0 to 1.4 sons per upper crum.
* **The granfilade's takeover**: any crum with room took its brother's
  sons until it was full (now: only a crum less than half full, up to the
  75% fill target).
* **An apex always had room for 5 sons**, one per section between the
  cuts; by bytes it need not, and the cutting pushed a level and cut again
  for ever until an apex with too few sons was left over-full and split
  after the edit.
* **The 2D partial takeover** (`takeovernephewsnd()` -> `takenephewnd()`)
  was never reached: a trace over all the engine tests found 367 merges
  and no takeovers.

Measuring TODO 36a also removed two cubic cases: the room test for every
uncle in `peelsoncorrectly()`, and the sizes of every pair of brothers in
`recombineseq()` (8.6 s and 4.2 s of CPU in the medium edits).

## 2. Cutting in bulk, recombining POOMs by V (TODO 39, 2026-12-26)

With the fan-out by bytes, three things made the edits slow and the POOMs
fragmented:

* **The sons beyond a cut moved one at a time**, each to the first uncle
  beyond the cut with room or to a new one, each followed by
  `setwispupwards()`: quadratic in the fan-out per level -- 12 s of CPU
  for the medium edits at 4 KB blocks.  `cutcrumnd()` and
  `transfersons()` now move them as one batch (2.0 s).
* **Shifting a displacement marked the son modified**: `setwispnd()`,
  `expandcrumleftward()`, `makegappm()`, `rearrangend()` and
  `fixdspsofbroschildren()` marked every son they shifted, so a cut, merge
  or gap rewrote (and first read in) a node for each son of the crums it
  touched, although the displacement is recorded in the father's node.
  They now mark the father.
* **POOMs were recombined in the diagonal order** (V + I) with any pair
  merged, as the spanfilade still is.  Merged POOM crums then spanned
  wide, overlapping V ranges -- in a document edited at random places I
  grows with time and V does not -- and each insert's cut split several
  crums per level (3 leaves per insert in the long benchmark at 1 KB, 12
  at 4 KB), which recombine then merged again.  `recombinepm()` merges
  only neighbours in V, so a cut passes through one crum per level.  The
  links benchmark did not change (its documents are barely edited; the
  open question is `docs/NOTES.md` note 5).

Before TODO 39, `insertnd()` recombined only after a split, so the long
session's POOM (8,000 inserts at random places) was 23 levels high with
about 2 bottom crums per leaf; recombining after every insert, before the
cuts were batched, made it 3 levels high but took 22 s of CPU instead of
1.3.

## 3. The link and version-comparison semantics (TODO 40, 2026-12-26)

Settled with the user when the bugs in links and SHOWRELATIONOF2VERSIONS
were fixed; `docs/algorithms.md` 5.8 and 5.9 describe the result, and
`tests/unit/data/engine-links.txt` checks it.  Five further decisions,
taken without the user while fixing them and listed for review in
`docs/NOTES.md` (note 15, open question 7), were accepted by the user on
2026-12-31 (the second list below).

- RETRIEVEENDSETS: each spanfilade hit is clipped to the I-spans asked
  about, converted to V in each *query* document that holds it, and
  clipped to the V-spans asked about ("most specific: a query can always
  be broadened to a whole document"); one V-spec per document, spans
  sorted and merged.
- FINDLINKSFROMTOTHREE: the home set restricts the links' addresses; no
  home set means all links; results sorted by address, no duplicates.
- FINDNUMOFLINKSFROMTOTHREE and FINDNEXTNLINKSFROMTOTHREE were enabled
  (they were off in every front end); "after LASTLINK" means a greater
  address, whether or not LASTLINK is in the result; N <= 0 gives none.
- SHOWRELATIONOF2VERSIONS ignores I-span items in its specsets.
- FOLLOWLINK of an empty end is an empty set; a link end of several spans
  is stored once per span (fixed at the user's request: it used to be
  stored with repeated pieces).

Taken without the user, accepted 2026-12-31:

- A link records content (I-spans), not V-positions, so FOLLOWLINK and
  RETRIEVEENDSETS report *every* place the content has in the document
  concerned: an end made on one copy of transcluded text comes back as
  both copies.  Inherent in the I-based design rather than chosen:
  reporting only the places that were linked would need links that
  record positions.
- RETRIEVEENDSETS: a hit found from an I-span item is reported as an
  I-span, clipped to it; the I-spans follow the V-specs in the result.
- SHOWRELATIONOF2VERSIONS orders its pairs by the second position
  (document, then V-position), then the first, and merges a pair into
  *any* earlier pair it continues in both documents, not only the one
  just before it in that order (kept by TODO 58's sweep).
- The expected value of `relation-with-repeated-piece`
  (`tests/unit/data/engine-edit.txt`, via `tools/testgen/edit_extra.txt`)
  was changed: "abc" at 1.8 and "def" at 1.11 of the version are the
  original's "abcdef" in sequence, so they are one triple, 1.1 <-> 1.8
  width 6.
- FINDDOCSCONTAINING keeps the order in which the I-spans are searched
  (not sorted).

## 4. SHOWRELATIONOF2VERSIONS by comparing every pair of pieces (until TODO 58, 2026-12-31)

`showrelationof2specsets()` (`src/correspond.c`), as rewritten for TODO
40, cut each specset into pieces as it does now, but merged the V-spans
asked about with `addtospanset()` (an insertion into a sorted list, which
then rescanned the whole list: quadratic in the request's V-spans) and
found each document's entry by a linear search.  It then compared every
piece of the first specset with every piece of the second
(`pairofpieces()` n x m times, twice: once to count the pairs, once to
fill them), sorted the pairs into the order of the answer, and merged
each pair into any earlier one it continued by scanning all of them
(quadratic in the number of pairs k).  The retrievals that cut the
documents into pieces put each POOM bottom crum's context into a sorted
linked list as it was found (`incontextlistnd()`, `src/context.c`),
quadratic in the crums of a retrieval; the granfilade's retrieval
(`findcbcinspanseq()`) appended each context by walking the whole list.
Fine for versions of a document with a few crums, not for large,
fragmented ones (decided 2026-12-27): with one-byte pieces (a document of
every other byte of another, its versions), N = 4,000 pieces took 0.5 to
2.6 s a request, N = 16,000 7.8 to 51 s (`tools/bench.py relation`;
`docs/storage.md` 2.11 has the figures since).  Of the two replacements in
the TODO item -- a sort-and-sweep of the pieces by I-start, or a lookup
of each piece of the smaller set in the other document's POOM restricted
in I (`retrieverestricted()`, as `sporgl.c` does) -- the sweep was chosen
(2026-12-31, with the user): all in `correspond.c`, no V-restriction to
apply again per document; the merge through a sorted table of the pairs'
starts rather than a hash table of their ends (no hash of tumblers
needed).  The answers are the same, order included (the existing cases,
1,300 random sessions compared with the old build, and model-checked
specsets of several documents and V-spans in `engine-versions.txt`).  The same measurements showed COPY and CREATENEWVERSION quadratic in
the pieces they insert: `insertnd()` recombined the POOM after every
piece (and the spanfilade after every one that split a crum), and
`recombine()` looks at every crum modified in the request, so all the
earlier pieces again (7.2 s for a version of 16,000 pieces); and
`span2spanset()` appended each span with `onitemlist()`, which walked
the whole list.  Recombining once per request was chosen with the user
over a per-edit modification stamp (closer to the old trees, but a
change to `crumchanged()`'s users); the trees after a copy of 16,000
pieces are the same.

## 5. Editing by descent (TODO 67, 2026-12-31 to 2027-01-01)

Until TODO 67 every edit of a POOM cut the tree from the apex at its
knives (`makecutsnd()`, with fixed-point loops over the sons of every crum
on the way, `setwispupwards()` after each cut and `recombine()` merging
the pieces again); since, inserts and deletions edit it by descent and
rearrangements cut it by descent in one pass (`docs/algorithms.md` 3.4
and 3.5), and the cutting code is gone.  The design study that measured
the question and then recorded each step as it was built follows as it
was written (it was `docs/design/edit-by-descent.md`).  The model of
descent it describes (`measureedit()`, the `W_M*` counters) was removed
with the cutting code; the measurement build keeps the tumbler operations
by call site.

A design study (2026-12-31, for TODO 67, with what it found for TODO 70):
how much work an edit of a POOM does by cutting, what editing by descent
would do instead, and what the tumbler operations handle.  It measures and
models.  Inserts and deletions work by descent since
(`docs/algorithms.md` 3.5; what they do now is in section 6);
rearranges are still cut, and a 2D crum's sons are not yet kept in V
order.  The enfilades and the cuts are described in
`docs/algorithms.md`, the tumblers in `docs/tumblers.md`, the earlier study
of tumbler CPU in `docs/history/tumblers.md` (the TODO 71 study).  Figures are from macOS on
Apple silicon, master 570a7ce plus the measurement tools (below), 64 MB of
crum budget unless said otherwise; *estimates* are marked as such.

### 5.1 The question

After TODO 69 an edit's CPU is still mostly per-son walks, and grows with
the block size: in the long session at 2 and 4 KB the inserts' cuts are
48 and 51% of the CPU and `recombinepm()` 15 and 17% (`docs/NOTES.md`
note 2); 4 KB blocks cost 40 to 60% more CPU in the edits than 2 KB
(`docs/storage.md` 2.11).  Two ways to less arithmetic were proposed: do
fewer operations (TODO 67, editing by descent instead of cutting) or
shorter ones (TODO 70, the digits that brothers share stored once, so that
an operation handles only the differences).  Which operations are there,
and how long are they?

### 5.2 How it was measured (tools)

* **The work of the edits** (`xustats.work[]`, `headers/stats.h`; always
  compiled, plain counters), summed per request type in the stats file
  ("# work" lines): `whereoncrum()` calls, sons visited by `setwispnd()`
  and by `sonsbytes()`, displacements shifted by an edit, upper crums
  split by a cut, bottom crums sliced, crums split for size, brothers
  merged, nephews taken over.
* **The measurement build** (`make MEASURE=1`, build directories tagged
  `-m`; `XU_MEASURE`, `headers/config.h`).  Before each edit's cuts,
  `measureedit()` (`src/ndcuts.c`) runs a model of editing by descent on
  the same knives and changes nothing (section 3).  And `tumblercmp()`,
  `tumbleradd()` and `tumblersub()` record, per call site -- the return
  addresses into the caller and into its caller, found through the frame
  pointers the build keeps -- the digits each call handles and how many of
  them are the same in both operands ("# tumblerop" lines).  The build does
  not inline, so its timings are not the engine's; only its counts are
  used.
* `tools/bench.py run --measure DIR` runs the benchmarks of
  `docs/storage.md` 2.11 with that build and keeps each session's stats
  file; `tools/editwork.py [--sites] DIR/*.tsv` summarizes them (call
  sites symbolized with `nm` and `atos`).

The runs: `tools/bench.py run --sizes long,medium --budgets 3,64 --blocks
1024,2048,4096,8192 --measure DIR`, and the long session with 30,000
inserts at 2 and 4 KB.

### 5.3 Cutting against descent

**What an edit does today** (`docs/algorithms.md` 3.4): `makecutsnd()`
cuts the POOM down from the apex at each knife (two for an insert or a
delete, three or four for a rearrange): it tests every son of each node on
the way against the knives (`whereoncrum()`, in fixed-point loops), splits
every upper crum a knife passes through (`cutcrumnd()`), and refits the
wisps of the crums above after each cut (`setwispupwards()`, a walk over
all the sons of each); then the edit shifts, frees or moves the sons of
the node where the sections meet; then `recombinepm()` merges the crums
the cuts split (sizing the pairs with `sonsbytes()`).

**The model of descent** (`measureedit()`): from the apex down, only
through the crums a knife passes through.  At each node visited, every son
is classified against the knives: a son a knife passes through is
descended into (a bottom one would be sliced); any other lies in a section
between knives and would be shifted, freed or moved whole -- one
operation, its subtree untouched.  Counted: the nodes visited, the sons
classified (and, with the sons kept in V order, a binary search per knife
instead), the sons wholly past a knife (in the first section past it, an
insert's shift, and in later ones), the slices, the nodes where a knife
passes through more than one son, and the nodes whose sons are not in
memory (not modelled).  It assumes one wisp refit per node visited, done in
O(1) (an insert widens its ancestors by the inserted width in V and
extends their reach in I; a delete needs a walk only where the son that
went set the minimum or the maximum).

**Sons touched per edit** -- cutting: `whereoncrum()` calls + sons
visited by `setwispnd()` and `sonsbytes()` + shifts; descent: sons
classified (or the binary searches) + sons wholly past a knife + slices
+ one per node visited:

| session | block | cutting | descent | descent, V order |
|---|---|---|---|---|
| long, an insert | 1 KB | 1,317 | 96 | 61 |
| long, an insert | 2 KB | 2,020 | 159 | 82 |
| long, an insert | 4 KB | 3,773 | 292 | 125 |
| long, an insert | 8 KB | 5,163 | 444 | 176 |
| long (30,000 inserts), an insert | 4 KB | 4,014 | 318 | 139 |
| medium edit: insert / copy / rearrange / delete | 2 KB | 1,551 / 1,586 / 2,128 / 927 | 78 / 97 / 136 / 61 | 45 / 58 / 92 / 34 |
| medium edit: insert / copy / rearrange / delete | 8 KB | 3,310 / 3,767 / 4,466 / 1,934 | 181 / 226 / 298 / 148 | 81 / 103 / 157 / 63 |

So descent would touch **12 to 20 times fewer sons** per edit, of every
kind, and 25 to 40 times fewer with the sons in V order.  From 1 to 8 KB
cutting grows 4 times, descent with V order 2.9 times.

**An insert in detail** (the long session, 30,000 inserts, 4 KB):
cutting makes 1,703 `whereoncrum()` calls, visits 1,712 sons in
`setwispnd()` and 586 in `sonsbytes()`, splits 1.7 upper crums that
recombine merges again (1.7 merges), slices 1 bottom crum and shifts 13
displacements; the measurement build counted about 4,000 tumbler compares
and 3,500 additions per insert (the medium edit's inserts: 4,031 and
3,545).  Descent would visit 2.7 nodes, classify 211 sons (31 compares
with V order), shift 104 and slice 1.

**What is left linear in the fan-out** under descent with V order: the
shift of the brothers past the edit on each level (104 sons an insert
above).  Removing it would mean a POOM's V displacements relative to the
left brother, as the granfilade's are -- every lookup then a running sum
over the brothers, and the I dimension unchanged; a trade-off to measure
when it matters.

**The precondition holds.**  In every session (about 60,000 modelled
edits, every block size and budget) no node had a knife passing through
more than one son: a POOM's levels are disjoint in V (`recombinepm()`,
`docs/algorithms.md` 3.3), so descent follows one crum per level and
knife.  With a 3 MB budget many nodes on the way had their sons reaped
(up to half the inserts' paths), and the model does not read them; the
figures above are with 64 MB, where 225 of the medium edit's 4,902
inserts met a node not yet read (documents opened cold).  Editing by
descent reads the sons on its path, as cutting does.

### 5.4 The tumbler operations: how long, and how much shared

Mean digits handled per operation (a compare: the significant digits of
the longer operand; an addition: the digits of the answer), and the mean
of them that are the same in both operands (a compare: the leading digits
that agree, at the same level and sign; an addition: the augend's digits
above the addend's level, copied unchanged) -- what an operation on the
differences alone would not touch:

| session (2 KB) | compare: digits / shared | addition: digits / shared | shared, of the digits |
|---|---|---|---|
| long (edits in V) | 1.4 / 0.3 | 1.9 / 0.8 | 22 to 42% |
| medium edit | 3.5 / 1.6 | 3.6 / 2.0 | 45 to 56% |
| medium load | 5.9 / 3.4 | 5.9 / 4.2 | 57 to 71% |
| medium links | 7.9 / 4.2 | 7.2 / 4.4 | 52 to 62% |
| medium read-hot | 8.1 / 4.9 | 6.8 / 5.0 | 60 to 73% |

The edits' own operations are short: a POOM's displacements are relative
to the father, and a V-position has two digits, so there is little prefix
to share; their cost is the number of operations (section 3).  The long
operands are the I-side walks, at absolute I-addresses (`doc.0.1.N`),
whose prefix every brother shares: `intervalcmp()` under `whereoncrum()`
in the granfilade (`findcbcseqcrum()`, `findpreviousisagr()`: retrieving
text and allocating addresses) is 31% of the medium load's tumbler
operations and a third of the links session's, 7.3 digits of which 5
shared; `dspadd()` 6.5 digits, 5 shared; the spanfilade's
`findsontoinsertundernd()` 9 digits, 5 shared; `crumqualifies2d()` (link
and restricted searches) 8.2 digits, but only about 2 shared.  Those walks
build each son's absolute address (the father's offset plus the son's
displacement or width) and compare it with an absolute target, so the
shared prefix is handled once per son.  Subtracting the node's offset from
the target once per node, and comparing the sons' relative values with
it, would leave only the differences -- in memory, without TODO 70's change
of the packed form (*estimate*: 50 to 70% of the digits those walks handle).

### 5.5 Recommendation: the order of TODO 67, 9 and 70

1. **TODO 67 first**, all the way: editing by descent for inserts, then
   deletes, then rearranges (the same invariants, so the cutting code can
   stay for the kinds not yet converted), with a 2D crum's sons kept in V
   order.  It removes 95 to 97% of the per-son work of the edits, makes
   their cost grow far more slowly with the block size, and leaves nothing
   for recombine to merge after an insert (leaves still split when full).
2. **TODO 9 next** (`docs/history/tumblers.md` (the TODO 71 study)), sized to the operations
   that remain after 67 -- measured again with `tools/bench.py --measure`.
3. **TODO 70 last**: the shared prefixes, in memory first (the relative
   probe of section 4, and a prefix shared by a node's sons in the form
   9 chooses), then on disk (a format change) where the node histogram
   says it pays.

### 5.6 Inserts and deletions by descent, as built

Built 2026-12-31 (`makegappm()`, `docs/algorithms.md` 3.5): the gap is
opened by descent, with every son of a node on the path classified (the
sons are not in V order yet), each node refitted once by a walk over its
sons, and no recombine after an insert unless something was split.  The
insertion that follows (`doinsertnd()`) refits only up to the first crum
whose wisp did not change.  Sons touched per insert (the same counters as
section 3; the long session, 64 MB):

| block | cutting | descent, as built | the model's descent (the gap only) |
|---|---|---|---|
| 1 KB | 1,317 | 425 | 96 |
| 2 KB | 2,020 | 714 | 159 |
| 4 KB | 3,773 | 1,247 | 292 |
| 8 KB | 5,163 | 1,974 | 444 |

At 2 KB: 243 `whereoncrum()` calls, 246 sons visited by `setwispnd()`,
167 by `sonsbytes()`, 59 shifts; in the medium edit 870 per insert and
854 per copy against 1,551 and 1,586.  The model counted the gap alone;
the rest is the insertion, which classifies the sons of each node on its
path again (`findsontoinsertundernd()`) and sizes the nodes it changes
for the split test (`toomanysons()`).  CPU (best of two runs, 64 MB; 1 /
2 / 4 / 8 KB): the long session 0.56 / 0.72 / 1.11 / 1.50 s by cutting,
0.33 / 0.40 / 0.56 / 0.82 by descent; with 30,000 inserts 3.01 / 4.77 s
at 2 / 4 KB, now 1.61 / 2.36; the medium edit 0.50 / 0.65 / 0.93 / 1.29,
now 0.41 / 0.52 / 0.73 / 0.99.  Profiled (`sample`, the long session with
30,000 inserts at 2 KB): the gap's walk 24% of the CPU, most of it
`whereoncrum()` on every son of the nodes on the path; the insertion 24%,
of which the split tests' `sonsbytes()` 11%.  The sons in V order (a
binary search per knife, in the gap and in the insertion) and sizes kept
incrementally are what would remove most of the rest.

Deletions followed (`deletend()` by descent, the same walk with the
span freed and what follows moved back; a crum on the path that starts
inside the span re-expressed relative to the span's start, so that no
displacement becomes negative, `docs/algorithms.md` 3.5).  Sons touched
per deletion in the medium edit (64 MB): 927 by cutting, 235 by descent
at 2 KB (the model: 61), 1,932 and 491 at 8 KB (the model: 148); merges
after a deletion 0.4 and 0.2 per deletion before, none since.  CPU of the
medium edit (best of two runs; 1 / 2 / 4 / 8 KB) 0.41 / 0.52 / 0.73 /
0.99 s with inserts by descent, 0.37 / 0.47 / 0.68 / 0.92 with deletions
too.

**The sons in V order, reconsidered** (2027-01-01).  Section 3's "descent,
V order" column counted a binary search per knife.  A crum's sons are a
linked list (`leftson`, `rightbro`), so there is nothing to search: in V
order a walk could stop after the last knife, but an insert's or a
deletion's sons after the first knife are shifted anyway, so only a
document's link subspace would be skipped.  The remaining per-son cost
was cut instead without changing the structure: an insert's wisps
refitted by growth (`growwispupwards()`, and the gap's nodes widened to
the furthest reach of the sons that moved), the gap no longer sizing the
leaf the insertion sizes again, and the sons compared with positions made
relative to the node once (`whereonson()`, `docs/tumblers.md` section 4).
Sons touched per insert in the long session: 425 / 714 / 1,247 / 1,974
at 1 / 2 / 4 / 8 KB before, 257 / 407 / 701 / 1,039 after (sons refitted
246 to 7 at 2 KB); CPU (best of two) 0.33 / 0.40 / 0.55 / 0.81 s before,
0.25 / 0.30 / 0.36 / 0.47 after; with 30,000 inserts 1.61 / 2.36 s at 2 /
4 KB, now 1.21 / 1.56; the medium edit 0.37 / 0.47 / 0.68 / 0.92, now
0.34 / 0.43 / 0.60 / 0.81.  What is left per insert at 2 KB: 243 sons
classified (by the gap and again by `findsontoinsertundernd()`), 98 sized
(the leaf, for the split test) and 59 shifted.  Going further would take
a per-node array of sons (a binary search, the array kept by every
adoption and disowning) or V displacements relative to the left brother
(a shift in O(1), every lookup a running sum), and a size kept up to date
as the sons change.

**Rearrangements** (2027-01-01) were left to the last: by plain descent a
node on the path would get sons moved outside its V range and overlap its
brothers.  They are cut instead, by descent and in one pass
(`cutdownpm()`), which gives the shape the cuts gave -- each son of the
apex between two knives -- so the moves, `recombine()` and the split of
the apex follow as before, with the same crums split, sliced and merged.
Sons touched per rearrangement in the medium edit (64 MB): 487 / 715 /
1,019 / 1,405 at 1 / 2 / 4 / 8 KB, against 1,520 / 2,152 / 3,071 / 4,404
by the cuts; the medium edit's CPU 0.31 / 0.39 / 0.55 / 0.75 s, against
0.34 / 0.43 / 0.60 / 0.81 (best of two runs).
