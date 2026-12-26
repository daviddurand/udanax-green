# Notes

Observations and open questions that are not (yet) TODO items or known
bugs: things noticed while working, with what was measured, for a later
decision.  When one is acted on, move it to `docs/TODO.md` (or fix it) and
remove it here.

## From TODO 39 (cut in bulk, recombine by V), 2026-12-26

1. **Reaped fragments are never merged.**  `recombinepm()` and
   `recombinend()` (`src/recombine.c`) merge only crums whose sons are in
   memory (`ishouldbother()` refuses a size of -1).  Under a small crum
   budget the brothers of a cut's fragments are often reaped, so the
   fragments stay: the long benchmark's POOM is 4 levels high with 13 to
   16 sons per node at 3 MB, against 3 levels and 21 to 24 at 64 MB
   (`docs/storage.md` section 2.11).  Reading the sons in to merge would
   cost block reads now and save nodes later; a policy decision.  (The
   `fanout-fragmented-poom` scenario in `tests/unit/data/engine.txt` sets a
   large budget because of this.)

2. **What is left of the CPU at 4 KB blocks.**  The long session at 4 KB
   (1.9 s) is now mostly the checkpoint -- packing the modified nodes
   (`uniqueoutloaf()`) and `fitsubtree()`'s `toomanysons()` ->
   `sonsbytes()` for every modified crum -- and `recombinepm()`'s
   `sonsbytes()` of the modified sons, each proportional to the fan-out.
   Computing a node's size once (e.g. checking the size while packing,
   instead of `sonsbytes()` before) would remove one pass per modified
   node.  Also `eatbrossubtreend()` calls `setwisp()` on every son of the
   merged crum, which should be a no-op (moving a son does not change its
   own sons' layout) and costs the square of the fan-out above the leaves.

3. **Over-full crums during a cut are relieved one son at a time.**
   `makecutsbackuptohere()` (`src/ndcuts.c`) still calls
   `peeloffcorrectson()` -> `newpeelcrumoffnd()` while a crum has too many
   sons: each son goes to the first right brother with room (a room test
   costs the brother's sons) or a new one, with `makeroomonleftnd()` and
   `setwispupwards()` each -- the pattern TODO 39 removed from the cuts
   themselves.  Rarely reached now (a cut no longer adds sons to the crum
   it cuts, only one to its father per level and knife), so left alone;
   `peeloffcorrectson()` could also put a son into a brother on the other
   side of a cut, which the fixed-point loops (`cutsons()`,
   `makecutsnd()`) then cut again.

4. **Editing without cutting upper crums (not pursued).**  Inserts,
   deletes and rearranges cut the POOM down from the apex so that the edit
   can classify the apex's sons (`newfindintersectionnd()` returns the
   apex).  An alternative: walk down only through the crums that straddle
   a cut and apply each section's action (shift, free, nothing) to whole
   subtrees at every level, slicing only bottom crums; no upper crum would
   be split, so no fragments and no recombine after inserts, and a
   checkpoint would write only the path.  With POOMs kept apart in V
   (`recombinepm()`) a cut passes through one crum per level, so batch
   cutting already gets most of the benefit; worth reconsidering if the
   cuts show up in profiles again.

5. **POOMs grouped by V only.**  `recombinepm()` merges neighbours in V,
   so a POOM's crums can overlap widely in I, and lookups by I-span
   (`ispan2vspanset()`: links, FINDDOCSCONTAINING, comparing versions)
   may visit more crums than with the diagonal order.  The links benchmark
   did not change (`docs/storage.md` section 2.11), but its documents are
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

## Open questions

Decisions still to be made, raised by the notes above (numbers refer to
the TODO 39 section).

1. **Should recombine read reaped sons in to merge fragments?**  Under a
   small crum budget the fragments next to reaped brothers are never
   merged (note 1).  Reading them in costs block reads at the time and
   saves nodes, reads and writes later.  Always, never, or only when the
   fragment is small (say under a quarter of a loaf)?
2. **Fold the size check into packing?**  `fitsubtree()` computes the
   size of every modified node with `sonsbytes()` before the checkpoint
   packs the same node (note 2).  Checking the size while packing, and
   splitting only when the packed loaf does not fit, would remove one pass
   per modified node -- most of what is left of the CPU at 4 KB blocks.
   Worth doing now, or with TODO 36b, which changes what a node is on
   disk?
3. **Replace the one-son-at-a-time relief of over-full crums during a
   cut?**  `peeloffcorrectson()` (note 3) is rarely reached now; leave it,
   or replace it with one split by V (`splitcrumnd()`) followed by
   another pass of the cuts?
4. **Edit by descent instead of cutting?**  Shifting or freeing whole
   subtrees on the way down, with no upper crum split (note 4), would
   write only the path of an edit and need no recombine after inserts.
   Pursue it, or only if the cuts show up in profiles again?
5. **Is the V-only grouping of POOMs acceptable for I-lookups?**  Measure
   a workload of heavily edited, transcluded documents followed by link
   following and version comparison (note 5) before deciding whether
   POOMs need a different merge order.
6. **Does the second cut of an insert need to split anything?**  Measure
   editing documents that have links (note 6); if crums holding both text
   and links keep being split and merged again, keep `recombinepm()` from
   merging across the subspace boundary.
