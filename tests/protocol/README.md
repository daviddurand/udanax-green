# Protocol tests

Sessions of FEBE requests and replies (`docs/protocol.md`) run against
the real programs: `backend` over pipes and `backenddaemon` over TCP,
with several clients at once, servers killed and restarted.  They test
what the unit tests, which run the engine in-process, cannot: the
handshake, framing and failure replies on the wire, the daemon's login
and its handling of several clients, the request log across real
crashes, and the daemon's stalls (partial requests, silent connections, clients that do not read).

| File | Covers |
|------|--------|
| `protocol_test.c` | the driver: reads a data file, runs its sessions against the servers they name, reports as the unit-test drivers do, with the FEBE client `src/febeclient.c` (connect over TCP or start `backend` on pipes, the handshake, framed requests, raw bytes, framed replies, each read and write with a time limit; no engine code, and xufe links it too) |
| `data/editing.txt` | insert, retrieve, rearrange, delete, copy, the base address, 8-bit text, a 1 MiB text; what survives a QUIT and a kill |
| `data/links-versions.txt` | links (made, followed, found, their end sets), versions and the open modes that make them, accounts |
| `data/failures.txt` | the handshake (protocol 1 refused), framing (the empty request, newlines between requests, bytes a handler does not read, a request without a length), a failure reply of each kind, tumbler overflow |
| `data/daemon.txt` | the daemon's login (and refused logins), clients that go away during the handshake, the login or before their reply, descriptors above 32, the base address per connection, two clients on one store, a connection keeping its opens when another leaves, a restart on the same port, the handshake's account and the logins in a store made with another node (`store.node`) |
| `data/daemon-hangs.txt` | the daemon's event loop: no hang on a partial request, a connection that sends no handshake, requests sent together or a client that does not read (each once a hang); a request a byte at a time, pipelined requests, 26 clients at once, a client leaving during a large reply, the login timeout, the client limit |
| `data/reqlog.txt` | the request log with syncs: a server killed after its replies replays the log; checkpoints when idle, at QUIT and when the daemon's last client has gone |
| `data/signals.txt` | the daemon's signals: SIGINT drains (idle connections closed, requests in progress finished, then checkpoint and exit; a second SIGINT, or SIGTERM, stops at once and drops half-sent requests), SIGHUP checkpoints, SIGTSTP checkpoints and suspends it; a client that leaves without QUIT |
| `data/uploads.txt` | streamed uploads (UPLOAD, UPLOADDOCUMENT): small and segment-sized bodies, a body over MAXREQUESTSIZE, the log replayed after one, other clients served while a body arrives, a client or the server ending in the middle of one, the failures, pipelining |
| `data/group-commit.txt` | the daemon's group commit: a round of requests from several clients appended to the log and synced once, replies written after the sync; one request per connection per round; replies in order; a crash between the appends and the sync (no reply sent, the requests replayed); a checkpoint inside a round |
| `data/access.txt` | who can reach the daemon: the default loopback bind and the refusal of other addresses, `daemon.bind` 0.0.0.0 and ::1, the Unix-domain socket (alone, with TCP, its mode, a stale socket file removed, a file or a live socket in its place refused at start), the login of an account that does not exist.  What another user could do is not tested (that needs a second user or machine) |
| `data/restart.txt` | restarts in-process after an internal error (`test.internal_error`): the failing request answered with code 7, the other connections, their opens and edits carrying on, the failing connection's opens dropped, `backend`'s session going on, an upload arriving meanwhile completed, the daemon stopping after `restart.max` restarts |
| `data/recover.txt` | kill and recover: the server killed at every point of a scripted session, restarted, and the state checked |
| `data/backup.txt` | the daemon's backups (SIGUSR1, `backup.directory`, `backup.step_bytes`): ignored without a directory or while one is being made, a backup that verifies and that a daemon started on a copy reads back (not the changes after its checkpoint), other clients served while 96 MiB are copied, a second backup linking the first's sealed segment files, a stale `.partial` removed, a missing directory, and SIGINT or SIGTERM during a backup (abandoned, nothing left) |

`make check` builds `protocol_test` into the build directory and runs
each data file as a job of its own, concurrently with the unit tests
(`tests/parallel.sh`).  By hand:

    build/w64-anative-dall-call/protocol_test build/w64-anative-dall-call tests/protocol/data/editing.txt

