# Tumblers: history

Behaviour of the tumbler arithmetic that has been fixed, and designs
and open questions that have been superseded or settled; the current
behaviour is in `docs/tumblers.md`, and each fix is marked `Fixed:` at
its site in `src/tumble.c` or `src/tumbleari.c`.

* **Overflow truncated silently.**  A result that needs more than
  `NPLACES` digits, or a digit that does not fit in a `tdigit` -- in
  `tumbleradd()`, `tumblerincrement()`, `prefixtumbler()` and
  `docidandvstream2tumbler()` -- lost its lower digits, so different
  results could compare equal.  Now `xu_fail(XU_EOVERFLOW)`.
* **Adding a negative displacement** computed the difference `a - d`
  when `|a| > |d|`: `1.5 + -0.3` gave `1.5`, not `1.2`.  Now it moves
  backwards (`weaksub()`), and fails with `xu_fail(XU_EINPUT)` when there
  is no such position.
* **Aliased addition**: `tumbleradd(&x, &d, &x)` (result aliased to the
  first operand), common when applying rearrangement offsets, had a sign
  bug.
* **`NPLACES` was 11**, which a link in a version of a version already
  exceeds; it became 16 by default (`make PLACES=N`, 11 to 32), and 20
  with the inline form of TODO 9 (an even number from 12 to 32).

## Validators and assertions: the specification (TODO 6, 2026-12-28)

Section 7 of `docs/tumblers.md` was a proposal before TODO 6 built it.
It read:

> Proposed validator predicates, each accepting zero:
>
> | Predicate | Checks |
> |---|---|
> | `isvalidiaddress(t)` | not negative, normalized, `exp == 0`, no two adjacent zeros, at most 3 zeros, does not end in 0 |
> | `isvalidvposition(t)` | not negative, `exp == 0`, no zero digits (in practice 2 digits; subspace 1..3) |
> | `isvaliddisplacement(t)` | normalized; for VD: no zero after the first significant digit |
> | `isonestory(t)` | (`is1story`) a single significant digit |
> | `isvalidspankey(t)` | first digit 1..4, rest a valid IA |
>
> Proposed assertion points (debug builds and tests):
>
> 1. **Request boundaries** (`get1fe.c`/`get2fe.c` and `get1.c`/`get2.c`):
>    document and account ids are IA; V-spans are (VP, VD) -- reject the
>    request otherwise instead of failing deep inside.
> 2. **Address allocation** (`granf2.c`): every allocated address is a valid
>    IA and lies under its hint (`tumbleraccounteq` / prefix check).
> 3. **Arithmetic**: after `tumblersub(a, b, d)` assert `b + d == a`; after
>    `tumbleradd` of a point, the result is a valid point of the same space;
>    points are never negative.
> 4. **`tumblerintdiff`**: assert `a - b` is one-story.
> 5. **`insertpm` conversion**: assert the I-width is one-story and the POOM
>    invariant (equal I and V counts) for the new crum.
> 6. **`tumblerincrement`**: target level in range; for shift 1 or 2 the
>    argument is an IA; for shift -1 a VP.
> 7. **Enfilade consistency** (cheap enough for debug builds, ideal for
>    tests): for every node, `cwid` equals the composition of its children's
>    `cwid`s; POOM bottom crums satisfy the I/V count invariant.

What changed when it was built:

* There are two displacement validators, one per space
  (`isvalididisplacement`, `isvalidvdisplacement`), instead of one
  `isvaliddisplacement`; "does not end in 0" holds for every tumbler (its
  length is that of its last non-zero digit), so it is not checked.
* The request boundary refuses arguments of the wrong kind in every
  build (`xu_refuse()`, code 1), rather than asserting.  Checking that a
  document or account is an I-address is not enough there: an account
  set to a document's address made documents with four-zero atoms, so
  the accounts, nodes and documents that new addresses are made under
  are limited by their number of fields; and a span's end is checked as
  well as its start and width (an I-span ending between addresses, a
  span whose end overflows).
* The shift checks of item 6 are at the callers: `tumblerincrement()` is
  used with shift 1 on V-positions as well as on I-addresses (`1 -> 1.1`),
  and the general shifts are part of its contract (`tumbler.txt`).
* "After `tumbleradd` of a point, the result is a valid point" is checked
  on the points the trees hold (the `CHECK_ENF` walk), since
  `tumbleradd()` does not know its operands' kinds.  A first attempt to
  check the grasps computed by `prologuend()` and `whereoncrum()` found
  that their offsets are often relative to a subtree, and that search
  bounds such as `5` (just past the span types) are legitimate there.
* Before the checks were built, every one of them was tried on the test
  suite with failures logged instead of aborting: none failed on the
  engine's own values; the failures were all client input (an INSERT at
  a V-address with twelve leading zeros in a smoke test, the account-0
  documents of xumain, `38~` making node `0.0`) and the documented
  non-invertible subtractions of `tumbler.txt`.
* An open question of `docs/tumblers.md` section 8 is settled: whether
  V-positions always have exactly two digits, or deeper ones (`1.2.3`)
  were meant to be allowed (`makegappm()` assumes two).  A client's
  insertion point must have two, so every position a POOM holds has two
  (checked by the `CHECK_ENF` walk); a retrieval may still name a deeper
  one, which finds nothing.

