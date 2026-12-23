# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. Register COPY in the request table (init.c note, xfail NEW-init.c:copy)
2. Fix sortknives() (edit.c note, xfail NEW-edit.c:sortknives)
3. Rearrange: reply after the work, "?" when it fails (fns.c note, xfail NEW-fns.c:rearrange-reply)
4. weaksub(): `a + -d` is the shortest `x` with `x + d = a`; document it (TUMBLERS.md section 8), set the tumbler tests to it, fix -- the last tumbler xfail cases
5. SHOWRELATIONOF2VERSIONS: merge pieces that are sequential in both documents
6. First document gets the account's address (granf2.c note, xfail NEW-granf2.c:first-document): decide how accounts are created, then fix
7. Engine-level tests for writing, reading and deleting enfilades on disk (TODO 18)
8. Copy-on-write disk store with atomic checkpoints, free space by reachability (TODO 1)
9. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
10. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
11. Request log with replay; less frequent checkpoints (TODO 4)
12. Every request gets exactly one reply (TODO 25)
13. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
