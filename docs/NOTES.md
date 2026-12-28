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
   fragments stay: the long benchmark's POOM is 4 levels high with 13 to
   16 sons per node at 3 MB, against 3 levels and 21 to 24 at 64 MB
   (`docs/storage.md` section 2.11).  Reading the sons in to merge would
   cost block reads now and save nodes, reads and writes later; a policy
   decision.  (The `fanout-fragmented-poom` scenario in
   `tests/unit/data/engine.txt` sets a large budget because of this.)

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
   it cuts, only one to its father per level and knife): only a crum that
   was over-full before the cut gets there, and 12,750 random edits under
   five settings (fan-outs of 3 and 4, a small crum budget) never made
   one (TODO 18, 2026-12-27).  `engine-versions.txt` reaches it by
   lowering `test.max_sons` after building wide trees.  So left alone;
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
   cutting already gets most of the benefit.

5. **POOMs grouped by V only.**  `recombinepm()` merges neighbours in V,
   so a POOM's crums can overlap widely in I, and lookups by I-span
   (`ispan2vspanset()`: links, FINDDOCSCONTAINING, comparing versions)
   may visit more crums than with the diagonal order.  The links benchmark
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

7. **The checkpoint's time is its writes.**  Without the syncs, writing
   the blocks of the checkpoints (`writecheckpoint()`: the nodes, the map
   pages, the slot, one `pwrite()` each) takes 0.35 to 0.85 s per
   benchmark session, 31 to 71% of the request time; packing takes 0.08 to
   0.25 s and `fitsubtree()` 0.05 to 0.14 s.  One node per block writes
   about half as many blocks again per checkpoint as loaves did (small
   nodes no longer share a block).  TODO 37 (a contiguous run per
   checkpoint) would allow one `pwritev()` per checkpoint; measured and
   deferred (`docs/history/storage.md` section 7).

8. **RSS with small budgets.**  With slabs (TODO 36b) the peak RSS of the
   long session with a 3 MB budget is 13 MB instead of 8 (crum memory
   itself is the same): slabs of many sizes, freed and allocated as the
   reaper churns, fragment the heap where the per-size free queues reused
   blocks of one size.  Rounding slab sizes to powers of two gave 12.5 MB
   and more block reads, so it was not kept.  At the default 64 MB the
   RSS is lower than before.  Only small budgets are affected.

10. **Size-dependent test bounds.**  `engine.txt`'s tree heights and
    blocks per checkpoint (`a-checkpoint-writes-each-block-once`,
    `fanout-fragmented-poom`) assume 1 KB blocks and 16 tumbler places: at
    512-byte blocks they fail before and after TODO 36b, and with 32
    places one more block per checkpoint is written than allowed.  Either
    per-configuration expected values (a `bN` prefix like `pN`) or bounds
    derived from the block size would let `make check` run those builds
    (TODO 29).

## From TODO 41 (small POOMs inline), 2026-12-26

11. **The root nodes in the slot.**  The mechanism that keeps a small
    POOM's apex node in its orgl crum could keep the granfilade's and the
    spanfilade's root nodes in the checkpoint slot when they are small,
    saving up to two block writes per checkpoint.  The granfilade's root
    is usually nearly full (about 45 sons at 1 KB), so the gain would be
    mostly for small files; not done.

12. **What is left of the file's overhead.**  After the medium load the
    file is 1.31 times the text at 1 KB blocks, 1.29 at 2 KB, 1.54 at 4 KB
    and 2.04 at 8 KB (1.57, 1.82, 2.59 and 4.14 before TODO 41;
    `docs/history/storage.md` section 7).  What fills the rest at large blocks was not measured;
    candidates are the granfilade's text leaves (68% full at 4 KB after
    TODO 36b), the spanfilade's leaves and the POOMs still in blocks.  A
    fill report by kind of node (the sweep could count bytes per kind)
    would tell.