## The exponent's range and tumblerincrement() of zero (TODO 20, 2026-12-28)

Found by `-Wconversion` (`docs/history/tooling.md`).  The exponent is a
`short`, and nothing kept it in range: `gettumbler()` stored a client's
exponent unchecked (an exponent of 65536 became 0, so
`65536.1.1.0.1.0.1` named document `1.1.0.1.0.1`), `tumblerptrtofixed()`
did the same with one read from `enf.enf`, and `tumblerjustify()`,
`partialtumblerjustify()` and `prefixtumbler()` could move it below
`SHRT_MIN`, where it wrapped to a large positive exponent.  Now a client's
exponent beyond `SHRT_MAX` is refused (code 1), a stored one is corruption
(`gerror()`), and a result below `SHRT_MIN` fails with `XU_ELIMIT`.

`tumblerincrement()` of a zero tumbler made neither check of the non-zero
case: a negative count was stored as a wrapped digit and a negative shift
as a positive exponent; a count of 0 left `exp = -shift` with no digits
(not normalized).  The zero case now checks the level (`0 .. NPLACES-1`)
and the count as the non-zero case does, and gives zero for a count of 0.

`intof()` returned values up to 2^32 - 2 as `UINT`, though `humberput()`
writes at most 2^31 - 1; it now returns an `INT` and reports a larger
humber as corruption.

## Tumblers in memory: the design study (TODO 71, 2026-12-31) and the inline form (TODO 9, 2027-01-01)

The study that measured what the fixed in-memory tumbler cost and
recommended an inline variable-length form; TODO 69 (section 9 below)
and then TODO 9 built what it recommended: the inline form of two widths
described in `docs/tumblers.md` section 1 (the figures after TODO 9 are
in `docs/storage.md` 2.11, the decisions and the measurements before it
under "The inline form, as built" below).  It was
`docs/design/tumblers.md`, and follows as it was written.

A design study (2026-12-31, TODO 71): how much of the engine's CPU goes
to handling tumblers in their fixed in-memory form, what a variable-length
form (TODO 9) would save and cost, what would limit tumbler length once
`NPLACES` is gone, and in which order TODO 9, 67, 69 and 70 should go.  It
measures; of what it recommends, TODO 69 is built (section 9, with the
figures after it); sections 3 to 6 are the figures before it.  The tumbler model is in
`docs/tumblers.md`, the enfilades in `docs/algorithms.md`, the disk
format in `docs/storage.md`.  Figures are from macOS on Apple silicon (M2
Ultra), branch `todo-71-tumbler-cpu` on master fde3f62, the ordinary
build (64-bit digits, 16 places, `-O1 -g`) unless said otherwise;
estimates are marked as such.

### 1. The question

In a B-tree wide nodes cost little: most operations are one sequential
scan over compact sorted keys.  Here every edit walks all the sons of each
node on its path several times (TODO 69: `setwispnd()`, `cutsons()` and
`whereoncrum()`, `sonsbytes()`), and each step handles whole fixed
tumblers: a `tumbler` is 144 bytes (16 + 8 x 16 places), almost all of it
zero places, and the operations copy it whole (struct assignment,
`movetumbler()`; `absadd()` builds its answer in a local and copies it
out), scan it from the end for its last digit (`nstories()`, behind
`tumblerpackedsize()` and `tumblerfixedtoptr()`) and compare it place by
place.  Would a form with only the significant digits make each step
cheap enough that wide nodes cost little?

### 2. How it was measured (tools)

* `tools/bench.py run --profile DIR` runs each session of the
  `docs/storage.md` 2.11 benchmarks under macOS `sample` (every
  millisecond); `--places N` and `--word-bits W` choose the build.
* `tools/profile.py` reads a `sample` report back into a call tree and
  gives self and inclusive time per function, the self time grouped into
  categories -- compare, arithmetic, packed size (`tumblerpackedsize()`,
  `nstories()`), pack, unpack, copy, clear -- and per source line.  The
  inlined struct copies are found by line: `sample` gives file:line for
  every frame, a sample on a line that copies a tumbler counts as a copy,
  and a sample in `memmove`/`memcpy` (a 144-byte assignment compiles to a
  call) is charged to the line that called it.  `--table` gives one row
  per report.
* `stats.file` writes a line `# tumblers` at exit (`src/stats.c`): the
  tumblers of the crums in memory by tree, bottom or upper crum, field
  (dsp, wid per dimension; the homedoc of a 2D bottom crum) and number of
  significant digits.  `tools/tumblersizes.py` summarizes it, from a
  kept stats file or by replaying the `febe` requests of engine test
  scenarios (`tests/unit/data/engine-*.txt`) through a backend.
* `make tumbler-bench` runs `tests/bench/tumbler_bench.c`, a
  micro-benchmark of the operations of the per-son walks in three forms:
  F, the engine's tumbler and functions; V, an inline variable-length
  form (`tests/bench/vtumbler.c`: a digit count and the significant
  digits, 32 bits each, inline up to 12: 52 bytes); P, the packed humbers
  of `enf.enf` kept in memory (comparison by exponent and `memcmp()`,
  addition decoding only the digit it adds to, size read from the length
  byte).  Every V and P result is checked against the engine's.

