# Part I: Enfilades

An *enfilade* is a balanced tree whose nodes carry two numbers: a
*width*, how much of the index space the subtree covers, and a
*displacement*, where the subtree starts relative to its parent.  Nothing
in an enfilade stores an absolute position.  A position is worked out on
the way down, by adding displacements.  That one decision is what makes
the edits Xanadu needs cheap: moving a whole block of a document means
changing one number, not renumbering everything in it.

This part builds the idea up from the problem it solves.  It uses plain
integers for every position, width and displacement; Part II looks at
why the arithmetic works, and what changes when the integers are replaced
by the multi-level numbers the real system uses.

## 1. The problem

Xanadu separates *content* from *arrangement*.

- Every piece of content -- every byte ever typed or imported -- gets a
  permanent address when it is stored, and keeps it for ever.  Content is
  never changed or deleted.  Call the space of these addresses **I**
  (for *invariant*).
- A document is an *arrangement* of content: position 1 shows some byte,
  position 2 another, and so on.  Call the positions of a document its
  **V** space (for *virtual*: the view the reader sees).  Editing a
  document changes its arrangement, never the content.

So a document is a map from V-positions to I-addresses.  Typing new text
stores it at fresh I-addresses and puts it into the arrangement.  Deleting
takes it out of the arrangement (the content stays where it was).  Quoting
from another document -- *transclusion* -- puts the other document's
I-addresses into this arrangement, so both share the same content, and a
new version of a document starts as a copy of the old arrangement.
Because shared content has the same I-address everywhere, the system can
answer "where else does this text appear?" and "what changed between these
two versions?" by comparing I-addresses.

Content that is typed in one go gets consecutive I-addresses, and it
usually stays together, so the map is stored as a list of *runs*: "the
V-positions *v* to *v + n - 1* show the I-addresses *i* to *i + n - 1*".
Editors call this a piece table.  The question is how to store the list
so that these stay cheap even for a document of millions of runs:

| Operation | What it does to the runs |
|---|---|
| retrieve V-positions *a* to *b* | find the runs covering them |
| insert *n* bytes at position *k* | split the run at *k*; every run after *k* moves *n* to the right |
| delete positions *a* to *b* | split at *a* and *b*; drop the runs between; every run after moves left |
| rearrange: swap two adjacent blocks | split at three points; one block moves right, the other left |
| find content by I-address | which V-positions show I-address *i*? |

The obvious structures each fail one of these.  An array of runs sorted by
V-position makes the lookups a binary search, but an insertion near the
start has to renumber every run after it.  A linked list makes insertion
cheap once you are there, but finding position *k* means walking the
list.  A balanced search tree keyed by V-position finds things in
logarithmic time, but its keys *are* the positions: an insertion changes
the key of every later run.

The way out is to store no positions at all.

## 2. Widths: trees that know their size

Put the runs in the leaves of a balanced tree, in order, and let every
node record its **width** (*wid*): the total length of the leaves below
it.  A leaf's wid is the length of its run; an upper node's wid is the sum
of its sons' wids.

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
root.  To find position 12, look at the root's sons from left to right,
subtracting the width of each son you pass:

1. at the root, 12 > 6, so it is not in "hello "; pass it: 12 - 6 = 6,
   counted from the start of the second son;
2. in the second son, 6 > 4: pass "big ": 6 - 4 = 2;
3. 2 <= 5: it is the 2nd position of "world": the "o".

The work is proportional to the height of the tree times the number of
sons per node: logarithmic in the number of runs.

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

A node that gets too many sons is split in two, and the father gets a son
more; when the root is split, the tree grows a new root above it.  This is
the B-tree discipline, and it keeps the tree balanced.  Section 5 shows
these steps.

## 3. Displacements: where a subtree starts

In a tree of widths, a son's position relative to its father is
*implied*: it is the sum of the wids of its brothers to the left.  An
enfilade makes it explicit.  Each node records a **displacement**
(*dsp*): where it starts, relative to where its father starts.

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
- a father's **wid** is the extent of its sons: the largest *dsp + wid*
  among them;
- a father **starts where its first son starts**: the smallest dsp among
  its sons is 0.  This is a normalization rule, and section 4 shows why it
  matters.

When the sons are contiguous and in order, as here, the dsps carry no
information that the wids did not: each is the sum of the wids to its
left.  What do they buy?

**A subtree moves by changing one number.**  Adding *d* to a node's dsp
moves the node and everything below it by *d*, without touching
anything below it.  Here the second son of the root is moved 3 positions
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
its width to.  With displacements the sons of a node need not be
contiguous, and -- this will matter for two dimensions, in section 6 --
they need not be in any particular order either: each son says where it
is, so the order of the list of sons is free.

**Edits touch only a path.**  Inserting at position *k* must move
everything after *k*.  In a tree with displacements that is, at each
level of the path down to *k*, adding *n* to the dsps of the sons that lie
wholly after *k* -- at most one node's sons per level -- and adding *n* to
the wids on the path.  Everything below those sons moves with them.

The cost of an edit stays proportional to the depth of the tree times its
fan-out, as with widths, but now an edit can be any *move*: insertion
moves the content after the insertion point to the right, deletion moves
it left, and rearrangement moves two blocks past each other, one right and
one left.  A move to the left adds a negative number to a dsp.  That is
the subject of the next section.
