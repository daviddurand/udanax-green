# Notes

Observations and open questions that are not (yet) TODO items or known
bugs: things noticed while working, with what was measured, for a later
decision.  When one is acted on, move it to `docs/TODO.md` (or fix it) and
remove it here; when one is settled, record the decision where it belongs
(the current doc, or `docs/history/`) and remove it.  Numbers are
permanent: a removed note or question leaves a gap.

## From TODO 39 (cut in bulk, recombine by V), 2026-12-26

1. **Reaped fragments are never merged.**  `recombinepm()` and
   `recombinend()` (`src/recombine.c`) merge only crums whose sons are in
   memory (`ishouldbother()` refuses a size of -1).  Under a small crum
   budget the brothers of a cut's fragments are often reaped, so the
   fragments stay: at the end of the long benchmark (`tools/bench.py run
   --sizes long`; 2026-12-31, commit a99956a) the POOM's leaves in memory
   have 5.7 sons on average with a 3 MB budget against 22.8 with 64 MB at
   1 KB blocks, and 11.2 against 48.3 at 2 KB (the same heights, 4 and 3
   levels; `docs/storage.md` section 2.11).  Reading the sons in to merge
   would cost block reads now and save nodes, reads and writes later; a
   policy decision.  (The `fanout-fragmented-poom` scenario in
   `tests/unit/data/engine.txt` sets a large budget because of this.)

2. **Where the CPU of an insert goes.**  Checkpoints are rare (the request
   log, TODO 4): in the long session at 4 KB blocks (64 MB, no syncs; 1.4
   s of CPU, 2026-12-31 at a99956a, profiled with macOS's `sample`) the
   three checkpoints are under 1% of the CPU.  About 40% is the inserts'
   cuts (`makecutsnd()`, about a third of it `setwispupwards()` after each
   cut) and about 25% `recombinepm()`, half of that `sonsbytes()` of the
   sons it compares, each proportional to the fan-out; TODO 67.  Computing
   a node's size once (kept with the node, or checked while packing
   instead of `sonsbytes()` before) would remove most of the `sonsbytes()`
   passes.  `eatbrossubtreend()` calls `setwisp()` on every son of the
   merged crum (a no-op: moving a son does not change its own sons'
   layout), but it does not show in the profile.

3. **Over-full crums during a cut are relieved one son at a time.**
   `makecutsbackuptohere()` (`src/ndcuts.c`) still calls
   `peeloffcorrectson()` -> `newpeelcrumoffnd()` while a crum has too many
   sons: each son goes to the first right brother with room (a room test
   costs the brother's sons) or a new one, with `makeroomonleftnd()` and
   `setwispupwards()` each -- the pattern TODO 39 removed from the cuts
   themselves.  Rarely reached now (a cut no longer adds sons to the crum
   it cuts, only one to its father per level and knife): only a crum that
   was over-full before the cut gets there, and 12,750 random edits under
   five settings (fan-outs of 3 and 4, a small crum budget) never made
   one (TODO 18, 2026-12-27).  `engine-versions.txt` reaches it by
   lowering `test.max_sons` after building wide trees.  So left alone;
   `peeloffcorrectson()` could also put a son into a brother on the other
   side of a cut, which the fixed-point loops (`cutsons()`,
   `makecutsnd()`) then cut again.

4. **Editing without cutting upper crums.**  Inserts, deletes and
   rearranges cut the POOM down from the apex so that the edit
   can classify the apex's sons (`newfindintersectionnd()` returns the
   apex).  An alternative: walk down only through the crums that straddle
   a cut and apply each section's action (shift, free, nothing) to whole
   subtrees at every level, slicing only bottom crums; no upper crum would
   be split, so no fragments and no recombine after inserts, and a
   checkpoint would write only the path.  With POOMs kept apart in V
   (`recombinepm()`) a cut passes through one crum per level, so batch
   cutting already gets most of the benefit; but the cuts are about 40%
   of an insert's CPU (note 2): TODO 67.

5. **POOMs grouped by V only.**  `recombinepm()` merges neighbours in V,
   so a POOM's crums can overlap widely in I, and lookups in a POOM by
   I-span (`ispan2vspanset()` -> `permute()`: FOLLOWLINK and
   RETRIEVEENDSETS converting I-spans back to V) may visit more crums
   than with the diagonal order.  (SHOWRELATIONOF2VERSIONS reads its
   documents' POOMs by V since TODO 58, `docs/algorithms.md` 5.9, and
   FINDDOCSCONTAINING searches only the spanfilade.)  The links benchmark
   did not change when POOMs began to be grouped by V
   (`docs/history/storage.md` section 7), but its documents are
   barely edited; a workload with heavily edited, transcluded documents
   followed by I-lookups would show it.

