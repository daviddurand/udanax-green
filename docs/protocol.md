# The FEBE protocol and the server

How the front ends talk to the backend, how requests, replies and errors
flow, and how the multi-user daemon works.  The changes agreed for them
(protocol 2, the request log, the daemon's event loop) are designed in
`docs/design/protocol-2.md`; the order of the work is in `docs/PLAN.md`,
the detail of each step in `docs/TODO.md`; the bugs in this area are the
"Server robustness / security" and "Error handling" notes of
`docs/KNOWN_BUGS.md`.

## 1. FEBE (protocol 1)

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
  `?` alone for any failure.  Every request gets exactly one reply.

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
CREATENODE_OR_ACCOUNT 38).  Every other number, a request that is not a
number and the empty request `0:` answer `?`.  The debugging requests
(SETDEBUG 15, SHOWENFILADES 17, EXAMINE 20, DUMPGRANFWIDS 23, IOINFO 25,
SETMAXIMUMSETUPSIZE 32) prompt for and read their answers on xumain's
terminal, so only xumain has them (`src/xumain.c`); over FEBE they are
unknown requests.

## 2. The front ends and the request cycle

| Program | Main | Talks over | Account |
|---|---|---|---|
| `backend` | `be.c` | stdin / stdout | the default account |
| `backenddaemon` | `bed.c`, `socketbe.c` | TCP, all interfaces, `daemon.port` | named by the client at login |
| `xumain` | `xumain.c` | a terminal, prompts (`get1.c`, `get2.c`, `put.c`) | the default account |
| `engine_test` | `tests/unit/engine_test.c` | a temporary file (the `febe` cases) | the default account |

All of them run a request the same way: `dorequest()` (`src/xuerror.c`)
reads it, runs it and answers it, and the front end flushes the reply.
`dorequest()` is the one place a reply leaves, and it sends exactly one per
request:

1. `getrequest()` reads the request (a framed one: `readrequest()`) and
   checks its number; a request it rejects is answered `?`;
2. the handler runs under `xu_runrequest()`, which forbids disk writes; it
   parses its arguments from the request buffer, does the work and writes
   its reply -- the results, or `?` when a `do*()` function failed -- to
   `taskptr->outp`, which for the length of the request is an in-memory
   stream (`open_memstream()`), not the client;
3. if the request changed anything, it is checkpointed (two full syncs;
   `docs/storage.md` 2.10);
4. the reply is written to the client stream: the handler's, or `?`
   instead when `xu_fail()` was called in the read phase (section 3).  So a
   reply means the change is durable, and a request that failed leaves no
   partial reply.  The `-l` transcript records the replies sent;
5. the orgls the request pinned are released and crum memory is reaped
   to the budget.  Under `CHECK_ALLOC` it then checks that no crum is left
   reserved and no context alive.

QUIT is answered like any request; the front end then closes `enf.enf` and
exits (`backend`, xumain) or drops the client (the daemon).  xumain's
handlers prompt for their arguments on its terminal, so in xumain
(`task.interactive`) they write to it as they run, and a failure prints `?`
after whatever they printed.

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

## 3. Errors

A request either runs to its end or fails in its read phase; an internal
error aborts the process.

* A handler whose `do*()` returns FALSE answers `?` itself.
* `xu_fail(code, ...)` (`headers/xuerror.h`) in a request's read phase --
  a tumbler overflow in address arithmetic on the client's tumblers,
  `memory.crum_max` reached while a retrieval reads nodes from disk --
  jumps back to `dorequest()`, which logs the code and message to stderr,
  drops the handler's reply and answers `?`.  The backend goes on.  Before
  that, `dorequest()` frees what the request was using when it was jumped
  out of: the crums it had reserved (`unreserveall()`: none is reserved
  between requests), its contexts (`contextfreeall()`: every context is on
  a live list in `src/context.c`), a node's slab (`slabclose()`); the read
  phase changes nothing persistent, which `dorequest()` checks
  (`enfiladesmodified()`, an internal error if not).  A node is read from
  disk whole or not at all: `slabopen()` checks `memory.crum_max` once for
  all of it.
* `xu_fail()` in the change phase -- in a request that does not mark its
  phases (INSERT, COPY, REARRANGE, DELETEVSPAN, XACCOUNT, OPEN, CLOSE,
  QUIT) that is all of it -- and `gerror()` or `assert()` anywhere abort.
  In the daemon an abort ends every client's session; the restart opens
  the last checkpoint.  Some aborts can be caused by a client (the
  "Error handling" notes of `docs/KNOWN_BUGS.md`, such as a COPY of a span
  whose arithmetic overflows); TODO 3 moves each failure condition into
  the read phase or makes it an internal error.
