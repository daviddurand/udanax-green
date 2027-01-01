# Protocol, server and configuration: history

Behaviour of the front ends, the daemon and their configuration that has
been changed; the current behaviour is in `docs/protocol.md`, the planned
changes in `docs/design/protocol-2.md`.

* **The daemon's device line.**  A front end's first line named how it
  wanted to talk: `SOCKET` or a device such as a tty.  Originally the
  daemon opened whatever path the client sent; later a device was accepted
  only if it was exactly the `-d DEVICE` given at startup.  Dropped with
  the login's move (protocol 2's requests, below).
* **Settings** were read from `.backendrc`, which is no longer read; they
  are in `xanadu.toml` and `-o KEY=VALUE` (`README.md`, Configuration).
* **Debugging output** was under `#ifndef DISTRIBUTION`; it is under
  `DEBUG_<AREA>` / `CHECK_<AREA>` switches (`headers/debug.h`).
* **One reply per request** (2026-12-27, TODO 25).  Handlers wrote their
  replies straight to the client's stdio stream, so the dispatcher could
  not take a reply back: `xu_fail()` in a request's read phase returned to
  `dorequest()`, which aborted the process (before the switch, the read
  phases were audited for state left behind when jumped out of: reserved
  crums, contexts, a node half read under `memory.crum_max`, an open
  slab; saved globals such as `debug` and pinned orgls were found
  harmless); a request `getrequest()` rejected -- an unknown number, a
  malformed one, the empty request `0:` -- got no reply, so the client
  waited forever; INSERT and DELETEVSPAN answered success before doing the
  work (a 1980s speed hack), so a failed one was reported as done; QUIT
  exited inside its handler, its reply flushed by `exit()`; and the
  debugging requests were in every front end's table, where over FEBE
  they sent no reply, read their answers past the framing and could
  abort the server.  The design (then `docs/protocol.md` 4.1): handlers
  write into a per-request buffer, `dorequest()` sends exactly one reply,
  a read-phase failure is answered instead of aborting, INSERT and
  DELETEVSPAN answer after the work, the debugging requests only in
  xumain.  Decided with the user while building it: the empty request
  is answered `?`; after a read-phase failure everything a request can
  leave behind is released at once (every reserved crum, every live
  context, the slab) rather than at each site; `memory.crum_max` is
  checked once per node read from disk.
* **Protocol 2's replies** (2026-12-27, TODO 26).  In protocol 1 (the
  handshake `P1~` / `\nP1~`) requests were framed but replies were not:
  a client found the end of a reply only by parsing it, and any failure
  was answered `?` alone, saying nothing about what went wrong (each
  handler wrote the `?` itself, `putrequestfailed()`).  The design (then
  `docs/design/protocol-2.md` section 2): the handshake becomes `P2~` /
  `\nP2~` and protocol 1 is dropped (no other clients); replies are framed
  like requests (`LENGTH:` and the reply); a failure reply is
  `?CODE~MESSAGE`, CODE a number and MESSAGE the rest of the frame, for
  people and logs (framing makes escaping unnecessary), with the codes
  extended from `xu_status`: 1 bad input, 2 tumbler overflow, 3 limit,
  4 not found, 5 not permitted, 6 unknown request, 7 failed, not yet
  classified (until TODO 3); a success reply unchanged.  Decided with the
  user while building it: a `get*()` function that rejects a request's
  arguments answers code 1 (only `do*()` FALSE returns are 7); handlers
  refuse a request with `xu_refuse()`, which records the code and message
  and returns, and `dorequest()` writes every failure reply; xumain prints
  a failure as a readable line (`? 7 (failed): RETRIEVEV failed`), not in
  the wire format; the engine tests unframe the replies and show a failure
  as `?CODE~` (the code is checked, not the message), while `feberaw`
  compares the framed output as it is; the clients brought along are the
  smoke tests' (including the Perl `febe()` client in `tests/smoke.sh`)
  and `tools/bench.py`.
