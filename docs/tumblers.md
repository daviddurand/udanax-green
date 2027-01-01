# Tumblers: kinds, operations and contracts

This is a model of how the engine uses tumblers, reconstructed from the
callers of the operations in `src/tumble.c` and `src/tumbleari.c`.  The
arithmetic itself does not say what a tumbler *means*; the code that calls
it does.  The model is the specification for

* the comments on every tumbler function (its expected argument and result
  kinds),
* the kind validators, the checks of client arguments and the debug
  assertions (section 7) that check those expectations at run time,

and the basis for the expectations in `tests/unit/data/tumbler.txt`.

Section 8 lists what is inferred rather than certain.  Bugs in the
arithmetic that have been fixed, and the specification section 7 was
built from, are in `docs/history/tumblers.md`.

## 1. Representation

A tumbler (`struct structtumbler`, `headers/common.h`) is a digit count,
a sign, an exponent and its significant digits, held inline in one of two
widths: up to `NPLACES` digits of 32 bits (*narrow*), or, when one of
them is 2^32 or more, up to `NWIDEPLACES` = `NPLACES` / 2 digits of 64
bits (*wide*).  `NPLACES` is the Makefile's `PLACES`, an even number from
12 to 32, 20 by default (11 originally; `headers/config.h`):

    ndigits   the digits up to the last non-zero one (0 for zero)
    sign      0 or 1 (negative)
    role      0; reserved for a role tag (TODO 7)
    wide      1 if the digits are 64-bit (d.w[]), 0 if 32-bit (d.n[])
    exp       <= 0: the number of leading zero digits, negated (a short)
    d         the digits; digit 0 is the first significant one

so `0.0.5` is `exp -2, digits {5}`, and `1.1.0.1` is
`exp 0, digits {1,1,0,1}`.  A normalized tumbler has a first digit that is
not 0 unless it is zero (`tumblerjustify()` normalizes).  The zero tumbler
(no digits, `exp 0`) is written `0`.  In a valid tumbler a digit is at
most `XU_INT_MAX` (2^63 - 1 in the ordinary build, 2^31 - 1 in the small
one, `WORD_BITS=32`, whose digits are therefore always narrow): the client
arguments are refused beyond it, the kind validators refuse it, and on
disk a digit is a humber of 1 to 9 bytes holding any such value (the
table of section 5; `docs/storage.md` 2.4).  A tumbler is wide exactly
when one of its digits needs it -- in practice an atom or V-position
beyond 2^32 - 1, in a document of more than 4 GB of text -- and the
operations return narrow answers whenever the digits fit.

Throughout, a *level* (or *story*) is a digit position counted from the
first digit: digit 0 is level 0.  `tumblerlength(t)` is the index of the
last significant digit plus one (`nstories(t) - exp`).

Only the first `ndigits` digits are part of the value; the storage after
them is not kept zero.  So `nstories()` answers without scanning, and the
compares, additions and justifications touch only the significant digits
and clear nothing.  The common case -- both operands narrow -- is handled
on the 32-bit digits directly; a wide operand or a wide answer goes
through an array of 64-bit digits (`storedigits()`, which also
normalizes).  The functions of `src/tumble.c` and `src/tumbleari.c` keep
the count and the width right; code elsewhere reads a digit with
`tumblerdigit(t, i)` (0 from `ndigits` on) and writes one with
`tumblersetdigit(t, i, d)`, which keeps them right too (the front ends'
readers, constants built in place), never through the digits themselves.
`tumblerwellformed()` checks both, and they are asserted on the operands
of the compare and the arithmetic (section 7).  A tumbler takes 8 + 4 x
`NPLACES` bytes in either build: 88 with 20 places.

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
(`setlinkvsas()`).  No zero digits.  The positions stored in a POOM have
exactly two digits: a client's insertion point must have two
(`vpositionarg()`, section 7.2), and `makegappm()` (`insertnd.c`) relies
on it (see `tumblerincrement` with shift -1 below).  A V-span in a
retrieval may start at any V-position (`1`, `1.2.3`); it finds nothing
below the second digit.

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
| Request arguments: document, account, link, node ids | IA (full, or relative to the session's base: `docs/protocol.md` section 1) |
| Request arguments: V-spans (`typevspan`: stream, width) | VP, VD |
| I-spans (`typeispan`) | IA, ID |
| Sporgls (`typesporgl`): origin, width, address | IA, ID, IA |
| Granfilade (GRAN, dimension `WIDTH`): `cwid`; `cdsp` is not stored (found by walking) | ID |
| POOM dimension `I` / `V`: `cdsp`, `cwid` | ID / VD |
| Spanfilade dimension `ORGLRANGE` / `SPANRANGE`: `cdsp`, `cwid` | SK displacements / ID |
| Context `totaloffset`, retrieval results, crum grasp and reach | the dimension's point kind |
| Bottom-crum `homedoc` (2D info) | IA |
| `typetask.account` | IA (node.0.account) |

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
more than `NWIDEPLACES` digits with one of 2^32 or more (section 1), or a
digit that does not fit in a `tdigit`, is an **overflow**:
`xu_fail(XU_EOVERFLOW)` (`headers/xuerror.h`).  The same holds for
`prefixtumbler()`, `docidandvstream2tumbler()` and `tumblerincrement()`,
which also refuses a digit stepped beyond `XU_INT_MAX` (the address
allocations step a digit by one).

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

Addition is monotonic in the displacement, and `p - g` is the
displacement that takes `g` to `p`; so `g + d` compares with a point `p`
as `d` with `p - g`.  The edits use this to compare a node's sons with a
position once made relative to the node's grasp, instead of adding the
grasp to every son's displacement (`whereonson()`, `src/retrie.c`;
`editdownpm()`, `findsontoinsertundernd()`, `isanextensionnd()`); under
`CHECK_ENF` each such comparison is checked against the absolute one.

