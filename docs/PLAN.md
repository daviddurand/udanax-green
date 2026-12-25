# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.


1. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
2. Request log with replay; less frequent checkpoints (TODO 4)
3. Storage management, stage 2: incremental compaction, so the file stops outgrowing the text (TODO 28)
4. Every request gets exactly one reply (TODO 25)
5. The other protocol notes in docs/KNOWN_BUGS.md (FEBE readers and writers, handshake)
