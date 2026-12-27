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
