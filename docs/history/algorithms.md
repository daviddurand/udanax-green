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
`tests/unit/data/engine-links.txt` checks it.  The decisions taken without
the user are still open (`docs/NOTES.md` note 15).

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
