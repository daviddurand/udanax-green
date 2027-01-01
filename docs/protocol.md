# The FEBE protocol and the server

How the front ends talk to the backend, how requests, replies and errors
flow, and how the multi-user daemon works.  The changes agreed for them
(the daemon's access) are designed in `docs/design/protocol-2.md`; the order of the work is in `docs/PLAN.md`,
the detail of each step in `docs/TODO.md`; the bugs in this area are the
"Server robustness / security" and "Error handling" notes of
`docs/KNOWN_BUGS.md`.

## 1. FEBE (protocol 2)

FEBE ("front end / back end") is a text protocol from the 1980s, extended
here with framing and failure codes.  Its syntax is ASCII, apart from the
bytes of text, which may be any bytes:

* **Number**: decimal digits ending in `~` (or a newline): `11~`.  A
  number is at most `XU_INT_MAX` (2^63 - 1; 2^31 - 1 in the small build,
  `WORD_BITS=32`): a larger one -- a tumbler's exponent or digit, a count,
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
`P2~`; the backend answers `\nP2~` followed by the store's **default
account** as a tumbler (`\nP2~0.1.1.0.1~`), or `\nP?~` to anything else
(protocol 1 among them) and gives up.  The handshake is not framed.  The
default account is NODE.0.1 under the store's node, which is chosen when
the store is made (`store.node`, 1.1 by default; `docs/storage.md` 2.3)
and never changes, so the addresses of two stores made with different
nodes never meet.  It is the account of a `backend` session; a client of
the daemon logs in as it unless it has an account of its own (`xufe`
without `-a`, the protocol tests' `open`).  `backend` reads the handshake
before it opens the store (a refused one leaves no `enf.enf`) and answers
it after.

**Framing.**  After the handshake every request is sent as its length, a
colon and the request: `3:11~` creates a document.  An upload's frame is
`LENGTH/SIZE:`, the request followed by a body of SIZE bytes (Uploads,
below).  The backend reads the whole request (`framefeed()`,
`readrequest()`, `src/get2fe.c`) into the task's buffer before parsing it
and discards what the handler does not read, so a malformed request fails
without affecting the next.  Newlines between requests are skipped.  A
missing length or a request over `MAXREQUESTSIZE` (10 MiB, 10,485,760
bytes) ends the connection.  The buffer keeps the size of the largest
request read (in the daemon, each connection's, freed after a request
over 1 MiB).  Every reply is
framed the same way (`dorequest()`, `src/xuerror.c`):
`17:11~0.1.1.0.1.0.1~` answers `3:11~`.  A client reads a reply by its length, without parsing it.

**Failure replies.**  A request that fails is answered `?CODE~MESSAGE`:
CODE is a number, MESSAGE the rest of the frame -- text for people and
logs, not to be parsed: a basic message, a colon and the details
(`3:99~` is answered `22:?6~unknown request: 99`).  The basic messages
are the codes' names, with code 1 split in two: `malformed request` (the
request number or the frame's contents) and `bad argument`, whose details
name the argument as `docs/operations.md` does, an item of a set by its
number, then what is wrong with it (`bad argument: spec set, item 2: a
tumbler that is not normalized`; `refusearg()`, `src/task.c`).  Not found
and not permitted name the address (`not permitted: document 1.1.0.1.0.9
not open for writing`).  The codes (`xu_status`, `headers/xuerror.h`):

| Code | Meaning | Produced by |
|---|---|---|
| 1 | bad input: malformed request, invalid argument | a request that does not start with a number, the empty request `0:`, a number above `XU_INT_MAX`, a handler's `get*()` function that rejects the arguments (among them a tumbler of the wrong kind, below, OPEN's type or mode out of range, and address 0 where a document or link is looked up); a COPY or CREATELINK I-span whose width is zero or reaches across levels; a REARRANGE cut that is not a V-position in the first cut's subspace; a DELETEVSPAN of width 0 |
| 2 | tumbler overflow: a result needs more than `NPLACES` digits (more than `NWIDEPLACES` = `NPLACES` / 2 with a digit of 2^32 or more, `docs/tumblers.md` section 1), or a digit beyond `XU_INT_MAX` | a tumbler argument of more than `NPLACES` digits (`NWIDEPLACES` with a digit of 2^32 or more); a span whose end needs more than `NPLACES` digits (`spanarg()`); address arithmetic on the client's tumblers; a new address deeper than `NPLACES` digits; a new document of more than `NPLACES` - 4 digits (`NWIDEPLACES` - 4 with a digit of 2^32 or more), which would have no room for its content's addresses and its links' spanfilade keys (CREATENEWDOCUMENT, CREATENEWVERSION, OPEN's copying modes; `createorglgr()`); an insertion that would put content past V-position `XU_INT_MAX` (INSERT, COPY, CREATELINK; `checkvroom()`, `src/do1.c`) |
| 3 | limit: some other size or address-space limit | `memory.crum_max` reached while a retrieval reads nodes from disk |
| 4 | not found: no such document, link or account | a document, link or account that a request needs and that has no orgl in the granfilade (`requireorgl()`, `src/granf1.c`): a V-spec's document where the request needs no open (FINDDOCSCONTAINING, RETRIEVEENDSETS, the link searches, COPY's source, CREATELINK's endsets), CREATENEWVERSION's original, FOLLOWLINK's link, OPEN's document; the account of CREATENEWDOCUMENT |
| 5 | not permitted: not open, not open for writing, not permitted | a document that a request needs open and the connection does not have open as needed -- for writing where it changes it (INSERT, COPY, REARRANGE, DELETEVSPAN, CREATELINK), for reading or writing where it reads (RETRIEVEV, RETRIEVEDOCVSPAN(SET), SHOWRELATIONOF2VERSIONS); this is checked before whether the document exists; CLOSE of a document the connection does not have open; OPEN with BERTMODEONLY that cannot be granted without a new version; a daemon connection's request before its login (`validrequest()`, section 2) |
| 6 | unknown request | a request number that is not in the table (or is xumain's only) |
| 7 | internal error | a bug in the backend met by the request, which changed nothing: the backend restarted (section 3) |

Each request's own failures, with an example of each, and every message
any request can get are listed in `docs/operations.md`.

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
The base starts as the session's account (the default account in
`backend`, 1.1.0.1 with the default node; the login account in the
daemon) and XACCOUNT sets it to the new account.  BASE
(37) sets it to its argument, a full or relative I-address (`2.5~` is
bad input), clears it with `0~`, or, with `+~`, leaves it
as it is; it answers the new base (`37~0.0~` when cleared).  A relative
address with no base set is bad input (code 1); one that makes more than
`NPLACES` digits (`NWIDEPLACES` with a digit of 2^32 or more) is a tumbler
overflow (code 2).  Replies always give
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
must be an account, exactly two fields (node.0.account, `1.1.0.1`; a node
such as `1.1` is refused), and that of CREATENODE_OR_ACCOUNT an account or
node, at most two fields, not zero; the document of INSERT, CREATELINK and
CREATENEWVERSION, under which they make new addresses, at most three
fields (`1.1.0.1.0.1`), not zero; the V-address of INSERT and COPY
exactly two non-zero digits, subspace.position (`0.1.5~` is 1.5); an
I-span is an I-address and an I-displacement whose sum is an I-address,
a V-span a V-position and a V-displacement whose sum is a V-position
(`0.1.1~3.1~`, from 1.1 for 0.0.0.1, ends at 1.1.0.1 and is refused).  A
span whose end needs more than `NPLACES` digits (`NWIDEPLACES` with a
digit of 2^32 or more) is a tumbler overflow (code 2).