* **The session base address** (2026-12-27, TODO 55c).  Every request
  took full tumblers, which mostly share a long prefix
  (`0.1.1.0.1.0.1...`).  Decided with the user: a relative address is `+`
  and the digits to append to the base (prefix concatenation, not
  `tumbleradd()`, whose displacement would have to match the base's level
  and reaches siblings rather than descendants); only I-address arguments
  take it (`+` for a V-address or a width is bad input); replies stay in
  full, so they mean the same whatever the session's state; one request,
  BASE 37, sets (full or relative), clears (`0~`) and reports (`+~`) the
  base and answers the new one; the base starts as the account and
  XACCOUNT resets it (rather than starting empty); a relative address with
  no base is bad input (rather than an empty base); all front ends, per
  connection in the daemon, next to the account until TODO 52; the request
  log (TODO 4) has to record the base, since BASE changes nothing
  persistent (`docs/design/protocol-2.md` section 4).
* **Protocol 2's requests** (2026-12-28, TODO 50).  Input bytes had bit
  7 stripped (`readbyte()`), so text was 7-bit and 8-bit text silently
  corrupted; numbers were not checked, so a number with more digits than
  an `INT` holds wrapped (signed overflow); a text whose length ran past
  the end of its request was padded with NULs.  The daemon's login came
  before the handshake: a device line (`SOCKET`, or the `-d DEVICE` tty,
  which the daemon then opened and talked over), then a framed XACCOUNT
  whose `getrequest()` result was ignored, so any request was taken for
  the login, and which got no reply.  OPEN ignored parse failures,
  reported a valid NOBERTREQUIRED open as a failure, left type and mode to
  `doopen()` (code 7) and opened any address, recording it in bert; CLOSE
  ignored a missing tumbler.  The design (then
  `docs/design/protocol-2.md` section 2): text 8-bit clean, tumblers and
  numbers ASCII; an overflow is bad input (code 1); the login after the
  handshake as an ordinary XACCOUNT answered like any other, a refused
  account a failure reply and then the connection closed.  Decided with
  the user while building it: the device line and `-d DEVICE` go, so the
  daemon's handshake is `backend`'s; a first request other than XACCOUNT
  is refused with code 5 (not permitted), an account that does not parse
  or is not one with code 1, and either closes the connection (no
  retry); numbers are bounded by `XU_INT_MAX`, the type the readers
  produce (2^31 - 1, or 2^63 - 1 with `WORD_BITS=64`), until TODO 42
  makes it 2^64 - 1; OPEN's mode is required and checked for every type,
  NOBERTREQUIRED included; OPEN refuses an address with no orgl with code
  4 (not found), for every type -- accounts and nodes have orgls and can
  be opened; a text past the end of its request is refused (code 1).
  What protocol 2 is still to give the large-data work
  (`docs/design/large-data.md`): 64-bit numbers (TODO 42), no
  per-element text limit once text is out of the granfilade (TODO 43),
  uploads streamed into a segment (TODO 15's note) and streamed replies
  for large retrievals.
* **Error statuses** (2026-12-28, TODO 3, which took in TODO 22).  A
  handler whose `do*()` function returned FALSE refused the request with
  code 7, "failed, not classified" (`failed()`, `src/fns.c`; `xu_refuse()`,
  which did not jump because a `do*()` function could return FALSE after
  changing something, and such a request was checkpointed like any
  other).  INSERT, COPY, REARRANGE, DELETEVSPAN, XACCOUNT, CLOSE and QUIT
  did not mark their phases, so they were all change phase and any
  `xu_fail()` in them aborted.  So a client could not tell a missing
  document from one not open, and a failed request might have changed
  state: an INSERT into a document not open for writing stored its text
  first, a CREATELINK made the link's orgl before checking the document
  and the endsets, a CREATENEWVERSION of another account's missing
  document made the version first.  Clients could abort the backend: a
  `gerror()` in `docreatenewversion()` (logged in as a node, the internal
  open of the new version was refused), one in `tumblerincrement()` (an
  address deeper than `NPLACES` digits), INSERT into a document too deep
  for its text's addresses (14 digits and more: the 8th version in a
  chain from 1.1.0.1.0.1), a version of one of 15 digits and a COPY into
  one of 16 (the spanfilade key), and a COPY, INSERT or link whose
  content went past V-position `XU_INT_MAX`.  `docopyinternal()`'s result
  was ignored.  CLOSE of a document that was not open succeeded, and
  RETRIEVEDOCVSPANSET of an empty document failed.  The design (then
  `docs/design/protocol-2.md` section 3): every condition on one side of
  the line -- found before anything changed, an `xu_fail()` with its code
  in the read phase; after, an internal error.  Decided with the user
  (2026-12-27): a document address with fewer than 3 places left for its
  content is refused when it is allocated (code 2).  (Raised to 4 places
  on 2027-01-01: with 3, a link in a document of `NPLACES` - 3 digits had
  a spanfilade key of `NPLACES` + 1, and CREATELINK failed in its change
  phase, an internal error -- the `src/spanf1.c` note; decided with the
  user to refuse such documents rather than the links in them.)  Decided while
  building it (2026-12-28): code 7 is retired, a `do*()` FALSE after the
  checks is an internal error; when a document is both missing and not
  open, not permitted (5) is reported, permission being checked first; a
  V-position past `XU_INT_MAX` is a tumbler overflow (2); a missing
  document in a V-spec of the link searches is not found (4), as
  elsewhere (it was ignored); RETRIEVEDOCVSPANSET of an empty document
  answers the empty set; a DELETEVSPAN of width 0 is bad input (1);
  XACCOUNT takes only an account, node.0.account, not a node (1).  And,
  for TODO 22's decisions made while fixing crashes: corrupt or
  inconsistent `enf.enf` data keeps aborting (the store cannot be
  trusted; the restart reads the last checkpoint), and the daemon keeps
  dropping a client whose reply cannot be written (the change is durable
  by then).  `docs/operations.md` gained its Errors section and each
  request's own failures, checked against the source's failure messages
  by `tools/operations.py`.  The messages were then made uniform (decided
  with the user, 2026-12-28): they had no common form -- some began with a
  function's name (`tumbleradd: result needs more than 16 digits`), a
  malformed argument was only `REQUEST: malformed arguments`, and none
  named the address concerned; and the Errors section repeated every
  message in full.  Now each is a basic message and details, a bad
  argument is named (and the item of a set numbered), not found and not
  permitted name the address, and the Errors section lists the basic
  messages and the general details under them.
