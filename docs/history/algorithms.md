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
