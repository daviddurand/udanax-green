# Udanax Green (Xanadu) backend

The Udanax Green hypertext backend (1979–1999, Udanax.com; released under the
Udanax Open-Source License, i.e. the X11 license), ported from K&R C to C17
with a GNU Make build.

## Status of this code base

This repository is all of the Udanax Green code that exists: there are no
other front ends, clients or deployed back ends that depend on it.  The
FEBE protocol, the `backenddaemon` login sequence, the `enf.enf` disk
format and every other interface can therefore be changed freely -- no
compatibility with the original behaviour needs to be preserved.

## Building

Requires GNU Make, a C17 compiler (clang or gcc) and, for `xufe`, libedit
(part of macOS; `libedit-dev` on Debian and Ubuntu).  `INSTALL.md` takes
a new machine from the prerequisites to a running local server.

    make                 # build all programs (64-bit INT and digits, native pointers)
    make check           # build, then run the smoke, unit and protocol tests
    make unit            # build and run only the unit tests (tests/unit/)
    make sanitize        # 'make check' built with -fsanitize=address,undefined
    make check-all       # check, WORD_BITS=32 check, check at 1 KB and 8 KB blocks, sanitize and analyze, at the same time
    make analyze         # clang's static analyzer over src/ and the tests' C sources
    make coverage        # the unit tests with clang's source coverage: report for src/
    make tumbler-bench   # micro-benchmark of tumbler forms (tests/bench/, docs/design/tumblers.md)
    make WORD_BITS=32    # the small build: 32-bit INT and digits
    make PLACES=16       # tumblers of 16 digits (even, 12 to 32; default 20)
    make BLOCKSIZE=4096  # 4 KB disk blocks (1024, 2048, 4096 or 8192; default 2048)
    make check-linux     # gcc + all tests in a native Linux container (Docker)
    make check32         # the same with 32-bit addresses (i386, emulated: slow)
    make check-be        # the same on a big-endian host (s390x, emulated: slow)
    make large           # the large-scale tests: GiB imports and uploads, many documents (minutes)
    make large-linux     # the same, small tier, with gcc in the Linux container (Docker)
    make ADDRESS_BITS=32 # add -m32 (needs a platform that can link 32-bit)
    make compdb          # write compile_commands.json for clangd / clang tools
    make DEBUG=all CHECK=all     # with all debugging output and checks (as the tests)
    make DEBUG=disk,enf          # debugging output for some areas only
    make clean-config    # remove this configuration's build directory only
    make clean           # remove build/ (every configuration)
    make distclean       # also compile_commands.json and clangd's .cache/

Each configuration builds into its own directory,
`build/w<WORD_BITS>-a<ADDRESS_BITS|native>/` (with `-p<PLACES>` unless
`PLACES` is 20, `-b<BLOCKSIZE>` unless `BLOCKSIZE` is 2048, a `-san` suffix for `SANITIZE=1`, which `make sanitize` sets, `-cov` for `COVERAGE=1`, which `make coverage` sets, and `-d<DEBUG>-c<CHECK>` unless
both are `none`), so they can coexist.  A directory's objects are rebuilt
when its compiler or flags change (`OPTFLAGS`, `CPPFLAGS`); `make -s
build-dir` prints the configuration's directory.

### Debugging output and consistency checks

`headers/debug.h` has a compile-time switch per functional area (`tumbler`,
`alloc`, `disk`, `enf`, `granf`, `spanf`, `links`, `bert`, `febe`):
`DEBUG_<AREA>` for diagnostic output and `CHECK_<AREA>` for expensive
consistency checks.  The Makefile's `DEBUG` and `CHECK` variables (`all`,
`none` or a comma-separated list of areas) set them; both default to
`none`, so that a plain `make` builds a quiet, fast backend (`CHECK=enf`
makes production-size sessions 13 to 50 times slower: `docs/tumblers.md`
section 7).  `make check`, `make unit`, `make sanitize` and `make
coverage` always test with everything on (`DEBUG=all CHECK=all`, in
`build/w<WORD_BITS>-a<ADDR>-dall-call/`); `make check` also builds the
default configuration and checks that it is the quiet one.  `make compdb`
uses `DEBUG=all CHECK=all`, so that clangd sees the conditional code.
Cheap invariants use plain `assert()`, on in every build (no
`-DNDEBUG`); the optimization level is `-O1 -g` (`OPTFLAGS`) for every
build.