* **The request size limit** (2026-12-29, TODO 60).  `MAXREQUESTSIZE`
  was 1 MiB, which bounded a text item to just under a megabyte; it was
  raised to 10 MiB (10 MiB rather than 10,000,000, and the same in every
  build, decided with the user) so that a text of nearly 10 MB goes in
  one INSERT.  The request buffer was kept at the size of the largest
  request rather than shrunk after a large one: the daemon has a single
  task, so it holds one such buffer, not one per client (per-connection
  buffers come with TODO 15).
* **The request log** (designed 2026-12-27 in `docs/design/protocol-2.md`
  section 4, built 2026-12-29, TODO 4; now `docs/storage.md` 2.10 and
  2.13).  Until then every changing request ended with a checkpoint, two
  full syncs (and an insert's sync of its segment), before its reply;
  and the daemon wrote an edit log, `ln<month>.<day>.<hour>:<minute>`, of
  the requests as they were read (failed ones too), without context or
  sync, opened with an unchecked `fopen()` (a crash on the first editing
  request in an unwritable directory).  The design, as written:

  **Log** (TODO 4).  After a request that changed something succeeds,
  `dorequest()` appends a record to a log next to `enf.enf` -- a sequence
  number, the account, the connection, the raw framed request bytes and a
  checksum -- syncs the log, then lets the reply go.  A request that fails or
  aborts is never logged, so replay cannot fail on it again.  Read-only
  requests are not logged.  A request may give relative addresses, resolved
  against its connection's base address (`docs/protocol.md` section 1),
  which BASE and XACCOUNT change without changing anything persistent: so a
  record carries the connection's base too (or BASE and XACCOUNT are logged
  per connection), and replay resolves relative addresses as they were.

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

  Decided with the user while building it (2026-12-29): replay runs with
  no bert, and an OPEN is logged only when it made a version, with a flag
  saying so, rather than logging and replaying every bert change (COPYIF
  decides from bert whether to make a version, and bert is not
  persistent); the slot records the last logged request it includes (a
  format change, 10 to 11) and the log is cut after a checkpoint without
  a sync, rather than a log header naming the checkpoint, rewritten with
  two more syncs; imports and requests over `log.record_max` are
  checkpointed at once rather than logged by stream address (that comes
  with streamed uploads, TODO 61); xumain checkpoints every changing
  request (it has no FEBE bytes to log) and refuses a log it would have
  to replay; the record's checksum is FNV-1a 64; the triggers' defaults
  are 10,000 requests, 64 MiB of log, 5 idle seconds and 1 MiB per
  record (the benchmarks: `docs/history/storage.md` section 13); a log of
  another version with records to replay stops the backend, otherwise it
  is started afresh.  A refused request that changed something became an
  internal error (it would have been answered as failed yet checkpointed;
  logging needs the two to agree).  The target of a quarter as many syncs
  is not reached by the log alone: one sync per changing request is the
  floor for a single client, against two or three before; group commit
  (TODO 51) lowers it for many.