Each session runs, once per server it names, in a fresh temporary
directory (`XU_PROTO_KEEP=1` keeps them and prints their names), with
its own servers, which are killed at its end.  A daemon listens on a
port the kernel picks as free (bind to port 0), passed as `-o
daemon.port=N`; if another program takes it first the daemon fails to
bind and the next one is tried, so concurrent runs do not collide.

## Data file format

As in the unit tests (`tests/unit/README.md`): one step per line, `#`
starts a comment (at the start of a token), tokens are separated by
blanks.

    session NAME SERVERS [OPTION]...
        [PREFIX]... [CLIENT] STEP ARGUMENTS...
        ...
    end

SERVERS is `backend`, `daemon` or `both` (the session runs once against
each).  OPTIONs: `timeout=S`, the time limit of every read and write, in
seconds (default 10; only a failing step waits that long); `fds=N`, the
daemon inherits N open descriptors, so that its own are above N;
`nostart`, the daemon is not started with the session (`restart` or
`startfails` starts it); `needs=ipv6`, the session is reported SKIP (not
FAIL) on a machine that cannot bind `::1`; and settings, `KEY=VALUE`, passed to the server as `-o KEY=VALUE`
(`log.checkpoint_idle=1`).

A CLIENT is a capital letter, `A` to `Z` (default `A`): a connection to
the daemon, or, against `backend`, the backend that client started (so
a session for both servers has one client at a time).  The steps:

