# Appendix: The theory of enfilades

Parts I to III used + and - on positions, widths and displacements
without asking what those operations must satisfy.  With integers, the
answer does not matter: integers satisfy everything.  With tumblers,
whose addition is not commutative, it does.  This appendix states what an
enfilade asks of its numbers, shows where each operation uses it, and
checks it for tumblers.

## A.1 Two kinds of value

An enfilade works with two kinds of value:

- **positions** (points), such as a V-position or an I-address;
- **displacements**, such as a width, the dsp of a node, or the offset
  of a move.

They combine in a few ways only:

| Expression | Result | Used for |
|---|---|---|
| position + displacement | position | where a child starts: its parent's start plus its dsp; where a node ends: its start plus its wid |
| displacement + displacement | displacement | composing dsps down a path; summing widths |
| position - position | displacement | a width from two ends; a dsp from two starts |
| displacement - displacement | displacement | the offsets of a rearrangement, such as *(c3 - c2) - (c1 - c0)* |

Adding two positions has no meaning, nor does subtracting a position from
a displacement.  With integers the two kinds look alike; with tumblers
they are told apart by use, and Part III's arithmetic is defined for
these combinations.

The positions are taken to be the origin plus a displacement, so in what
follows "+" always has a position or a displacement on the left and a
displacement on the right.

## A.2 The laws

These are the properties the algorithms rely on.  For each, *p* is a
position and *d*, *e* are displacements.

1. **Identity.**  *p* + 0 = *p*, and 0 + *d* = *d* + 0 = *d*.
2. **Associativity.**  (*p* + *d*) + *e* = *p* + (*d* + *e*), and
   likewise for three displacements.
3. **Order.**  Positions are totally ordered, displacements are ordered
   with 0 the smallest non-negative one, and adding never reverses the
   order: if *d* <= *e* then *p* + *d* <= *p* + *e*; if *p* <= *q* then
   *p* + *d* <= *q* + *d*; and *p* <= *p* + *d* for *d* >= 0.
4. **Difference.**  For *a* >= *b*, there is a displacement *a* - *b* >= 0
   with *b* + (*a* - *b*) = *a*.
5. **Negatives.**  A move to the left is an addition of a negative
   displacement -*d*, which undoes a move to the right:
   (*p* + *d*) + (-*d*) = *p*.

Commutativity, *d* + *e* = *e* + *d*, is **not** on the list.  Nothing in
an enfilade needs it, because every composition happens in an order fixed
by the tree: a parent's displacement on the left, its child's on the
right; a left sibling's width before its right sibling's.

In the terms of algebra: the displacements form a monoid (laws 1 and 2)
that acts on the positions, compatibly with the order (law 3), with a
left division (law 4).  Integers are the commutative special case, a
group.

## A.3 Upward: widths

In a tree of widths (section 2), a node's width is the composition of its
children's widths, in order:

    wid(node) = wid(c1) + wid(c2) + ... + wid(ck)

and the leaf at position *k* is found by composing the widths of
everything to its left.  The tree is a particular *grouping* of the
leaves' widths: (*w1* + *w2*) + (*w3* + (*w4* + *w5*)) for one shape,
((*w1* + *w2* + *w3*) + *w4*) + *w5* for another.  Associativity (law 2)
says that every grouping gives the same result.  That is what allows the
tree to have any shape:

- **splitting** a node in two regroups its children, and leaves its
  parent's width unchanged;
- **merging** two siblings regroups them the other way;
- **growing a new root** adds a level of grouping;
- **rebalancing** is free to choose any shape, and the total is the same.

Each node stores the composition of its subtree, and an edit recomputes
it only on the path it changed.  This is the general pattern of a tree
annotated by a monoid: ropes (with string lengths), order-statistic
trees (with counts) and finger trees (with any monoid "measure") are
built on it too.  Non-commutativity is harmless, since the children of a
node are composed in their order.

In a tree with displacements (section 3), the upward computation is
different: a node's extent is

    wid(node) = max over children c of ( dsp(c) + wid(c) )

with the smallest child dsp normalized to 0.  This needs law 3 rather
than law 2: *dsp* + *wid* is where a child ends, relative to its parent,
and "the parent ends where its furthest child ends" requires that adding
respects the order.  It does not need the children to be in any order,
which is what two dimensions use (section 7).

## A.4 Downward: displacements

A node's absolute position is the composition of the dsps on its path:

    pos(node) = dsp(root) + dsp(n1) + dsp(n2) + ... + dsp(node)

Associativity lets this be computed in any grouping: as a running total
on the way down (a left fold, one addition per level), or by adding a
whole subtree's composed offset at once.  And it gives the central
property of an enfilade: **changing one dsp moves a whole subtree**.  A
descendant of a node *n* is at

    pos(parent of n) + dsp(n) + r