* **Protocol tests** (designed 2026-12-27 in `docs/design/protocol-2.md`
  section 7, built 2026-12-30, TODO 19).  The design: "A small C client
  (`tests/protocol/`, no engine code linked) runs data files of sessions
  against `backend` (over pipes) and `backenddaemon` (over TCP), with
  several clients at once: send a request (framed for it), expect a
  reply, send raw bytes, pause, close, kill and restart the server, and
  compare.  It takes over the daemon tests of `tests/smoke.sh`,
  demonstrates the daemon's hangs as `xfail` cases until TODO 15 fixes
  them, and holds the crash-and-recover tests of the request log."
  Before it, `tests/smoke.sh` tested the daemon with `nc` and a FEBE
  client written in perl, its requests paced by fixed sleeps (requests
  sent together stall in the daemon's stdio buffer) and the daemon's
  ports counted up from one derived from the shell's PID; the FEBE
  sessions against `backend` (insert and retrieve, overflow, the request
  log's replay after a kill and its idle checkpoint) were shell
  pipelines.  Those daemon tests took most of the smoke tests' 59 s, and
  `make check` 59.5 s on the development machine (Apple M-series,
  2026-12-30, commit ff2f58e); with the protocol tests in their place,
  run concurrently, 19.4 s.

  Decided with the user (2026-12-29): the data files are line-based like
  the unit tests' (one step per line, every step a case, `xfail` and
  configuration prefixes), requests written unframed, replies matched
  exactly, by prefix or not at all; the client is a library of its own
  (`febeclient.c`) that other front ends -- the TUI of TODO 62 -- may
  link, with the driver beside it, and its own small runner reporting as
  the unit tests' does (their `testlib.c` includes the engine's headers);
  the daemon tests and the FEBE-only sessions leave `tests/smoke.sh`,
  which keeps the tests of the programs and their options; the
  kill-and-recover test kills at every point of a short session, after
  each reply and at a random moment during each request, the seed
  printed, with the states to compare taken from runs that end cleanly.
  Decided while building it: a daemon's port is one the kernel picks as
  free, the next tried if another program takes it first; reads wait 10
  s by default and the steps that a hang stops 1 s (`timeout=1`); a
  failed step stops its session; the random moment of a kill is within
  the time the request took in the reference runs (first drawn from 0
  to 5 ms, which, without syncs, always found the request done).
