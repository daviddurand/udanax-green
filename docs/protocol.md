# The FEBE protocol and the server

How the front ends talk to the backend, how requests, replies and errors
flow, and how the multi-user daemon works.  The changes agreed for them
(error statuses, the request log, the daemon's event loop) are
designed in
`docs/design/protocol-2.md`; the order of the work is in `docs/PLAN.md`,
the detail of each step in `docs/TODO.md`; the bugs in this area are the
"Server robustness / security" and "Error handling" notes of
`docs/KNOWN_BUGS.md`.

## 1. FEBE (protocol 2)

FEBE ("front end / back end") is a text protocol from the 1980s, extended
here with framing and failure codes.  Its syntax is ASCII, apart from the
bytes of text, which may be any bytes:

* **Number**: decimal digits ending in `~` (or a newline): `11~`.  A
  number is at most `XU_INT_MAX` (2^31 - 1, or 2^63 - 1 with
  `WORD_BITS=64`): a larger one -- a tumbler's exponent or digit, a count,
  a text length, a request number -- is bad input (code 1;
  `appenddigit()`, `src/get2fe.c`).
* **Tumbler**: the number of leading zero places, then `.digit` for each
  place, then `~`: `0.1.1.0.1.0.1~` is 1.1.0.1.0.1, `2.5~` is 0.0.5.
* **Relative address**: an I-address argument (below) may instead be `+`,
  then `.digit` for each further digit, then `~`: the session's base
  address followed by those digits.  With the base 1.1.0.1, `+.0.1~` is
  1.1.0.1.0.1, `+.0.1.1~` its first version, `+.0.1.0.2.1~` its first
  link, and `+~` the base itself.
* **Span**: two tumblers, start and width.
* **Span set**: a count, then that many spans.
* **Spec set**: a count, then items: `s~` and a span (an I-span), or `v~`, a
  document tumbler and a span set (a V-spec).
* **Text set**: a count, then items `tLENGTH~` followed by LENGTH bytes of
  text (counted, not escaped).  Text is 8-bit clean: the bytes, NUL and
  bit 7 included, are stored and returned as sent.  A LENGTH that runs
  past the end of the request is bad input (code 1).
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
| 1 | bad input: malformed request, invalid argument | a request that does not start with a number, the empty request `0:`, a number above `XU_INT_MAX`, a handler's `get*()` function that rejects the arguments (among them a tumbler of the wrong kind, below, and OPEN's type or mode out of range), `xu_fail(XU_EINPUT)` |
| 2 | tumbler overflow: a result needs more than `NPLACES` digits | a span whose end needs more than `NPLACES` digits (`spanarg()`), `xu_fail()` in address arithmetic on the client's tumblers (read phase) |
| 3 | limit: some other size or address-space limit | `memory.crum_max` reached while a retrieval reads nodes from disk |
| 4 | not found: no such document, version or link | OPEN of an address that has no orgl (`myopen()`, `src/fns.c`); otherwise not produced yet (TODO 3) |
| 5 | not permitted: not open, open in the wrong mode, another account's | a daemon connection's request before its login (`validrequest()`, section 2); otherwise not produced yet (TODO 3) |
| 6 | unknown request | a request number that is not in the table (or is xumain's only) |
| 7 | failed, not classified | a handler's `do*()` function that returns FALSE, until TODO 3 gives each such failure its code |

A success reply is the request number and the results, as listed above.

**The base address.**  Each session has a base address for relative
addresses (`typetask.base`; `getisa()` in `src/get2fe.c` reads an
I-address argument, `resolverelative()` in `src/task.c` resolves it with
`tumblerappend()`).  A relative address is accepted wherever the argument
is an I-address: the document of INSERT, COPY, REARRANGE, DELETEVSPAN,
CREATELINK, CREATENEWVERSION, RETRIEVEDOCVSPAN(SET), OPEN and CLOSE, the
document of a V-spec, the start of an I-span, FOLLOWLINK's link,
FINDNEXTNLINKSFROMTOTHREE's last link, and the addresses of XACCOUNT and
CREATENODE_OR_ACCOUNT.  Elsewhere -- V-addresses, cuts, widths -- `+` is
bad input (code 1), and I-span widths keep their absolute level (`8.5~`).
A relative address is checked like a full one once resolved (argument
kinds, below).
The base starts as the session's account (1.1.0.1 in `backend`; the login
account in the daemon) and XACCOUNT sets it to the new account.  BASE
(37) sets it to its argument, a full or relative I-address (`2.5~` is
bad input), clears it with `0~`, or, with `+~`, leaves it
as it is; it answers the new base (`37~0.0~` when cleared).  A relative
address with no base set is bad input (code 1); one that makes more than
`NPLACES` digits is a tumbler overflow (code 2).  Replies always give
addresses in full.  So, with D1 = 1.1.0.1.0.1:

    35~0.1.1.0.1.0.1~2~1~                    OPEN D1, in full
    35~+.0.1~2~1~                            the same, relative to 1.1.0.1
    37~+.0.1~       ->  37~0.1.1.0.1.0.1~    the base moves down to D1
    5~1~v~+~1~0.1.1~1.5~                     RETRIEVEV of D1's 1.1 to 1.5
    13~+~           ->  13~0.1.1.0.1.0.1.1~  a new version of D1 ("+.1")
    37~0~           ->  37~0.0~              no base: "+" is refused

