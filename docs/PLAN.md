# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. Length-prefixed FEBE requests, so the rest of a request that fails to parse is discarded (get2fe.c note, xfail NEW-get2fe.c:request-resync)
2. Register COPY in the request table (init.c note, xfail NEW-init.c:copy)
3. Fix sortknives() (edit.c note, xfail NEW-edit.c:sortknives)
4. Rearrange: reply after the work, "?" when it fails (fns.c note, xfail NEW-fns.c:rearrange-reply)
5. weaksub(): `a + -d` is the shortest `x` with `x + d = a`; document it (TUMBLERS.md section 8), set the tumbler tests to it, fix -- the last tumbler xfail cases
6. SHOWRELATIONOF2VERSIONS: merge pieces that are sequential in both documents
7. First document gets the account's address (granf2.c note, xfail NEW-granf2.c:first-document): decide how accounts are created, then fix
8. Engine-level tests for writing, reading and deleting enfilades on disk (TODO 18)
9. Copy-on-write disk store with atomic checkpoints, free space by reachability (TODO 1)
10. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
11. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
12. Request log with replay; less frequent checkpoints (TODO 4)
13. Every request gets exactly one reply (TODO 25)
14. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
