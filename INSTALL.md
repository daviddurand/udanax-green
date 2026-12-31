# Installing Udanax Green

How to build the backend on a new machine, test it, and run a local
server.  Linux and macOS are supported; Windows is not.  There is no
configure step: the Makefile knows both systems.

## 1. Prerequisites

You need GNU Make, a C17 compiler (clang or gcc), libedit (line editing
for `xufe`, the interactive client) and Perl (the smoke tests use it for
time limits and test data).  Python 3 is optional: it
is used to check that `docs/operations.md` is up to date (skipped
without it) and by the tools in `tools/`.  Docker is optional, for the
cross-platform checks only (section 3).

**macOS.**  The Xcode Command Line Tools have everything (clang, GNU
Make, libedit, Perl, Python 3):

    xcode-select --install

**Debian, Ubuntu:**

    sudo apt-get install gcc libc6-dev libedit-dev make perl
    sudo apt-get install python3                 # optional

**Fedora, RHEL:**

    sudo dnf install gcc glibc-devel libedit-devel make perl-interpreter diffutils
    sudo dnf install python3                     # optional

The Makefile uses clang unless told otherwise.  With gcc, set `CC` for
every `make` below -- `make CC=gcc ...` -- or once in your shell:

    export CC=gcc

(or install clang as well: `clang` on both).

Then get the sources:

    git clone https://github.com/daviddurand/udanax-green
    cd udanax-green

## 2. Build

    make

This builds four programs in `build/w64-anative/`:

| Program | What it is |
|---|---|
| `backend` | the backend for one client, speaking FEBE on stdin and stdout |
| `backenddaemon` | the multi-user server: FEBE over TCP |
| `xufe` | an interactive client of the protocol: starts `backend`, or connects to `backenddaemon` |
| `xumain` | an interactive front end for a terminal that runs the engine itself (prompts for each request) |

The default build has no debugging output and none of the expensive
consistency checks (cheap `assert()`s stay on).  The tests build with
everything on, into a directory of its own; to build it yourself:

    make DEBUG=all CHECK=all          # into build/w64-anative-dall-call/

Each configuration builds into its own directory under `build/`, so
both can be kept.  `README.md` lists the other options (`WORD_BITS=32`
for the small build, `PLACES`, `BLOCKSIZE`); those that change the store
format (`PLACES`, `BLOCKSIZE`, `WORD_BITS`) must stay the same for the
life of a store.  There is no `make install`: run the programs from
the build directory, or copy them where you like.

## 3. Test

    make check

builds everything with debugging output and checks on and runs the
smoke, unit and protocol tests (about 15 seconds on a recent laptop); it
also builds the default build.  It ends with lines such as

    PASS: the default build is the quiet one (build/w64-anative)
    RESULT (build/w64-anative-dall-call): PASS -- every test passed, no bugs detected

Known, unfixed bugs are listed in `docs/KNOWN_BUGS.md`; those that a test
can show are tests marked `xfail`, and while any are present plain `make
check` fails, saying whether every failure was an expected one.  `make
check KNOWN_BUGS_OK=1` accepts those and fails only on something
unexpected.

With Docker you can also run the tests with gcc on Linux, and on other
architectures (emulated, so slow):

    make check-linux                   # native architecture, gcc
    make check32                       # 32-bit addresses (i386)
    make check-be                      # big-endian (s390x)

The large-scale tests (`tools/large.py`, Python 3) import and upload
files of several gigabytes, make many documents and versions and run a
long editing session, checking every reply and the content at known
places, and print what they measure (`docs/storage.md` section 2.11):

    make large                         # about 4 minutes; about 10 GiB of disk at the peak
    make large TIER=small              # 4 GiB files, fewer documents
    make large-linux                   # the small tier with gcc on Linux (Docker)

They work in the system's temporary directory (`$TMPDIR`), which should
be on a file system that can clone files -- APFS, btrfs or XFS -- and
have room for about 10 GiB; elsewhere the imports are copied and the
tests take longer.

## 4. A local server

### 4.1 The store

A store is three things in one directory: `enf.enf` (the enfilades),
`enf.seg/` (the content, in segment files) and `enf.log` (the request
log).  Every program uses the store in its **current directory**, and
makes a new one there if there is no `enf.enf`.  It also writes its
messages to `backenderror` there.  So make a directory for the store
and run the programs from it:

    mkdir ~/xanadu-store
    cd ~/xanadu-store

Only one process at a time can have a store open: a second one exits
with a message.

### 4.2 The server's node address

