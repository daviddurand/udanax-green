# The FEBE protocol and the server

How the front ends talk to the backend today, how requests, replies and
errors flow, how the multi-user daemon works, and the changes agreed on
2026-12-27 (section 4).  The order of the work is in `docs/PLAN.md`, the
detail of each step in `docs/TODO.md`; the bugs in this area are the
"Server robustness / security" and "Error handling" notes of
`docs/KNOWN_BUGS.md`.

## 1. FEBE today (protocol 1)

FEBE ("front end / back end") is a 1980s text protocol.  Its syntax:

* **Number**: decimal digits ending in `~` (or a newline): `11~`.
* **Tumbler**: the number of leading zero places, then `.digit` for each
  place, then `~`: `0.1.1.0.1.0.1~` is 1.1.0.1.0.1, `2.5~` is 0.0.5.
* **Span**: two tumblers, start and width.
* **Span set**: a count, then that many spans.
* **Spec set**: a count, then items: `s~` and a span (an I-span), or `v~`, a
  document tumbler and a span set (a V-spec).
* **Text set**: a count, then items `tLENGTH~` followed by LENGTH bytes of
  text (counted, not escaped).
* **Request**: the request number, then its arguments, in the order given by
  the `get*()` functions of `src/get1fe.c`.
* **Reply**: the request number again, then the results (`src/putfe.c`), or
  `?` alone for any failure.

**Handshake.**  The front end sends a line (ignored), newlines, and
`P1~`; the backend answers `\nP1~` (or `\nP?~` and gives up).

**Framing.**  After the handshake every request is sent as its length, a
colon and the request: `3:11~` creates a document.  The backend reads the
whole request (`readrequest()`, `src/get2fe.c`) into the task's buffer
before parsing it and discards what the handler does not read, so a
malformed request fails without affecting the next.  A missing length or a
request over `MAXREQUESTSIZE` (1 MB) ends the connection.  **Replies are
not framed**: a client finds the end of a reply only by parsing it.

**Limits of the format.**  Input bytes have bit 7 stripped
(`readbyte()`), so text is 7-bit.  Numbers are not checked for overflow.
There are no request ids: replies come in the order of the requests, one
request at a time per connection.  `?` says nothing about what went wrong.

**The requests** (`headers/requests.h`, table in `src/init.c`): the editing
and retrieval requests (INSERT 0, RETRIEVEDOCVSPANSET 1, COPY 2,
REARRANGE 3, RETRIEVEV 5, SHOWRELATIONOF2VERSIONS 10, CREATENEWDOCUMENT 11,
DELETEVSPAN 12, CREATENEWVERSION 13, RETRIEVEDOCVSPAN 14, QUIT 16,
FOLLOWLINK 18, FINDDOCSCONTAINING 22, CREATELINK 27, RETRIEVEENDSETS 28,
FINDNUMOFLINKSFROMTOTHREE 29, FINDLINKSFROMTOTHREE 30,
FINDNEXTNLINKSFROMTOTHREE 31, XACCOUNT 34, OPEN 35, CLOSE 36,
CREATENODE_OR_ACCOUNT 38); the debugging requests (SETDEBUG 15,
SHOWENFILADES 17, EXAMINE 20, DUMPGRANFWIDS 23, IOINFO 25,
SETMAXIMUMSETUPSIZE 32), written for xumain's terminal, which over FEBE send
no reply and read past the framing (`src/init.c` note); every other number
answers `?`.

## 2. The front ends and the request cycle

| Program | Main | Talks over | Account |
|---|---|---|---|
| `backend` | `be.c` | stdin / stdout | the default account |
| `backenddaemon` | `bed.c`, `socketbe.c` | TCP, all interfaces, `daemon.port` | named by the client at login |
| `xumain` | `xumain.c` | a terminal, prompts (`get1.c`, `get2.c`, `put.c`) | the default account |
| `engine_test` | `tests/unit/engine_test.c` | a temporary file (the `febe` cases) | the default account |

All of them run a request the same way: `getrequest()` reads it,
`dorequest()` (`src/xuerror.c`) runs it, and the front end flushes the
reply.  `dorequest()`:

1. runs the handler under `xu_runrequest()`, which forbids disk writes; the
   handler parses its arguments from the request buffer, does the work and
   writes its reply into the output stream's stdio buffer;
2. if the request changed anything, checkpoints (two full syncs;
   `docs/storage.md` 2.10), so a reply means the change is durable;
3. releases the orgls the request pinned and reaps crum memory to the
   budget.

**The daemon** (`bed.c`, `socketbe.c`).  Login: the client sends a line
naming the device to talk over (`SOCKET`, or the one `-d DEVICE`), then a
framed XACCOUNT request whose account is taken as is, then the handshake.
The main loop `select()`s on the client descriptors (2 s timeout) and, for
each ready one, copies that player's streams and account into the one shared
task and runs one request with **blocking stdio**; between rounds it polls
for new connections.  EOF or a framing error while a request is read
`longjmp()`s back to `xanadu()`, which drops that client (nothing can have
changed yet); an output error drops it after the request.  The open
documents (bert, `bert.c`) are keyed by the player's slot.  The daemon also
writes an edit log, `ln<month>.<day>.<hour>:<minute>`, of the requests as
they are read (failed ones too), without context or sync.