Points of different spaces never mix (I with V) except through the POOM
mapping and `insertpm()`'s explicit width conversion.  Comparisons
(`tumblercmp`, `tumblereq`, max/min, `intervalcmp`) take two tumblers of the
same kind.

**Round-trip invariant.**  For every subtraction `d = a - b` the code relies
on `b + d == a`.  This holds when `a` and `b` have the same sign and
`|a| >= |b|`.  For `|a| < |b|` it holds when `a` has no digits below the
first place where it differs from `b`: `1.2 - 1.5 = -0.3` and
`1.5 + -0.3 = 1.2`.  Otherwise subtraction has dropped them and the move
back cannot restore them: `1.2.4 - 1.5 = -0.3` but `1.5 + -0.3 = 1.2`, and
`1.7 - 2.3 = -1.3` but `2.3 + -1.3 = 1`.  Nor does it hold in general for
operands of different signs: `1.2.4 - -0.3 = 1.5` but `-0.3 + 1.5 = 1.2`.
Displacements at one level (plain counts, such as rearrangement offsets
within a document's text) and V-positions within one subspace always
qualify.  `tumblersub()` asserts the round trip wherever it is guaranteed
(section 7.3); no subtraction in the engine's tests is of the other kind.
`tumbleradd(&x, &d, &x)` (result aliased to the first operand) is common,
e.g. applying rearrangement offsets.

## 5. Operations by kind

| Operation | Arguments -> result | Notes |
|---|---|---|
| `tumblerclear`, `iszerotumbler`, `movetumbler`, `tumblercopy` | any | zero is the origin and the null displacement |
| `tumblercmp`, `tumblereq` | X, X -> order | same kind; lexicographic |
| `tumblermax`, `tumblermin` | X, X -> X | same kind; `lockmax`/`lockmin` over all dimensions of a wisp; the result may alias either argument, and is written only if it changes |
| `intervalcmp(left, right, x)` | P, P, P -> position | is `x` before/at/inside/at end/after `[left, right)` |
| `tumbleradd` / `functiontumbleradd` | P,D -> P; D,D -> D | section 4; result may alias either argument |
| `tumblersub` | P,P -> D; P,D -> P; D,D -> D | section 4 |
| `absadd`, `strongsub`, `weaksub` | internal | magnitude helpers of add/sub; callers outside `tumble.c` should not use them |
| `tumblerincrement(t, shift, n)` | see below | adds count `n` at level `lastlevel(t) + shift` |
| `tumblerintdiff(a, b)` | P, P -> count | first digit of `a - b`, exponent ignored: only meaningful when `a - b` is one-story, i.e. `a` and `b` differ only at one level (asserted, section 7.3) |
| `is1story` | D -> bool | is the displacement a single digit |
| `nstories`, `tumblerlength`, `lastdigitintumbler` | any -> count | digit-position queries; `lastdigitintumbler` of a one-story D is its count |
| `tumblerjustify`, `partialtumblerjustify` | any | normalization after construction |
| `tumblerdigit(t, i)` | any -> digit | digit `i`, 0 from the digit count on (section 1) |
| `tumblersetdigit(t, i, d)` | any | set digit `i`, keeping the digit count and width; FALSE if the digits would not fit (section 1) |
| `tumblerrawdigits(t)` | any -> count | the digits that can be read from `t` even if it is not well formed (printing) |
| `tumblerdigitroom(t)` | IA -> count | how far `t`'s last digit can grow: to `XU_INT_MAX`, or below 2^32 if `t` has more than `NWIDEPLACES` digits (a document's room for text, `inserttextgr()`) |
| `tumbleraccounteq(doc, account)` | IA, IA -> bool | same node and account fields |
| `tumblertruncate(t, n)` | IA -> IA | keep the first `n` digits (address allocation) |
| `prefixtumbler(t, n)` | IA -> SK; D -> D (`n` = 0) | prepend digit `n`; implemented by addition, but it is construction |
| `tumblerappend(a, b, c)` | IA, digits -> IA | `a.b`: `b`'s digits, its leading zeros included, after `a`'s (`1.1.0.1 . 0.2 = 1.1.0.1.0.2`); a relative address after the session's base (`resolverelative()`, `task.c`); FALSE if more than `NPLACES` digits |
| `beheadtumbler(t)` | SK -> IA; VP -> count-at-level-0 | drop the first digit |
| `docidandvstream2tumbler(doc, vp)` | IA, VP -> DK | `doc.0.vp` |
| `tumblercheck`, `tumblercheckptr` | any | structural check (normalization, digit signs, the digit count); aborts |
| `tumblerisvalid` | any -> bool | the same structural check, without aborting |
| `isvalidiaddress`, `isvalidvposition`, `isvalididisplacement`, `isvalidvdisplacement`, `isvalidspankey` | any -> bool | kind validators (section 7.1) |
| `iaddressfields(t)` | IA -> count | the number of fields: 1 node, 2 account, 3 document, 4 atom; 0 for zero |
| `tumbleraddfits(a, d)` | P, D (not negative) -> bool | whether `tumbleradd(a, d)` has a result (no `XU_EOVERFLOW`) |
| `tumblerassertfailed` | message, any | a failed `asserttumbler()` (section 7.3); aborts |
| `humberput`, `intof`, `lengthof`, `tumblerfixedtoptr`, `packedhumber`, `packedtumbler` | digit / any tumbler | disk encoding; digits must be at most `XU_INT_MAX` (`humber64put()` and `humber64get()` encode any 64-bit value), and `intof()` reports a larger humber (only a corrupt `enf.enf` has one) with `gerror()`; `packedhumber()` and `packedtumbler()` read only before the end of the node and report corrupt data with `gerror()` (docs/storage.md 2.9) |