**OPEN and CLOSE.**  OPEN takes a document, a type (0 NOBERTREQUIRED:
nothing is recorded, 1 READBERT, 2 WRITEBERT) and a mode (1 BERTMODEONLY,
2 BERTMODECOPYIF, 3 BERTMODECOPY), the mode sent and checked for every
type though type 0 does not use it (`openarg()`, `src/task.c`); one out of
range is bad input (code 1).  The address must have an orgl in the
granfilade (a document, or an account or node, which have one too), or
OPEN fails with code 4.  With BERTMODEONLY, an open that could only be
granted by making a new version -- the document is open for writing on
another connection, or open here in the other type, or writing is asked
for another account's document -- fails with code 5.  The copying modes
make a version, which can fail as CREATENEWVERSION does (code 2).
CLOSE takes a document (code 1 without one) that the connection has
open, or fails with code 5.  Every failure of OPEN and CLOSE comes
before they change anything.

**Limits of the format.**  Numbers are bounded by `XU_INT_MAX`, which
every value the backend stores can hold (humbers are 64 bits,
`docs/storage.md` 2.4).  A text item is bounded only by its request
(`MAXREQUESTSIZE`, 10 MiB less the request's other arguments; one longer than the rest of its request is bad
input, code 1); retrieved text has no limit (`docs/storage.md` 2.12).
There are no request ids: replies
come in the order of the requests, one request at a time per connection.

