# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. Never write a committed block: pack only into blocks allocated since the last checkpoint, owner per block (TODO 1)
2. Space accounting (live bytes, loaves, owner per block) and a free list saved at each checkpoint; refcounts removed; dead loaves released after the next checkpoint (TODO 1)
3. fsync and short read/write checks; the daemon's idle flush is a checkpoint; reachability sweep under CHECK_DISK (TODO 1)
4. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
5. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
6. Request log with replay; less frequent checkpoints (TODO 4)
7. Every request gets exactly one reply (TODO 25)
8. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