### Test results

Success means **no bugs detected**: `make check` and `make unit` fail if any
test fails, including the unit-test cases marked `xfail` that demonstrate
known, not yet fixed bugs.  The output says whether the failures were all
expected (`XFAIL`, known bugs) or include unexpected ones (`FAIL`, `XPASS`);
see `tests/unit/README.md`.  To accept the known bugs and fail only on
unexpected results, add `KNOWN_BUGS_OK=1`:

    make check KNOWN_BUGS_OK=1
    make check32 KNOWN_BUGS_OK=1     # passed through to the container

### Word and address sizes

`headers/config.h` controls the sizes that matter to this code:

* **Word size** (`XU_WORD_BITS`, set by `WORD_BITS=64|32`, default 64): the
  width of `INT`/`UINT`, the engine's general integer type (counts, disk block
  numbers, tumbler digits).  64 is the ordinary build: digits, widths and
  block numbers up to 2^63 - 1.  32 is the small build: 32-bit `INT`, with
  the limits of 2^31 - 1; its tumblers, and so its crum memory, are the
  ordinary build's (docs/storage.md sections 2.1 and 2.11).  Format strings for `INT` use the `XU_PRId`, `XU_PRIu` and
  `XU_PRIx` macros.
* **Tumbler places** (`XU_TUMBLER_PLACES`, set by `PLACES=12..32`, an even
  number, default 20): `NPLACES`, the number of digits a tumbler holds
  inline, 32 bits each -- or half as many of 64 bits in a tumbler with a
  digit of 2^32 or more (`docs/tumblers.md` section 1); longer addresses are
  an overflow error.  The original was 11, which a link in a version of a
  version already exceeds.  `enf.enf` files are not portable between
  values.  Unit-test cases for a particular value carry a `pN` prefix
  (`tests/unit/README.md`).
* **Block size** (`XU_BLOCKSIZE`, `headers/diskformat.h`, set by
  `BLOCKSIZE=1024|2048|4096|8192`, default 2048): the size of a disk
  block of `enf.enf`, which holds one node of an enfilade, and so also
  sets the fan-out (text is not in the nodes: docs/storage.md section
  2.12).  A store keeps the size it was made with; a build of another
  size refuses it.  The tests pass at every size, and `make check-all`
  runs them at 1 KB and 8 KB as well as the default (docs/storage.md
  section 2.1 says why the range stops there).
* **Address size** (`XU_ADDRESS_BITS`): detected from the compiler target;
  `ADDRESS_BITS=32|64` adds `-m32`/`-m64`.  Current macOS SDKs cannot link
  32-bit programs, so 32-bit-address builds must be done elsewhere (e.g. an
  i386 Linux container).

The disk file (`enf.enf`) is the same on every host: the checkpoint slots
and the space-map blocks use fixed-width little-endian fields (64-bit for
block numbers), and everything else is stored in the "humber"
variable-length encoding, most significant byte first, which holds any
64-bit value in 1 to 9 bytes.  A file can be moved between big- and
little-endian machines, but not between builds with another block size,
number of tumbler places or word size: the ordinary build may store values
the small one cannot read, so the slot records the digit width.