* **Player slots and signal handlers** (2026-12-30, TODO 52).  The daemon
  kept its clients in an array of `PLAYER` slots (`headers/players.h`):
  before each request it copied the slot's streams, account, base and
  login into the one task shared by every connection, and XACCOUNT and
  BASE wrote them back through the global `user`, the slot index, which
  bert, the request log and the engine's open checks also took for the
  connection.  When a client left, the last slot was moved into its
  place, but its opens in bert stayed under its old index: it lost them,
  and the next client given that slot found them as its own.  The
  signal handlers did the work themselves: SIGINT's called stdio,
  `closediskfile()` and `exit()` -- at once, without a checkpoint, if
  the daemon was waiting, else after the request in progress, with
  one; SIGHUP's (`crash()`) printed, closed descriptors 0 to 31 and
  exited with status 9, without a checkpoint; SIGTERM was not caught.
  The design (then `docs/design/protocol-2.md` section 5): a connection
  structure with an id that never moves replaces the slots and the
  copying, bert is keyed by the id, the handlers only set a flag or
  write to a self-pipe and the loop shuts down between requests.
  Decided with the user while building it: each connection owns its
  task (the engine reads the id from the task it is handed, rather than
  from a current-connection global); a self-pipe, with `SA_RESTART` so
  that a signal does not cut a request short; SIGINT and SIGTERM
  checkpoint and stop, SIGHUP checkpoints and carries on, SIGTSTP
  checkpoints before suspending; `backend` and xumain keep a plain task,
  connection 0, and their default signal actions.