`tumblerincrement(t, shift, n)` covers several distinct uses, which a
validator would distinguish by the caller's intent:

| shift | Meaning | Kind | Example |
|---|---|---|---|
| 0 | advance a point by `n` at its last level | P -> P | `doc.0.1.5 -> doc.0.1.18` after 13 characters |
| 1 | first child in the same field (version, sub-node) | IA -> IA | `1.1.0.1.0.1 -> 1.1.0.1.0.1.1` |
| 1 | first position of a subspace | VP -> VP | `1 -> 1.1`, `2 -> 2.1` (`setlinkvsas()`, `findnextlinkvsa()`, `makegappm()`) |
| 2 | first child across a field boundary (adds a separator) | IA -> IA | `1.1.0.1 -> 1.1.0.1.0.1` |
| `length - 1` from zero | make a one-story displacement at a given level | count -> D | `insertpm()`, `tumbler2spanset()` |
| -1 | step the subspace digit of a V-position | VP -> VP | `makegappm()`: `1.5 -> 2.5` |

The target level `lastlevel(t) + shift` (for a zero `t`, `shift` itself)
must be in `0 .. NPLACES-1`, and the digit must stay in range: `n` may be
negative, but not below the digit it is added to (both `XU_EOVERFLOW`).
A zero `t` with `n` 0 gives zero.
`tumblerincrement()` itself does not know the use, so the kinds are
checked by its callers: the new addresses of allocation (section 7.3)
and `makegappm()`'s argument for shift -1.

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

## 7. Validators and assertions

