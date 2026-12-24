# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. Disk leaks when crums are rewritten (corediskout.c notes, xfail corediskout.c:336)
2. NPLACES configurable in headers/config.h, default 16 (TODO 8)
3. Memory-management notes (docs/KNOWN_BUGS.md "Use-after-free / leaks / stale data")
4. Restore every consistency check and run the editing and disk tests with them (TODO 11)
5. First document gets the account's address (granf2.c note, xfail NEW-granf2.c:first-document): decide how accounts are created, then fix
6. Copy-on-write disk store with atomic checkpoints, free space by reachability (TODO 1)
7. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
8. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
9. Request log with replay; less frequent checkpoints (TODO 4)
10. Every request gets exactly one reply (TODO 25)
11. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
