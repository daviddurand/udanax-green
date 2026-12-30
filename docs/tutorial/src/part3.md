# Part III: Tumblers

Parts I and II used plain integers for every address, position, width
and displacement.  The real system uses **tumblers**: numbers written as
a sequence of non-negative integers separated by dots, such as
`1.1.0.1.0.1.0.1.13`.  A tumbler can have any number of digits, and each
digit can be as large as needed.

Tumblers solve a problem that integers leave open.  The store holds
content from many servers, accounts, documents and versions, all of them
created at different times by different owners, and everything in it
must have a permanent address in *one* ordered space -- the I-space of
Part II.  With integers, new content can only go at the end, so the
content of a document would be scattered across the space as it is typed
over the years, and "everything in this document" would not be a range.
Tumblers give every owner a part of the space of its own, which it can
fill for ever without running into its neighbours, and every such part is
a single interval of the ordered space.

## 11. Tumblers as addresses

An I-address is a tumbler made of up to four **fields**, separated by
single zero digits:

    node . 0 . account . 0 . document . 0 . element

A field is one or more non-zero digits.  For example,
`1.1.0.1.0.1.0.1.13` is

| Field | Digits | Meaning |
|---|---|---|
| node | `1.1` | a server (node 1, its first sub-node) |
| account | `1` | the first account on that server |
| document | `1` | the account's first document |
| element | `1.13` | byte 13 of the document's text |

and shorter tumblers name the things that contain it: `1.1.0.1.0.1` is the
document, `1.1.0.1` the account, `1.1` the server.

**Ownership.**  Each address is the root of all the addresses that
extend it, and whoever owns it allocates under it, without asking anyone
else: a server makes accounts under its node, an account makes documents
under its account, and a document's content gets addresses under the
document.  Within a field, more digits make sub-things of the same kind:
`1.1` is a sub-node of node `1`, the account `1.1.0.1.3` a sub-account of
`1.1.0.1`.  Since a field can always take another digit, and a digit can
always grow, there is always room: no allocation ever renumbers anything.

**The node is the server's own field.**  Every address a server makes
starts with its node, so the servers that share a store -- or exchange
content -- never make the same address.  A server's node is chosen once,
when its store is created.

**Versions** are sub-documents: the first version of document
`1.1.0.1.0.1` is `1.1.0.1.0.1.1`, a version of that version is
`1.1.0.1.0.1.1.1`, and so on.  A new version shares its original's
content (section 8), which keeps the addresses it was first stored at;
only content typed into the version gets addresses under the version.
So an I-address records where content *originated*: the document it was
first typed into.  Every byte of a document of many versions and
quotations carries its provenance in its address, at no cost.

**The element field** says what kind of thing is stored and which one.
Its first digit is the kind: `1` for text, `2` for links.  So
`1.1.0.1.0.1.0.1.13` is the 13th byte of text stored in the document, and
`1.1.0.1.0.1.0.2.3` the third link made in it.  A link has an I-address
like content, which is where its map is kept (section 9).

## 12. Order

Tumblers are ordered **lexicographically**, digit by digit from the left,
a shorter tumbler counting as if extended by zeros.  So

    1.1  <  1.1.0.1  <  1.1.0.1.0.1  <  1.1.0.1.0.1.0.1.13  <  1.1.0.1.0.1.1  <  1.1.0.1.0.2  <  1.1.0.1.1  <  1.2

Look at what comes between `1.1.0.1.0.1` (a document) and
`1.1.0.1.0.2` (the next document): the first document's content (whose
addresses continue with `.0.`) and then its versions (which continue with
a non-zero digit), and nothing else.  Because fields are separated by a
*single* zero, and a field never contains a zero, everything an address
owns -- its content, its versions, their content, their versions -- lies
in one interval, before anything owned by the next address at the same
level.  The whole hierarchy of servers, accounts, documents, versions and
content is laid out on one line, and every subtree of the hierarchy is an
interval of that line.

This is what Part II needed.  The store is one enfilade ordered by
I-address; "all the content of this document", "all of this account",
"everything on this server" are each a single span of it.  And a span of
I-addresses, the unit in which links and the spanfilade refer to content,
can name a few bytes or a whole account equally well.

## 13. Arithmetic: points and displacements

Parts I and II added displacements to positions and subtracted positions
to get displacements.  Tumblers have both operations, but they are not
the integer ones, because a tumbler has digits at different *levels*: a
position in a document's text is at a deeper level than the document
itself.

A **displacement** says "move by *n* at level *L*": it is written with
*L* leading zeros, then *n*, then possibly more digits.  `0.13` moves by
13 at level 1; `0.0.0.1` moves by 1 at level 3.

**Addition**, *a* + *d*, where *d*'s first non-zero digit is at level
*L*:

- *a*'s digits before level *L* are kept;
- at level *L*, *d*'s digit is added to *a*'s;
- after level *L*, the digits are *d*'s, and *a*'s are dropped.

| *a* | *d* | *a* + *d* |
|---|---|---|
| `1.1` | `0.13` | `1.14` |
| `1.5` | `1.1` | `2.1` |
| `1.5.3` | `0.2` | `1.7` |
| `1.1.0.1` | `0.0.0.0.0.1` | `1.1.0.1.0.1` |

