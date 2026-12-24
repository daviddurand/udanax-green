# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. Reaper ages crums into RESERVED: a separate reserved flag instead of age 0xff (credel.c note, xfail NEW-credel.c:reaper-age)
2. Disk leaks when crums are rewritten (corediskout.c notes, xfail corediskout.c:336)
3. NPLACES configurable in headers/config.h, default 16 (TODO 8)
4. Memory-management notes (docs/KNOWN_BUGS.md "Use-after-free / leaks / stale data")
5. Restore every consistency check and run the editing and disk tests with them (TODO 11)
6. First document gets the account's address (granf2.c note, xfail NEW-granf2.c:first-document): decide how accounts are created, then fix
7. Copy-on-write disk store with atomic checkpoints, free space by reachability (TODO 1)
8. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
9. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
10. Request log with replay; less frequent checkpoints (TODO 4)
11. Every request gets exactly one reply (TODO 25)
12. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
