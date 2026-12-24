# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. Space accounting, continued (TODO 1, 29): the copy-on-write space map and free list saved at each checkpoint, replacing the bitmap.  (Done: format constants in `headers/diskformat.h`; refcounts gone, format 3; committed blocks never written, dead loaves freed after the next checkpoint, `src/diskspace.c`; block owners in the block headers, format 4.)
2. Short read/write checks (the checkpoint's fsyncs and the daemon's idle-flush checkpoint are done); reachability sweep under CHECK_DISK (TODO 1)
3. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
4. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
5. Request log with replay; less frequent checkpoints (TODO 4)
6. Every request gets exactly one reply (TODO 25)
7. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
