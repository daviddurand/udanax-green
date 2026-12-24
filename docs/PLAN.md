# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. Never write a committed block, together with space accounting replacing the bitmap and the partial-free table (the refcounts are gone, format 3): block states, live bytes / loaves / owner per block, copy-on-write space map and free list saved at each checkpoint, dead loaves released after the next checkpoint (TODO 1, 29; the format constants are in `headers/diskformat.h`)
2. fsync and short read/write checks; the daemon's idle flush is a checkpoint; reachability sweep under CHECK_DISK (TODO 1)
3. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
4. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
5. Request log with replay; less frequent checkpoints (TODO 4)
6. Every request gets exactly one reply (TODO 25)
7. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