* **The blocking daemon** (2026-12-30, TODO 15 and 63).  The daemon's
  main loop `select()`ed on its clients' descriptors (2 s timeout), read
  each ready client's request and wrote its reply with blocking stdio,
  and accepted new connections between rounds, reading each one's
  handshake there, also blocking.  So a client that sent part of a
  request, or connected and sent no handshake, hung every other user;
  requests a client sent together sat in its stdio buffer while
  `select()` saw the descriptor idle; a client that stopped reading hung
  everyone once its socket's buffer was full; a new connection waited up
  to the 2 s timeout for its handshake's answer while the others were
  idle; and a signal arriving while a request was half sent waited for
  it.  At most 25 clients (`MAX_CONNECTIONS`, before TODO 52
  `MAX_PLAYERS`), with descriptors below `FD_SETSIZE`; `listen()` with a
  backlog of 0.  The listening socket had no `SO_REUSEADDR`, so a daemon
  restarted while the connections it had closed were in TIME_WAIT (after
  a crash, or soon after a clean stop) could not bind its port.  The
  design (then `docs/design/protocol-2.md` section 5): one thread,
  `poll()` over the listening socket, the signal pipe and the
  connections, all non-blocking; per connection an input buffer (a
  request runs only once its whole frame has arrived) and an output
  buffer (when a client's unread replies pass a limit, its requests wait);
  requests round-robin; the login a connection state with a timeout, as a
  half-sent request; `daemon.max_clients` for `MAX_CONNECTIONS`.  Decided
  with the user while building it: a login timeout
  (`daemon.login_timeout`, 30 s) but none for a half-sent request, which
  holds up only its own client; `daemon.max_clients` 256; a fixed 1 MiB
  limit of unwritten replies; a request buffer over 1 MiB freed after its
  request; SIGINT a clean stop that lets the requests in progress finish
  (a second SIGINT, or SIGTERM, stops at once, dropping requests partly
  sent) -- under TODO 52 SIGINT and SIGTERM had both stopped at once
  between requests, a half-sent request being read to its end first.
* **Uploads held in memory** (2026-12-30, TODO 61).  A client could send
  text only inside a request, so at most `MAXREQUESTSIZE` (10 MiB) at a
  time, the whole request held in memory; larger content had to be put
  in the import directory by other means and imported.  The design (then
  `docs/design/protocol-2.md` section 8 and `docs/design/large-data.md`
  section 4): stream a large frame's body into a segment file as it
  arrives, then one granfilade, POOM and spanfilade entry as for an
  import, logged by stream address.  Decided with the user while building
  it: the frame `LENGTH/SIZE:` with a body after the request, and the
  requests UPLOAD and UPLOADDOCUMENT mirroring IMPORT and IMPORTDOCUMENT
  (rather than the size as an argument, or an oversized frame, which
  would have tied the frame reader to the requests' grammar); the body
  staged in a file of its own and renamed into place, rather than
  written into a segment reserved for it; `upload.max` (64 GiB), a body
  over it read and discarded and the request failed; checkpointed as an
  import is, logging by stream address left for TODO 64; no checksum.
* **One log sync per request in the daemon** (2026-12-30, TODO 51).  Each
  changing request's record was synced before its reply, in the daemon
  as in `backend`, so every changing request cost a sync (about 4 ms on
  the development machine), whatever the number of clients.  The design
  (then `docs/design/protocol-2.md` section 4): run the round's whole
  requests, append each changing one, sync once, then release all the
  round's replies.  Decided with the user while building it: no commit
  delay (a round is what is ready when it starts); nothing special when a
  request in a round aborts the process (the round's earlier records,
  appended and unsynced, are replayed or lost, their replies never sent);
  the benchmark a `concurrent` mode of `tools/bench.py`.
* **The daemon on every interface** (2026-12-30, TODO 53).  The daemon
  listened on TCP on every interface (`INADDR_ANY`), IPv4 only, at
  `daemon.port`, and its clients connected over numeric IPv4; with no
  authentication, anyone who could reach the port could act as any
  account.  A login (XACCOUNT) of an account that did not exist was
  accepted, and the session's later requests failed (a new document:
  "not found: no such account").  The design (then
  `docs/design/protocol-2.md` section 6): listen on the loopback
  interface by default (`daemon.bind`), and optionally on a Unix-domain
  socket (`daemon.socket`) whose permissions say who may connect;
  authentication later (TODO 54).  Decided with the user while building
  it: the two listeners independent, either turned off (an empty
  `daemon.bind`) but not both; numeric IPv4 or IPv6 addresses only, no
  host names (one address, one listener), an IPv6 one IPv6 only; the
  socket's permissions a setting, `daemon.socket_mode` (`"0600"`), rather
  than the umask, with no check of the peer's credentials; a stale socket
  file removed at start, the file removed at a clean stop; a login of an
  account that does not exist refused (code 4), in `backend` too;
  `xufe -s SOCKET`.
* **An internal error aborted the process** (until 2026-12-30, TODO 5).
  `gerror()` and `xu_fail()` after a request's first change called
  `abort()`: in the daemon every client's session ended, and the next
  start opened the last checkpoint and replayed the log.  TODO 5 asked
  to restart in-process instead -- longjmp to the request loop, discard
  the in-core state, reload from the checkpoint and the log, keep the
  connections -- which needed every global to be resettable; first all
  the engine's mutable state was gathered into one struct, `xu`
  (`headers/engine.h`; asked for by the user while the restart was
  being built).  Decided with the user: only `gerror()` and `xu_fail()`
  restart (a failed `assert()`, signals and sanitizer reports still
  abort; a `longjmp()` out of a signal handler is not safe); the failing
  request is answered with a new code, 7, and its connection kept, with
  its opens dropped while the others' are kept; `backend` restarts too,
  xumain does not; at most 5 restarts in 60 seconds (`restart.max`,
  `restart.window`).  Found while building it: a request whose change
  was durable before the error (its record appended, or its
  checkpoint's slot written) is in the reopened store, so it gets its
  own reply, not code 7; reopening the store removed every upload
  staging file, which would have dropped the other connections' uploads
  in progress, so only the first opening in a process removes them; and
  closing `enf.enf` to reopen it would have dropped its lock, so the
  descriptor is kept.
* **One node for every server** (until 2026-12-31, TODO 65).  Every
  store made the account 1.1.0.1 (a global `defaultaccount`,
  `src/entexit.c`), so every server allocated the same addresses under
  node 1.1 and the documents of two servers could not be told apart.
  The handshake was answered `\nP2~` alone, and clients assumed the
  account: `xufe -a` defaulted to 1.1.0.1, the protocol tests' `open` to
  `0.1.1.0.1`.  TODO 65 (asked for 2026-12-30 with `INSTALL.md`) chose
  the node when a store is made and recorded it in the slot
  (`docs/storage.md` 2.3).  Decided with the user (2026-12-31): a
  setting, `store.node` (which `-o` also gives), defaulting to 1.1
  rather than refusing to make a store without one, so that existing
  examples and tests stay as they are; a node is one field of non-zero
  numbers, at most `NPLACES` - 9 of them (room for an atom of a version
  of a version), rather than any field or only nodes starting with 1;
  the default account stays NODE.0.1; and clients learn it from the
  handshake's answer (`\nP2~0.1.1.0.1~`) rather than assuming 1.1.0.1 or
  logging in with a special XACCOUNT 0.