Its failure modes (each a note in `docs/KNOWN_BUGS.md`): a client that sends
part of a request, or connects and sends nothing, blocks every user; requests
a client sends together sit in the stdio buffer while `select()` sees the
descriptor idle; a client that stops reading blocks every user once its
socket buffer is full; the signal handlers call stdio and `exit()`; moving a
player to another slot leaves its open documents behind; anyone who can
reach the port can be any account; at most 25 clients (`MAX_PLAYERS`) and
descriptors below `FD_SETSIZE`.

## 3. Errors today

* A handler whose `do*()` returns FALSE answers `?`.
* `xu_fail(code, ...)` (`headers/xuerror.h`) in a request's read phase
  returns the code to `dorequest()`, which still **aborts**; in the change
  phase, and `gerror()` or `assert()` anywhere, abort too.  In the daemon an
  abort ends every client's session; the restart opens the last checkpoint.
* A request `getrequest()` rejects (an unknown number) gets no reply at
  all; INSERT and DELETEVSPAN answer success before doing the work, so a
  failed one is reported as done (notes in `get2fe.c` and `fns.c`).

## 4. The changes (agreed 2026-12-27)

Decided with the user: evolve FEBE in place rather than design a new
protocol; a single-threaded `poll()` event loop for the daemon; the request
log early, group commit after the event loop; a failure answers a code and a
message; protocol tests driven by a C client and data files; the daemon
listens on the loopback interface (and optionally a Unix-domain socket) now,
authentication later; the debugging requests only in xumain.

### 4.1 The dispatcher owns the reply (TODO 25)

A handler no longer writes to the client.  It writes its reply into a
per-request buffer; `dorequest()` sends exactly one reply: the buffer if the
request succeeded, or one failure reply (discarding the buffer) if the
handler failed, `xu_fail()` was called in its read phase, or `getrequest()`
rejected the request.  So a read-phase failure stops aborting the process:
before that switch, every read phase is checked to leave nothing behind
when jumped out of (reserved crums, saved globals such as `debug` or the
reap level, the orgls it pinned).  INSERT and DELETEVSPAN answer after the
work.  The debugging requests leave the FEBE request table (they stay in
xumain).  The reply is still the old format here; 4.2 changes it.

### 4.2 FEBE protocol 2 (TODO 26, 50)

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

### 4.3 Error statuses (TODO 3)

Every condition a request can fail on is put on one side of the line: a
failure found before anything changed is an `xu_fail()` with its code in
the read phase, and reaches the client as a failure reply; one found after
state has started to change is an internal error and aborts (the request
log or the checkpoint makes that safe).  This replaces the FALSE returns
that now answer code 7, and covers the `gerror()`s that clients can reach
(`do1.c`, `tumble.c`) and the ignored results (`docopyinternal()`).

### 4.4 The request log and recovery (TODO 4, 51)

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
blocks between checkpoints, so checkpoints need not be forced by memory
(`docs/storage.md` 3.1); restart in-process after an internal error
(TODO 5).

### 4.5 The daemon (TODO 52, 15)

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

### 4.6 Access (TODO 53, 54)

TODO 53: the daemon listens on the loopback interface by default
(`daemon.bind`), and optionally on a Unix-domain socket (`daemon.socket`)
whose file permissions say who may connect.  Real authentication (TODO 54,
not scheduled) waits for remote users.

### 4.7 Protocol tests (TODO 19)

A small C client (`tests/protocol/`, no engine code linked) runs data files
of sessions against `backend` (over pipes) and `backenddaemon` (over TCP),
with several clients at once: send a request (framed for it), expect a reply,
send raw bytes, pause, close, kill and restart the server, and compare.  It
takes over the daemon tests of `tests/smoke.sh`, demonstrates the daemon's
hangs as `xfail` cases until TODO 15 fixes them, and holds the
crash-and-recover tests of the request log.  `make check` runs it.

## 5. Open questions

* Whether the daemon keeps the device line before the handshake (`SOCKET`
  or the `-d DEVICE` tty) or drops talking over a device (TODO 50).
* The checkpoint triggers' defaults (TODO 4), from the benchmarks.
* Whether an empty request (`0:`) gets a failure reply or none (TODO 25;
  today none, as `engine.txt`'s `framing-raw` checks).
* Large content (`docs/large-data.md` section 4, TODO 43 and 45): a
  request runs only when its whole frame is there (4.5) and the log keeps
  the raw request bytes (4.4), so a large import would be held in memory
  whole and written twice.  The body of a large frame should be streamed
  into a segment file as it arrives, and logged by stream address.