**The requests** (`headers/requests.h`; names, mnemonics, summaries, the
shapes of their arguments and replies and which front ends have them in
`requestinfo[]`, `src/requestinfo.c`): the editing and
retrieval requests, listed with their arguments, replies and an example
each in `docs/operations.md`.  Every other number is answered with code 6, a
request that is not a number and the empty request `0:` with code 1.  The
debugging requests
(SETDEBUG 15, SHOWENFILADES 17, EXAMINE 20, DUMPGRANFWIDS 23, IOINFO 25,
SETMAXIMUMSETUPSIZE 32) prompt for and read their answers on xumain's
terminal, so only xumain has them (`src/xumain.c`); over FEBE they are
unknown requests (code 6).  `?` or `help` at xumain's prompt lists the
requests it has (`src/get2.c`), from the same table.

**Imports.**  IMPORT (39) inserts a file into a document open for
writing, at a V-address, and replies with the bytes imported;
IMPORTDOCUMENT (40) makes a new document in the session's account
holding a file from V-position 1.1, and replies with the document and the
bytes.  The file is not sent: the request names it, a text item, in the
**import directory** (the setting `import.directory`), where the operator
or another program has put it.  Without that setting the requests are
refused (code 5).  The name must be a plain file name -- no `/`, not `.`
or `..` -- of a regular file, not a symbolic link (opened with
`O_NOFOLLOW`; `src/import.c`), so a client cannot make the backend read
anything else it can read: `enf.enf`, the segment files, the system's
files.  The file's bytes are stored in the request's read phase, so a
file that cannot be read, or a full disk, refuses the request and changes
nothing (`docs/storage.md` 2.12).  The daemon runs nothing else while it
copies a large file (or clones it: much faster where the file system
can): the other clients wait meanwhile.
`backend -i FILE` does an IMPORTDOCUMENT of any file the operator names
(through links too) outside a session, in the default account, prints
the new document and the bytes and exits (status 1, with the message, if
it fails); it is refused while another process has the store open
(`enf.enf` is locked: `docs/storage.md` section 2.3).

**Uploads.**  UPLOAD (41) and UPLOADDOCUMENT (42) are IMPORT and
IMPORTDOCUMENT with the text sent by the client instead of named: the
request's frame is `LENGTH/SIZE:`, the request's LENGTH bytes followed by
a **body** of SIZE bytes, the text -- any bytes, and any size up to the
setting `upload.max` (64 GiB; 0 refuses uploads), not bounded by
`MAXREQUESTSIZE`.  The frame reader (`framefeed()`) streams the body into
a staging file of the connection's, `enf.seg/upload.<connection>`, as it
arrives, never holding it in memory; the daemon serves its other clients
meanwhile, and the request runs once the body is whole.  It then takes
the staging file as an import takes its file (`docs/storage.md` 2.12):
appended to the active segment if smaller than `import.append_max`, else
renamed to be the file of segments of its own (no copy); one granfilade,
one POOM and one spanfilade entry.  UPLOAD replies with the bytes stored,
UPLOADDOCUMENT with the new document and the bytes.  A body over
`upload.max` is read and discarded as it arrives, and the request fails
(code 3; code 5 with uploads off); one that cannot be stored (a full disk)
fails it with code 3; UPLOAD without a body, or a body sent with any other
request, is refused (code 1).  A body a request does not take, or that
was arriving when its connection ended, is dropped with its staging file;
one left by a crash is removed when the store is opened (by a new process:
a restart after an internal error, section 3, keeps the connections'
uploads).  An upload, like
an import, is logged by the stream address and length of its bytes, which
are in the segment files and synced before the record is written; the
replay takes them where they are (`docs/storage.md` 2.13).

