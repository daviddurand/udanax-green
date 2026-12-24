# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. NPLACES configurable in headers/config.h, default 16 (TODO 8)
2. Memory-management notes (docs/KNOWN_BUGS.md "Use-after-free / leaks / stale data")
3. Restore every consistency check and run the editing and disk tests with them (TODO 11)
4. First document gets the account's address (granf2.c note, xfail NEW-granf2.c:first-document): decide how accounts are created, then fix
5. Copy-on-write disk store with atomic checkpoints, free space by reachability (TODO 1)
6. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
7. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
8. Request log with replay; less frequent checkpoints (TODO 4)
9. Every request gets exactly one reply (TODO 25)
10. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
