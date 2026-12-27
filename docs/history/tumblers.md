# Tumblers: history

Behaviour of the tumbler arithmetic that has been fixed; the current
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