## 2. The front ends and the request cycle

| Program | Main | Talks over | Account |
|---|---|---|---|
| `backend` | `be.c` | stdin / stdout | the default account |
| `backenddaemon` | `bed.c`, `socketbe.c` | TCP on `daemon.bind` (loopback by default) and `daemon.port`, and a Unix-domain socket (`daemon.socket`) if set; a `poll()` loop, many clients | named by the client's login (its first request, XACCOUNT) |
| `xumain` | `xumain.c` | a terminal, prompts (`get1.c`, `get2.c`, `put.c`) | the default account |
| `engine_test` | `tests/unit/engine_test.c` | a temporary file (the `febe` cases) | the default account |

`xufe` (`src/xufe.c`, `docs/xufe.md`) is not a front end of the engine but
a client of the protocol, for trying requests by hand: it starts `backend`
on pipes or connects to `backenddaemon` and logs in, and sends requests
typed in a human notation, showing the framed request and reply and the
reply decoded.  It links no engine code: the protocol through
`src/febeclient.c`, the requests' names and shapes from
`src/requestinfo.c`.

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
   an in-memory stream (`open_memstream()`), not the client -- or refuses
   the request when its `get*()` function rejects the arguments
   (`xu_refuse()`, code 1 or 2), or fails it with `xu_fail()` when one of
   the checks before its first change fails (section 3);
3. if the request changed anything, it is made durable: appended to the
   request log, `enf.log`, which is synced (one full sync; in the daemon
   one for a round of requests, group commit), or
   checkpointed instead when a checkpoint is due (`docs/storage.md` 2.10,
   2.13).  The record is the request's bytes as the client framed them,
   with the connection's account and base address (and for an import or
   upload, whose bytes are not in the request, where its bytes are in the
   segments), so that replaying it after a crash does what the request
   did;
4. the reply is written to the client stream, framed: the handler's, or
   the failure reply instead when the handler refused the request or
   `xu_fail()` was called in its read phase (section 3).  So a reply means
   the change is durable, and a request that failed leaves no partial
   reply.  Every failure is also logged to stderr (`backenderror`).  The
   `-l` transcript records the replies sent;
5. the orgls the request pinned are released and crum memory is reaped
   to the budget (with a checkpoint first if modified crums, which the
   reaper cannot free, keep it over the budget).  Under `CHECK_ALLOC` it then checks that no crum is left
   reserved and no context alive.

QUIT is answered like any request; the front end then checkpoints what
the request log holds, closes the store and
exits (`backend`, xumain) or drops the client (the daemon).  xumain's
handlers prompt for their arguments on its terminal, so in xumain
(`task.interactive`) they write to it as they run, unframed, and a failure
prints a line with the code, its name and the message (`? 7 (failed):
RETRIEVEV failed`) after whatever they printed.  Its I-address prompts take
relative addresses too (`+.0.1`), relative to the default account at
first, as in `backend`; its prompts check the argument kinds as FEBE does
(section 1).

