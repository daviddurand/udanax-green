# Design: FEBE protocol 2, the request log and the daemon

The changes to the protocol and the server agreed on 2026-12-27, not yet
built (TODO 25, 26, 50, 3, 4, 51, 52, 15, 53, 54, 19; their order is in
`docs/PLAN.md`).  How things work today is in `docs/protocol.md`.  As
each part is built, its description moves into `docs/protocol.md` and the
part is removed here (`docs/design/README.md`).

Decided with the user: evolve FEBE in place rather than design a new
protocol; a single-threaded `poll()` event loop for the daemon; the request
log early, group commit after the event loop; a failure answers a code and a
message; protocol tests driven by a C client and data files; the daemon
listens on the loopback interface (and optionally a Unix-domain socket) now,
authentication later; the debugging requests only in xumain.

## 1. The dispatcher owns the reply (TODO 25)

A handler no longer writes to the client.  It writes its reply into a
per-request buffer; `dorequest()` sends exactly one reply: the buffer if the
request succeeded, or one failure reply (discarding the buffer) if the
handler failed, `xu_fail()` was called in its read phase, or `getrequest()`
rejected the request.  So a read-phase failure stops aborting the process:
before that switch, every read phase is checked to leave nothing behind
when jumped out of (reserved crums, saved globals such as `debug` or the
reap level, the orgls it pinned).  INSERT and DELETEVSPAN answer after the
work.  The debugging requests leave the FEBE request table (they stay in
xumain).  The reply is still the old format here; section 2 changes it.

## 2. FEBE protocol 2 (TODO 26, 50)

The handshake becomes `P2~` / `\nP2~`; protocol 1 is dropped (no other
clients).

* **Framed replies** (TODO 26): `LENGTH:` and the reply, like requests.
* **Failure replies** (TODO 26): `?CODE~MESSAGE`, where CODE is a number
  and MESSAGE the rest of the frame, for people and logs (framing makes
  escaping unnecessary).  The codes, extended from `xu_status`:

  | Code | Meaning |
  |---|---|
  | 1 | bad input: malformed request, invalid argument |
  | 2 | tumbler overflow: a result needs more than `NPLACES` digits |
  | 3 | limit: some other size or address-space limit |
  | 4 | not found: no such document, version or link |
  | 5 | not permitted: not open, open in the wrong mode, another account's |
  | 6 | unknown request |
  | 7 | failed, not yet classified (until TODO 3 has been through every case) |

  A success reply is unchanged: the request number, then the results.
* **Requests** (TODO 50): text is 8-bit clean (no stripping; tumblers and
  numbers stay ASCII); numbers are checked and an overflow is bad input; the
  daemon's login moves after the handshake and becomes an ordinary
  XACCOUNT request answered like any other (a refused account is a failure
  reply, then the connection is closed); the remaining FEBE reader notes
  (OPEN's argument checks, the login's unchecked `getrequest()`).

## 3. Error statuses (TODO 3)

Every condition a request can fail on is put on one side of the line: a
failure found before anything changed is an `xu_fail()` with its code in
the read phase, and reaches the client as a failure reply; one found after
state has started to change is an internal error and aborts (the request
log or the checkpoint makes that safe).  This replaces the FALSE returns
that now answer code 7, and covers the `gerror()`s that clients can reach
(`do1.c`, `tumble.c`) and the ignored results (`docopyinternal()`).

## 4. The request log and recovery (TODO 4, 51)

**Log** (TODO 4).  After a request that changed something succeeds,
`dorequest()` appends a record to a log next to `enf.enf` -- a sequence
number, the account, the connection, the raw framed request bytes and a
checksum -- syncs the log, then lets the reply go.  A request that fails or
aborts is never logged, so replay cannot fail on it again.  Read-only
requests are not logged.

**Checkpoints** become rare: every N logged requests, every so many log
bytes, after so many idle seconds, at a clean shutdown, and when the crum
memory held by modified crums nears the budget (the reaper cannot free a
modified crum until it has been written).  The checkpoint slot records the
sequence number of the last request it includes; once it is durable the log
starts afresh.

**Recovery**: open the last checkpoint, then replay the records after its
sequence number through the request path in replay mode: no reply, no
checkpoint per request, and no bert checks (the request was permitted when
it ran).  A replayed request that fails is an internal error.  A torn last
record (short, or a bad checksum) was never acknowledged and is dropped.
Replay must be deterministic: nothing may depend on pointer values,
uninitialized memory or reaping, which the tests check by recording a
session, replaying it into an empty `enf.enf` and comparing retrievals, and
by killing the backend at random points and comparing what recovers.  The
daemon's edit log (`ln...`) and the `logstuff` / `interfaceinput` code go.
A new code version must start from a checkpoint (the log is in the protocol's
format).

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

* Whether the daemon keeps the device line before the handshake (`SOCKET`
  or the `-d DEVICE` tty) or drops talking over a device (TODO 50).
* The checkpoint triggers' defaults (TODO 4), from the benchmarks.
* Whether an empty request (`0:`) gets a failure reply or none (TODO 25;
  today none, as `engine.txt`'s `framing-raw` checks).
* Large content (`docs/design/large-data.md` section 4, TODO 43 and 45): a
  request runs only when its whole frame is there (section 5) and the log keeps
  the raw request bytes (section 4), so a large import would be held in memory
  whole and written twice.  The body of a large frame should be streamed
  into a segment file as it arrives, and logged by stream address.