where *r* is the composition of the dsps below *n* on its path.  If
*dsp(n)* changes from *d* to *d* + *e*, that becomes pos(parent of *n*)
+ (*d* + *e*) + *r*: the same path with *e* composed in at *n*.  With
integers, every descendant has moved by exactly *e*; with tumblers, each
has made the same move at *e*'s level.  Either way, none of them was
visited.  A segment tree with *lazy
propagation* uses the same idea, an "add this offset to everything below"
tag on a node; the difference is that an enfilade never pushes the tag
down.  The offset stays in the node, as part of the structure.

## A.5 The extent invariant and searching

Searching skips any node whose extent does not contain the position
looked for.  That is correct only if every node's extent contains the
extents of its descendants.  With the two rules of a normalized tree --
the smallest child dsp is 0, and a node's wid is the largest *dsp + wid*
of its children -- it does, by induction up the tree: a child *c* of a
node that starts at *s* starts at *s* + *dsp(c)* >= *s* (law 3, since
*dsp(c)* >= 0), and ends at (*s* + *dsp(c)*) + *wid(c)* = *s* + (*dsp(c)*
+ *wid(c)*) (law 2) <= *s* + *wid(node)* (law 3).

## A.6 Subtraction

Every place where the tree changes shape uses subtraction (law 4):

- **Re-expressing a child under a new parent** (splitting, cutting,
  merging, section 5).  A child whose absolute start is *a*, moved to a
  parent that starts at *P*, gets the dsp *a* - *P*, so that *P* + (*a* -
  *P*) = *a*: its position, and everything below it, is unchanged.
- **Normalizing** (section 4).  With *m* the smallest child dsp, the
  parent's dsp becomes *P* + *m* and each child's *d* - *m*.  The
  positions are unchanged because (*P* + *m*) + (*d* - *m*) = *P* + (*m* +
  (*d* - *m*)) = *P* + *d*, by laws 2 and 4.  Since *m* is the smallest,
  *d* >= *m*, and law 4 applies.
- **Offsets of moves** (sections 4 and 5).  Rearranging with cuts *c0* <
  *c1* < *c2* moves one block by *c2* - *c1* and the other by -(*c1* -
  *c0*): differences of positions, one of them negated (law 5).  With
  four cuts, the middle block moves by a difference of two differences.
- **Widths from positions.**  A span given by its two ends has the width
  *end* - *start*.

In the two-dimensional enfilades every one of these is done in each
dimension separately: boxes, corners (a minimum per dimension), extents
(a maximum per dimension) and the laws all work component by component.
The one thing that does not carry over is a total order of the children:
positions in two dimensions are only partially ordered, which is why a
search may enter several children whose boxes contain a point in one
dimension (section 7).

## A.7 Tumblers satisfy the laws

Tumbler addition (section 13) keeps the digits of the left operand
before the level *L* of the right operand's first non-zero digit, adds at
*L*, and takes the right operand's digits after *L*.

**Associativity**, for non-negative displacements *d* at level *L1* and
*e* at level *L2*:

- if *L2* < *L1*: adding *e* overrides everything from *L2* on, and *d*
  touched nothing before *L1*, so (*p* + *d*) + *e* = *p* + *e*.  And
  *d* + *e* = *e* (its digits before *L2* are zeros), so *p* + (*d* + *e*)
  = *p* + *e* too;
- if *L2* >= *L1*: both sides keep *p*'s digits before *L1*, add *d*'s
  digit at *L1* (and *e*'s too, if *L2* = *L1*), take *d*'s digits from
  *L1* to *L2*, add *e*'s at *L2*, and take *e*'s after it.

So tumbler addition is associative, though not commutative:
`0.13 + 1.1 = 1.1` but `1.1 + 0.13 = 1.14`.

**Order.**  Adding a non-negative displacement never moves a position
backwards, and never reverses two positions -- though it can make two
different positions equal: `1.5.3 + 0.2` and `1.5.4 + 0.2` are both
`1.7`, because the move lands at the start of the place moved to.  The
laws ask only that the order is not reversed, so this is allowed; but it
means that addition cannot be cancelled: *p* + *d* = *q* + *d* does not
give *p* = *q*.

**Difference.**  For *a* >= *b* >= 0, *a* - *b* is the displacement that
takes *b* to *a* (section 13), and *b* + (*a* - *b*) = *a* holds by
construction.  The other way round is where care is needed: a difference
computed from two positions at different depths can lose digits, so that
moving back by it does not return to the start.  `1.2.4 - 1.5` is
`-0.3`, but `1.5 + -0.3` is `1.2`, not `1.2.4`.  This is the "round trip"
of law 5 failing for a negative displacement whose target has digits
below the level it moves at.

**Where the laws hold.**  For the enfilades' uses the conditions are met:

- within one level -- a document's V-positions in one subspace, and the
  offsets between them -- tumblers are integers, and every law holds,
  negatives included;
- normalization subtracts the smallest dsp from the others, so its
  differences are of non-negative values, larger minus smaller, where law
  4 holds;
- moves to the left (negative offsets) happen in V, within one subspace.

So the algorithms of Parts I and II carry over to tumblers unchanged, as
long as negative displacements stay within one level.  That restriction
is where the algebra and the design meet: rearrangement is confined to
one subspace of a document, and deletion and insertion shift positions
only up to the start of the next subspace.
