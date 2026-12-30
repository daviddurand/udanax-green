# Part II: Documents and links

Part I built one editable buffer over a store of permanent content: the
buffer is a sequence of runs, each showing a stretch of I-addresses, kept
in an enfilade so that every edit touches only a few paths.  Copying
costs only runs, and copies share I-addresses with what they were copied
from.

This part takes the remaining step.  A *document* is one such map, with
positions of its own -- its V-space -- and there are many documents over
the one store.  Versions and quotations are copies of maps; links refer
to content by I-address; and one more enfilade, an index over the whole
store, answers the questions that cross documents.

## 6. Documents: maps over a shared store

The **store** is the space of I-addresses and the content at each.  It
only grows, at the end, and nothing in it ever moves, so it needs none of
the machinery of Part I: it is kept in an enfilade ordered by I, whose
positions are implied by the widths, as in section 2.  Finding the bytes
at an I-address is a walk down that tree.  The store holds more than
bytes: each document and each link is stored at an I-address of its own,
and what is kept there is the document's map.

A **document** is a map from its V-positions to I-addresses: exactly the
buffer of Part I, one per document.  Typing into a document stores the
new bytes at fresh I-addresses and inserts a run into the document's map;
deleting, rearranging and copying change only the map.

Part I's tree answers questions asked in V: "what is at positions *a* to
*b*?" is a walk down the tree by V-position.  Documents also have to
answer questions asked in I:

- "where in this document does this content appear?" -- to follow a link
  into it, whose ends are I-addresses (section 9);
- "what do these two versions have in common, and where?" -- to compare
  them (section 8).

A tree ordered by V answers these only by visiting every leaf.  A second
tree per document, ordered by I, would answer them, but every edit would
then have to change both.  The enfilade answers both kinds of question
with a single tree, by giving each node a displacement and a width in
*both* dimensions.

## 7. Two dimensions: the POOM

Draw a document's map in a plane, with I across and V down, and put a
mark at (*i*, *v*) whenever V-position *v* shows I-address *i*.  Each
V-position shows exactly one I-address, so each row has one mark: the
drawing is a permutation matrix, which is where the Xanadu name for a
document's enfilade, **POOM**, comes from.  A run -- *n* consecutive
V-positions showing *n* consecutive I-addresses -- is a diagonal stretch
of *n* marks.

Take a document into which "hello world" was typed (I-addresses 0 to 10),
and then "big " was inserted at V-position 6 (stored at I-addresses 11 to
14).  It reads "hello big world", and has three runs:

| Run | V-positions | I-addresses |
|---|---|---|
| "hello " | 0 to 5 | 0 to 5 |
| "big " | 6 to 9 | 11 to 14 |
| "world" | 10 to 14 | 6 to 10 |

A node of the two-dimensional enfilade has a dsp and a wid in each
dimension, written here as pairs (I, V).  Together they describe a box in
the plane, and the rules of Part I hold in each dimension separately:

- a node's box is the **bounding box** of its children: its corner is,
  in each dimension, the smallest corner among its children, so that its
  children's dsps are at least 0 and the smallest is 0, in each
  dimension;
- its wid is, in each dimension, the largest *dsp + wid* among its
  children;
- a node's absolute corner is the sum of the dsps on the path to it.

A run's box is a square, *n* by *n*, with the run on its diagonal.

```poom
caption: The document "hello big world" in the plane (left: I across, V down; each run a diagonal of cells, each upper node a dashed box) and as a tree (right: dsp and wid as (I, V) pairs).  P's box covers I 0 to 14 although it holds only 10 of those I-addresses; Q's box lies inside it in I, below it in V.
node name=R
  node name=P
    run v=0 i=0 "hello "
    run v=6 i=11 "big "
  node name=Q
    run v=10 i=6 "world"
```

Note what the corner of a box is.  P's corner is (0, 0), from "hello ",
but its wid in I, 15, comes from "big ", which reaches I-address 14: a box
takes its extent in each dimension from whichever children reach
furthest, and these need not be the same child.  The box is not a set of
points the node covers, only a bound on them.