**Argument kinds.**  Each tumbler argument must be of its kind
(`docs/tumblers.md` sections 2 and 7.2; `src/task.c`), or the request is
refused with code 1: a tumbler must be normalized (`0.0.5~` -- a first
digit 0 -- is refused; `2.5~` is 0.0.5); an I-address argument must be an
I-address (`2.5~` and `0.1.1.0.0.1~` are not); the address of XACCOUNT
and CREATENODE_OR_ACCOUNT must be an account or node, at most two fields
(`1.1.0.1`), not zero; the document of INSERT, CREATELINK and
CREATENEWVERSION, under which they make new addresses, at most three
fields (`1.1.0.1.0.1`), not zero; the V-address of INSERT and COPY
exactly two non-zero digits, subspace.position (`0.1.5~` is 1.5); an
I-span is an I-address and an I-displacement whose sum is an I-address,
a V-span a V-position and a V-displacement whose sum is a V-position
(`0.1.1~3.1~`, from 1.1 for 0.0.0.1, ends at 1.1.0.1 and is refused).  A
span whose end needs more than `NPLACES` digits is a tumbler overflow
(code 2).

**OPEN and CLOSE.**  OPEN takes a document, a type (0 NOBERTREQUIRED:
nothing is recorded, 1 READBERT, 2 WRITEBERT) and a mode (1 BERTMODEONLY,
2 BERTMODECOPYIF, 3 BERTMODECOPY), the mode sent and checked for every
type though type 0 does not use it (`openarg()`, `src/task.c`); one out of
range is bad input (code 1).  The address must have an orgl in the
granfilade (a document, or an account or node, which have one too), or
OPEN fails with code 4 in its read phase.  CLOSE takes a document (code 1
without one); it succeeds whether or not the document was open (a note
in `docs/KNOWN_BUGS.md`).

**Limits of the format.**  Numbers are bounded by `XU_INT_MAX` (TODO 42
moves the bound to 2^64 - 1).  A text item holds at most `GRANTEXTLENGTH`
bytes (`headers/diskformat.h`; TODO 43 removes the limit).  There are no request ids: replies
come in the order of the requests, one request at a time per connection.

**The requests** (`headers/requests.h`; names, summaries and which front
ends have them in `requestinfo[]`, `src/init.c`): the editing and
retrieval requests, listed with their arguments, replies and an example
each in `docs/operations.md`.  Every other number is answered with code 6, a
request that is not a number and the empty request `0:` with code 1.  The
debugging requests
(SETDEBUG 15, SHOWENFILADES 17, EXAMINE 20, DUMPGRANFWIDS 23, IOINFO 25,
SETMAXIMUMSETUPSIZE 32) prompt for and read their answers on xumain's
terminal, so only xumain has them (`src/xumain.c`); over FEBE they are
unknown requests (code 6).  `?` or `help` at xumain's prompt lists the
requests it has (`src/get2.c`), from the same table.

## 2. The front ends and the request cycle

| Program | Main | Talks over | Account |
|---|---|---|---|
| `backend` | `be.c` | stdin / stdout | the default account |
| `backenddaemon` | `bed.c`, `socketbe.c` | TCP, all interfaces, `daemon.port` | named by the client's login (its first request, XACCOUNT) |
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
RETRIEVEV failed`) after whatever they printed.  Its I-address prompts take
relative addresses too (`+.0.1`), relative to the account 1.1.0.1 at
first, as in `backend`; its prompts check the argument kinds as FEBE does
(section 1).

**The daemon** (`bed.c`, `socketbe.c`).  A new connection does the
handshake (section 1), read by `new_players()`; then its first request is
its login, an XACCOUNT whose account is taken as is, read and answered in
the main loop like any request (`34~`).  Until it succeeds the task's
`loginrequired` is set and `validrequest()` refuses any other request with
code 5; a refused login (code 1 for an account that does not parse or is
not an account, 5 for another request) gets its failure reply and the
connection is closed (`xanadu()`).  The main loop `select()`s on the client descriptors (2 s timeout) and, for
each ready one, copies that player's streams and account into the one shared
task and runs one request with **blocking stdio**; between rounds it polls
for new connections.  EOF or a framing error while a request is read
`longjmp()`s back to `xanadu()`, which drops that client (nothing can have
changed yet); an output error drops it after the request.  The account and
the base address are per connection (`PLAYER.account`, `PLAYER.base`),
copied into the task for each request; XACCOUNT and BASE write them back.
The open
documents (bert, `bert.c`) are keyed by the player's slot.  The daemon also
writes an edit log, `ln<month>.<day>.<hour>:<minute>`, of the requests as
they are read (failed ones too), without context or sync.

Its failure modes (each a note in `docs/KNOWN_BUGS.md`): a client that sends
part of a request, or connects and sends no handshake, blocks every user; requests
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
  phases (INSERT, COPY, REARRANGE, DELETEVSPAN, XACCOUNT, CLOSE, QUIT)
  that is all of it -- and `gerror()` or `assert()` anywhere abort.
  In the daemon an abort ends every client's session; the restart opens
  the last checkpoint.  Some aborts can be caused by a client (the
  "Error handling" notes of `docs/KNOWN_BUGS.md`, such as an insertion
  into a document whose atom addresses overflow); TODO 3 moves each
  failure condition into the read phase or makes it an internal error.
  The debug assertions on tumbler kinds (`CHECK_TUMBLER`, `CHECK_ENF`;
  `docs/tumblers.md` section 7.3) are not reachable from a client: the
  argument checks (section 1) refuse what would fail them.
