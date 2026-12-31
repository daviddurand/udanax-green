# xufe: an interactive front end for the protocol

`xufe` speaks FEBE (protocol 2, `docs/protocol.md` section 1) to
`backend` or `backenddaemon`, for trying requests by hand and exploring a
store.  Choose a request by its mnemonic, its name or its number, give
its arguments on the line or answer a prompt for each, and xufe shows the
framed request it sends, the framed reply and the reply decoded, in the
notation it reads, so addresses and spans can be copied into the next
request.  It complements xumain, which runs the engine in-process
behind prompts and keeps the debugging requests; xufe goes through the
protocol, as any client does.

It links no engine code: the connection is `src/febeclient.c` (which the
protocol tests use too), and the requests' names, mnemonics, summaries and
argument and reply shapes are the table in `src/requestinfo.c`, from which
the engine's request names, xumain's help and `docs/operations.md` also
come.  Line editing and history are libedit's (on macOS it comes with the
system; on Debian it is `libedit-dev`).

## Running it

    xufe [-q] [-r] [-t SECONDS] [-b BACKEND] [-- BACKEND-OPTIONS...]
    xufe [-q] [-r] [-t SECONDS] -p PORT [-h HOST] [-a ACCOUNT]
    xufe [-q] [-r] [-t SECONDS] -s SOCKET [-a ACCOUNT]

The first form starts BACKEND (by default the `backend` in xufe's own
directory, `build/.../backend`) on pipes, in the current directory, which
holds the store (`enf.enf`, made there if absent): the options after `--`
are BACKEND's (`-- -o import.directory=/tmp/in`).  The second connects to
`backenddaemon` on HOST (a numeric IPv4 or IPv6 address, default
127.0.0.1) and PORT, the third to its Unix-domain socket SOCKET (a path,
`daemon.socket`); both log in as ACCOUNT, which must exist -- by default
the store's default account, which the server names in its answer to the
handshake (1.1.0.1 in a store made with the default node 1.1,
`store.node`).  `-q` hides the framed bytes;
`-r` shows texts and frames with no escapes at all; `-t` is the time
limit of each reply (60 seconds).  The end of the input
(Ctrl-D) closes the connection (the backend checkpoints and exits); QUIT
does too, after its reply.

    $ cd /tmp/store && ~/xanadu/build/w64-anative/xufe
    xufe: backend started, protocol 2
    xufe: help lists the requests
    1.1.0.1> new
      > 3:11~
      < 17:11~0.1.1.0.1.0.1~
      1.1.0.1.0.1
    1.1.0.1> open $ write
      > 21:35~0.1.1.0.1.0.1~2~1~
      < 17:35~0.1.1.0.1.0.1~
      1.1.0.1.0.1
    1.1.0.1> ins +.0.1 1.1 "hello world"
      > 31:0~+.0.1~0.1.1~1~t11~hello world
      < 2:0~
      ok
    1.1.0.1> rv +.0.1:1.1+0.11
      > 25:5~1~v~+.0.1~1~0.1.1~1.11~
      < 19:5~1~t11~hello world
      1 item
        text "hello world"
    1.1.0.1> open 1.1.0.1.0.9 read
      > 21:35~0.1.1.0.1.0.9~1~1~
      < 42:?4~not found: no such document 1.1.0.1.0.9
      failed (4): not found: no such document 1.1.0.1.0.9

The prompt is the session's base address, as BASE last reported it (xufe
asks for it when it connects and after an XACCOUNT).

## Commands

| Command | |
|---|---|
| `help` | the requests: mnemonic, name, number, summary; and these commands |
| `help REQUEST` | a request's arguments, how each is written, its defaults and its reply |
| `help notation` | the notation below |
| REQUEST ARGUMENTS... | a request, by mnemonic (`ins`), name (`INSERT`, any case) or number (`0`) |
| `base ADDRESS`, `base 0`, `base` | BASE: set, clear or report the base address |
| `base ..` | the base address up a level: its last digit dropped, and the 0 before it (1.1.0.1.0.1 to 1.1.0.1) |
| `raw REQUEST` | REQUEST as the protocol writes it (`35~+.0.1~2~1~`; escapes `\n`, `\t`, `\xHH`), framed; the reply decoded by its request number |
| `frames on`, `frames off` | show the framed requests and replies, or not (`-q`) |
| `# ...` | a comment |