**Searching in V.**  To find what is at V-position 12, go down into the
children whose box contains 12 in V.  The boxes of P (V 0 to 9) and Q (V
10 to 14) do not overlap in V, so there is one: Q, and in Q the run
"world", which starts at V-position 10 and I-address 6.  Inside a run the
two dimensions advance together, so V-position 12, two after the run's
start, shows I-address 6 + 2 = 8.

**Searching in I.**  To find where I-address 8 appears, go down into the
children whose box contains 8 in I.  Now P (I 0 to 14) and Q (I 6 to 10)
*both* qualify, so both are searched.  In P, neither run contains I 8 --
the box was only a bound -- and in Q the run "world" does: I 8 is two
after its start, so it is at V-position 10 + 2 = 12.  A search in I can
visit more nodes than a search in V, because the boxes overlap in I.

Why do they overlap in I, and not in V?  Because of how the nodes are
grouped.  A node's children can be grouped by V or by I, not both:
content typed at different times sits side by side in V but far apart in
I.  POOM nodes are grouped by V -- splitting divides a node's children
by V, cutting cuts by V, recombining merges neighbours in V -- so the
boxes of siblings stay apart in V, and searches and cuts in V go down one
path.  Searches in I pay for it.  The children of a node are kept in no
particular order: each states its position in both dimensions, which is
why the displacements of section 3 were needed.

**Editing.**  Every edit of a document is an edit of its arrangement:
insertions, deletions, rearrangements and copies move runs in V, and
never change a run's I-addresses.  The operations of section 5 work
unchanged, with cuts made in V and offsets added to the V half of the
dsps.  Here is the rearrangement of section 4 -- swap "hello " and "big
" -- on this document.  The cut at V 6 splits P into two; the block
"hello " moves 4 down in V, the block "big " 6 up (a negative offset);
and recombining merges the two nodes that are now neighbours in V.

```poom
caption: After swapping "hello " and "big ": the text reads "big hello world".  In the plane, the runs moved only vertically; in the tree, only the V halves of the runs' dsps changed (from 0 to 4 and from 6 to 0).
node name=R
  node name=P hl
    run v=4 i=0 "hello " hl
    run v=0 i=11 "big " hl
  node name=Q
    run v=10 i=6 "world"
```

The I half of a dsp changes only through normalization, when the set of
children of a node changes.  An insertion or a copy can add a run whose
I-addresses lie *before* the corner of the node it goes into -- copying
older content into a node whose box starts at a later I-address.  For a
moment that run has a negative I-dsp, and normalization moves the node's
corner left, exactly as in section 4.

## 8. Versions, transclusion and comparison

**A new version** of a document is a new document whose map is a copy of
the original's: the same runs, showing the same I-addresses.  It takes
no new content, and costs a number of runs, not of bytes.  From then on
the two are edited independently; content typed into either gets fresh
I-addresses, and content they keep in common keeps its addresses in
both.

**Transclusion** -- quoting -- is a copy from one document into another:
the quoting document gets runs showing the quoted content's I-addresses.
It is the same operation as making a version, applied to part of a
document.  The quotation is not a copy of the text; it *is* the text, so
the system can always tell where a quotation came from, and show it in
its original context.

**Comparing two documents** -- "what do these versions have in common?"
-- is answered from their maps alone.  For each run of the first and
each run of the second, the I-addresses they have in common show the
same content, at positions that follow from the offsets within the runs.
Take D1, "hello world" as first typed (one run: V 0 to 10, I 0 to 10),
and D2, a version of it into which "big " was then inserted (the
document of section 7):

| D1 run | D2 run | Common I-addresses | D1 positions | D2 positions |
|---|---|---|---|---|
| V 0-10 = I 0-10 | V 0-5 = I 0-5 ("hello ") | 0 to 5 | 0 to 5 | 0 to 5 |
| V 0-10 = I 0-10 | V 6-9 = I 11-14 ("big ") | none | | |
| V 0-10 = I 0-10 | V 10-14 = I 6-10 ("world") | 6 to 10 | 6 to 10 | 10 to 14 |

