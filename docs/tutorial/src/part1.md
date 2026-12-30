# Part I: Enfilades

Xanadu was designed as a hypertext system, with goals that an ordinary
file system or editor does not have.  Two of them shape its data
structures.

- **Keeping the history of documents, economically.**  Every version of
  every document stays retrievable, and documents share content: a new
  version shares nearly all of its text with the version it came from,
  and a quotation shares its text with its source.  Storing each version
  as a separate copy costs space in proportion to the number of versions
  times their size.  Instead, each piece of content should be stored once,
  and each version should be represented by how it arranges content that
  is shared, so that a version costs in proportion to how much it differs.
  Sharing should also be visible: the system should be able to say what
  changed between two versions, and which documents contain a passage.
- **Links that survive editing.**  A link connects regions of documents --
  a phrase here to a paragraph there -- not whole files.  When a document
  is edited (text inserted before the linked phrase, the phrase moved to
  another place), the link should stay attached to the same text.  A link
  that recorded character offsets would be wrong after the first edit, so
  a link must refer to the content itself.

Both goals need content to have an identity that does not depend on where
it currently appears.

This part explains the data structure built for them, the enfilade, on
a single editable buffer of shared content.  Part II builds documents and
links on it, and Part III looks at why the arithmetic works, and at what
changes when the integers used here for every position, width and
displacement are replaced by the multi-level numbers the real system
uses.

## 1. Content and arrangement

Xanadu separates content from arrangement.  This separation is
accomplished by a data structure called the *enfilade*: a balanced tree
whose nodes carry two numbers, a *width* (how much of the index space the
subtree covers) and a *displacement* (where the subtree starts relative
to its parent).  No node in an enfilade stores an absolute position: a
position is worked out on the way down the tree, by adding displacements.
As a result, moving a whole block of a document changes one number
instead of renumbering everything in the block.

### Two address spaces

The separation gives two spaces of addresses.

- Every piece of content -- every byte ever typed or imported -- gets a
  permanent address when it is stored, and keeps it for ever.  Content is
  never changed or deleted.  The space of these addresses is called **I**
  (for *invariant*).
- A document is an *arrangement* of content: position 1 shows some byte,
  position 2 another, and so on.  The positions of a document are its
  **V** space (for *virtual*: the view the reader sees).  Editing a
  document changes its arrangement, never the content.

So a document is a map from V-positions to I-addresses.  Typing new text
stores it at fresh I-addresses and puts it into the arrangement.  Deleting
takes it out of the arrangement; the content stays where it was.  Quoting
from another document -- *transclusion* -- puts the other document's
I-addresses into this arrangement, so that both share the same content,
and a new version of a document starts as a copy of the old arrangement.

This is how the two goals are met.  A version costs only its
arrangement, since the content it shares is stored once.  Shared content
has the same I-address everywhere, so "what changed between these two
versions?" and "where else does this text appear?" are answered by
comparing I-addresses.  And a link records the I-addresses of the text
at its ends, not V-positions: editing moves text around in V, but its
I-addresses never change, so the link follows it.

### Managing the invariant space

Begin with I alone.  The store is a growing space of content: new bytes
are appended, each at the next free I-address, and nothing in it is ever
changed or removed.  What gets edited is a *sequence* built from that
content: a text buffer whose positions 1, 2, 3, ... each show one byte of
the store.  For now there is a single buffer; documents come later.

Content that is typed in one go gets consecutive I-addresses, and it
usually stays together, so the buffer is stored as a list of *runs*: "the
next *n* positions show the I-addresses *i* to *i + n - 1*".  (Editors
call such a list a piece table.)  These are the operations, and what each
does to the runs:

| Operation | What it does |
|---|---|
| insert *n* new bytes at position *k* | store the bytes at the next *n* I-addresses; split the run at *k* and put a run for them there; every run after *k* moves *n* to the right |
| delete positions *a* to *b* | split at *a* and *b* and drop the runs between (their content stays in the store); every run after moves left |
| rearrange: swap two adjacent blocks | split at three points; one block moves right, the other left |
| copy positions *a* to *b* to position *k* | split at *a*, *b* and *k*; put runs showing the *same* I-addresses at *k*; every run after *k* moves right |
| retrieve positions *a* to *b* | find the runs covering them, then their bytes in the store |
| find content by I-address | which positions show I-address *i*? |

Copying is what makes sharing possible.  It copies no content, only runs:
the copy shows the same I-addresses as the original, so it costs the size
of the run list rather than the size of the text, and the system can
always tell that the two show the same content.

The store, for its part, is never rearranged: it is ordered by I-address,
and only grows at the end.  The buffer is the hard part.  The question is
how to store its list of runs so that all these operations stay cheap even
when it holds millions of runs.

The obvious structures each fail one of the operations.  An array of runs
sorted by position makes the lookups a binary search, but an insertion
near the start has to renumber every run after it.  A linked list makes
insertion cheap once you are there, but finding position *k* means walking
the list.  A balanced search tree keyed by position finds things in
logarithmic time, but its keys *are* the positions: an insertion changes
the key of every later run.