### 3. Where the CPU goes

Self time of the tumbler functions, by category, as a share of all the
backend's samples (`tools/bench.py run --sizes long,medium --long-n 30000
--budgets 64 --blocks 1024,2048,4096,8192 --profile DIR`, then
`tools/profile.py --table`; the long session here has 30,000 inserts,
not the 8,000 of 2.11, for more samples):

| session | block | compare | arithmetic | packed size | copy | tumbler, all | `setwispnd` incl. | `makecutsnd` incl. | `sonsbytes` incl. |
|---|---|---|---|---|---|---|---|---|---|
| long | 1 KB | 19.8% | 16.9% | 15.0% | 15.5% | 67.4% | 39.4% | 29.1% | 15.9% |
| long | 2 KB | 26.6% | 17.3% | 13.1% | 18.7% | 75.9% | 57.0% | 20.9% | 13.8% |
| long | 4 KB | 35.4% | 21.2% | 9.8% | 13.7% | 80.2% | 70.9% | 14.7% | 10.4% |
| long | 8 KB | 12.5% | 19.7% | 29.6% | 19.7% | 81.7% | 23.2% | 44.5% | 31.3% |
| medium edit | 1 KB | 14.1% | 20.3% | 15.8% | 18.9% | 69.2% | 26.5% | 32.2% | 16.5% |
| medium edit | 2 KB | 11.2% | 24.7% | 19.0% | 18.6% | 74.0% | 14.3% | 30.2% | 19.9% |
| medium edit | 4 KB | 16.2% | 21.4% | 19.1% | 18.6% | 75.3% | 16.9% | 28.2% | 21.2% |
| medium edit | 8 KB | 13.3% | 24.1% | 18.9% | 23.3% | 79.7% | 20.5% | 29.5% | 20.8% |
| medium load | 1 KB | 10.6% | 14.6% | 6.9% | 10.9% | 43.5% | 6.1% | 0.1% | 8.1% |
| medium load | 8 KB | 12.1% | 14.0% | 20.2% | 12.1% | 58.9% | 7.6% | 0.0% | 24.6% |
| medium read-hot | 2 KB | 11.6% | 26.4% | 0.4% | 18.6% | 57.4% | -- | -- | -- |

(Pack and unpack -- the checkpoints and node reads -- are under 0.3%
everywhere; the medium edit has 400 to 1,250 samples, the long session
2,800 to 14,000.)  So **two thirds to four fifths of an edit's CPU is
tumbler handling**, and the share grows with the block size.  Within it,
at 2 KB in the long session: `tumblercmp()` 27% (nearly all of it called
by `setwispnd()`'s `lockmin()`/`lockmax()`), `absadd()` 21% (of which the
copy of the whole mantissa, a `memmove`, 7%, and the copy of the answer,
`movetumbler()`, 9%), `nstories()` 7.5% (the scan from place 16 down) and
`tumblerpackedsize()` 6% (called by `packedsonsize()` for every son of a
node in `sonsbytes()`).  The callers: `setwispnd()` 45% (its compares and
adds), `whereoncrum()` 11%, `packedsonsize()` 12%.

The long session at 4 KB is out of line: 17.8 s of CPU for 30,000
inserts against 6.9 at 2 KB and 10.5 at 8 KB, 71% of it in `setwispnd()`
under `recombinepm()` (TODO 69).

### 4. The width sweep

The same benchmarks (2.11's: the long session of 8,000 inserts, the
medium load and edit; 64 MB) built with 11, 16 and 32 places and with
32- and 64-bit digits, best of three runs, CPU seconds:

| digits, places (tumbler bytes) | block | long | medium load | medium edit |
|---|---|---|---|---|
| 64-bit, 11 (104) | 1 / 2 / 4 / 8 KB | 0.68 / 1.11 / 1.18 / 1.75 | 1.47 / 1.84 / 1.97 / 2.59 | 0.56 / 0.72 / 1.01 / 1.50 |
| 64-bit, 16 (144) | 1 / 2 / 4 / 8 KB | 0.74 / 1.27 / 1.32 / 2.02 | 1.47 / 1.85 / 1.98 / 2.63 | 0.59 / 0.75 / 1.11 / 1.61 |
| 64-bit, 32 (272) | 2 / 4 / 8 KB | 2.05 / 1.95 / 3.00 | 2.20 / 2.49 / 3.42 | 1.02 / 1.51 / 2.35 |
| 32-bit, 11 (~56) | 1 / 2 / 4 / 8 KB | 0.74 / 1.21 / 1.33 / 1.92 | 1.49 / 1.85 / 1.97 / 2.50 | 0.58 / 0.76 / 1.09 / 1.66 |
| 32-bit, 16 (~80) | 1 / 2 / 4 / 8 KB | 0.79 / 1.34 / 1.50 / 2.21 | 1.51 / 1.91 / 2.02 / 2.62 | 0.61 / 0.80 / 1.18 / 1.76 |
| 32-bit, 32 (~144) | 2 / 4 / 8 KB | 1.30 / 1.52 / 2.31 | 1.87 / 2.15 / 2.84 | 0.82 / 1.23 / 1.85 |

(32 places do not build at 1 KB: an orgl crum with its POOM inline would
not fit a node, section 6.)  Dropping 5 of 16 places saves 9 to 13% in
the long session and 3 to 9% in the edits at every block size; doubling
to 32 places costs 36 to 61% with 64-bit digits.  Halving the digit
width does *not* help -- the 32-bit build is 2 to 9% slower at the same
number of places, though its tumblers are half the size -- so what costs
is not the bytes held (the caches) but the work per place: the loops
over all `NPLACES` places and the whole-struct copies, whose cost jumps
past about 150 bytes (64-bit, 32 places).

### 5. The tumblers actually held

`# tumblers` at the end of each session (crums in memory; 64 MB, so
nothing reaped), summarized by `tools/tumblersizes.py`; the engine tests'
scenarios replayed (the 4 and 3 failure replies are the ones the
scenarios expect):

