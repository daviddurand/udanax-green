# Tumblers: kinds, operations and contracts

This is a model of how the engine uses tumblers, reconstructed from the
callers of the operations in `src/tumble.c` and `src/tumbleari.c`.  The
arithmetic itself does not say what a tumbler *means*; the code that calls
it does.  The model is meant to be the specification for

* comments on every tumbler function (its expected argument and result
  kinds), and
* validator functions and debug assertions (section 7) that check those
  expectations at run time,

and it is the basis for the expectations in `tests/unit/data/tumbler.txt`.

Function and file names refer to the sources at the time of writing;
section 8 lists what is inferred rather than certain.

## 1. Representation

A tumbler (`struct structtumbler`, `headers/common.h`) is a sign, an
exponent and up to `NPLACES` digits (16 by default, 11 originally;
`headers/config.h`):

    sign      0 or 1 (negative)
    exp       <= 0: the number of leading zero digits, negated
    mantissa  digits; mantissa[0] is the first significant digit

so `0.0.5` is `exp -2, mantissa {5}`, and `1.1.0.1` is
`exp 0, mantissa {1,1,0,1}`.  A normalized tumbler has `mantissa[0] != 0`
unless it is zero (`tumblerjustify()` normalizes).  The zero tumbler (all
digits 0, `exp 0`) is written `0`.

Throughout, a *level* (or *story*) is a digit position counted from the
first digit: digit 0 is level 0.  `tumblerlength(t)` is the index of the
last significant digit plus one (`nstories(t) - exp`).

`xvartumbler` and `varandnotfixed` are unused in-memory fields (the
latter is only ever set to 0).

## 2. Spaces and kinds

The engine works in two coordinate spaces:

* **I-space** -- permanent ("invariant") addresses of everything stored:
  nodes, accounts, documents and the atoms (characters, links) inside
  them.  The granfilade is ordered by I-address.
* **V-space** -- the current ("virtual") arrangement of one document: the
  positions at which its content is seen.  The POOM maps V to I.

In each space a tumbler is either a **point** (a location) or a
**displacement** (a difference of locations: a width, or an offset of a
node relative to its parent).  Together with two kinds of composite key
and plain integer counts, this gives:

| Kind | Symbol | Example | Sign | Zero digits |
|---|---|---|---|---|
| I-address (point) | IA | `1.1.0.1.0.1.0.1.13` | never negative | single zeros separate fields |
| I-displacement | ID | `0.0.0.0.0.0.0.0.13`, `0.0.0.1.0.1` | may be negative (rare) | leading zeros = level; after the first significant digit, digits come from an address and may include separators |
| V-position (point) | VP | `1.13`, `2.1` | never negative | none |
| V-displacement (width/offset) | VD | `0.13`, `1.1` | may be negative | leading zeros only |
| Span key (spanfilade) | SK | `1.1.1.0.1.0.1` | never negative | as IA, after the prefix digit |
| Doc-V key | DK | `1.1.0.1.0.1.0.1.13` | never negative | IA, separator, VP |
| Count | (INT) | `13` | may be negative | -- |

The **zero tumbler** is both the origin point of a space and the null
displacement; validators must accept it as either.

### 2.1 I-addresses (IA)

    node . 0 . account . 0 . document . 0 . atomtype . position

A field is one or more non-zero digits (sub-nodes, sub-accounts and
versions add digits to a field); a single zero digit separates fields, so
an address has at most three zeros, never two adjacent, and its first
digit is not zero.  Evidence:

* `findisatoinsertnonmolecule()` (`granf2.c`) allocates a child with
  `depth = 1` when parent and child are the same kind
  (`supertype == subtype`: a node under a node, a version under a
  document) and `depth = 2` when crossing a level (a document under an
  account), then `tumblerincrement(..., depth, 1)`: a shift of 2 leaves a
  separator.  Account `1.1.0.1` -> first document `1.1.0.1.0.1`; version
  `1.1.0.1.0.1.1`.  Nodes and accounts are made with
  `makehint(NODE, NODE, ...)`, i.e. depth 1 (no separator between a node
  and its sub-nodes; the node/account boundary is not visible in the
  address itself).
