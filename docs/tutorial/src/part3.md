# Part III: Tumblers

Parts I and II used plain integers for every address, position, width
and displacement.  The real system uses **tumblers**: numbers written as
a sequence of non-negative integers separated by dots, such as
`@1.1.0.1.0.1.0.1.13`.  A tumbler can have any number of digits, and each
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

## 11. The four fields

An I-address is made of up to four **fields**, separated by single zero
digits.  Here is the address of one byte of text:

```tumbler
caption: The address of byte 13 of a document's text, and its four fields.  Each field has its own colour, lighter for the digits after a field's first; the zeros that separate the fields are black.
1.1.0.1.0.1.0.1.13
sub 8-8 "kind: text"
sub 9-9 "byte 13"
```

- the **node** is the server: `@1.1`;
- the **account** is an owner on that server: `@1.1.0.1`;
- the **document** is one of the account's documents: `@1.1.0.1.0.1`;
- the **element** is a thing in the document: its first digit is the
  kind (`1` for text, `2` for links), its second which one -- here the
  13th byte of the text.

A field is one or more non-zero digits, so a zero always marks the start
of the next field, and an address never has two zeros in a row.  Each
prefix of an address that ends a field names something that contains
it: the address above is in document `@1.1.0.1.0.1`, which is in account
`@1.1.0.1`, which is on node `@1.1`.  The rest of this section and the
next take the fields one at a time.

**One line.**  Tumblers are ordered **lexicographically**: digit by digit
from the left, a shorter tumbler counting as if extended by zeros, so
that a tumbler comes before everything that extends it.  `1` < `1.1` <
`1.2` < `2`.  All tumblers lie on one line, and the system's whole
address space -- every server, account, document, version, byte and
link -- is laid out along it.

The pictures in this part show stretches of that line, with tumblers as
ticks, and brackets under the line for the spans that belong together: a
bracket starts at a tumbler and runs up to, but not including, the next
one shown after it.  An ellipsis (...) stands for more tumblers of the
same kind.  The colours are those of the fields.

**Nodes.**  The first field names the servers.  A node can have
sub-nodes, made by appending a digit: `@1.1`, `@1.2`, ... are sub-nodes
of node `@1`, and `@1.1.1` would be a sub-node of `@1.1`.

```line
caption: Nodes.  All of these tumblers are in the node field.  Everything under node 1 -- its sub-nodes 1.1, 1.2, ..., and everything they hold -- comes before node 2.
items: 1 | 1.1 | 1.2 | ... | 2 | 2.1 | ... | 3 | ...
bracket 1-9 row=1 field=node "the node field"
bracket 1-4 row=2 field=node "node 1"
bracket 5-7 row=2 field=node "node 2"
bracket 8-9 row=2 field=node "node 3 ..."
bracket 2-2 row=3 field=node.sub "node 1.1"
bracket 3-4 row=3 field=node.sub "node 1.2 ..."
bracket 6-7 row=3 field=node.sub "node 2.1 ..."
```

The tumblers a bracket covers are exactly the ones that start with its
first tumbler's digits: the line is divided by prefixes, and every
bracket is an interval.  This is what makes the rest work.

## 12. Accounts, documents, elements

**Accounts.**  The accounts on node `@1.1` are `@1.1.0.1`, `@1.1.0.2`,
`@1.1.0.3`, ...: the node's address, a separating `0`, and an account
number.  Like nodes, accounts have sub-accounts, made by appending a
digit within the field: `@1.1.0.1.1`, `@1.1.0.1.2`, ... are sub-accounts of
`@1.1.0.1`.

```line
caption: Inside node 1.1.  Its accounts come first (each with its sub-accounts and everything they hold), then its sub-nodes.
items: 1.1 | 1.1.0.1 | 1.1.0.1.1 | ... | 1.1.0.2 | 1.1.0.3 | ... | 1.1.1 | ... | 1.2
bracket 1-9 row=1 field=node "node 1.1"
bracket 2-4 row=2 field=account "account 1.1.0.1"
bracket 5-5 row=2 field=account "account 1.1.0.2"
bracket 6-7 row=2 field=account "account 1.1.0.3 ..."
bracket 8-9 row=2 field=node.sub "sub-node 1.1.1 ..."
bracket 3-4 row=3 field=account.sub "sub-accounts"
```

The `0` is what puts a node's accounts *inside* the node's bracket but
*before* its sub-nodes: `@1.1.0.3` < `@1.1.1`, because 0 < 1 in the third
digit.

**Documents** are numbered the same way within an account:
`@1.1.0.1.0.1`, `@1.1.0.1.0.2`, `@1.1.0.1.0.3`, ....  A **version** of a
document is a sub-document, made by appending a digit within the
document field: the versions of `@1.1.0.1.0.1` are `@1.1.0.1.0.1.1`,
`@1.1.0.1.0.1.2`, ..., and a version of a version is
`@1.1.0.1.0.1.1.1`.  In the next picture, *A* stands for the account
`@1.1.0.1`.

