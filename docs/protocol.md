# The FEBE protocol and the server

How the front ends talk to the backend, how requests, replies and errors
flow, and how the multi-user daemon works.  The changes agreed for them
(the rest of protocol 2, the request log, the daemon's event loop) are
designed in
`docs/design/protocol-2.md`; the order of the work is in `docs/PLAN.md`,
the detail of each step in `docs/TODO.md`; the bugs in this area are the
"Server robustness / security" and "Error handling" notes of
`docs/KNOWN_BUGS.md`.

## 1. FEBE (protocol 2)

FEBE ("front end / back end") is a text protocol from the 1980s, extended
here with framing and failure codes.  Its syntax:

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
* **Reply**: the request number again, then the results (`src/putfe.c`),
  or a failure reply (below).  Every request gets exactly one reply.

**Handshake.**  The front end sends a line (ignored), newlines, and
`P2~`; the backend answers `\nP2~`, or `\nP?~` to anything else (protocol
1 among them) and gives up.  The handshake is not framed.

**Framing.**  After the handshake every request is sent as its length, a
colon and the request: `3:11~` creates a document.  The backend reads the
whole request (`readrequest()`, `src/get2fe.c`) into the task's buffer
before parsing it and discards what the handler does not read, so a
malformed request fails without affecting the next.  Newlines between
requests are skipped.  A missing length or a request over
`MAXREQUESTSIZE` (1 MB) ends the connection.  Every reply is framed the
same way (`dorequest()`, `src/xuerror.c`): `17:11~0.1.1.0.1.0.1~` answers
`3:11~`.  A client reads a reply by its length, without parsing it.

**Failure replies.**  A request that fails is answered `?CODE~MESSAGE`:
CODE is a number, MESSAGE the rest of the frame -- text for people and
logs, never empty, with no syntax of its own (`3:99~` is answered
`16:?6~no request 99`).  The codes (`xu_status`, `headers/xuerror.h`):

| Code | Meaning | Produced by |
|---|---|---|
| 1 | bad input: malformed request, invalid argument | a request that does not start with a number, the empty request `0:`, a handler's `get*()` function that rejects the arguments, `xu_fail(XU_EINPUT)` |
| 2 | tumbler overflow: a result needs more than `NPLACES` digits | `xu_fail()` in address arithmetic on the client's tumblers (read phase) |
| 3 | limit: some other size or address-space limit | `memory.crum_max` reached while a retrieval reads nodes from disk |
| 4 | not found: no such document, version or link | not produced yet (TODO 3) |
| 5 | not permitted: not open, open in the wrong mode, another account's | not produced yet (TODO 3) |
| 6 | unknown request | a request number that is not in the table (or is xumain's only) |
| 7 | failed, not classified | a handler's `do*()` function that returns FALSE, until TODO 3 gives each such failure its code |

A success reply is the request number and the results, as listed above.

**Limits of the format.**  Input bytes have bit 7 stripped
(`readbyte()`), so text is 7-bit.  Numbers are not checked for overflow.
There are no request ids: replies come in the order of the requests, one
request at a time per connection.  (TODO 50 makes text 8-bit clean and
checks numbers.)

**The requests** (`headers/requests.h`, table in `src/init.c`): the editing
and retrieval requests (INSERT 0, RETRIEVEDOCVSPANSET 1, COPY 2,
REARRANGE 3, RETRIEVEV 5, SHOWRELATIONOF2VERSIONS 10, CREATENEWDOCUMENT 11,
DELETEVSPAN 12, CREATENEWVERSION 13, RETRIEVEDOCVSPAN 14, QUIT 16,
FOLLOWLINK 18, FINDDOCSCONTAINING 22, CREATELINK 27, RETRIEVEENDSETS 28,
FINDNUMOFLINKSFROMTOTHREE 29, FINDLINKSFROMTOTHREE 30,
FINDNEXTNLINKSFROMTOTHREE 31, XACCOUNT 34, OPEN 35, CLOSE 36,
CREATENODE_OR_ACCOUNT 38).  Every other number is answered with code 6, a
request that is not a number and the empty request `0:` with code 1.  The
debugging requests
(SETDEBUG 15, SHOWENFILADES 17, EXAMINE 20, DUMPGRANFWIDS 23, IOINFO 25,
SETMAXIMUMSETUPSIZE 32) prompt for and read their answers on xumain's
terminal, so only xumain has them (`src/xumain.c`); over FEBE they are
unknown requests (code 6).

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
   checks its number; a request it rejects gets a failure reply (code 1 or
   6) and nothing else happens;
2. the handler runs under `xu_runrequest()`, which forbids disk writes; it
   parses its arguments from the request buffer, does the work and writes
   its results to `taskptr->outp`, which for the length of the request is
   an in-memory stream (`open_memstream()`), not the client -- or, when
   its `get*()` function rejects the arguments or its `do*()` function
   fails, refuses the request (`xu_refuse()`, code 1 or 7: section 3);
3. if the request changed anything, it is checkpointed (two full syncs;
   `docs/storage.md` 2.10);
4. the reply is written to the client stream, framed: the handler's, or
   the failure reply instead when the handler refused the request or
   `xu_fail()` was called in its read phase (section 3).  So a reply means
   the change is durable, and a request that failed leaves no partial
   reply.  Every failure is also logged to stderr (`backenderror`).  The
   `-l` transcript records the replies sent;
5. the orgls the request pinned are released and crum memory is reaped
   to the budget.  Under `CHECK_ALLOC` it then checks that no crum is left
   reserved and no context alive.

QUIT is answered like any request; the front end then closes `enf.enf` and
exits (`backend`, xumain) or drops the client (the daemon).  xumain's
handlers prompt for their arguments on its terminal, so in xumain
(`task.interactive`) they write to it as they run, unframed, and a failure
prints a line with the code, its name and the message (`? 7 (failed):
RETRIEVEV failed`) after whatever they printed.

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

A request either runs to its end -- succeeding, or refusing itself -- or
fails in its read phase; an internal error aborts the process.

Every failure reaches the client as a failure reply, `?CODE~MESSAGE`
(section 1), with the code and message of one of:

* `xu_refuse(code, ...)` (`headers/xuerror.h`): a handler whose `get*()`
  function rejects the arguments refuses the request with code 1, one
  whose `do*()` function returns FALSE with code 7 (`src/fns.c`);
  `getrequest()` refuses a request it rejects (code 1 or 6).  It returns:
  the handler goes on to its end, and `dorequest()` sends the failure
  reply instead of whatever the handler wrote.  It does not jump because a
  `do*()` function may return FALSE after it has changed something (TODO
  3 sorts those out); such a request is checkpointed like any other.  The
  first refusal of a request counts.
* `xu_fail(code, ...)` in a request's read phase -- a tumbler overflow in
  address arithmetic on the client's tumblers (code 2), `memory.crum_max`
  reached while a retrieval reads nodes from disk (code 3) -- jumps back
  to `dorequest()`, which drops the handler's reply and answers with the
  failure reply.  The backend goes on.  Before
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
