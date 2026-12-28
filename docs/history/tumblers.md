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
  exceeds; it is 16 by default (`make PLACES=N`, 11 to 32).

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