**The daemon** (`bed.c`, `socketbe.c`) is one thread running a `poll()`
loop over the signal pipe, the listening sockets and the client
connections, none of it blocking.  Each client connection is a
`typeconnection` (`headers/connection.h`), allocated when it is accepted
and freed when it closes, never moved meanwhile.  It owns a task of its
own, which is its session: the account, the base address, whether it has
logged in (`loginrequired`), its id, `task.connection`, numbered from 1
and never shared by two open connections (`backend` and xumain have the
one session, 0), and the request being read.  The engine sees the
connection only through the task it is handed: the open documents (bert,
`bert.c`) are keyed by the id, and the request log records it.

Each pass of the loop:

1. **accepts** the connections waiting (the listening sockets are in the
   `poll()` set, so a new connection is answered at once);
2. **reads** what has arrived on each connection into its input buffer
   (64 KiB) and parses it as it comes (`connread()`, `connparse()`):
   first the handshake (section 1), then request frames, whose bodies go
   straight into the task's request buffer (`framefeed()`).  A request runs
   only once its whole frame is there; the bytes after it (requests sent
   together) wait in the input buffer, which is not read further while it
   is full.  A request buffer larger than 1 MiB is freed after its
   request;
3. **runs a round**: at most one request per connection that has a whole
   one, taking the connections in turn from a starting point that moves
   on each round (`runround()`, `serve()`).  A request runs as in the
   other front ends (`dorequest()`), its reply collected in memory and
   appended to the connection's output buffer.  A client with more than
   1 MiB of replies unwritten runs no more requests until it has read
   them, so a client that does not read holds up only itself;
4. **syncs the request log once** for the round's changing requests,
   whose records were appended unsynced (**group commit**,
   `reqlogsync()`; `docs/storage.md` 2.13): no reply is sent before what
   it reports is durable;
5. **writes** each connection's output as far as its socket takes it
   (`connwrite()`), the rest when it is writable again.
6. **copies a step of a backup**, if one is being made (SIGUSR1:
   about `backup.step_bytes` bytes, `backupstep()`; `docs/storage.md`
   2.14); while a backup runs, `poll()` does not wait, so the backup goes
   on between rounds and the clients are served between its steps.

So nothing one client does -- sending part of a request, a byte at a
time, connecting and saying nothing, not reading -- holds up the others.
A local import that has to copy its file (IMPORT, IMPORTDOCUMENT,
section 1, Imports) does it within its request, and the other clients
wait meanwhile.

A new connection's first request is its login, an XACCOUNT of an account
that exists, answered like any request (`34~`); nothing proves that the
client may use that account (section 2, Access).  Until it succeeds
`loginrequired` is set and `validrequest()` refuses any other request
with code 5; a refused login (code 1 for an account that does not parse
or is not an account, 4 for one that does not exist, 5 for another
request) gets its failure reply and the connection is closed once it has
been written.  A connection that has
not completed its handshake and login within `daemon.login_timeout`
seconds (30; 0 for no limit) is closed; a logged-in connection may stay
idle indefinitely.  At most `daemon.max_clients` connections (256) are
served at once: one more is accepted and closed at once.  The daemon
raises its soft limit on open descriptors to fit.

A connection ends with QUIT (after its reply is written), at the end of
its input (after the whole requests it sent are answered; a request left
incomplete is dropped, nothing having changed for it), with a framing
error (no reply: the stream can no longer be followed) or with an output
error (a client gone, EPIPE: its unwritten replies are dropped; what they
answer is durable).  Its opens are closed then; the other connections'
are untouched.  The `-l` transcript records each request as it runs,
labelled with its connection's id, and the replies.

**Signals.**  The handlers only record the signal and write a byte to a
pipe (a self-pipe) that is in the loop's `poll()`; the loop acts on it
between requests, so nothing is half done and every answered request is
in the log.