So "hello " is at the same place in both, "world" moved 4 positions
later, and "big " is in D2 only: it was inserted.  None of this needed
the text, a diff algorithm or any record of the edits: shared content
has the same identity in both versions.  The cost is in the product of
the numbers of runs, which is small for versions that differ by a few
edits.

What the maps cannot answer is a question about *all* documents: "which
documents contain this passage?"  That needs an index over the store
(section 10).

## 9. Links

A **link** connects content: it has a *from* end, a *to* end, and a
third end that says what kind of link it is (a comment, a footnote, a
citation...).  Each end is a set of I-address spans -- the content it was
made on -- not V-positions in some document.

A link is stored like a document: at an I-address of its own, with a map
of its own.  Its V-space holds its three ends one after another, and its
map shows, for each end, the I-addresses of that end's content.  So the
link's ends are kept in a POOM like any document's, with the same
operations.  A document, in turn, lists the links it holds in a second
region of its V-space, after its text: positions there show the links'
addresses.  (In the real system the regions are separate *subspaces*,
which tumblers make natural: Part III.)

**Following a link** into a document is a search in I, in that
document's POOM: take the I-spans of the end, and ask the document where
they appear (section 7).  The answer is every place the content has in
the document -- if it is quoted twice, both places.

**Links survive editing.**  Suppose a link's from end is the word "big"
in the document of section 7: I-addresses 11 to 13.  After the
rearrangement that made "big hello world", the link has not changed --
it still says I 11 to 13 -- and following it into the document now finds
V-positions 0 to 2, where "big" is now.  If "big" is deleted from the
document, the link still exists and still names the same content; the
document no longer shows it, but every version that does -- the one
before the deletion, a quotation elsewhere -- can still be found and
followed into.

## 10. The spanfilade: who refers to what

Two questions cannot be answered from any one map:

- which documents contain this content (all of them, not just the ones
  you already have)?
- which links have an end on this content?

Both ask, given some I-addresses, *who refers to them*.  The answer comes
from one more enfilade, over the whole store, called the **spanfilade**.
It is two-dimensional, like a POOM:

- one dimension is the **referrer**: a document, or one end of a link.
  Referrers are numbered so that each kind forms a range of its own --
  the documents, the from ends of links, their to ends, their third
  ends -- so that a search can be restricted to one kind;
- the other dimension is **I**.

Each entry says "this referrer refers to these I-addresses": a box of
width 0 in the referrer dimension and the span's length in I.  Entries are
added whenever content enters a document or a link end -- typing, copying,
making a version, making a link -- and the boxes of upper nodes bound
them as in a POOM.

```refs
caption: The spanfilade for three documents and a link, as rows of I-spans: D1 is "hello world", D2 its version "hello big world", D3 quotes "world" from D2, and link L goes from "big" in D2 to "world" in D3.  The shaded band is the question "who refers to I-addresses 6 to 10?" (the word "world").
!query=6+5
D1: 0+11
D2: 0+6 11+4 6+5
D3: 6+5
L from: 11+3
L to: 6+5
```

"Which documents contain *world*?" is a search of the spanfilade for the
entries in the documents' range whose I-span overlaps I 6 to 10: D1, D2
and D3.  "Which links point to *world*?" is the same search in the range
of the to ends: L.  The search goes down into every node whose box meets
both the referrer range and the I-span, as any search in a
two-dimensional enfilade does.

The spanfilade only grows.  Deleting text from a document changes the
document's map but leaves its entry here, so the index answers "which
documents contain, or once contained, this content?"  In a system that
keeps every version, that is a natural question; a caller who wants only
current content checks the candidates' maps.

That completes the structures: one enfilade for the store, one POOM per
document and per link, and the spanfilade.  All of them are trees of
displacements and widths, edited by the operations of Part I.  Part III
looks at why the arithmetic in all of them works, and at the numbers the
real system uses in place of integers.
