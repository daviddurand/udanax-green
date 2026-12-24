# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. Rearrange with 4 cuts and unequal sections (edit.c note, xfail edit.c:155)
2. Check rearrange cuts: V-positions of one subspace, else "?" (do1.c note, xfail NEW-edit.c:cut-checks)
3. Deleting all of a document's text (edit.c note, xfail NEW-edit.c:delete-all)
4. Copy-on-write disk store with atomic checkpoints, free space by reachability (TODO 1)
5. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
6. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
7. Request log with replay; less frequent checkpoints (TODO 4)
8. Every request gets exactly one reply (TODO 25)
9. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
