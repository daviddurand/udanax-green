# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.

1. Reachability sweep under CHECK_DISK, then the owner sweep for loaves orphaned by deletion (TODO 1)
2. A checkpoint after every editing request; no disk writes mid-request (TODO 2)
3. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
4. Request log with replay; less frequent checkpoints (TODO 4)
5. Every request gets exactly one reply (TODO 25)
6. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
