# Protocol, server and configuration: history

Behaviour of the front ends, the daemon and their configuration that has
been changed; the current behaviour is in `docs/protocol.md`, the planned
changes in `docs/design/protocol-2.md`.

* **The daemon's device line.**  A front end's first line names how it
  wants to talk: `SOCKET` or a device such as a tty.  Originally the
  daemon opened whatever path the client sent; now a device is accepted
  only if it is exactly the `-d DEVICE` given at startup.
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
