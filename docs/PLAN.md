# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. Remove dead code (TODO 23)
2. Fix the tumbler bugs, overflow first, reporting through xu_fail() and request read phases (TODO 3; KNOWN_BUGS "Overflow / silent truncation")
3. Fix the other known bugs that the unit tests can show (KNOWN_BUGS, xfail cases)
4. Engine-level tests for writing, reading and deleting enfilades on disk (TODO 18)
5. Copy-on-write disk store with atomic checkpoints, free space by reachability (TODO 1)
6. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
7. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
8. Request log with replay; less frequent checkpoints (TODO 4)
