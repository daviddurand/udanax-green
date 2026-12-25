# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.


1. Write each fresh block once per checkpoint (TODO 34)
2. Production-size benchmarks: the baselines for what follows (TODO 33)
3. Reap by node, before the fan-out grows (TODO 35)
4. Fan-out by bytes, loaves kept (TODO 36a)
5. The apex in its father's record and one node per block, format 7 (TODO 36b)
6. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
7. Request log with replay; less frequent checkpoints (TODO 4)
8. Every request gets exactly one reply (TODO 25)
9. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
