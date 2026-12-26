# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.  After each step that
changes how storage is allocated or laid out (TODO 35, 36a, 39, 36b, 37), re-run
the production-size benchmarks and revisit the default sizes (TODO 36).


1. Cut in bulk, then recombine the fragments the cuts leave (TODO 39)
2. The apex in its father's record and one node per block, together as one step, format 7 (TODO 36b)
3. Allocate each checkpoint's fresh blocks contiguously (TODO 37)
4. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
5. Request log with replay; less frequent checkpoints (TODO 4)
6. Every request gets exactly one reply (TODO 25)
7. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