* `findisatoinsertmolecule()` puts atoms at `doc.0.atomtype.N`: text at
  `doc.0.1.N` (`TEXTATOM` = 1), links at `doc.0.2.N` (`LINKATOM` = 2).
  Consecutive characters have consecutive last digits.
* `tumbleraccounteq(doc, account)` compares digits up to the second zero:
  "same account" = same node and account fields.
* Ordering (`tumblercmp`) is lexicographic, shorter tumblers zero-extended.
  With single-zero separators everything under `1.1.0.1` (`1.1.0.1.0.x`)
  sorts after `1.1.0.1` and before the sub-account `1.1.0.1.1`, so one
  ordered space holds the whole hierarchy.

Capacity: an atom address uses 4 + digits-per-field digits (e.g. 9 for
`1.1.0.1.0.1.0.1.13`); deep versions or long node/account fields can
exceed `NPLACES`.

### 2.2 V-positions (VP)

    subspace . position

Within a document the first digit selects a subspace -- `1` text, `2`
links -- and the second is the position, counted from 1.  A link's own
V-space holds its endsets at `1.1` (from), `2.1` (to), `3.1` (three)
(`setlinkvsas()`).  No zero digits.  In practice V-positions have exactly
two digits: `makegappm()` (`insertnd.c`) relies on it (see `tumblerincrement`
with shift -1 below).

### 2.3 Displacements (ID, VD)

A displacement says "move by N at level L": its leading zeros are the
exponent (the level), not separators.  Widths of spans and of enfilade
nodes (`cwid`) and node offsets relative to their parent (`cdsp`) are
displacements.

* A V-displacement is normally **one-story** (a single significant digit):
  13 characters from `1.1` is `0.13`.  A difference of V-positions in
  different subspaces is two-story (`2.1 - 1.5 = 1.1`).  Since V-positions
  have no zeros, a VD has no zero after its first significant digit.
* An I-displacement can have separators after its first significant digit,
  because subtraction copies the larger address's remaining digits: from
  `1.1.0.1.0.5.0.1.3` to `1.1.0.2.0.1` is `0.0.0.1.0.1`.
* Displacements may be negative: rearrangement adds negative offsets
  (section 4).
* A displacement at a higher level covers whole subtrees: `spanf1.c`
  uses width `1` from `1` to mean "all of subspace 1", and
  `tumbler2spanset()` makes a one-unit span at an address's last level.

### 2.4 Composite keys

* **Span key (SK)** -- the spanfilade's ORGLRANGE dimension:
  `spantype . IA`, built by `prefixtumbler(ia, spantype)` and taken apart by
  `beheadtumbler()`.  `LINKFROMSPAN` = 1, `LINKTOSPAN` = 2,
  `LINKTHREESPAN` = 3, `DOCISPAN` = 4.  No separator after the prefix.
  Widths in this dimension are deepened with `prefixtumbler(width, 0)`.
* **Doc-V key (DK)** -- `docidandvstream2tumbler(doc, vp)` = `doc . 0 . vp`
  (`correspond.c`).

### 2.5 Counts

Plain integers (`INT`) that tumblers convert to and from:
`tumblerintdiff()` returns one, `tumblerincrement()` adds one at a level,
and text lengths become I- and V-widths through them.

## 3. Where each kind lives

| Place | Kind |
|---|---|
| Request arguments: document, account, link, node ids | IA |
| Request arguments: V-spans (`typevspan`: stream, width) | VP, VD |
| I-spans (`typeispan`) | IA, ID |
| Sporgls (`typesporgl`): origin, width, address | IA, ID, IA |
| Granfilade (GRAN, dimension `WIDTH`): `cwid`; `cdsp` is not stored (found by walking) | ID |
| POOM dimension `I` / `V`: `cdsp`, `cwid` | ID / VD |
| Spanfilade dimension `ORGLRANGE` / `SPANRANGE`: `cdsp`, `cwid` | SK displacements / ID |
| Context `totaloffset`, retrieval results, crum grasp and reach | the dimension's point kind |
| Bottom-crum `homedoc` (2D info) | IA |
| `typetask.account`, `PLAYER.account` | IA (node.0.account) |