Dropping *a*'s lower digits is what outline numbering does: two sections
on from section 1.5.3 is section 1.7, not 1.7.3.  Moving at a level lands
at the *start* of the place moved to.  It also means that addition is
**not commutative**: `0.13 + 1.1` is `1.1`, since `1.1` starts at a
higher level than `0.13` and replaces everything below it.  The order of
operands matters, and in an enfilade it is always the same: a position
(or the displacement of an ancestor) on the left, the displacement of
what lies within it on the right.

**Subtraction**, *a* - *b*, is the displacement *d* that takes *b* to *a*,
that is, with *b* + *d* = *a*: `1.14 - 1.1 = 0.13`, `2.1 - 1.5 = 1.1`.
When *a* comes before *b*, the result is negative: `1.2 - 1.5 = -0.3`,
and adding a negative displacement moves backwards, `1.5 + -0.3 = 1.2`.
These are the negative displacements of section 4.

**Spans.**  A span is a start and a width, and covers the tumblers from
the start up to but not including start + width.  A width at a high level
covers whole subtrees: from `1.1.0.1` with width `0.0.0.1`, the span
reaches `1.1.0.2`, so it covers all of account `1.1.0.1` -- every
document, version and byte in it.  A width of 1 at the level of a
document's element field covers a whole kind of element: all of its text,
or all of its links.

**Within one level, tumblers are integers.**  Positions `1.1`, `1.2`, ...
in a document's text and displacements `0.1`, `0.2`, ... between them add
and subtract exactly as integers do, because they differ only in their
last digit.  Everything that Parts I and II did with integers inside one
document's text is unchanged; the extra levels matter where an enfilade
spans several levels of the hierarchy, as the store does.

**The store's widths.**  The store's enfilade is ordered by I-address and
uses widths only (section 6): a leaf's width is the distance from its
address to the next leaf's, and an upper node's width is its children's
widths composed in order.  For a store holding account `1.1.0.1`, its
document `1.1.0.1.0.1`, and that document's text starting at
`1.1.0.1.0.1.0.1.1`:

| Leaf | Address | Width (to the next leaf) |
|---|---|---|
| (the empty start) | `0` | `1.1.0.1` |
| account | `1.1.0.1` | `0.0.0.0.0.1` |
| document | `1.1.0.1.0.1` | `0.0.0.0.0.0.0.1.1` |
| text | `1.1.0.1.0.1.0.1.1` | (the last leaf) |

Adding the widths from the left, `0 + 1.1.0.1 = 1.1.0.1`, then
`+ 0.0.0.0.0.1 = 1.1.0.1.0.1`, then `+ 0.0.0.0.0.0.0.1.1 =
1.1.0.1.0.1.0.1.1`, gives each leaf's address, just as summing integer
widths did in section 2.  Composing widths that are not commutative is
safe only because the composition is still *associative*: an upper node
can add up its children's widths, and its parent can add up those sums,
and the result is the same as adding all the leaves' widths in order.
The appendix looks at why that is, and what else the enfilade asks of its
numbers.

## 14. V-positions and subspaces

A V-position is a tumbler too, of two digits: **subspace.position**.
A document's V-space has a subspace per kind of element: its text is at
`1.1`, `1.2`, ..., and the links it holds at `2.1`, `2.2`, ....  (Part I
counted the text from 0 for simpler arithmetic; in the real system it
starts at `1.1`.)  A link's own V-space has its three ends at `1.1` (the
from end), `2.1` (the to end) and `3.1` (the third end).

Each subspace behaves as a separate line of positions.  An insertion into
the text moves the text after it, but not the links: the shift is made
only up to the start of the next subspace, `2.1`, where the operations of
section 5 put a second cut.  And a V-span with width `1` at level 0 --
from `1` to `2` -- covers all of a document's text, whatever its length.

The POOM still works with pairs of an I-dsp and a V-dsp, now pairs of
tumblers; a run still advances by the same count in both dimensions,
counted in the last digit of each.

## 15. The spanfilade's keys

Section 10 numbered the referrers of the spanfilade so that each kind
formed a range.  With tumblers, the kind is a digit put in front of the
referrer's address:

| Key | Referrer |
|---|---|
| `1.` *link* | the from end of the link |
| `2.` *link* | its to end |
| `3.` *link* | its third end |
| `4.` *document* | a document's content |

All document entries have keys starting with `4`, so "which documents
contain this content?" searches the span from `4` to `5` in the referrer
dimension; "which links have their from end on this content?" searches
from `1` to `2`; and a search for the links of one account searches the
keys `1.` followed by the account's span.

## 16. What the enfilade asks of tumblers

Every operation of Parts I and II -- summing widths upward, accumulating
displacements downward, normalizing a node by moving its children's
smallest dsp into its own, cutting, moving blocks by negative offsets --
was written with + and -.  With tumblers in place of integers the same
algorithms work, provided the tumbler operations keep the properties the
algorithms rely on: that composing displacements is associative, that
moving by a difference lands where it should (*b* + (*a* - *b*) = *a*),
and that adding the same displacement to two positions does not
reverse their order.  Within one level all of these hold, as they do for integers.
Across levels they hold for the uses the system makes of them, but not
for every pair of tumblers.  The appendix states the properties and why
each operation needs them.
