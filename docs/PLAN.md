# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. Runtime configuration: xanadu.toml (or -c FILE) and -o key=value overrides replace .backendrc; memory pool initial / increment / maximum; tests can run with tiny pools (TODO 30)
2. Never write a committed block, together with space accounting replacing the bitmap, the partial-free table and refcounts: block states, live bytes / loaves / owner per block, copy-on-write space map and free list saved at each checkpoint, dead loaves released after the next checkpoint; format constants in one header derived from the block size (TODO 1, 29)
3. fsync and short read/write checks; the daemon's idle flush is a checkpoint; reachability sweep under CHECK_DISK (TODO 1)
4. A configured maximum size for enf.enf (TODO 30)
5. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
6. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
7. Request log with replay; less frequent checkpoints (TODO 4)
8. Every request gets exactly one reply (TODO 25)
9. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