| source | tumblers | mean digits | largest | zero | in 4 digits | in 8 | in 12 |
|---|---|---|---|---|---|---|---|
| long session (8,000 inserts) | 79,428 | 0.80 | 9 | 21% | 100% | 100% | 100% |
| medium load | 115,082 | 2.41 | 10 | 25% | 81.7% | 95.2% | 100% |
| medium edit | 143,844 | 1.57 | 10 | 26% | 92.2% | 98.4% | 100% |
| medium links | 106,935 | 2.45 | 10 | 24% | 81.2% | 95.3% | 100% |
| `engine-links.txt` (13 scenarios) | 8,513 | 1.56 | 10 | 30% | 87.1% | 98.3% | 100% |
| `engine-versions.txt` (21 scenarios) | 41,904 | 1.38 | 13 | 24% | 91.7% | 98.6% | 99.9% |

By field: displacements are relative to the father, so a bottom crum's
dsps are short (POOM V-dsp 1 to 4 digits, I-dsp 1 to 2, every width 1);
the long ones are where an absolute address is held -- an upper POOM
crum's I-dsp (9: `doc.0.1.1`), a spanfilade crum's document dsp (4 to
10) and its homedoc (6 to 7, 13 at the end of a version chain), and the
granfilade apex's width (9 to 13).  A POOM bottom crum's homedoc is set
only for content that arrived as a sporgl (links, version copies;
`unpacksporgl()`) and is zero otherwise.  A quarter of all tumblers are
zero (granfilade dsps, the spanfilade's width in the document dimension,
most POOM homedocs).  No significant digit needs more than 31 bits.
`nstories(0)` is 1, so a zero tumbler is packed with one digit, 0: three
bytes where two would do (TODO 10).