| Signal | The daemon |
|---|---|
| SIGINT | a clean stop: it closes its listening sockets (new connections are refused; the Unix-domain socket's file is removed) and the connections that are between requests or not logged in; a connection with a request in progress -- partly sent, or whole and waiting -- has it run and answered, and is closed once the reply is written.  When none is left it checkpoints, closes `enf.enf` and exits with status 0 |
| a second SIGINT, SIGTERM | stops at once: requests partly sent are dropped (nothing has changed for them), replies already made get one attempt to be written without waiting; it checkpoints, closes every connection (its client sees the end of the stream), closes `enf.enf` and exits with status 0 |
| SIGHUP | checkpoints and carries on |
| SIGTSTP | checkpoints, then suspends itself (the default action) until SIGCONT |
| SIGUSR1 | starts a backup into `backup.directory` (a new directory named by the time in UTC and the checkpoint, linking the sealed segment files of the earlier backup there of the same store with the latest checkpoint; `docs/storage.md` 2.14), copied in steps between rounds of requests; ignored, with a message, without `backup.directory` or while a backup runs.  A stop (SIGINT, SIGTERM) or a restart in-process abandons a backup, removing its partial copy |
| SIGPIPE, SIGXCPU | ignored: a client gone while its reply is written is an output error, and drops only that client |

Each is logged to `backenderror`.  Other signals have their default
action (SIGKILL, or a crash: the next start replays the log,
`docs/storage.md` 2.13).

The daemon checkpoints the logged requests once none has come for
`log.checkpoint_idle` seconds, and when its last client has gone;
`backend` checkpoints them when its input has been silent that long (it
looks without blocking first, so that a request already in its input
buffer is not kept waiting), at QUIT and at the end of its input.

**Access.**  The daemon listens on TCP at `daemon.bind`, a numeric IPv4
or IPv6 address (`127.0.0.1` by default: this machine only; `0.0.0.0` or
`::` for every interface, `::` IPv6 only), port `daemon.port` (55146);
and, if `daemon.socket` names a path, on a Unix-domain socket there
(relative to the store directory), whose file has the permissions
`daemon.socket_mode` (octal, `"0600"` by default: only the daemon's
user may connect; `"0660"` its group too).  Either may be turned off
(`daemon.bind = ""`, or no `daemon.socket`), not both.  It prints
`accepting connections (the store's default account is 1.1.0.1)` to
`backenderror` once it listens.  A socket
file left by a daemon that did not stop cleanly is removed at the next
start; a file there that is not a socket, or a socket another program
listens on, stops the daemon at start (exit status 1).  The file is made
with its permissions (no moment with looser ones) and removed at a clean
stop, if it is still the daemon's.  There is no authentication: whoever
can connect can log in as any account (a note in `docs/KNOWN_BUGS.md`;
TODO 54) -- with the defaults, anyone with an account on the machine
(over TCP on the loopback interface).  To restrict the daemon to some
users, turn TCP off and give the socket a mode (and a directory) that
admits only them.

The TCP listener has `SO_REUSEADDR`, so a daemon restarted -- after a
crash, or soon after a clean stop -- binds its port although the
connections it closed are still in TIME_WAIT.

The protocol tests (`tests/protocol/README.md`) run sessions of requests
and replies against `backend` and `backenddaemon`, with a small FEBE client
(`src/febeclient.c`, no engine code; xufe uses it too).

## 3. Errors

A request either succeeds or fails before it has changed anything; a
failure after its first change is an internal error, after which the
backend restarts in-process (below) or, failing that, aborts.

Every request has two phases (`headers/xuerror.h`): its read phase, in
which it parses its arguments and checks everything it can fail on --
argument kinds, the documents, links and accounts it needs (that they
exist, `requireorgl()` in `src/granf1.c`, and that the connection has them
open as needed), the room its new addresses and V-positions need -- and
its change phase, from just before its first change.  Each handler
(`src/fns.c`) calls `xu_readphase()` at its start, and the code that
makes the first change calls `xu_changephase()`: `createorglgr()` and
`inserttextgr()` (`src/granf2.c`) once a new address is known,
`docopy()`, `dorearrange()` and `dodeletevspan()` (`src/do1.c`) before
they change the document, `doopen()` and `doclose()` (`src/bert.c`)
before they change bert.  XACCOUNT, BASE and QUIT change only the
session, and are in their read phase throughout.

Every failure reaches the client as a failure reply, `?CODE~MESSAGE`
(section 1), with the code and message of one of:

* `xu_refuse(code, ...)`: a handler whose `get*()` function rejects the
  arguments refuses the request (code 1, or 2 for a span or a relative
  address that overflows); `getrequest()` refuses a request it rejects
  (code 1, 5 or 6).  It returns: the `get*()` function returns FALSE,
  the handler goes on to its end, and `dorequest()` sends the failure
  reply instead of whatever the handler wrote.  The first refusal of a
  request counts.  A refusal comes before any change; a refused request
  that has changed something is an internal error (it would be answered
  as failed, and not logged).
* `xu_fail(code, ...)` in a request's read phase -- every other failure
  a client can cause (the codes in section 1) -- jumps back to
  `dorequest()`, which drops the handler's reply and answers with the
  failure reply.  The backend goes on.  Before that, `dorequest()` frees
  what the request was using when it was jumped out of: the crums it had
  reserved (`unreserveall()`: none is reserved between requests), its
  contexts (`contextfreeall()`: every context is on a live list in
  `src/context.c`), a node's slab (`slabclose()`); the read phase changes
  nothing persistent, which `dorequest()` checks (`xu_requestchanged()`,
  an internal error if not).  A node is read from disk whole or not at
  all: `slabopen()` checks `memory.crum_max` once for all of it.

A `do*()` function that returns FALSE once its arguments are parsed is an
internal error (`failed()`, `src/fns.c`), as are `xu_fail()` in the change
phase, `gerror()` and a failed `assert()`.  So are an exhausted limit
found only while changing -- `memory.crum_max` reached, a crum too big for
a node (`docs/storage.md` 2.4) -- and corrupt or inconsistent `enf.enf`
data: the store in memory cannot be trusted.

**Restarts.**  In `backend` and `backenddaemon` an internal error in a
request -- `gerror()` or `xu_fail()` (`xu_internalerror()`,
`src/xuerror.c`) -- jumps back to `dorequest()`, which restarts the
engine in the same process (`enginerestart()`, `src/entexit.c`): all it
has in memory (`xu`, `headers/engine.h`) is discarded -- every crum freed
by the ring of all crums, not by the trees, which may be half changed --
and the store is opened again as after a crash: the last checkpoint,
read through the descriptor that holds the `enf.enf` lock, the segments
cut to their committed lengths, the request log replayed
(`docs/storage.md` 2.13).  The log holds every request answered since
the checkpoint, the round's records not yet synced among them (group
commit); never the failing one, unless it was being made durable.  Then
the request is answered:

