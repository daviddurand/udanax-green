# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.  After each step that
changes how storage is allocated or laid out, re-run the production-size
benchmarks, replace the figures in `docs/storage.md` section 2.11 (the old
ones go to `docs/history/storage.md`) and revisit the default sizes.

Protocol and server (agreed 2026-12-27; design in `docs/design/protocol-2.md`):

1. Protocol 2, requests: 8-bit text, checked numbers, the daemon's login after the handshake (TODO 50)
2. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
3. Request log with replay; less frequent checkpoints (TODO 4)
4. Protocol-level tests: a C FEBE client and session files for backend and backenddaemon (TODO 19)
5. The daemon: per-connection state, bert by connection, safe signal handlers (TODO 52)
6. The daemon as a poll() event loop with per-connection buffers (TODO 15)
7. Group commit: one log sync per round of requests (TODO 51)
8. Daemon access: loopback by default, optional Unix-domain socket (TODO 53)

Large data (scheduled 2026-12-27; design in `docs/design/large-data.md`):

9. 64-bit humbers and tumbler digits (TODO 42)
10. Content outside the trees, in segment files; bytes as atoms (TODO 43, 46)
11. Segment rewrites: sealing, compression (TODO 44)
12. Imports: cloned or copied files, streamed uploads (TODO 45)
13. Backup and copying a live store (TODO 48)
14. Large-scale tests (TODO 49)