Every address in the store begins with the server's node, chosen once,
when the store is created, and recorded in it: the store's default
account is NODE.0.1, and its documents NODE.0.1.0.1, NODE.0.1.0.2, and
so on.  Give servers different nodes so that their addresses never meet.
The node is the setting `store.node`, one field of non-zero numbers
separated by dots (`1.7`, `5`, `1.2.3`; at most 7 numbers with the
default 16 tumbler places); without it a new store gets node `1.1`
(account `1.1.0.1`).  Set it before the first start, in `xanadu.toml`

    [store]
    node = "1.7"

or with `-o store.node=1.7`; it is read only when `enf.enf` is created.
Later it may be left out, but a `store.node` that names another node is
refused: the program exits (status 1) saying which node the store has.
A store restored from a backup keeps its node.  The server names its
default account in its answer to the handshake (`docs/protocol.md`
section 1), and `xufe` logs in as that account unless given `-a`.

### 4.3 Settings

The programs have built-in defaults.  A file `xanadu.toml` in the store
directory (or the file given with `-c FILE`) changes some, and
`-o KEY=VALUE` options change them again.  To see every setting, its
value and what it does:

    backend -o help

A small settings file for a server:

    # ~/xanadu-store/xanadu.toml
    [store]
    node = "1.7"                # this server's node (section 4.2)

    [daemon]
    port = 55146                # the TCP port (this is the default)
    socket = "xanadu.sock"      # also listen on this Unix-domain socket

    [import]
    directory = "import"        # files IMPORT and IMPORTDOCUMENT may take

    [memory]
    crum_budget = 128_000_000   # bytes of tree nodes kept in memory

A relative `import.directory` is relative to the store directory.  An
unknown setting or a bad value stops the program with a message.

### 4.4 Start the server

From the store directory (`B` here is the build directory, e.g.
`~/udanax-green/build/w64-anative`):

    $B/backenddaemon                    # listens on 127.0.0.1, port 55146
    $B/backenddaemon -o daemon.port=56000
    $B/backenddaemon -o daemon.socket=xanadu.sock   # and on a Unix-domain socket
    $B/backenddaemon -o daemon.bind= -o daemon.socket=xanadu.sock   # on the socket only
    $B/backenddaemon -l transcript.txt  # also log the protocol traffic

It runs in the foreground; its messages go to `backenderror`, which says
where it listens and then `accepting connections`.