13. **Inline nodes outside the slab.**  `varunpackloaf()` sizes a
    granfilade leaf's slab for its text or its apex records
    (`slabextra()`, `src/corediskin.c`), not both, so in a leaf of orgl
    crums the records take the room and each inline node gets its own
    allocation (`crumapexsetinline()`).  Correct and counted, but more
    allocations; the peak RSS with a 3 MB budget varied by up to a few MB
    between runs (heap fragmentation, note 8).  Sizing the slab after
    parsing the node, or counting the orgl crums first, would put them in
    the slab.

## From TODO 40 (links and version comparison), 2026-12-26

15. **Decisions taken without the user, to review.**
    - A link records content (I-spans), not V-positions, so FOLLOWLINK and
      RETRIEVEENDSETS report *every* place the content has in the
      document concerned: L3's from-end, made on the first copy of
      "world" in D3, comes back as both copies.  Inherent in the I-based
      design rather than chosen, but it is what the tests now expect.
    - RETRIEVEENDSETS: a hit found from an I-span item is reported as an
      I-span, clipped to it; the I-spans follow the V-specs in the result.
    - SHOWRELATIONOF2VERSIONS orders its pairs by the second position
      (document, then V-position), then the first, and merges a pair into
      *any* earlier pair it continues in both documents (not only the one
      just before it in that order).
    - The expected value of `relation-with-repeated-piece`
      (`tests/unit/data/engine-edit.txt`, via
      `tools/testgen/edit_extra.txt`) was changed: "abc" at 1.8 and "def"
      at 1.11 of the version are the original's "abcdef" in sequence, so
      they are one triple, 1.1 <-> 1.8 width 6, by the file's own rule.
    - SHOWRELATIONOF2VERSIONS now costs the product of the numbers of
      pieces (POOM crums within the V-spans asked about) of the two
      specsets: fine for versions of a document, slow for large,
      fragmented ones.
    - FINDDOCSCONTAINING keeps the order in which the I-spans are
      searched (not sorted).

16. **Not done.**
    - FOLLOWLINK's result is not sorted or merged per document as
      RETRIEVEENDSETS's is: consecutive pieces of one document make one
      V-spec, but a document whose pieces are not consecutive appears more
      than once, and its V-spans are in I order.
    - No test has a link whose address starts with a digit of 100 or more
      (the range the old default home set left out); such addresses are
      hard to make.
    - Links already in an `enf.enf` whose ends were V-specs of several
      spans keep their repeated pieces.
    - TODO 31 (the spanfilade only grows, so FINDDOCSCONTAINING and the
      link searches also see content that has been deleted) is unchanged.

## From TODO 18 (engine tests), 2026-12-27

17. **How deep versions can go.**  A version of D is D.N, so each
    version in a chain adds a digit: with 16 places the chain from
    1.1.0.1.0.1 has room for 9 versions with content.  Documents of more
    than 13 digits (the 8th version on) cannot take new text, whose
    I-addresses doc.0.1.N do not fit (an INSERT aborts: the note in
    `inserttextgr()`, `src/granf2.c`), a document of 16 digits can hold
    no content at all (its spanfilade key 4.doc does not fit: the note in
    `insertspanf()`, `src/spanf1.c`), and SHOWRELATIONOF2VERSIONS of a
    document of more than 13 digits with common content fails with code 2,
    since its reply writes each position as one tumbler doc.0.1.N.  Wider
    tumblers (`PLACES`, up to 32) move the limits; protocol 2 could send
    a document and a position separately.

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

## Protocol and server bugs: where the plan fixes them, 2026-12-27

The `REVIEW(c17)` notes in the protocol, front-end and daemon code, and the
step of the protocol/server plan (`docs/PLAN.md`, `docs/design/protocol-2.md`) that
is to fix each (line numbers as in `docs/KNOWN_BUGS.md` on that date):