`enf.enf` (format 13) starts with two checkpoint slots (blocks 0 and 1);
each records the apexes of the granfilade and spanfilade, the root of
the space map (which blocks are in use) and of the segment table, the
active segment's committed length, the last logged request it
includes, the store's random id and its node address, and carries a sequence number and
checksum, and opening the file uses the newer valid one.  Every other
block holds one node of an enfilade (the sons of one crum), a page of
the space map or of the segment table; a small document's or link's POOM
takes no block, being kept in its entry in the granfilade.  The content
-- the bytes of the text inserted, any bytes -- is not in `enf.enf` but in
segment files in the directory `enf.seg/` beside it, appended to as text
is inserted; a granfilade text crum holds where its bytes are (an
extent).  `enf.enf`, `enf.seg/` and `enf.log` are one store: copy or
move them together, while no program has it open (a store in use is
backed up with SIGUSR1 or `backend -b`).  Every request that changes something is made
durable before its reply is sent, by appending it -- the request as the
client sent it, with the account and base address it ran with -- to the
request log, `enf.log`, and syncing that (one `fsync()`; on macOS
`F_FULLFSYNC`, which also makes the drive flush its cache); an import or
an upload is logged by where its bytes are in the segment files, which
are synced first.  A checkpoint
comes every 10,000 such requests or 64 MiB of log, after 5 idle seconds,
at a clean exit, for a request over 1 MiB, and when
modified crums fill the crum budget: it writes the changed nodes and the
changed pages of the space map to new blocks (copy-on-write), then the
other slot, with a sync before and after; the blocks the old copies
used are freed once the new slot is durable, free blocks at the end
of the file are cut off, and the log starts afresh.  Opening the store
replays the requests in the log that the last checkpoint does not
include.  Nothing is written to `enf.enf` in the middle of a request, so
a crash, abort or internal error at any point loses at most the request in progress (no
reply has been sent for it), and the store opens to the last completed
one.  A file without a valid slot -- damaged, of the old
format, or made with another block size or `PLACES` -- is refused rather
than re-initialized; a new file is made only when `enf.enf` does not
exist.  One process at a time has a store open: `enf.enf` is locked
(`flock()`), and another program started on it exits with a message.  `docs/storage.md` describes the disk store and crum memory.

## Programs

| Program         | Main         | Front end                         | Talks over          |
|-----------------|--------------|-----------------------------------|---------------------|
| `backend`       | `be.c`       | `get1fe.c get2fe.c putfe.c` (FEBE)| stdin / stdout      |
| `backenddaemon` | `bed.c`, `socketbe.c` | FEBE                     | TCP on 127.0.0.1 port 55146 (`daemon.bind`, `daemon.port`), and a Unix-domain socket (`daemon.socket`); see Configuration |
| `xumain`        | `xumain.c`   | `get1.c get2.c put.c` (human-readable) | terminal       |
| `xufe`          | `xufe.c`     | a FEBE client (`febeclient.c`)    | starts `backend` on pipes, or connects to `backenddaemon` (TCP or its socket) |