A dimension's point = origin (zero) + the sum of the `cdsp`s from the root,
and a node's reach = its grasp + its `cwid`.

POOM invariant: a bottom crum's I-width and V-width contain the same count
(their last digits are equal): one atom per position.

## 4. Arithmetic

Addition is "point (or displacement) moved by a displacement", and is **not
commutative**.  `tumbleradd(a, d)` (`absadd()` for equal signs), with `L` the
level of `d`'s first significant digit:

* digits of `a` above level `L` are kept,
* `d`'s first significant digit is added to `a`'s digit at level `L`,
* the digits below `L` are taken from `d`; `a`'s lower digits are dropped.

So `1.1 + 0.13 = 1.14`, `1.5 + 1.1 = 2.1`, `1.5 + 1 = 2`, `1.5.3 + 0.2 = 1.7`.

A result that needs more than `NPLACES` digits (the displacement's first
digit at or beyond `a`'s last place, or its lower digits running past it),
or a digit that does not fit in a `tdigit`, is an **overflow**:
`xu_fail(XU_EOVERFLOW)` (`headers/xuerror.h`).  The same holds for
`tumblerincrement()`, `prefixtumbler()` and `docidandvstream2tumbler()`.
(These used to truncate silently, so different results could compare
equal.)

Subtraction `tumblersub(a, b)` is the displacement `d` with `b + d = a`
(`strongsub()`): `1.14 - 1.1 = 0.13`, `2.1 - 1.5 = 1.1`, and
`1.5 - 0.3 = 1.5` (`b` at a lower level than `a`'s first digit: since
`0.3 + 1.5 = 1.5`).  For `a < b` the result is negative:
`a - b = -(b - a)`, so `1.2 - 1.5 = -0.3` and `1.7 - 2.3 = -1.3`.

Adding a negative displacement **moves backwards**: `a + -d` is the
shortest `x` with `x + d = a` (`weaksub()`).  With `L` the level of
`d`'s first digit, `a`'s digits above `L` are kept and `d`'s first digit is
subtracted from `a`'s digit at `L`; `a`'s digits below `L` must equal
`d`'s (they are the ones `x + d` takes from `d`) and are dropped:
`1.5 + -0.3 = 1.2`, `2.1 + -1.1 = 1`, `1.1.0.1.0.5 + -0.0.0.0.0.2 =
1.1.0.1.0.3`.  The operands may come in either order and either may be the
negative one; the result has the sign of the larger:
`0.2 + -0.13 = -0.11`, `-0.13 + 0.2 = -0.11`.  When there is no such `x`
-- `a`'s lower digits differ from `d`'s (`1.5 + -1.2`: every `x + 1.2`
ends in `.2`), or `a`'s digit at `L` is smaller than `d`'s
(`1.2 + -0.5`) -- the addition fails with `xu_fail(XU_EINPUT)`.
(Until the fix, `a + -d` was the difference `a - d` when `|a| > |d|`:
`1.5 + -0.3` gave `1.5`.)

Kind rules (P = point, D = displacement of the same space):

| Expression | Result | Used for |
|---|---|---|
| P + D | P | reach = grasp + width; absolute = parent + cdsp (`whereoncrum`, `prologuend`) |
| D + D | D | parent width = children's widths composed in order (`setwidseq`); accumulating offsets |
| P - P | D | width = reach - grasp; relative = absolute - parent |
| P - D | P | relative/absolute conversion of the other operand |
| D - D | D | rearrangement offsets, e.g. `(c3 - c2) - (c1 - c0)` (may be negative) |
| -D | D | `edit.c` negates offsets by flipping `sign` |
| P + P, D - P, -P | **invalid** | |

Points of different spaces never mix (I with V) except through the POOM
mapping and `insertpm()`'s explicit width conversion.  Comparisons
(`tumblercmp`, `tumblereq`, max/min, `intervalcmp`) take two tumblers of the
same kind.

**Round-trip invariant.**  For every subtraction `d = a - b` the code relies
on `b + d == a`.  This holds for `a >= b`.  For `a < b` it holds when `a`
has no digits below the first place where it differs from `b`:
`1.2 - 1.5 = -0.3` and `1.5 + -0.3 = 1.2`.  Otherwise subtraction has
dropped them and the move back cannot restore them: `1.2.4 - 1.5 = -0.3`
but `1.5 + -0.3 = 1.2`, and `1.7 - 2.3 = -1.3` but `2.3 + -1.3 = 1`.
Displacements at one level (plain counts, such as rearrangement offsets
within a document's text) and V-positions within one subspace always
qualify.  `tumbleradd(&x, &d, &x)` (result aliased to the first operand)
is common, e.g. applying rearrangement offsets; the sign bug it used to
have is fixed.

## 5. Operations by kind

| Operation | Arguments -> result | Notes |
|---|---|---|
| `tumblerclear`, `iszerotumbler`, `movetumbler`, `tumblercopy` | any | zero is the origin and the null displacement |
| `tumblercmp`, `tumblereq` | X, X -> order | same kind; lexicographic |
| `tumblermax`, `tumblermin` (and `macro...`) | X, X -> X | same kind; `lockmax`/`lockmin` over all dimensions of a wisp |
| `intervalcmp(left, right, x)` | P, P, P -> position | is `x` before/at/inside/at end/after `[left, right)` |
| `tumbleradd` / `functiontumbleradd` | P,D -> P; D,D -> D | section 4; result may alias either argument |
| `tumblersub` | P,P -> D; P,D -> P; D,D -> D | section 4 |
| `absadd`, `strongsub`, `weaksub` | internal | magnitude helpers of add/sub; callers outside `tumble.c` should not use them |
| `tumblerincrement(t, shift, n)` | see below | adds count `n` at level `lastlevel(t) + shift` |
| `tumblerintdiff(a, b)` | P, P -> count | first digit of `a - b`, exponent ignored: only meaningful when `a - b` is one-story, i.e. `a` and `b` differ only at one level |
| `is1story` | D -> bool | is the displacement a single digit |
| `nstories`, `tumblerlength`, `lastdigitintumbler` | any -> count | digit-position queries; `lastdigitintumbler` of a one-story D is its count |
| `tumblerjustify`, `partialtumblerjustify` | any | normalization after construction |
| `tumbleraccounteq(doc, account)` | IA, IA -> bool | same node and account fields |
| `tumblertruncate(t, n)` | IA -> IA | keep the first `n` digits (address allocation) |
| `prefixtumbler(t, n)` | IA -> SK; D -> D (`n` = 0) | prepend digit `n`; implemented by addition, but it is construction |
| `beheadtumbler(t)` | SK -> IA; VP -> count-at-level-0 | drop the first digit |
| `docidandvstream2tumbler(doc, vp)` | IA, VP -> DK | `doc.0.vp` |
| `tumblercheck`, `tumblercheckptr` | any | structural check (normalization, digit signs); aborts |
| `humberput`, `intof`, `lengthof`, `tumblerfixedtoptr`, `tumblerptrtofixed` | digit / any tumbler | disk encoding; digits must be < 2^31 |

`tumblerincrement(t, shift, n)` covers several distinct uses, which a
validator would distinguish by the caller's intent:

| shift | Meaning | Kind | Example |
|---|---|---|---|
| 0 | advance a point by `n` at its last level | P -> P | `doc.0.1.5 -> doc.0.1.18` after 13 characters |
| 1 | first child in the same field (version, sub-node) | IA -> IA | `1.1.0.1.0.1 -> 1.1.0.1.0.1.1` |
| 2 | first child across a field boundary (adds a separator) | IA -> IA | `1.1.0.1 -> 1.1.0.1.0.1` |
| `length - 1` from zero | make a one-story displacement at a given level | count -> D | `insertpm()`, `tumbler2spanset()` |
| -1 | step the subspace digit of a V-position | VP -> VP | `makegappm()`: `1.5 -> 2.5` |

The target level `lastlevel(t) + shift` must be in `0 .. NPLACES-1`.

## 6. Conversions

* **I-width -> V-width** (`insertpm()`, `orglinks.c`): count =
  `tumblerintdiff(iwidth, 0)`; V-width = count at level
  `tumblerlength(vsa) - 1`.  Valid only if the I-width is one-story (the
  REVIEW note there).
* **V-span -> I-spans** and back go through the POOM (`retrieve...`,
  `context2span()`), which converts offsets between the dimensions with
  `tumblerintdiff()` -- again one-story differences.
* **Origin + displacement -> point**: the root of an enfilade starts at
  the origin, so its `cwid` is also the reach of the whole tree;
  `fetchorglgr()` compares the granfilade root's width directly with an
  address on that basis.

## 7. Validators and assertions (specification)

Proposed validator predicates, each accepting zero:

| Predicate | Checks |
|---|---|
| `isvalidiaddress(t)` | not negative, normalized, `exp == 0`, no two adjacent zeros, at most 3 zeros, does not end in 0 |
| `isvalidvposition(t)` | not negative, `exp == 0`, no zero digits (in practice 2 digits; subspace 1..3) |
| `isvaliddisplacement(t)` | normalized; for VD: no zero after the first significant digit |
| `isonestory(t)` | (`is1story`) a single significant digit |
| `isvalidspankey(t)` | first digit 1..4, rest a valid IA |

Proposed assertion points (debug builds and tests):

1. **Request boundaries** (`get1fe.c`/`get2fe.c` and `get1.c`/`get2.c`):
   document and account ids are IA; V-spans are (VP, VD) -- reject the
   request otherwise instead of failing deep inside.
2. **Address allocation** (`granf2.c`): every allocated address is a valid
   IA and lies under its hint (`tumbleraccounteq` / prefix check).
3. **Arithmetic**: after `tumblersub(a, b, d)` assert `b + d == a`; after
   `tumbleradd` of a point, the result is a valid point of the same space;
   points are never negative.
4. **`tumblerintdiff`**: assert `a - b` is one-story.
5. **`insertpm` conversion**: assert the I-width is one-story and the POOM
   invariant (equal I and V counts) for the new crum.
6. **`tumblerincrement`**: target level in range; for shift 1 or 2 the
   argument is an IA; for shift -1 a VP.
7. **Enfilade consistency** (cheap enough for debug builds, ideal for
   tests): for every node, `cwid` equals the composition of its children's
   `cwid`s; POOM bottom crums satisfy the I/V count invariant.

## 8. Open questions

* A document created under an account that has no granfilade entry gets
  the account's own address (REVIEW note in `granf2.c`).  A new `enf.enf`
  now has the default account `1.1.0.1` (decided 2026-12-23), so this only
  happens to other accounts -- in `backenddaemon`, whose clients may log in
  with any account.  Related to how accounts are created (last item).

* Whether V-positions are always exactly two digits, or deeper
  V-positions (`1.2.3`) were meant to be allowed; `makegappm()` assumes two.
* Whether I-displacements are ever legitimately negative (V-displacements
  are, in rearrangement).
* `nstories(0)` is 1 and `tumblerlength(0)` follows from it; callers
  appear not to depend on either for the zero tumbler.
* The node/account boundary is not marked in an address (both are made
  with depth 1); `tumbleraccounteq()` treats the first zero as the
  node/account separator, which matches only if accounts are created as
  `node.0.account` -- `docreatenode_or_account()` uses
  `makehint(NODE, NODE, ...)`, so how an account's first separator is
  produced needs checking.
