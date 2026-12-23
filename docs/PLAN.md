# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. Request-level error propagation: read-phase errors reach the request handler, which still aborts (TODO 24)
2. Remove dead code (TODO 23)
3. Fix the tumbler bugs, overflow first, reporting through item 1 (TODO 3; KNOWN_BUGS "Overflow / silent truncation")
4. Fix the other known bugs that the unit tests can show (KNOWN_BUGS, xfail cases)
5. Engine-level tests for writing, reading and deleting enfilades on disk (TODO 18)
6. Copy-on-write disk store with atomic checkpoints, free space by reachability (TODO 1)
7. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
8. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
9. Request log with replay; less frequent checkpoints (TODO 4)