| Note | Fixed by |
|---|---|
| `get2fe.c:40` (bit 7 stripped) | TODO 50 |
| `get2fe.c:172` (number overflow) | TODO 50 |
| `get1fe.c:209` (OPEN's arguments) | TODO 50 |
| `socketbe.c:154` (login's unchecked `getrequest()`) | TODO 50 |
| `do1.c:236`, `tumble.c:681` (`gerror()` / abort reachable from clients) | TODO 3 |
| `do1.c:250` (`docopyinternal()` result ignored) | TODO 3 |
| `do1.c:90`, `do1.c:145`, `do1.c:164` (COPY, DELETEVSPAN, CREATELINK abort on an overflowing span; found with TODO 25) | TODO 3 |
| `get1fe.c:175`, `get1fe.c:194` (CREATENODE_OR_ACCOUNT, CLOSE ignore a malformed tumbler; found with TODO 25) | TODO 50 |
| `bert.c:290` (OPEN of a document that does not exist; found with TODO 25) | TODO 50 |
| `bed.c:115` (edit log's unchecked `fopen()`) | TODO 4 (the edit log goes) |
| `socketbe.c:255` (bert keyed by player slot) | TODO 52 |
| `bed.c:252`, `socketbe.c:303` (signal handlers) | TODO 52 |
| `bed.c:153`, `bed.c:179`, `bed.c:226`, `socketbe.c:141` (blocking I/O) | TODO 15 |
| `socketbe.c:276` (all interfaces, trusted account) | narrowed by TODO 53; closed by TODO 54 (not scheduled) |

Not in any step: the xumain-only notes `get2.c:126` (EOF loop),
`put.c:127` (`write()` past the stdio buffer) and `xumain.c:94`
(`sourceunixcommand()`'s uninitialized file name; the request is off in
safe mode, which every front end uses) and `xumain.c:49` (account 0,
found with TODO 55c, 2026-12-27), since xumain is a debugging tool
and not part of the protocol; and the informational
`headers/common.h:197`.

## Open questions

Decisions still to be made, raised by the notes above (questions 1 to 6
come from the TODO 39 section, 7 to 9 from the TODO 40 section, 10 and
11 from the TODO 18 section).

1. **Should recombine read reaped sons in to merge fragments?**  The
   costs and savings are in note 1.  Always, never, or only when the
   fragment is small (say under a quarter of a loaf)?
3. **Replace the one-son-at-a-time relief of over-full crums during a
   cut?**  Leave it (note 3), or replace it with one split by V
   (`splitcrumnd()`) followed by another pass of the cuts?
4. **Edit by descent instead of cutting?**  Pursue it (note 4), or only
   if the cuts show up in profiles again?
5. **Is the V-only grouping of POOMs acceptable for I-lookups?**  Measure
   a workload of heavily edited, transcluded documents followed by link
   following and version comparison (note 5) before deciding whether
   POOMs need a different merge order.
6. **Does the second cut of an insert need to split anything?**  Measure
   editing documents that have links (note 6); if crums holding both text
   and links keep being split and merged again, keep `recombinepm()` from
   merging across the subspace boundary.
7. **Are the decisions of note 15 right?**  In particular: report every
   place linked content has in a document (FOLLOWLINK, RETRIEVEENDSETS),
   or only the places that were linked -- which the I-based link store
   cannot tell apart today; and the order and merging of
   SHOWRELATIONOF2VERSIONS's pairs.
8. **Should FOLLOWLINK sort and merge its result per document**, as
   RETRIEVEENDSETS does (note 16)?
9. **Is SHOWRELATIONOF2VERSIONS's cost acceptable** (note 15), or should
   it look up one version's pieces in the other's POOM by I-span instead
   of comparing every pair of pieces?
10. **Should address allocation refuse documents without room for their
    content** (note 17) -- CREATENEWVERSION and CREATENEWDOCUMENT failing
    with code 2 beyond NPLACES - 3 digits -- or should only the requests
    that run out of room fail (cleanly, with TODO 3)?
11. **Keep or remove the paths no request takes** (note 18): the POOM
    branch of `retrieve()`, the homedoc restriction, `takenephewnd()`,
    the non-apex branch of `makecutsdownnd()`?