Three layers check the kinds of section 2 at run time.  The validators
(7.1) are predicates, always compiled.  The front ends use them to refuse
a client's tumblers of the wrong kind (7.2), in every build.  Debug
assertions (7.3), under `CHECK_TUMBLER` and `CHECK_ENF`
(`headers/debug.h`), check the engine's own values; with 7.2 in place no
client request reaches them, so one that fails is an internal error.

### 7.1 Validators

In `src/tumble.c`; each accepts zero (the origin and the null
displacement), rejects a tumbler that is not well formed
(`tumblerwellformed()`: the digit count and width those of the digits,
normalized, no negative zero, no digit negative as an `INT`, the role byte
0), and never aborts.  Zero digits are counted among the significant
digits only; leading zeros are the exponent.

| Predicate | Checks |
|---|---|
| `isvalidiaddress(t)` | IA: not negative, `exp == 0`, at most 3 zeros, never two adjacent |
| `isvalidvposition(t)` | VP: not negative, `exp == 0`, no zero digits (any number of digits) |
| `isvalididisplacement(t)` | ID: any sign (section 8), at most 3 zeros after the first significant digit, never two adjacent |
| `isvalidvdisplacement(t)` | VD: any sign, no zero after the first significant digit |
| `isvalidspankey(t)` | SK: not negative, `exp == 0`, first digit 1..4, then nothing or a valid IA (no separator after the span type) |
| `isvalidnode(t)` | a store's node (`store.node`, `docs/storage.md` 2.3): not zero (unlike the others), not negative, `exp == 0`, no zero digits, at most `NODEMAXDIGITS` (`NPLACES` - 9) digits, each below 2^32 |
| `is1story(t)` | a single significant digit |

The cases are in `tests/unit/data/tumbler.txt` (operations `iaddress`,
`vposition`, `idisp`, `vdisp`, `spankey`, `node`).

### 7.2 Client arguments

The `get*()` functions of both front ends (`src/get1fe.c`,
`src/get2fe.c` for FEBE; `src/get1.c`, `src/get2.c` for xumain) check
every tumbler as they read it, with the functions of `src/task.c`; one of
the wrong kind is refused with `xu_refuse()` (section 3 of
`docs/protocol.md`), and the `get*()` function fails:

| Argument | Rule | Function | Code |
|---|---|---|---|
| any tumbler | well formed (FEBE: no first digit 0) | `gettumbler()` | 1 |
| any I-address (documents, links, the base, V-spec documents, I-span starts, ...) | `isvalidiaddress` | `iaddressarg()` (in `getisa()`) | 1 |
| the account of XACCOUNT (the daemon's login) | an IA of exactly 2 fields, node.0.account | `loginaccountarg()` | 1 |
| an account or node: CREATENODE_OR_ACCOUNT | an IA of at most 2 fields, not zero | `accountarg()` | 1 |
| a document to make addresses under: INSERT, CREATELINK, CREATENEWVERSION | an IA of at most 3 fields, not zero | `documentarg()` | 1 |
| the V-position of INSERT and COPY | a VP of exactly two digits | `vpositionarg()` | 1 |
| an I-span / a V-span | start IA / VP, width ID / VD and not negative, end (start + width) IA / VP | `spanarg()` | 1 |
| a tumbler of more than `NPLACES` digits, or more than `NWIDEPLACES` with one of 2^32 or more | | `gettumbler()`, `getisa()` | 2 |
| a span whose end needs more than `NPLACES` digits (`NWIDEPLACES` wide) | | `spanarg()` (`tumbleraddfits()`) | 2 |

The limits on fields keep every new address an I-address: a document
under an account of at most two fields has at most three, and its atoms
(`doc.0.atomtype.N`) at most four; a version (`doc.N`) keeps its
document's fields.  Without them an account set to a document's address
would make documents that are the prefixes of that document's atom
addresses, with atoms of four zeros (`docs/history/tumblers.md`).  The cuts of REARRANGE are checked by
`checkcuts()` (`do1.c`; code 1), the widths of a COPY's or
CREATELINK's I-spans by `checkispanwidths()` (one-story; code 1).  The cases
are in `tests/unit/data/engine.txt` (scenario `tumbler-argument-kinds`).

### 7.3 Assertions

`asserttumbler(ok, t, what)` (`headers/common.h`) calls
`tumblerassertfailed()` when `ok` is false: it prints the place, what was
expected and `t`, and aborts with `gerror()`.  Under `CHECK_TUMBLER`:

| Where | Asserts |
|---|---|
| `tumblercmp()`, `tumbleradd()`, `tumblersub()` | the operands' digit counts and widths are those of their digits (`assertdigitcount()`) |
| `tumblersub()` | `b + (a - b) == a` where section 4 guarantees it (`subinverts()`) |
| `tumblerintdiff()` | `a - b` is one-story |
| `findisatoinsertgr()` (`granf2.c`) | a new address is a valid IA, under and not equal to the hint's address; a new node or account at a missing address is a valid IA |
| `insertpm()` (`orglinks.c`) | the V-position has two digits, the I-span start is an IA, the I-width is one-story and not negative, and the new crum's I- and V-widths count alike (the POOM invariant) |
| `findaddressofsecondcutforinsert()` (`makegappm()`, `insertnd.c`) | the position has two digits (shift -1 steps the subspace digit) |

Under `CHECK_GRANF`, `findisatoinsertgr()` checks its hint with
`validhint()` (`do2.c`): a type pair `makehint()` can make, an atom type
exactly for atoms, and an I-address.

Under `CHECK_ENF`, `assertsubtreeisok()` (`test.c`; through
`asserttreeisok()`, which checks the whole enfilade at every insertion
into a POOM or the spanfilade (`insertnd()`), after cuts and splits and
around COPY's insertion, and in the engine tests' `checktrees`), given a
full crum, also walks the tree
with absolute offsets: every crum's widths are displacements of their
dimension's space, not negative, and its grasp and reach are points of
their dimension's kind (section 3: GRAN and POOM I and SPAN SPANRANGE
I-addresses, POOM V V-positions of at most two digits, SPAN ORGLRANGE
span keys).  Besides, it checks that each father's width is what its sons
make it and the POOM invariant for every bottom crum.  The check that a point stays a point
of its space after an addition is done there, on the points the trees
hold, rather than in `tumbleradd()`, which does not know the kinds.