```line
caption: Inside account A = 1.1.0.1: its documents, each followed by its versions, then the sub-accounts.
items: A | A.0.1 | A.0.1.1 | A.0.1.2 | ... | A.0.2 | A.0.3 | ... | A.1 | ...
bracket 1-10 row=1 field=account "account A"
bracket 2-5 row=2 field=document "document A.0.1"
bracket 6-6 row=2 field=document "document A.0.2"
bracket 7-8 row=2 field=document "A.0.3 ..."
bracket 9-10 row=2 field=account.sub "sub-account A.1 ..."
bracket 3-3 row=3 field=document.sub "version A.0.1.1"
bracket 4-5 row=3 field=document.sub "version A.0.1.2 ..."
```

**Elements** are the things a document holds.  The element field's first
digit says what kind they are, `1` for text and `2` for links, and its
second digit which one.  Writing *D* for the document `@1.1.0.1.0.1`, the
bytes of its text are at `@D.0.1.1`, `@D.0.1.2`, ..., and the links made
in it at `@D.0.2.1`, `@D.0.2.2`, ....  A link has an I-address like a
byte, which is where its map is kept (section 9).

```line
caption: Inside document D = 1.1.0.1.0.1: its text, its links, then its versions, each holding its own content and versions in turn.
items: D | D.0.1.1 | D.0.1.2 | ... | D.0.2.1 | D.0.2.2 | ... | D.1 | ... | D.2 | ... | 1.1.0.1.0.2
bracket 1-11 row=1 field=document "document D"
bracket 2-4 row=2 field=element "text: D.0.1"
bracket 5-7 row=2 field=element "links: D.0.2"
bracket 8-9 row=2 field=document.sub "version D.1"
bracket 10-11 row=2 field=document.sub "version D.2 ..."
```

**Ownership.**  Each address owns the bracket it starts, and whoever
holds it allocates under it, without asking anyone else: a server makes
accounts under its node, an account makes documents under itself, and a
document's content gets addresses under the document.  There is always
room: a field can always take another digit, and a digit can always
grow, so no allocation ever renumbers anything, and nothing allocated in
one bracket can land in another.

**The node is the server's own field.**  Every address a server makes
starts with its node, so servers that share a store, or exchange
content, never make the same address.  A server's node is chosen once,
when its store is created.

**Versions and provenance.**  A new version shares its original's
content (section 8), which keeps the addresses it was first stored at;
only content typed into the version gets addresses in the version's
bracket.  So an I-address records where content *originated*: the
document it was first typed into.  In a document made of many versions
and quotations, every byte carries its provenance in its address, at no
cost.

**Every owner is an interval.**  Because every bracket is an interval of
the line, "all the content of this document", "all of this account" and
"everything on this server" are each a single span.  The store is one
enfilade ordered by I-address, and a span of I-addresses -- the unit in
which links and the spanfilade refer to content -- can name a few bytes
or a whole account equally well.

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

## 17. Room to grow

The fields of an address are fixed -- node, account, document, element --
but *within* a field, the line can be divided further without disturbing
anything already there.  Nothing about the order or the arithmetic
depends on how many kinds of element a document has, or how many digits
a position has.

**A new kind of element.**  A document holds text at `@D.0.1` and links
at `@D.0.2`.  A third kind -- say, some structure that is neither text
nor link -- could be given `@D.0.3`.  Its bracket falls after the links
and before the versions, inside the document's bracket, and every
existing address keeps its place.

```line
caption: A third kind of element, D.0.3 (in bold), fits between the links and the versions; nothing else moves.
items: D | D.0.1.1 | ... | D.0.2.1 | ... | D.0.3.1* | ... | D.1 | ... | 1.1.0.1.0.2
bracket 1-9 row=1 field=document "document D"
bracket 2-3 row=2 field=element "text"
bracket 4-5 row=2 field=element "links"
bracket 6-7 row=2 field=element "new: D.0.3"
bracket 8-9 row=2 field=document.sub "versions"
```

The same holds in V: a document's V-space has a subspace per kind of
element (section 14), and a subspace `3` would sit after `2` in it.

**Deeper positions.**  A V-position is two digits, subspace and
position, and a V-span runs between two of them.  Nothing in the order or
the arithmetic stops positions from having more steps: `1.3.7` could be
position 7 within part 3 of the text, a span from `1.3` with width `0.1`
would cover all of part 3, and inserting into part 3 would move positions
only up to the start of part 4, as an insertion into the text now moves
positions only up to the start of the links.  Multi-step positions would
give a document's V-space a hierarchy of its own -- chapters, sections,
paragraphs -- with the same enfilades and the same operations.

This is the general property of tumblers: whatever has an address can be
subdivided, at any time, by appending digits, and the subdivision is an
interval of the parent's place on the line.  The system can grow new
kinds of things inside existing ones without renumbering anything.