An enfilade avoids the renumbering by storing no positions at all.  The
next two sections build it in two steps: first widths, then
displacements.

### What this does not give yet

A buffer over an invariant, shared address space, with cheap copying, is
the foundation, but it is not yet a hypertext system.  It has no
separate documents, each with positions of its own -- their *virtual*
addresses -- and no links between them.  Copies and shared I-addresses
make those possible, but one more step is needed: a map from each
document's V-positions to the I-addresses it shows, built with the same
kind of tree.  That step, and documents and links with it, is Part II.
The rest of this part is about the buffer and the enfilade that holds
it.

## 2. Widths: trees that know their size

Put the runs in the leaves of a balanced tree, in order, and let every
node record its **width** (*wid*): the total length of the leaves below
it.  A leaf's wid is the length of its run; an upper node's wid is the sum
of its children's wids.

This is a familiar structure: it is a *rope* (the string data structure
of Boehm, Atkinson and Plass) and, with a width of 1 per element, an
*order-statistic tree*.  The text "hello big world", stored as three runs:

```tree
caption: Widths only.  Every node knows how many positions it covers; no node knows where it is.
!positions
!nodsp
node
  "hello "
  node
    "big "
    "world"
```

No node knows its position, but every position can be found from the
root.  To find position 12, look at the root's children from left to right,
subtracting the width of each child you pass:

1. at the root, 12 > 6, so it is not in "hello "; pass it: 12 - 6 = 6,
   counted from the start of the second child;
2. in the second child, 6 > 4: pass "big ": 6 - 4 = 2;
3. 2 <= 5: it is the 2nd position of "world": the "o".

The work is proportional to the height of the tree times the number of
children per node: logarithmic in the number of runs.

**Inserting** is as cheap.  To insert "ger" at position 10 (making "hello
bigger world"), find position 10 as above.  It falls inside the run "big ",
so split that run in two ("big" and " "), and put a new leaf for "ger"
between them.  Then add 3 to the wid of every node on the path back to
the root.  Nothing to the right of the insertion is touched: the leaf
"world" now covers positions 14 to 18 instead of 11 to 15, but nothing
recorded that it was at 11.

```tree
caption: After inserting "ger" at position 10.  The run "big " is split; the new leaf and the nodes whose wid changed are green.
!positions
!nodsp
node hl
  "hello "
  node hl
    "big" hl
    "ger" hl
    " " hl
    "world"
```

A node that gets too many children is split in two, and the parent gets a child
more; when the root is split, the tree grows a new root above it.  This is
the B-tree discipline, and it keeps the tree balanced.  Section 5 shows
these steps.

## 3. Displacements: where a subtree starts

In a tree of widths, a child's position relative to its parent is
*implied*: it is the sum of the wids of its siblings to the left.  An
enfilade makes it explicit.  Each node records a **displacement**
(*dsp*): where it starts, relative to where its parent starts.

```tree
caption: The same tree with displacements on the edges.  A leaf's position is the root's position plus the dsps on the path to it: "world" starts at 1 + 6 + 4 = 11.
!positions
node
  "hello "
  node
    "big "
    "world"
```

Reading the tree:

- the **absolute position** of any node is the sum of the dsps on the
  path from the root (plus the root's own start, 1 here);
- a parent's **wid** is the extent of its children: the largest *dsp + wid*
  among them;
- a parent **starts where its first child starts**: the smallest dsp among
  its children is 0.  This is a normalization rule, and section 4 shows why it
  matters.

When the children are contiguous and in order, as here, the dsps carry no
information that the wids did not: each is the sum of the wids to its
left.  What do they buy?

**A subtree moves by changing one number.**  Adding *d* to a node's dsp
moves the node and everything below it by *d*, without touching
anything below it.  Here the second child of the root is moved 3 positions
right, leaving a gap at positions 7 to 9:

```tree
caption: The subtree holding "big world" moved right by 3: one dsp changed (green), from +6 to +9, and nothing below it.  The root's wid grew to cover it.
!positions
node hl
  "hello "
  node dsp=9 hl
    "big "
    "world"
```

With widths alone a gap cannot even be expressed: there is no leaf to give
its width to.  With displacements the children of a node need not be
contiguous, and -- this will matter for two dimensions, in section 6 --
they need not be in any particular order either: each child says where it
is, so the order of the list of children is free.

**Edits touch only a path.**  Inserting at position *k* must move
everything after *k*.  In a tree with displacements that is, at each
level of the path down to *k*, adding *n* to the dsps of the children that lie
wholly after *k* -- at most one node's children per level -- and adding *n* to
the wids on the path.  Everything below those children moves with them.

The cost of an edit stays proportional to the depth of the tree times its
fan-out, as with widths, but now an edit can be any *move*: insertion
moves the content after the insertion point to the right, deletion moves
it left, and rearrangement moves two blocks past each other, one right and
one left.  A move to the left adds a negative number to a dsp.  That is
the subject of the next section.