The tests run with every check on (`tumbler.txt` has cases where
`tumblerintdiff()`'s assertion aborts).

**Cost** (2026-12-28, commit 6dd32b7): CPU seconds of `tools/bench.py`
sessions (2 KB blocks, 64 MB crum budget), built with `DEBUG=none` and the
`CHECK` setting shown; "enf, no point walk" is `CHECK=enf` without the
walk above (the commit before TODO 6):

| Session (requests) | `CHECK=none` | `CHECK=tumbler` | `CHECK=enf`, no point walk | `CHECK=enf` |
|---|---|---|---|---|
| medium load (35,201) | 3.5 | 3.7 | 45.6 | 161.9 |
| medium edit (11,294) | 1.5 | 1.6 | 19.6 | 57.5 |
| long (16,003) | 1.9 | 2.0 | 95.5 | 257.6 |

The `CHECK_TUMBLER` assertions cost about 5%.  `asserttreeisok()` walks
the whole enfilade at every insertion, so `CHECK_ENF` grows with the
size of the trees, and the point walk makes it about three times as
expensive; the retrieval sessions are not affected.  `make check` takes
the same time with and without the new checks (about 35 s), its trees
being small.  Production-size runs use `CHECK=none` (as `tools/bench.py`
does).

## 8. Open questions

* Whether I-displacements are ever legitimately negative (V-displacements
  are, in rearrangement).
* `nstories(0)` is 1 and `tumblerlength(0)` follows from it.  The
  packed form depends on it: `tumblerfixedtoptr()` and
  `tumblerpackedsize()` write zero with one digit, 0 (three bytes where
  two would do; a quarter of the tumblers held are zero,
  `docs/history/tumblers.md` (the TODO 71 study) section 5), and `enf.enf` holds that form;
  other callers appear not to depend on either for the zero tumbler.
* The node/account boundary is not marked in an address (both are made
  with depth 1); `tumbleraccounteq()` treats the first zero as the
  node/account separator, which matches only if accounts are created as
  `node.0.account` -- `docreatenode_or_account()` uses
  `makehint(NODE, NODE, ...)`, so how an account's first separator is
  produced needs checking.  A store's default account is given in full,
  NODE.0.1 (`defaultaccount()`, `createdefaultaccount()` in
  `src/entexit.c`), and is made at that address, so its separator comes
  from the caller; for CREATENODE_OR_ACCOUNT's other accounts the
  question stands.