The mnemonics: `ins` INSERT, `vspanset` RETRIEVEDOCVSPANSET, `copy`,
`rearrange`, `rv` RETRIEVEV, `relation` SHOWRELATIONOF2VERSIONS, `new`
CREATENEWDOCUMENT, `delete` DELETEVSPAN, `version` CREATENEWVERSION,
`vspan` RETRIEVEDOCVSPAN, `quit`, `follow` FOLLOWLINK, `finddocs`
FINDDOCSCONTAINING, `link` CREATELINK, `endsets` RETRIEVEENDSETS,
`numlinks`, `findlinks`, `nextlinks` (FINDNUMOF-, FIND-, FINDNEXTN-
LINKSFROMTOTHREE), `account` XACCOUNT, `open`, `close`, `base`,
`mkaccount` CREATENODE_OR_ACCOUNT, `import`, `importdoc`
IMPORTDOCUMENT, `upload`, `uploaddoc` UPLOADDOCUMENT.  xumain's debugging
requests are not in the protocol, and xufe says so.

## Notation

Tumblers are written as people write them; xufe sends the protocol's
form (`1.1.0.1.0.1` is sent `0.1.1.0.1.0.1~`, the width `0.0.5` is
`2.5~`).

| Argument | Written | |
|---|---|---|
| address (document, link, account) | `1.1.0.1.0.1` | in full |
| | `+.0.1`, `+` | relative to the base address, or the base itself; sent as typed, resolved by the backend |
| | `$` | the last address a reply gave (a new document, link, version, the document opened) |
| | `0` | where it means "none" (`nextlinks`' last link, `base 0`) |
| V-address | `1.1` | |
| span | `1.1+0.11` | START+WIDTH |
| | `1.1..1.12` | START..END, END excluded: xufe works out the width |
| V-spec | `+.0.1:1.1+0.5,2.1+0.3` | DOC:SPAN,SPAN... |
| I-span | `i:+.0.1.0.1.1+0.0.0.0.0.0.0.0.5` | `i:` and a span of I-addresses |
| spec set | an item, `{ITEM ITEM ...}`, `{}` | `{}` is empty |
| span set (home set) | a span, `{SPAN ...}`, `{}` | |
| text, text set | `"hello\n"`, `@FILE`, a word; `{TEXT ...}` | escapes `\n \t \r \0 \\ \" \xHH`; `@FILE` is the file's bytes |
| OPEN's type, mode | `none`, `read`, `write` (0-2); `only`, `copyif`, `copy` (1-3) | |
| FOLLOWLINK's end | `from`, `to`, `three` (1-3) | |
| REARRANGE's cuts | `1.1 1.7 1.12 [1.20]` | the rest of the line |
| upload body | `@FILE`, `"..."` | a file is streamed as the body (`LENGTH/SIZE:` frame), never held in memory |

Arguments left off the end of a line take their defaults -- OPEN's mode
`only`, the home set `{}`, `nextlinks`' last link `0`, BASE's `+` -- or
are asked for, one prompt each, as xumain does.  At a prompt for a text
the whole line is the text unless it starts with `"`, `@` or `{`; at a
prompt for a set several items may be typed.  An argument xufe cannot
read (a malformed tumbler, an unknown type, a missing file) is reported
and nothing is sent; everything else is the backend's to judge, and its
failure replies are shown as they come (`failed (CODE): MESSAGE`).

Replies are decoded by the request's reply shapes: addresses, numbers,
spans (`1.1+0.11`), span sets (`{1.1+0.11 2.1+0.3}`), lists of items
(texts, V-specs, I-spans, addresses) and span pairs.  Text is shown
quoted, whole, and taken to be UTF-8 (or another 8-bit encoding): bytes
128-255 and whitespace (newlines, tabs, ...) are written as they are;
the other control bytes are escaped (`\xHH`) so that content cannot
drive the terminal, as are `\\` and `\"`; with `-r` nothing is escaped.
A framed request or reply is cut after 200 bytes, a failure message
after 4096, never in the middle of a UTF-8 sequence.

## Scripts

When its input is not a terminal, xufe echoes each line after its
prompt, so a script's output reads as the session:

    xufe <session.in >session.out

The tests in `tests/xufe/` are such scripts (`NAME.in`) with the output
expected (`NAME.out`); `make check` runs each against `backend` and
`backenddaemon` (`tests/xufe/run.sh`), or the servers a script's
`# servers:` line names, with the options its `# options:` line gives.