* with code 7, `internal error: MESSAGE`, if its change did not reach
  the store; its connection's opens are dropped (the request may have
  been changing them), and its session goes on;
* with its own reply, if its change was durable before the error -- its
  record appended to the log, or its checkpoint's slot written -- since
  the reopened store holds it;
* not again, if it had been answered (an error in the reaper after the
  reply).

The other connections keep their sessions, their opens, their requests
in progress and their uploads arriving; their requests in the same round
run after the restart.  Each restart is logged to `backenderror`
(`internal error in request N: restarting the engine`) and counted in
the stats (`restarts`).  More than `restart.max` restarts (5) within
`restart.window` seconds (60) mean a fault that keeps coming back: the
next internal error aborts.  `restart.max = 0` turns restarts off.

The process aborts, as without restarts, on a failed `assert()` (and on
signals such as SIGSEGV, and sanitizer reports), on an internal error in
xumain (whose handlers prompt on its terminal), in `backend -i`, outside
a request (a checkpoint when idle, the log's sync after a round), while
the store is opened or the log replayed, and during a restart.  The next
start then opens the last checkpoint and replays the log, which holds
every request answered since -- never the one that aborted, so the
replay cannot abort on it again.  The daemon drops a client when
writing its reply fails; the request's change is durable by then.  The
debug assertions on tumbler kinds (`CHECK_TUMBLER`, `CHECK_ENF`;
`docs/tumblers.md` section 7.3) are not reachable from a client: the
argument checks (section 1) refuse what would fail them.
