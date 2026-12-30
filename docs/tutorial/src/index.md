# Enfilades: a tutorial

The data structures at the heart of the Udanax Green (Xanadu) backend,
explained for computer scientists, independently of the code.  Positions
are plain integers throughout; the last section says what changes with
*tumblers*, the multi-level numbers the real system uses.

- [Part I: Enfilades](part1.html) -- the goals; content and arrangement;
  an invariant, shared address space and a buffer over it; trees of
  widths; displacements, and negative ones; the operations, drawn.
- [Part II: Documents and links](part2.html) -- V-space maps: documents,
  versions and transclusion; the two-dimensional enfilade (the POOM);
  links; the spanfilade.
- [Part III: The algebra](part3.html) -- why associativity lets widths be
  summed upward and displacements accumulated downward; the role of
  subtraction; from integers to tumblers.

For the backend itself -- how these ideas are implemented, with the names
of the functions -- see `docs/algorithms.md`; for tumblers,
`docs/tumblers.md`.
