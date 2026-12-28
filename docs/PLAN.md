# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.  After each step that
changes how storage is allocated or laid out, re-run the production-size
benchmarks, replace the figures in `docs/storage.md` section 2.11 (the old
ones go to `docs/history/storage.md`) and revisit the default sizes.

Groundwork (scheduled 2026-12-27):

1. More compiler checks and the static analyzer's findings (TODO 20)

Protocol and server (agreed 2026-12-27; design in `docs/design/protocol-2.md`):

2. Protocol 2, requests: 8-bit text, checked numbers, the daemon's login after the handshake (TODO 50)
3. Stop: audit error statuses so clean failures and aborts can be told apart (TODO 3)
4. Request log with replay; less frequent checkpoints (TODO 4)
5. Protocol-level tests: a C FEBE client and session files for backend and backenddaemon (TODO 19)
6. The daemon: per-connection state, bert by connection, safe signal handlers (TODO 52)
7. The daemon as a poll() event loop with per-connection buffers (TODO 15)
8. Group commit: one log sync per round of requests (TODO 51)
9. Daemon access: loopback by default, optional Unix-domain socket (TODO 53)

Large data (scheduled 2026-12-27; design in `docs/design/large-data.md`):

10. 64-bit humbers and tumbler digits (TODO 42)
11. Content outside the trees, in segment files; bytes as atoms (TODO 43, 46)
12. Segment rewrites: sealing, compression (TODO 44)
13. Imports: cloned or copied files, streamed uploads (TODO 45)
14. Backup and copying a live store (TODO 48)
15. Large-scale tests (TODO 49)