6. **The second cut of an insert.**  `makegappm()` cuts at the insertion
   point and at the start of the next subspace (`2.1` for text,
   `findaddressofsecondcutforinsert()`), so that links do not move.  In a
   document without links nothing straddles `2.1`; with links, a crum
   holding both text and links is split there at every insert until the
   two are apart, and `recombinepm()` can merge a text crum with a link
   crum that is its neighbour in V, which the next insert splits again.
   Not measured: the benchmarks' link documents are not edited after the
   links are made.

## From TODO 36b (one node per block), 2026-12-26

8. **RSS with small budgets.**  With slabs (TODO 36b) the peak RSS with
   a 3 MB crum budget is several times crum memory: 10 to 26 MB in the
   benchmarks (`docs/storage.md` section 2.11, 2026-12-29; the long
   session 20.7 MB at 2 KB blocks with a peak of 5.2 MB of crums,
   2026-12-31): slabs of many sizes, freed and allocated as the reaper
   churns, fragment the heap, where the per-size free queues before them
   reused blocks of one size.  Rounding slab sizes to powers of two
   (measured after TODO 36b: 12.5 MB instead of 13 for the long session,
   and more block reads) was not kept.  At the default budget nothing is
   reaped and the RSS is 1.3 to 1.5 times crum memory.
   Only small budgets are affected.  (A granfilade leaf's slab is also
   larger than it needs: the `REVIEW(c17)` note in `src/corediskin.c`.)

## From TODO 40 (links and version comparison), 2026-12-26

16. **No test has a link whose address starts with a digit of 100 or
    more** (the range the old default home set left out); such
    addresses are hard to make.

## From TODO 18 (engine tests), 2026-12-27

18. **Paths no request takes.**  `retrieve()` of a POOM or the spanfilade
    (`findcbcnd()`, `src/retrie.c`): its only caller is `isaexistsgr()`,
    on the granfilade.  The homedoc restriction of
    `retrieverestricted()`: no caller passes one, and a document's POOM
    could not use it anyway -- its crums all have homedoc 0, because
    INSERT, COPY and CREATENEWVERSION insert content as I-spans; only a
    link's POOM records the document each piece came from.
    `takenephewnd()` (`src/recombine.c`): `ishouldbother()` lets
    `takeovernephewsnd()` run only when the two brothers fit together,
    so it always eats the whole brother.  The non-apex branch of
    `makecutsdownnd()` (`src/ndcuts.c`): it is called on the apex only.
    The first two are tested through driver ops (`retrievend`,
    `retrieverestricted` in `engine.txt`).

19. **A sonless upper crum does not occur.**  The `retr` fix in
    `findcbcnd()` (it was uninitialized when the father had no sons)
    cannot be shown: every POOM keeps a bottom crum, of zero width when
    the document is empty or emptied, so no upper crum is ever sonless
    when a search reaches it.

## Open questions

Decisions still to be made, raised by the notes above (questions 1 to 6
come from the TODO 39 section, 11 from the TODO 18 section).

1. **Should recombine read reaped sons in to merge fragments?**  The
   costs and savings are in note 1.  Always, never, or only when the
   fragment is small (say under a quarter of a block)?
3. **Replace the one-son-at-a-time relief of over-full crums during a
   cut?**  Leave it (note 3), or replace it with one split by V
   (`splitcrumnd()`) followed by another pass of the cuts?
5. **Is the V-only grouping of POOMs acceptable for I-lookups?**  Measure
   a workload of heavily edited, transcluded documents followed by
   FOLLOWLINK and RETRIEVEENDSETS (note 5) before deciding whether
   POOMs need a different merge order.
6. **Does the second cut of an insert need to split anything?**  Measure
   editing documents that have links (note 6); if crums holding both text
   and links keep being split and merged again, keep `recombinepm()` from
   merging across the subspace boundary.
11. **Keep or remove the paths no request takes** (note 18): the POOM
    branch of `retrieve()`, `takenephewnd()`, the non-apex branch of
    `makecutsdownnd()`?  (The homedoc restriction stays, for TODO 57.)