So an inline form of **8 digits** holds 95 to 99% of the tumblers and
**12** all those seen (with today's 16-place limit on what can exist).

### 6. The variable-length form: what it would save

The micro-benchmark (`make tumbler-bench`; nanoseconds per son, nodes of
10, 40 and 180 sons, "cold" = 40,000 sons in nodes visited in random
order, about the medium edit's crums; best of five runs of 40 ms), V/F
and P/F ratios for the shapes of section 5:

| operation | V/F cold | V/F hot | P/F cold |
|---|---|---|---|
| `setwisp` (min dsps, max dsp + wid, both dimensions) | 0.29 to 0.57 | 0.42 to 0.84 | 1.07 to 1.68 |
| `cut` (`whereoncrum()` on every son) | 0.32 to 0.60 | 0.67 to 1.03 | 0.65 to 1.85 |
| `size` (five packed sizes per son, `sonsbytes()`) | 0.32 to 0.45 | 0.35 to 0.47 | 0.06 to 0.08 |
| copy a son's five tumblers | 0.36 to 0.45 | -- | 0.14 to 0.40 |
| add (dsp + wid) | 0.17 to 0.41 | -- | 0.65 to 2.05 |
| compare brothers' dsps | 0.47 to 0.70 | -- | 0.87 to 2.68 |
| pack / unpack (checkpoint, node read) | 0.47 to 0.61 / 0.63 to 0.84 | -- | 0.26 to 0.31 / 0.45 to 0.70 |

With 32-bit digits (F 80 bytes) V/F for the copies is 0.7 and for the
walks 0.41 to 0.85: the gain is the work per place more than the bytes.
**The packed form loses on the walks** (compare and add 1.5 to 2.7 times
F: every humber has to be decoded or compared byte-wise behind a length)
and wins only where a length is all that is needed; it is not a good
in-memory form, though its O(1) size says the packed size of a tumbler
(or of a son) is worth keeping rather than recomputing.

*Estimate*: with tumbler handling at 70 to 80% of an edit's CPU and the
inline form doing it in 0.3 to 0.6 of the time, an edit would take
**about 30 to 50% less CPU** (the walks' share times one minus the ratio;
more at wide nodes, where the share is larger).  The width sweep agrees
in direction: 40 bytes less (11 places) saved 9 to 13%, and the inline
form also drops the scans for the last digit.  Crum memory would shrink
too: a 2D crum holds five tumblers, 720 bytes as F and 260 as V.
*Estimate*: the 2.11 peak of 30.3 MB in the medium edit would be about
13 MB (the small build's 80-byte tumblers, 64 bytes fewer each, bring it
to 18.4 MB; V saves 92 per tumbler).

Much of this can be had **without changing the representation**, by the
remedies of TODO 69: keeping each crum's `sonsbytes()` (the packed-size
share, 10 to 30%, rising with the block size, all but disappears), an
`absadd()` that writes its answer in place and copies only the
significant digits, and a digit count kept in the struct (the unused
`varandnotfixed` byte) so that `nstories()`, compares and copies stop at
the last digit.  *Estimate*: those three take a half to two thirds of
the saving above; what is left for a smaller struct is the copies (11 to
25% of the CPU, V/F 0.4) and the cache.

**What it would cost.**  A new tumbler type behind the existing
functions: `src/tumble.c` and `src/tumbleari.c` rewritten (their
contracts, `docs/tumblers.md` sections 4 to 7, unchanged in meaning),
plus the code outside them that touches the struct: about 45 uses of
`mantissa` in 15 files (`do1.c`, `get2.c`, `put.c`, `putfe.c`,
`spanf1.c`, `sporgl.c`, `ndcuts.c`, `test.c`, ...), 20 of `exp`, 61 of
`NPLACES`, 23 casts of locks (`typedsp`/`typewid` as tumbler arrays), and
the 16 struct fields that embed a tumbler (crums, contexts, spans, the
apex record, the log's account and base).  An inline form of fixed size
(8 or 12 digits) keeps crums fixed-size and copies cheap; a longer
tumbler would escape to a heap form (one pointer plus an allocation, a
new kind of crum memory to reap and account for, `docs/storage.md` 2.8),
or be refused as today.  The validators (section 7 of
`docs/tumblers.md`) carry over; TODO 7's role tag could share the count's
header word.  Risks: aliasing (`tumbleradd(&x, &d, &x)` is common) and
the round-trip invariant of subtraction, both covered by the unit tests;
the escape path, rare and so untested in practice unless tests force
it.  No disk format change: the packed form on disk is already
variable-length.

### 7. Without NPLACES: what limits remain

* **Digits**: at most `XU_INT_MAX` each (humbers of 64 bits, TODO 42);
  unchanged.
* **The exponent**: a `short`, so at most 32,767 leading zeros
  (`justifiedexp()`); unchanged unless widened.
* **Node fit**: a single son must fit a node (`xu_fail(XU_ELIMIT)`
  today for very long tumblers), every block's owner address must fit
  its header (`MAXBLOCKOWNERBYTES`, from `MAXPACKEDTUMBLER` = (2 +
  `NPLACES`) x 9 bytes), and an orgl crum with its POOM inline must fit a
  granfilade leaf (a static assertion on `INLINEAPEXBYTES`, which is
  what refuses 32 places at 1 KB).  Without `NPLACES` these become a
  limit in bytes chosen per block size -- e.g. a packed tumbler of at
  most a quarter of `SONSPAYLOAD` -- checked where a tumbler is made
  (the client argument checks and `tumbleradd()`'s overflow) instead of
  a digit count.  At 2 KB a quarter of `SONSPAYLOAD` is 469 bytes: at
  least 50 digits even if every digit took 9 bytes (about 200 of the
  usual one or two), far beyond the 13 of the deepest version chain in
  the tests; at 1 KB 213 bytes, at least 23 digits.
* **The node address**: `NODEMAXDIGITS` (`NPLACES` - 9) would become a
  rule of its own.
* **`enf.enf`**: the slot records `NPLACES` (a file is opened only by a
  build with the same value); it would record the byte limit, or
  nothing.
* **Version chains and long addresses** (TODO 3's fixed-size checks):
  limited by node fit only, so a chain could be several times deeper at
  2 KB than the 7 versions 16 places allow today (*estimate*: each
  version adds a digit of one or two bytes).

### 8. Recommendation: the order of TODO 69, 9, 70, 67 and 7

1. **TODO 69 first**: built (section 9).
2. **TODO 9 with TODO 7**, designed together, next: an inline form of
   8 to 12 digits with a count (32-bit digits with an escape for larger
   ones, or 64-bit digits and 8 places -- to be decided with the
   measurements after 69), a role tag in the same header (7), and the
   `NPLACES` limit replaced by a byte limit (section 7).  Worth doing
   for what 69 leaves (the copies, the crum memory) and for the limit;
   not urgent for CPU once 69 is in.
3. **TODO 70 after 9**, as a disk-format question of its own: the
   in-memory form should not be the packed one (P loses on the walks),
   so shorter keys on disk do not follow from 9; but 9's count makes a
   son's packed size cheap to keep, which 70's estimate needs.
4. **TODO 67** (edits by descent: fewer walks rather than cheaper ones)
   is complementary to all of these and stays where it is; after 69 the
   walks it removes are cheaper, so measure before deciding it.

### 9. After TODO 69

TODO 69 (2026-12-31; commits and the figures of each step in
`docs/history/storage.md` section 18) kept the representation and made
the per-son walks fewer and cheaper: a merge no longer refits every son
of the merged crum (the 4 KB anomaly of section 3: `setwisp()` on each
son, 16, 45 and 64% of the long session at 1, 2 and 4 KB); a digit count
in the tumbler (the unused `varandnotfixed` byte; the unused
`xvartumbler` pointer is gone, so a tumbler is 136 bytes); `absadd()`
writing in place; a 2D crum keeping its `sonsbytes()`; `tumblermin()`
and `tumblermax()` storing only a changed answer.  CPU seconds (64 MB,
best of two runs), before and after, at 1 / 2 / 4 / 8 KB:

| session | before | after |
|---|---|---|
| long, 8,000 inserts | 0.76 / 1.28 / 1.33 / 2.08 | 0.55 / 0.71 / 1.09 / 1.43 |
| long, 30,000 inserts | 3.63 / 6.92 / 17.84 / 11.03 | 2.25 / 2.95 / 4.67 / 7.59 |
| medium edit | 0.60 / 0.79 / 1.11 / 1.67 | 0.50 / 0.64 / 0.90 / 1.26 |
| medium load | 1.48 / 1.87 / 1.98 / 2.64 | 1.35 / 1.65 / 1.73 / 2.15 |

Without the 4 KB anomaly (the merge's refit), the tumbler remedies took
10 to 25% off the edits (medium edit 0.57 / 0.77 / 1.12 / 1.60 to 0.50 /
0.64 / 0.90 / 1.26), less than the half to two thirds of a
variable-length form's saving that section 6 estimated: the copies of
whole tumblers that remain are few (`absadd()` no longer copies, and a
struct copy is cheap next to the walks), while the compares and the
additions of the walks themselves remain.  The profile after it (the
categories of section 3; 30,000 inserts in the long session):

| session | block | compare | arithmetic | packed size | copy | clear | tumbler, all | `setwispnd` incl. | `makecutsnd` incl. | `sonsbytes` incl. |
|---|---|---|---|---|---|---|---|---|---|---|
| long | 1 KB | 18.2% | 26.4% | 6.6% | 1.9% | 5.0% | 58.5% | 29.2% | 41.3% | 7.4% |
| long | 2 KB | 19.9% | 28.5% | 7.2% | 2.0% | 6.0% | 64.3% | 32.4% | 47.9% | 7.9% |
| long | 4 KB | 21.8% | 31.5% | 9.1% | 1.8% | 7.6% | 71.9% | 35.5% | 51.2% | 9.7% |
| long | 8 KB | 25.6% | 30.9% | 9.2% | 1.4% | 7.4% | 74.6% | 39.7% | 53.5% | 10.3% |
| medium edit | 2 KB | 19.7% | 29.6% | 9.9% | 1.6% | 7.8% | 69.1% | 19.1% | 30.0% | 11.4% |
| medium edit | 4 KB | 22.4% | 33.8% | 5.8% | 1.1% | 9.0% | 72.1% | 23.4% | 30.6% | 7.3% |

So tumbler handling is still 60 to 77% of an edit's CPU, now mostly
compares and additions (the walks: `whereoncrum()` on every son in the
cuts, `setwispnd()` in the `setwispupwards()` after each cut), and
"clear", which is `absadd()` zeroing the digits past its answer in a
result it cannot read (a local, all `NPLACES` places).  What is left for
TODO 9 (*estimate*): the inline form's compares and additions in 0.4 to
0.6 of the time (section 6) and no clearing, so a further 25 to 35% off
an edit; and the crum memory.  4 KB still costs 40 to 60% more CPU than
2 KB in the edits: the walks grow with the fan-out, and fewer of them --
TODO 67, or a 2D crum's sons kept in V order so that a cut stops at the
first son past it -- is what would make wide nodes cheap.

### 10. The inline form, as built (TODO 9, 2027-01-01)

Measured first on master 586ba74, after editing by descent (TODO 67;
`tools/bench.py run --measure`, `tools/editwork.py --sites`, 2 KB, 64 MB):
the edits' own tumbler operations had become short -- in the long
session compares handled 1.8 digits and additions 1.9 on average, 90% of
operands of 0 to 2 digits -- and most of what remained were the I-side
walks (`intervalcmp()` under `whereoncrum()`, `dspadd()`,
`findcbcseqcrum()`, `findpreviousisagr()`, `crumqualifies2d()`): 6 to 8
digits, 16 to 62% of their operands of 9 digits or more (absolute
addresses `doc.0.1.N`), 43% of the medium load's operations and 34% of
the links session's.  So an inline capacity of 8 digits would have sent
the hot walks to an escape constantly; 12 to 13 was the least.  Tumbler
handling was 38 to 55% of the long session's CPU, 62 to 73% of the
medium edit's, 40 to 50% of the load and the reads.

Decided with the user (2027-01-01):

* **The form**: inline only, no out-of-line storage -- `xu_fail()`
  unwinds with `longjmp()`, so storage owned by a temporary could not be
  freed on a failure, and plain struct copies (`movewisp()` is a
  `movmem()`) would share it.  Two widths instead of an escape: 32-bit
  digits, or half as many 64-bit ones when a digit is 2^32 or more
  (documents of more than 4 GB of text; decision 1 of
  `docs/design/large-data.md` keeps 64-bit digits).  A role byte is
  reserved for TODO 7.  Rejected: an inline form of 12 digits with an
  escape to interned, immutable digits reclaimed by a mark-sweep at
  request boundaries (the smallest, but a missed holder is a
  use-after-free and the escape would rarely run in the tests); 64-bit
  digits only, 12 inline (104 bytes, a smaller gain).
* **PLACES** stays, as the inline capacity (an even number, 12 to 32),
  **default 20**: 88 bytes, 20 narrow digits (4 more than before) and 10
  wide (a wide atom address in a first-level version).  With 16 a wide
  tumbler would hold 8 digits, too few for an atom address.
* **The packed form** is unchanged; `MAXPACKEDTUMBLER` is bounded by 5
  bytes a digit (a narrow digit's humber; a wide tumbler has half as
  many digits), so the node payload grew a little (`SONSPAYLOAD` 1,930
  bytes at 2 KB instead of 1,878).
* **The small build** stays, with the same tumblers as the ordinary one.

The limit stays a number of digits; the byte limit from node fit that
section 7 considered would have needed the out-of-line storage.  Built
in two commits: the form behind the existing functions (3248c8b: crum
memory down about 30%, CPU about the same), then narrow fast paths for
`tumblerpackedsize()` -- 13% of the CPU at 8 KB -- and `absadd()`'s
prefix (e086d62: 2 to 10% less CPU).  The figures are in
`docs/storage.md` 2.11 (before them, `docs/history/storage.md` section
20).  Section 6 estimated 25 to 35% less CPU per edit; after TODO 67 the
walks it counted on were mostly gone, and what the profile shows now is
the compares and additions of the I-side walks on long absolute
addresses (TODO 70).


## Typed tumblers: role tags (TODO 7, 2027-01-01)

TODO 7 asked for the roles of tumblers to be made explicit where the
validators and assertions (`docs/tumblers.md` section 7) showed them
certain: either a runtime tag in the `role` byte TODO 9 had reserved
(always 0 until then, refused otherwise by `tumblerwellformed()`), or
distinct C types at module boundaries with the enfilade core on raw
tumblers behind conversion functions.

**The survey.**  I- and V-spans are one C type (`typeispan` and
`typevspan` are both `typespan`), in specsets that mix V-specs and
I-spans and tell them apart by `itemid` at run time.  A crum's `cdsp`
and `cwid` are arrays indexed by dimension, whose kind depends on the
enfilade and the dimension (GRAN WIDTH ID; POOM I ID, V VD; SPAN
ORGLRANGE SD, SPANRANGE ID), and the generic core (`lockadd()` and the
other lock operations, `dspadd()`) handles every dimension alike.  The
call sites: `movetumbler` 104, `tumblercmp` 66, `tumbleradd` 65,
`tumblerclear` 44, `tumblerincrement` 42.  Only two places wrote a
tumbler's header (`storedigits()` and `absadd()`'s fast path), so a tag
could be passed on for the price of a byte store.  The conversions
between spaces go through `INT` counts (`tumblerintdiff()` then
`tumblerincrement()`: `context.c`, `correspond.c`, `insertpm()`).  No
REVIEW note was about kinds.

**Decided with the user:**

* **A runtime tag**, not C types: C types could cover only a few
  boundaries (the spans would have to be split, and nothing would follow
  the crums' dimensions) at the cost of a refactor of some 300 sites,
  while a tag follows every value.  It is always passed on by the
  arithmetic; the checks are compiled under `CHECK_TUMBLER` only.
* **Role 0 is "unknown"** and matches anything (gradual typing): tags
  are added where the role is certain, and everything else works as
  before.  Rejected: strict tagging, which would need a role at every
  `tumblerclear()` and constructor.
* **The boundaries and the crums** are tagged: request arguments, new
  addresses, spans and the I/V conversion, and every crum's dsp and wid
  by its dimension, so that the core's walks are checked too.
* **Not stored on disk** (no format change): a crum's roles are rebuilt
  from its enfilade and dimension when a node is read.

Refinements made while building it: the role holds a space and a kind
separately, either unknown, so that an untagged zero used as an origin,
moved by a displacement, still gives a value of the right space; and the
checks ignore zero's kind, since zero is both the origin and the null
displacement (which the first run showed at once: a new crum's zero
dsp, a displacement, plus an I-address).

**The mismatches the checks found** were all arithmetic done across
kinds on purpose, not bugs, and are now explicit: the "diagonal" sort
key of 2-D crums, `dsp[0] + dsp[1]` across two spaces, in three places
(`splitcrumnd()`, `shellsort()`, `comparecrumsdiagonally()`; now
`diagonalkey()`); the root's width or dsp used as a point
(`fetchorglgr()`, `retrieveinspan()`, `retrievevspanpm()`,
`retrievedocumentpartofvspanpm()`; now `tumblerfromorigin()`);
`spanarg()`'s computation of a client span's end, which is there to be
refused, not asserted; `tumblersub()`'s round-trip check (P - D = P,
then D + P); and the end of a span of span keys beyond the last span
type (`4` + `1`), for which a span key's role takes any span type.
`isvalidspankey()` could abort under `CHECK_TUMBLER` once
`beheadtumbler()` asserted its answer's role; it beheads an untagged
copy.

The `CHECK_TUMBLER` cost measured before the tags and before TODO 9
(2026-12-28, commit 6dd32b7, the same sessions, CPU seconds):
`CHECK=none` / `CHECK=tumbler` 3.5 / 3.7 for the medium load, 1.5 / 1.6
for the medium edit, 1.9 / 2.0 for the long session: the assertions then
cost about 5%.  The current figures, with the role checks, are in
`docs/tumblers.md` section 7.4.

## Shorter keys: the I-side walks relative to the node (TODO 70, 2027-01-01)

TODO 70 asked whether the keys could be shorter: in memory, by comparing
relative to the node and by a prefix shared by a node's sons; on disk, by
packing the sons' tumblers shorter (a format change).  Measured first on
master a7b602f (`tools/bench.py run --measure`, `tools/editwork.py
--sites`, 2 KB, 64 MB): the granfilade's sequential walks --
`findcbcseqcrum()`, `findcbcseq()`, `findpreviousisagr()` and
`findcbcinspanseq()`, through `whereoncrum()`, `intervalcmp()` and
`dspadd()` -- were 75 to 95% of the tumbler operations of the medium
load, the reads and the links session, on 7 to 8 digits of which 5 were
shared (absolute addresses `doc.0.1.N`), two additions and two compares
per son, one of each redundant; by the profile 25 to 35% of the load's
and the reads' CPU at 2 KB, 35 to 45% at 4 KB.  The 2-D retrievals
(`crumqualifies2d()`) came next: 8 digits, 2 to 3 shared, in the links
session and 30% of the long session's operations.  The spanfilade's
insertion already compared relative to the node (TODO 67).

Decided with the user: the granfilade's walks first, then the 2-D
retrievals, each measured; the rest after measuring again.  Built:

* **The granfilade's walks** (0238b20): the target made relative to the
  node's first son once (`seqstart()`), each son compared by the running
  sum of its brothers' widths, one addition and one compare per son
  (`findsonseq()`; `findpreviousisagr()` with its reach compared first);
  `findcbcinspanseq()` stops at the first son past the span's end.  The
  load's compares 37.6 to 24.9 million, additions 34.8 to 19.4 million;
  request time (best of two) at 1 / 2 / 4 / 8 KB: the load 0.51 / 0.78 /
  0.80 / 1.13 s to 0.41 / 0.56 / 0.55 / 0.75, read-hot 0.23 / 0.29 /
  0.37 / 0.34 to 0.17 / 0.19 / 0.21 / 0.20, the edit 0.19 / 0.28 / 0.41
  / 0.59 to 0.17 / 0.23 / 0.33 / 0.52.
* **The 2-D retrievals** (85c1b48): the area made relative to the
  brothers' grasp once (`relativearea()`), each son's reach computed
  once per dimension (`sonqualifies2d()`).  The links session's 2-D
  operations 1.5 million on 8.2 digits to 0.67 million on 5.2; the long
  session's 5.0 million on 2.1 digits to 2.2 million on 1.1; request time
  long 0.18 to 0.16 s and links 0.05 to 0.04 at 2 KB (7 to 20%).

After both, the reads handle 2.6 to 4.7 digits an operation (about 1
shared), the long session 1.4; only the load's granfilade walk keeps 5 to
6 (3.4 shared), at the upper levels whose sons are whole documents.
Tumbler handling fell from 25 to 47% to 11 to 20% of the load's and the
reads' CPU (`findsonseq()` 15% of the load).  **A shared prefix in
memory** would save perhaps a third of that, about 5% of the load, at the
cost of a per-node prefix in the inline form: dropped (decided with the
user).  **The default block size** stays 2 KB (decided with the user):
4 KB now costs the same in the load and the reads, but 30 to 45% more in
the edits, whose walks in V this did not touch (`docs/storage.md` 2.11).

**The bytes of a node** (`# nodebytes`, `tools/nodebytes.py`; the medium
edit, 2 KB, 64 MB; nearly the same at every block size): a granfilade
leaf's sons take 51 bytes each, 87% of it text extents and orgl apex
records (inline POOMs), 6% zero dsps; its upper sons 10 bytes.  POOM
bottom sons 21 bytes: dsp0 31%, dsp1 22%, the widths 17% each, the
homedoc 14%; zero tumblers 16% (3 bytes each), a homedoc equal to the
previous brother's 13%.  Spanfilade bottom sons 32 bytes: dsp0 28%, dsp1
23%, the homedoc 30%, zeros 10%.  So a 1-byte mark for zero and the
homedoc once per node would take 10 to 25% off the POOM and spanfilade
sons and at most about 10% off `enf.enf`, while the larger fan-out would
cost the edits CPU: the on-disk part is left as TODO 70 (decided with
the user).

