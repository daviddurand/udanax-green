# Design: FEBE protocol 2, the request log and the daemon

The changes to the protocol and the server agreed on 2026-12-27, not yet
built (TODO 54, not scheduled).  How things work today is in `docs/protocol.md`.  As
each part is built, its description moves into `docs/protocol.md` and the
part is removed here (`docs/design/README.md`).

Decided with the user: evolve FEBE in place rather than design a new
protocol; a single-threaded `poll()` event loop for the daemon; the request
log early, group commit after the event loop; a failure answers a code and a
message; protocol tests driven by a C client and data files; the daemon
listens on the loopback interface (and optionally a Unix-domain socket) now,
authentication later.  (Section 1, the dispatcher owning the reply, is
built: `docs/protocol.md` sections 2 and 3; so is section 2, protocol 2 --
the handshake, framed replies and failure replies, TODO 26, and the
requests, TODO 50: `docs/protocol.md` section 1 and, for the daemon's
login, section 2; and section 3, error statuses, TODO 3: `docs/protocol.md`
section 3; and section 4, the request log, its checkpoints and recovery,
TODO 4, and group commit, TODO 51: `docs/storage.md` 2.10 and 2.13,
`docs/protocol.md` section 2;
and section 7, the protocol tests, TODO 19: `tests/protocol/README.md`;
and section 5, the daemon -- its per-connection state and signals,
TODO 52, and its event loop, TODO 15: `docs/protocol.md` section 2;
and the first part of section 6, the daemon's listeners, TODO 53:
`docs/protocol.md` section 2, Access.
The section numbers below are kept.)

## 6. Access (TODO 54)

Real authentication (TODO 54, not scheduled) waits for remote users: a
login that proves the account, e.g. challenge-response with a
per-account secret, in the protocol 2 handshake.  Until then who may
connect is limited by where the daemon listens (`daemon.bind`, the
loopback interface by default) and by the Unix-domain socket's
permissions (`daemon.socket`, `daemon.socket_mode`).