| Step | What it does |
|------|--------------|
| `open [ACCOUNT]` | connect (start a backend), do the handshake and log in: XACCOUNT of ACCOUNT, by default the account the handshake's answer names (`0.1.1.0.1` unless the session sets `store.node`), answered `34~` |
| `connect` | connect (start a backend), nothing sent |
| `handshake [ACCOUNT]` | send a line, a newline and `P2~`; expect `\nP2~` and an account (with ACCOUNT, that one: `0.1.7.0.1`) |
| `req REQUEST REPLY` | send REQUEST framed, read one framed reply and match it |
| `send REQUEST` | send REQUEST framed, read nothing |
| `expect REPLY` | read one framed reply and match it |
| `raw BYTES` | send BYTES as they are (no frame) |
| `read BYTES` | read exactly BYTES, unframed |
| `refused` | a connection attempt to the daemon fails (nothing listens: after SIGINT) |
| `silent S` | nothing arrives for S seconds (and the connection stays open) |
| `eof` | the server closes the connection, sending nothing more |
| `close` | close the connection (and wait for its backend to exit) |
| `exit [STATUS]` | close the connection; its backend must exit with STATUS (default 0) |
| `kill` | SIGKILL the servers: the daemon, or every backend of the session |
| `via tcp [ADDR]` | (daemon) how the later `open`, `connect` and `refused` steps reach the daemon: TCP to ADDR, a numeric IPv4 or IPv6 address (default `127.0.0.1`, also at the start of each session), or `external`, a non-loopback IPv4 address of this machine (found with `getifaddrs()`; with none, the rest of the session is SKIPped) |
| `via socket` | (daemon) the same, over the Unix-domain socket named by the session's `daemon.socket=` setting (relative to the session's directory) |
| `startfails TEXT...` | start the daemon (not running) with the session's settings: it must exit by itself with status 1 within the step's time limit, without saying "accepting connections", and `backenderror` must contain TEXT (the words joined by blanks) |
| `listen PATH` | the driver itself listens on a Unix-domain socket at PATH, until the session ends: another program that listens on it |
| `socketfile PATH MODE` | PATH is a socket with permission bits MODE (octal, `0600`); `-` instead of MODE: PATH does not exist.  Polled up to the step's time limit |
| `restart [sameport]` | start the daemon again unless it is running, on a new port (or on its port again); nothing for `backend`, whose next client starts one |
| `alive` | the daemon (or client A's backend) is still running |
| `signal SIG` | send SIG (`INT`, `TERM`, `HUP`, `TSTP`, `CONT`, ...) to the daemon, or to client A's backend |
| `exited [STATUS]` | the daemon ends by itself, within the step's time limit, with STATUS (default 0), not killed by a signal; its connections are dropped, and `restart` starts it again |
| `suspended` | the daemon is stopped (after SIGTSTP), within the step's time limit |
| `pause S` | wait S seconds |
| `filesize FILE N` | FILE (in the session's directory) has N bytes; `>N`, `<N`; `-` absent.  Polled until it holds, up to the step's time limit |
| `stats KEY SPEC` | the `# summary` line of the stats file (the session's `stats.file=NAME` setting; written by the daemon at a clean exit, so after `exited`) has KEY=value with value SPEC: `=N`, `<N` or `>N` (`stats logsyncs =1`) |
| `errlog TEXT...` | `backenderror` contains TEXT (the words joined by blanks).  Polled until it holds, up to the step's time limit |
| `noerrlog TEXT...` | `backenderror` does not contain TEXT (not polled) |
| `verify DIR[@N] [bad]` | `backend -V` on the backup DIR, or the Nth (1 is the oldest) complete backup of the directory DIR: it must say OK (exit 0), or with `bad` BAD (exit 1) |
| `cd DIR[@N]` | the later steps, and a daemon started by `restart`, work in DIR (a backup, or a copy of one, which the daemon changes), or in the Nth backup of DIR; `cd ..` goes back |
| `copy DIR[@N] DST` | `cp -R` of a backup (or directory) to DST, so that a daemon can run on it and the backup stay as it was |
| `backups DIR N`, `partials DIR N` | DIR holds N complete backups / N partial copies (names ending in `.partial`) |
| `mkfile PATH` | a small file, its directories made as need be |

Requests and replies are written unframed, the client adding and
removing the `LENGTH:`, with escapes for the bytes a token cannot hold:
`\s` a blank, `\n`, `\t`, `\\`, `\xHH` any byte, `\{N*C}` N copies of the
character C (`t1048576~\{1048576*z}`), and in replies `\*` and `\_`.  A
REPLY matches exactly; a trailing `*` matches any reply that starts with
what is before it (`?5~not\spermitted:*`), and `_` alone any reply.
Addresses are those of the protocol, `0.1.1.0.1.0.1~`, or relative to
the session's base address, `+.0.1~`.

Step prefixes, as in the unit tests: `xfail REF` (a known bug, REF its
note in `docs/KNOWN_BUGS.md`, `file:line`, or `NEW-file.c:function`),
`w32`/`w64`, `a32`/`a64`, `pN` (run only in that configuration), and
`timeout=S`, this step's time limit (`xfail ... timeout=1` for a step
that a hang stops: it fails in a second, and passes -- an XPASS -- once
the hang is fixed).  A `pN` (or `wN`, `aN`) before `session` applies to
the whole session.

**Kill and recover** blocks check that a crash loses no answered request
and leaves nothing half-done:

    recover NAME SERVERS [OPTION]...
        step REQUEST
        upload REQUEST BODY
        ...
        probe REQUEST
        ...
    end

An `upload` step is a request with a body (UPLOAD 41, UPLOADDOCUMENT 42);
REQUEST and BODY are tokens as in `raw`, and the step sends
`LENGTH/SIZE:` (REQUEST's and BODY's lengths), the request and the body in
one write.  Its reply, and the kills during it, are those of a `step`.
The steps are run in order on one client; the probes are read-only
requests that show the state (opening documents for reading, retrieving
them).  First, for every k from 0 to the number of steps, a reference run:
k steps, QUIT, and the probes on a fresh connection (to a new backend, or
the same daemon); the steps' replies are recorded.  Then for every k: k
steps (their replies must be the recorded ones), SIGKILL, restart, the
probes -- which must give the reference after k steps; and k steps, step
k + 1 sent, SIGKILL at a random moment within the longest time step
k + 1 took in the reference runs, restart, the probes -- the reference
after k or k + 1 steps.  Each kill point is a case.  The seed of the
random moments is printed (`XU_PROTO_SEED=N` repeats them), and for each
block how many of the kills during a change found it done.

## How cases run and are reported

Every step is a case, run once per server, and reported as in the unit
tests: nothing for a pass; `FAIL` (with the reason and the end of the
server's `backenderror`), `XFAIL`, `XPASS` or `SKIP`, each with the
server, e.g.

    tests/protocol/data/daemon-hangs.txt:13: XFAIL (daemon) [src/bed.c:165]: ...
        -> no reply: timed out

A failed step (an `XFAIL` too) stops its session for that server: the
connections' state is unknown, so the steps after it are `SKIP`ped.
The summary line and the exit status (0, 1 only expected failures, 2
something unexpected) are those of the unit-test drivers.
