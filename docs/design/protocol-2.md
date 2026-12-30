# Design: FEBE protocol 2, the request log and the daemon

The changes to the protocol and the server agreed on 2026-12-27, not yet
built (TODO 51, 52, 15, 53, 54, 19; their order is in
`docs/PLAN.md`).  How things work today is in `docs/protocol.md`.  As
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
section 3; and of section 4 the request log, its checkpoints and recovery,
TODO 4: `docs/storage.md` 2.10 and 2.13, `docs/protocol.md` section 2.
The section numbers below are kept.)

## 4. Group commit (TODO 51)

The request log is built (`docs/storage.md` 2.13): each changing request
is appended to `enf.log` and synced before its reply.

**Group commit** (TODO 51), once the daemon has an event loop: the daemon
runs the whole requests that are ready, appends each changing one to the
log, syncs once, and only then releases the replies of that round (all of
them, so that no reply shows state that a crash could still lose).

**Later** (not scheduled): let the reaper write modified crums to fresh
blocks between checkpoints, so checkpoints need not be forced by memory;
restart in-process after an internal error
(TODO 5).

## 5. The daemon (TODO 52, 15)

**Per-connection state** (TODO 52): a connection structure (streams,
account, an id that never moves, later the buffers) replaces the shared task
copying and the player slots, and bert is keyed by the connection id.
Signal handlers only set a flag (or write to a self-pipe); the main loop
shuts down cleanly between requests.

**Event loop** (TODO 15): one thread, `poll()` over the listening socket(s)
and the connections, all non-blocking.  Each connection has an input buffer
(a request runs only when its whole frame has arrived) and an output buffer
(written when the socket is writable; when a client's unread replies pass a
limit, its requests are no longer run until it reads them).  Requests run one
at a time, round-robin over the connections with a whole request ready.
Login is a state of the connection, with a timeout, as is a request left
half sent.  `daemon.max_clients` replaces `MAX_PLAYERS` (TODO 14), and
`poll()` removes the `FD_SETSIZE` limit.

## 6. Access (TODO 53, 54)

TODO 53: the daemon listens on the loopback interface by default
(`daemon.bind`), and optionally on a Unix-domain socket (`daemon.socket`)
whose file permissions say who may connect.  Real authentication (TODO 54,
not scheduled) waits for remote users.

## 7. Protocol tests (TODO 19)

A small C client (`tests/protocol/`, no engine code linked) runs data files
of sessions against `backend` (over pipes) and `backenddaemon` (over TCP),
with several clients at once: send a request (framed for it), expect a reply,
send raw bytes, pause, close, kill and restart the server, and compare.  It
takes over the daemon tests of `tests/smoke.sh`, demonstrates the daemon's
hangs as `xfail` cases until TODO 15 fixes them, and holds the
crash-and-recover tests of the request log.  `make check` runs it.

## 8. Open questions

* Large content (`docs/design/large-data.md` section 4, TODO 43 and 61): a
  request runs only when its whole frame is there (section 5), so a large
  upload is held in memory whole; the request log keeps the raw request
  bytes, so one longer than `log.record_max` is checkpointed rather than
  logged (`docs/storage.md` 2.13), not written twice.  The body of a large
  frame should be streamed into a segment file as it arrives, and logged by
  stream address.
