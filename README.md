# Udanax Green (Xanadu) backend

The Udanax Green hypertext backend (1979–1999, Udanax.com; released under the
Udanax Open-Source License, i.e. the X11 license), ported from K&R C to C17
with a GNU Make build.

## Building

Requires GNU Make and a C17 compiler (clang or gcc).

    make                 # build all programs (32-bit INT, native pointers)
    make check           # build, then smoke-test that each program starts
    make WORD_BITS=64    # 64-bit INT
    make ADDRESS_BITS=32 # add -m32 (needs a platform that can link 32-bit)
    make clean

Each configuration builds into its own directory,
`build/w<WORD_BITS>-a<ADDRESS_BITS|native>/`, so they can coexist.

### Word and address sizes

`headers/config.h` controls the two sizes that matter to this code:

* **Word size** (`XU_WORD_BITS`, set by `WORD_BITS=32|64`, default 32): the
  width of `INT`/`UINT`, the engine's general integer type (counts, disk block
  numbers, tumbler digits).  Format strings for `INT` use the `XU_PRId`,
  `XU_PRIu` and `XU_PRIx` macros.
* **Address size** (`XU_ADDRESS_BITS`): detected from the compiler target;
  `ADDRESS_BITS=32|64` adds `-m32`/`-m64`.  Current macOS SDKs cannot link
  32-bit programs, so 32-bit-address builds must be done elsewhere (e.g. an
  i386 Linux container).

The disk file (`enf.enf`) stores raw structures that contain `INT`s, so files
written by a `WORD_BITS=32` build cannot be read by a `WORD_BITS=64` build or
vice versa.

## Programs

| Program         | Main         | Front end                         | Talks over          |
|-----------------|--------------|-----------------------------------|---------------------|
| `backend`       | `be.c`       | `get1fe.c get2fe.c putfe.c` (FEBE)| stdin / stdout      |
| `backenddaemon` | `bed.c`, `socketbe.c` | FEBE                     | TCP (port 55146, or `port = N` in `./.backendrc`) |
| `xumain`        | `xumain.c`   | `get1.c get2.c put.c` (human-readable) | terminal       |

All other files in `src/` are the engine proper and are linked into every
program.  Each program reads and writes `enf.enf` (and some log files) in the
current directory.

## Layout

    headers/config.h   word/address size configuration
    headers/protos.h   prototypes for every external function
    headers/*.h        type definitions (common.h, enf.h, xanadu.h, coredisk.h, ...)
    src/               sources
    tests/smoke.sh     start-up smoke test (run by `make check`)
    .clang-format      formatting rules (`make format`)

## Tested configurations

| Compiler / platform              | WORD_BITS | Address | `make check`                    |
|----------------------------------|-----------|---------|---------------------------------|
| Apple clang 21, macOS arm64      | 32        | 64      | pass                            |
| Apple clang 21, macOS arm64      | 64        | 64      | pass                            |
| gcc 12, Debian i386 (container)  | 32        | 32      | backend aborts at quit (see below) |
| gcc 12, Debian i386 (container)  | 64        | 32      | pass                            |

The i386 `backend` failure is an original bug: `writeenfilades()` in
`corediskout.c` passes a partly uninitialized stack crum to the disk writer,
and on that platform the garbage `age` byte equals `RESERVED`, tripping an
internal assertion.  Re-opening an existing `enf.enf` also fails on every
platform (see the REVIEW note in `hgetinfo()` in `corediskin.c`).

## Known problems

The port deliberately did **not** fix bugs in the original logic.  Suspected
bugs and reliability problems are marked in the source with comments of the
form

    /* REVIEW(c17): ... */

List them with `grep -rn 'REVIEW(c17)' src headers`.  The compiler warnings
that remain in a normal build all point at such annotated sites.
