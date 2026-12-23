# How the engine uses tumblers

Notes reconstructed from how the rest of the code calls the tumbler
operations in `src/tumble.c`.  They explain the intended behaviour where the
arithmetic itself is ambiguous, and are the basis for the expectations in
`tests/unit/data/tumbler.txt`.

A tumbler is a sequence of non-negative digits plus a sign
(`struct structtumbler` in `headers/common.h`).  Leading zero digits are not
stored: they are counted by a negative exponent (`0.0.5` is `exp -2`,
mantissa `5`).  Tumblers are used in two different roles, and zero digits
mean different things in each.

## 1. Addresses: zero digits separate fields

Permanent ("I-space") addresses have a field structure

    node . 0 . account . 0 . document . 0 . atomtype . position

and a field may itself have several digits (sub-nodes, sub-accounts,
versions).  A zero digit is a **field separator**, so a field never
contains a zero.

Evidence:

* `findisatoinsertnonmolecule()` (`granf2.c`) allocates a child under a
  parent with `depth = 1` when parent and child are the same kind
  (`supertype == subtype`: a node under a node, a version under a
  document) and `depth = 2` when crossing a level (a document under an
  account).  It then uses `tumblerincrement(..., depth, 1)`: a shift of 2
  leaves a zero digit between the fields.  So account `1.1.0.1` gets first
  document `1.1.0.1.0.1`, while a version of that document is
  `1.1.0.1.0.1.1` (same field, no separator).  Creating a node or account
  uses `makehint(NODE, NODE, ...)`, i.e. depth 1.
* `findisatoinsertmolecule()` puts the atoms of a document at
  `doc.0.atomtype.N`: text at `doc.0.1.N` (`TEXTATOM` = 1) and links at
  `doc.0.2.N` (`LINKATOM` = 2).  Consecutive characters get consecutive
  last digits (`inserttextgr()` increments the last digit by the text
  length).
* `tumbleraccounteq(doc, account)` compares digit by digit and answers
  TRUE at the **second** zero: "same account" means the same node and
  account fields.
* `docidandvstream2tumbler()` builds the composite key `doc.0.vstream`,
  again with a zero separator.
* Ordering: `tumblercmp()` is lexicographic on the digit string (shorter
  tumblers zero-extended).  Because of the separators, everything under
  account `1.1.0.1` (`1.1.0.1.0.x...`) sorts after `1.1.0.1` and before any
  sub-account `1.1.0.1.1`, so one ordered address space (the granfilade)
  holds the whole hierarchy.

The spanfilade's ORGLRANGE dimension prefixes an address with one digit
giving the kind of span (`prefixtumbler(isa, spantype)`: `LINKFROMSPAN`=1,
`LINKTOSPAN`=2, `LINKTHREESPAN`=3, `DOCISPAN`=4) -- no separator -- and
strips it again with `beheadtumbler()`.

## 2. Document ("V-space") addresses: subspace.position

Within a document the first digit selects a subspace and the second is the
position: text at `1.N`, links at `2.N` (`findnextlinkvsa()` starts links
at `2.1`; `findvsatoappend()` treats `2` as the start of link space).  A
link document's own V-space holds its endsets at `1.1` (from), `2.1` (to)
and `3.1` (three) (`setlinkvsas()`).  V-addresses contain no zero
separators.

`makegappm()` (`insertnd.c`) finds the end of the current subspace with
`tumblerincrement(position, -1, 1, ...)`: a **negative** shift that steps
the subspace digit (`1.5` -> `2.5`, then normalised to `2.1`), so inserting
text shifts only the text subspace, not the links.  Negative shifts are
therefore legitimate as long as the digit they address exists.

## 3. Widths and displacements: zeros are just digits

A span is `(stream, width)`, and widths and relative positions (`cdsp`,
`cwid`) are **displacements**.  For these, leading zeros are only the
exponent -- they say at which level the displacement acts -- and carry no
field meaning.

* A width is normally "one-story": a single significant digit at some
  level.  Text at `1.1` with 13 characters has V-width `0.13`.
  `insertpm()` (`orglinks.c`) converts an I-width to a V-width by taking
  the count with `tumblerintdiff(width, 0)` (the first digit, exponent
  ignored) and placing it at the V-address's last level with
  `tumblerincrement(0, tumblerlength(vsa) - 1, count)`.  `ndcuts.c` checks
  `is1story` on widths before cutting.
* `tumblerintdiff(a, b)` returns the first digit of `a - b` **ignoring its
  exponent**: callers use it as "how many positions apart at the lowest
  level", for two addresses that differ only in their last digit.
* A width at a higher level covers whole subtrees: `spanf1.c` uses width
  `1` (mantissa `{1}`, exp 0) from `1` to mean "all of subspace 1".
  `prefixtumbler(width, 0)` moves a width one level deeper.

## 4. The arithmetic: position + displacement

`tumbleradd(a, d)` (`absadd()` for equal signs) is "position `a` moved by
displacement `d`", and is **not commutative**:

* digits of `a` above `d`'s first significant level are kept,
* `d`'s first significant digit is added at that level,
* the remaining (lower) digits are taken from `d`; `a`'s lower digits are
  discarded.

So `1.1 + 0.13 = 1.14`, `1.5 + 1.1 = 2.1`, and `1.5 + 1 = 2` (moving one
subspace forward lands at its start).

`tumblersub(a, b)` is the displacement `d` with `b + d = a`:
`1.14 - 1.1 = 0.13`, `2.1 - 1.5 = 1.1`, and `1.5 - 0.3 = 1.5` (`strongsub()`
returns `a` unchanged when `b` is at a lower level, because `0.3 + 1.5 =
1.5`).

**Negative results are needed.**  `makeoffsetsfor3or4cuts()` (`edit.c`)
computes rearrangement offsets as differences of cut positions and adds
them in place to node displacements; for a 4-cut swap,
`diff[2] = (c3 - c2) - (c1 - c0)` is negative whenever the second section
is shorter than the first, and 3-cut moves negate a difference explicitly.
So `1.2 - 1.5` should be `-0.3` (`1.5 + -0.3 = 1.2`) -- exactly the case
that `weaksub()` currently gets wrong (see its REVIEW note), which breaks
rearranging sections of unequal length.  The same derivation confirms the
REVIEW note in `makeoffsetsfor3or4cuts()`: section 1 should move by
`c3 - c1`, not `c2 - c0`.

`tumbleradd(&x, &d, &x)` (result aliased to the first operand) is common,
e.g. applying those offsets; that is why the in-place sign bug in
`functiontumbleradd()` matters.