`backend [-l LOGFILE]` and `backenddaemon [-l LOGFILE]`: `-l`
appends a transcript of the protocol traffic to LOGFILE (`fe:` sections are
what the front end sent, `be:` sections the replies; the daemon labels each
request with its connection's id).  `backend -i FILE` imports FILE into a
new document of the default account, prints the document and the number
of bytes, and exits (refused, like any second process, while another has
the store open).

`xumain` prompts for a request number, then for each argument in turn;
`?` or `help` at the prompt lists the requests it has, with a line on
what each does.  The end of its input is a QUIT.

`xufe` is an interactive client of the protocol, for trying requests by
hand and exploring a store: run in a store's directory it starts
`backend` there (`xufe -p PORT`, or `-s SOCKET`, connects to
`backenddaemon` instead and logs in); type a request by its mnemonic and its arguments in a
human notation (`ins +.0.1 1.1 "hello"`, `rv +.0.1:1.1+0.5`), or just
the request to be asked for each argument, and it shows the framed
request and reply and the reply decoded.  `help` lists the requests,
`help REQUEST` describes one; `docs/xufe.md` has the rest.

FEBE (protocol 2): after the handshake -- the front end sends a line,
newlines and `P2~`, the backend answers `\nP2~` and the store's default
account (`0.1.1.0.1~`) -- every request is sent as its
length in bytes, a colon and the request itself: `3:11~` creates a
document.  Newlines between requests are ignored.  The backend reads a whole
request before parsing it and discards whatever the request's handler does
not read, so a malformed request (or one with extra arguments) fails without
affecting the next.  A request without a length prefix, or longer than 10 MiB
(`MAXREQUESTSIZE` in `headers/common.h`), ends the connection.  Every
request gets exactly one reply, sent once the request is over (and its
change durable) and framed the same way: its results
(`17:11~0.1.1.0.1.0.1~`), or, if it failed, `?CODE~MESSAGE` -- a number
saying what kind of failure (1 bad input, 2 tumbler overflow, 3 limit,
4 not found, 5 not permitted, 6 unknown request; `docs/protocol.md`
section 1, each request's in `docs/operations.md`) and
a message for people, `BASIC: DETAILS` (`22:?6~unknown request: 99`;
a bad argument is named: `bad argument: text set, item 2: ...`).  A request that fails has
changed nothing: each checks everything before its first change.  The debugging requests
(SETDEBUG, SHOWENFILADES, ...) are xumain's only.  An I-address argument
(a document, link or account) may be given relative to the session's base
address: `+` and the digits to append, so that with the base 1.1.0.1 (the
account, where every session starts: the store's default account, NODE.0.1
under the node the store was made with, `store.node`, 1.1 by default)
`35~+.0.1~2~1~` opens 1.1.0.1.0.1;
BASE (`37~`) sets, clears or reports the base, and replies are always in
full.  Every tumbler argument must be of its kind (an I-address, an
account, a two-digit V-position to insert at, a span that ends at a point
of its space; `docs/tumblers.md` section 7.2), or the request fails with
code 1.  Text is 8-bit clean (any bytes, counted); the rest of the
syntax is ASCII, and a number above `XU_INT_MAX` is bad input (code 1).
In `backenddaemon` a connection's first request after the handshake is
its login, an XACCOUNT (`34~0.1.1.0.1~`, answered `34~`; a client that
has no account of its own logs in as the one the handshake named); anything else,
or an account that is refused or does not exist, gets a failure reply and
the connection is closed.  There is no authentication: the daemon listens
on the loopback interface by default, and optionally on a Unix-domain
socket whose permissions say who may connect.  The daemon is one thread, a `poll()` loop that serves many
clients at once (`daemon.max_clients`) without any of them holding up the
others: a request runs once it has arrived whole, and replies are written
as each client reads them.  It syncs the request log once per round of
requests (group commit), so many clients share each sync.  SIGINT stops it cleanly (the requests in
progress are finished, new ones refused, then a checkpoint); a second
SIGINT, or SIGTERM, stops it at once, between requests, with a
checkpoint; SIGHUP checkpoints and carries on, SIGTSTP (^Z)
checkpoints before it suspends, and SIGUSR1 makes a backup while it
serves its clients (`backup.directory`; `backend -b` backs up a store
not in use and `backend -V` verifies a backup: `docs/storage.md` 2.14).  A bug met by a request (an internal
error) does not end the session: `backend` and the daemon answer the
request with code 7, discard what they have in memory and open the store
again, keeping the connections (`docs/protocol.md` section 3).  IMPORT (39) and IMPORTDOCUMENT (40) take a whole file, named in
the import directory (`import.directory`, see Configuration; without it
they are refused), into a document open for writing or into a new one:
the file's bytes never pass through a request, so it is not bounded by
`MAXREQUESTSIZE` (`docs/protocol.md`, Imports).  UPLOAD (41) and
UPLOADDOCUMENT (42) do the same with a text the client sends after the
request (`LENGTH/SIZE:`, the request and SIZE bytes of text), streamed to
disk as it arrives, up to `upload.max` (64 GiB) (`docs/protocol.md`,
Uploads).  `docs/protocol.md` describes the protocol, the request cycle,
errors and the daemon in full, and `docs/operations.md` lists the
requests, each with its arguments, its reply and an example.

All other files in `src/` but `xufe.c` and `febeclient.c` (no engine
code) are the engine proper and are linked into every engine program.  Each program reads and writes the store -- `enf.enf`, `enf.seg/`
and `enf.log` -- in the current directory (and `backenderror`, its
messages).

## Configuration

Run-time settings (`src/settings.c`, `headers/settings.h`) have built-in
defaults; `./xanadu.toml` (if it exists, or the file given with `-c FILE`)
changes some, and `-o KEY=VALUE` options (repeatable) change them again.
`backend -o help` prints every setting, its value and what it does, as
TOML.  The file uses a subset of TOML:

    # crum memory (enfilade nodes in core)
    [memory]
    crum_budget = 128_000_000   # crum bytes kept cached between requests
    crum_low_water = 98         # once over the budget, reap down to this percent of it
    crum_max = 0                # never more than this; 0: no limit

    [disk]
    unsafe_nosync = false       # benchmarks only: skip the syncs of enf.enf and enf.log

    # the request log (enf.log): when to checkpoint instead of logging
    [log]
    checkpoint_requests = 10000 # at the latest after this many changing requests
    checkpoint_bytes = 67108864 # before the log passes this many bytes
    checkpoint_idle = 5         # once no request has come for this many seconds (0: never)
    record_max = 1048576        # a longer request is checkpointed, not logged

    # after an internal error in a request: restart in-process
    [restart]
    max = 5                     # at most this many restarts (0: abort at once)
    window = 60                 # within this many seconds; one more aborts

    [stats]
    file = ""                   # per-request counters for benchmarks; "": none

    [import]
    directory = ""              # IMPORT and IMPORTDOCUMENT take files from here; "": refused
    append_max = 524_288_000    # smaller imports and uploads are appended to the active segment

    [upload]
    max = 68_719_476_736        # the largest UPLOAD body, bytes (0: uploads refused)

    [backup]
    directory = ""              # where SIGUSR1 makes backups ("": SIGUSR1 ignored)
    step_bytes = 8_388_608      # bytes a backup copies between rounds of requests

    [daemon]
    port = 55146
    bind = "127.0.0.1"          # the TCP address: this machine only ("": no TCP)
    socket = ""                 # a Unix-domain socket to listen on too ("": none)
    socket_mode = "0600"        # its permissions: who may connect
    max_clients = 256           # connections served at once
    login_timeout = 30          # seconds for a new connection's handshake and login (0: none)

An unknown setting, a value of the wrong type or out of range, or a bad
line stops the program with a message (exit status 2).  Crums are allocated
in slabs, one per node read from disk, so freeing a node is one `free()`.  During
a request crum memory grows as needed (up to `crum_max`; a request that
needs more fails, or is an internal error if it has already changed something); after each
request, if crum memory exceeds the budget, the grim reaper frees crums --
those a checkpoint has written; if modified ones keep it over the budget,
a checkpoint comes first -- down to `crum_low_water` percent of it, a
node (a crum's sons, or a document's whole POOM) at a time, the least
recently used first (docs/storage.md section 2.8).  Small budgets are for tests that must force crums to be
freed and read back (`memory.crum_budget = 16384`; `make check` runs the
engine tests again that way, with `crum_low_water = 50`); the
defaults were chosen from the production-size benchmarks
(`tools/bench.py`, docs/storage.md section 2.11), and production can use gigabytes (sizes are `size_t`: up to
1 TB with 64-bit addresses, 2 GB with 32-bit ones).  The size of
`enf.enf` is limited only by the device (and 2^31 blocks in the small build).  Settings that
change the format of `enf.enf` are compile-time (`PLACES`, `BLOCKSIZE`, `WORD_BITS`).
`disk.unsafe_nosync` and `stats.file` are for benchmarks: the first skips
the syncs of the request log and of each checkpoint (a crash of the machine
may then lose or corrupt the store), the second writes a line of counters per request
(time, block reads and writes, reaping, crum memory) and a summary at
exit (`src/stats.c`), with the shape of the trees in memory.
`test.max_sons` is for tests: it also splits a crum with more sons than
that (the fan-out is otherwise by bytes: as many sons as fit in a disk
block), so that small documents build deep trees; `make check` runs the
engine tests again with 4.  `test.inline_bytes` is for tests too:
it lowers the size up to which a POOM is kept in its granfilade entry
instead of a block (1: never).  `test.import_copy` and `test.import_fault`
make imports copy rather than clone, and fail as on an unreadable file or
a full disk (`docs/storage.md` 2.1).  `test.backup_copy`, `test.backup_fault` and
`test.backup_write_limit` make a backup copy rather than clone, fail as
on a full disk, or crash after so many writes (`docs/storage.md` 2.14).

## Layout

    headers/config.h   word/address size configuration
    headers/debug.h    DEBUG_<AREA> / CHECK_<AREA> switches
    headers/xuerror.h  xu_fail() and request phases (request-level errors)
    headers/protos.h   prototypes for every external function
    headers/engine.h   the engine's mutable state: struct xuengine xu, a part per module
    headers/*.h        type definitions (common.h, enf.h, xanadu.h, coredisk.h, ...)
    src/               sources
    tests/smoke.sh     smoke tests of the three programs and their options
                       (run by `make check`)
    tests/unit/        data-driven unit tests (`make unit`, also run by
                       `make check`; see tests/unit/README.md)
    tests/protocol/    protocol tests: sessions run against backend and
                       backenddaemon (run by `make check`; see
                       tests/protocol/README.md)
    tests/xufe/        xufe's sessions, scripts and the output expected
                       (run by `make check`; docs/xufe.md)
    tests/bench/       micro-benchmarks (`make tumbler-bench`; built by
                       `make check`)
    .clang-format      formatting rules (`make format`)
    tools/             known_bugs.py (`make known-bugs`), operations.py
                       (`make operations`), tutorial.py (`make tutorial`),
                       bench.py (benchmarks), profile.py (summaries of
                       macOS sample(1) profiles), tumblersizes.py (sizes
                       of the tumblers held), large.py (`make large`),
                       comments-only.sh
                       (proof of comment-only commits), testgen/ (generators
                       of three engine-test data files)
    docs/              what exists: tumblers.md (tumbler model),
                       algorithms.md (enfilades and operations), storage.md
                       (disk store, crum memory), protocol.md (FEBE, request
                       cycle, daemon), operations.md (the requests, with
                       examples; partly generated), xufe.md (the
                       interactive client); KNOWN_BUGS.md
                       (generated), TODO.md
                       (planned work), PLAN.md (the order), NOTES.md
                       (observations, open questions)
    docs/tutorial/     a tutorial on enfilades and tumblers, independent of
                       the code: src/*.md, built into *.html (committed)
                       by `make tutorial` (needs Graphviz)
    docs/design/       designs for work not yet built (protocol 2: group
                       commit, the daemon; large data)
    docs/history/      how it got here: superseded designs, decisions,
                       earlier measurements, per area
    CLAUDE.md          working methods for Claude Code sessions

## Tested configurations

| Compiler / platform              | WORD_BITS | Address | Run with         |
|----------------------------------|-----------|---------|------------------|
| Apple clang 21, macOS arm64      | 64, 32    | 64      | `make check`, `make sanitize` |
| gcc 12, Debian arm64 (container) | 32, 64    | 64      | `make check-linux` |
| gcc 12, Debian i386 (container)  | 32, 64    | 32      | `make check32`   |
| gcc 12, Debian s390x, big-endian (container) | 32, 64 | 64 | `make check-be` |

`make check-linux`, `make check32` and `make check-be` need Docker.  Each
builds a Debian image (`tests/Dockerfile.linux`, of the host's own
architecture, `tests/Dockerfile.i386` or `tests/Dockerfile.s390x`; cached
after the first run), copies the working tree into a container and runs
`make check` (smoke, unit and protocol tests) for both word sizes.  `check-linux`
runs natively and takes about as long as a local check; `check32` is the
only way to test 32-bit addresses on current macOS, and runs emulated on any
host that is not x86, so it is much slower.  `check-be` runs emulated too;
it is the test of the byte order of `enf.enf`, run when the disk format
changes.

## Known problems

The port initially did **not** fix bugs in the original logic; some have
since been fixed (marked "Fixed:" in the source).  The remaining suspected
bugs and reliability problems are classified in `docs/KNOWN_BUGS.md` and
marked in the source with comments of the form

    /* REVIEW(c17): ... */

List them with `grep -rn 'REVIEW(c17)' src headers`.  The build itself is
warning-free (clang and gcc, both word sizes, with and without debugging
output and checks) with the warning set in the Makefile -- `-Wall -Wextra
-Wconversion -Wcast-align` and a few more, gcc adding `-Wcast-align=strict`
(its plain `-Wcast-align` is silent on x86 and arm64) and clang
`-Wshorten-64-to-32` and others -- and clang's static analyzer
(`make analyze`, part of `make check-all`) has no findings.
