# Enfilades: a tutorial

The data structures at the heart of the Udanax Green (Xanadu) backend,
explained for computer scientists, independently of the code.  Parts I
and II use plain integers for every position; Part III introduces
*tumblers*, the multi-level numbers the real system uses.

- [Part I: Enfilades](part1.html) -- the goals; content and arrangement;
  an invariant, shared address space and a buffer over it; trees of
  widths; displacements, and negative ones; the operations, drawn.
- [Part II: Documents and links](part2.html) -- V-space maps: documents,
  versions and transclusion; the two-dimensional enfilade (the POOM);
  links; the spanfilade.
- [Part III: Tumblers](part3.html) -- the addresses of the real
  system: fields and ownership, versions, order, arithmetic across levels,
  subspaces, the spanfilade's keys.

- [Appendix: The theory of enfilades](appendix.html) -- what an
  enfilade asks of its numbers: associativity for widths summed upward
  and displacements accumulated downward, order for searching,
  subtraction for every change of shape; and why tumblers qualify.

For the backend itself -- how these ideas are implemented, with the names
of the functions -- see `docs/algorithms.md`; for tumblers,
`docs/tumblers.md`.