**Who can connect can use any account**: there is no authentication
yet (`docs/TODO.md` item 54).  So the daemon listens on the loopback
interface only (`daemon.bind = "127.0.0.1"`): only programs on this
machine -- of any user -- can reach it.  `daemon.bind` takes a numeric
IPv4 or IPv6 address (`::1`; `0.0.0.0` or `::` for every interface,
which lets anyone who can reach the port in: keep it behind a firewall).
To admit only some users of the machine, turn TCP off and use the
Unix-domain socket: `daemon.socket` is its path (relative to the store
directory), and its file gets the permissions `daemon.socket_mode` --
`"0600"`, the default, admits only the user the daemon runs as; `"0660"`
its group too.  (Put the socket in a directory only those users can
enter as well: not every system checks a socket's own permissions.)  A
socket file left behind by a daemon that crashed is removed at the next
start; a clean stop removes it.

To try it, connect with `xufe`, from another terminal:

    $ $B/xufe -p 55146                  # or: $B/xufe -s xanadu.sock
    xufe: connected to 127.0.0.1:55146, protocol 2; logging in as 1.1.0.1
    1.1.0.1> new
      1.1.0.1.0.1
    1.1.0.1> open $ write
      1.1.0.1.0.1
    1.1.0.1> ins +.0.1 1.1 "hello world"
      ok
    1.1.0.1> rv +.0.1:1.1+0.11
      1 item
        text "hello world"

(on a store that already has documents, `new` gives the next address,
and `$` stands for the last address replied).  `xufe` also shows each
request and reply as framed on the wire, unless started with `-q`;
`help` lists the requests, and `docs/xufe.md` describes it.  Run in a
store directory without `-p` or `-s`, `xufe` starts a `backend` of its own there
instead of connecting to the daemon.

The protocol itself is plain text, so any program can talk to the
server; with `nc`, using a shell function that frames each request as its
length, a colon and the request:

    fr() { printf '%d:%s' "${#1}" "$1"; }

    { printf 'hello\n\nP2~'                          # the handshake
      fr '34~0.1.1.0.1~'                             # log in as account 1.1.0.1 (node 1.1)
      fr '11~'                                       # create a document
      fr '35~0.1.1.0.1.0.1~2~1~'                     # open it for writing
      fr '0~0.1.1.0.1.0.1~0.1.1~1~t11~hello world'   # insert text at 1.1
      fr '5~1~v~0.1.1.0.1.0.1~1~0.1.1~0.11~'         # retrieve 11 bytes from 1.1
      fr '16~'                                       # quit
    } | nc 127.0.0.1 55146               # or: nc -U xanadu.sock

The protocol is described in `docs/protocol.md`, and every request, with
an example, in `docs/operations.md`.

Without the daemon, `backend` serves one client on its stdin and stdout
(the same requests, without the login), and `xumain` prompts for
requests on a terminal (`?` lists them).

### 4.5 Importing files

`backend -i FILE` puts a file into a new document of the account
`1.1.0.1` and prints the document and the number of bytes:

    $ $B/backend -i notes.txt
    1.1.0.1.0.2 18

It needs the store to itself, so stop the server first.  While the
server runs, clients import with the requests IMPORT and IMPORTDOCUMENT,
which take a file by name from the import directory (`import.directory`;
without it they are refused) -- put the files there first -- or send the
bytes themselves over the connection with UPLOAD and UPLOADDOCUMENT
(`docs/operations.md`).

### 4.6 Stop the server

Every request that has been answered is already on disk (in the request
log, which the next start replays), so stopping the server loses
nothing that a client was told had been done.

* Ctrl-C (SIGINT) stops it cleanly: it accepts no new connections,
  finishes the requests in progress, checkpoints and exits.
* A second Ctrl-C, or `kill PID` (SIGTERM), stops it at once (between
  requests), also with a checkpoint.
* `kill -HUP PID` makes it checkpoint and carry on.
* `kill -USR1 PID` makes a backup (section 4.7).

A server that stopped without a checkpoint (a crash, SIGKILL, a power
cut) loses nothing either: the next program started on the store
replays the request log, and says so (`enf.log: 2 requests replayed`).
It can listen on its port again at once.

### 4.7 Backups

A running server makes a backup when it gets SIGUSR1, if the setting
`backup.directory` names where backups go (relative: to the store
directory):

    # in xanadu.toml
    [backup]
    directory = "/backups/xanadu"

    kill -USR1 PID

The backup is a new directory there, named by the time (UTC) and the
checkpoint, e.g. `20261231T163002Z-3`; `backenderror` says when it starts
and when it is done (or why it failed).  The server goes on serving its
clients while it copies.  The backup is the store as it was at the
start: every request answered before then, nothing after.  Each backup
is a complete store, but the content files it shares with the previous
backup of the store in the directory are hard links, not copies, so a backup
taken every hour costs little more than what changed (on APFS, btrfs or
XFS the rest is cloned, which costs little too).  Old backups are never
deleted: remove them yourself, oldest first or any of them -- each one
stands alone.  A directory ending in `.partial` is a backup that did not
finish (a crash, a full disk); it is never a usable backup, and the next
backup removes it.  A store no program has open is backed up with

    $B/backend -b /backups/xanadu/before-upgrade            # into a new directory
    $B/backend -b /backups/xanadu/b2 -p /backups/xanadu/b1  # linking what b1 has

(run in the store directory).  To check a backup, without changing it:

    $ $B/backend -V /backups/xanadu/20261231T163002Z-3
    backup /backups/xanadu/20261231T163002Z-3: OK: store 6cfa...1646, checkpoint 3, ...

To restore, stop the server, move the store directory aside, copy the
backup into a new store directory, and start the server there.  Do not
copy a backup over a store: an `enf.log` left there belongs to the old
store, and would be replayed on top of the backup.

    mv ~/xanadu-store ~/xanadu-store.old
    mkdir ~/xanadu-store && cp -Rp /backups/xanadu/20261231T163002Z-3/. ~/xanadu-store/
    cp -p ~/xanadu-store.old/xanadu.toml ~/xanadu-store/   # the settings, if any

The restored store keeps its node (section 4.2; the `store.node` in the
copied settings is the same) but gets a new id at its first start
(`backenderror` says so), so its first backup is a full one, never sharing files with
the backups of the store it replaced.  Copy, rather than start the
server in the backup directory itself, so that the backup stays as it
was (a backup that a server has opened no longer verifies).  A store (or a backup) can be moved
between machines, including between big- and little-endian ones, but
only between builds with the same `WORD_BITS`, `PLACES` and `BLOCKSIZE`
(a store made by another build is refused).
