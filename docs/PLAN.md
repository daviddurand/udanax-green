# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. Crash-injection tests: cut off the writes of a checkpoint after N blocks, reopen, expect the last checkpoint (TODO 1)
2. Header with two checkpoint slots; refuse a file without a valid one; roots as ordinary loaves (TODO 1)
3. Never write a committed block: pack only into blocks allocated since the last checkpoint, owner per block (TODO 1)
4. Space accounting (live bytes, loaves, owner per block) and a free list saved at each checkpoint; refcounts removed; dead loaves released after the next checkpoint (TODO 1)
5. fsync and short read/write checks; the daemon's idle flush is a checkpoint; reachability sweep under CHECK_DISK (TODO 1)
6. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
7. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
8. Request log with replay; less frequent checkpoints (TODO 4)
9. Every request gets exactly one reply (TODO 25)
10. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
