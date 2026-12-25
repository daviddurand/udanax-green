#!/usr/bin/env python3
"""Time a backend session of N editing requests (docs/storage.md 2.10).

Usage: tools/bench-inserts.py BACKEND N [SEED]

Runs BACKEND (a `backend` binary, best built with DEBUG=none CHECK=none)
in a fresh temporary directory on a FEBE session that creates a document
and makes N inserts of 40 characters at random places in it, each followed
by a retrieval of the inserted text, then quits.  Prints the wall time,
the CPU time (user + sys) of the backend and the size of enf.enf.  Every
insert is a changing request, so it makes a checkpoint.
"""
import os
import random
import resource
import shutil
import subprocess
import sys
import tempfile
import time


def fr(req):
    return "%d:%s" % (len(req), req)


def session(n, seed):
    rnd = random.Random(seed)
    doc = "0.1.1.0.1.0.1~"
    out = ["\nP1~", fr("11~"), fr("35~%s2~1~" % doc)]
    length = 0
    for i in range(n):
        pos = rnd.randint(1, length + 1)
        text = "".join(rnd.choice("abcdefghijklmnopqrstuvwxyz ") for _ in range(39))
        text = "%-39s\n" % text[:39]
        out.append(fr("0~%s0.1.%d~1~t%d~%s" % (doc, pos, len(text), text)))
        out.append(fr("5~1~v~%s1~0.1.%d~1.%d~" % (doc, pos, len(text))))
        length += len(text)
    out.append(fr("16~"))
    return "".join(out).encode()


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    backend = os.path.abspath(sys.argv[1])
    n = int(sys.argv[2])
    seed = int(sys.argv[3]) if len(sys.argv) == 4 else 1
    data = session(n, seed)
    tmp = tempfile.mkdtemp(prefix="xubench.")
    try:
        before = resource.getrusage(resource.RUSAGE_CHILDREN)
        start = time.monotonic()
        proc = subprocess.run([backend], input=data, cwd=tmp, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE)
        wall = time.monotonic() - start
        after = resource.getrusage(resource.RUSAGE_CHILDREN)
        cpu = (after.ru_utime - before.ru_utime) + (after.ru_stime - before.ru_stime)
        size = os.path.getsize(os.path.join(tmp, "enf.enf"))
        sys.stderr.write(proc.stderr.decode(errors="replace"))
        errfile = os.path.join(tmp, "backenderror")
        if os.path.exists(errfile):  # lines of ad-hoc instrumentation
            with open(errfile, errors="replace") as f:
                sys.stdout.write("".join(l for l in f if l.startswith("BENCH")))
        print("N=%d wall %.1f s cpu %.1f s enf.enf %.1f MB exit %d %s" %
              (n, wall, cpu, size / 1e6, proc.returncode,
               "ok" if proc.stdout.endswith(b"16~") else "INCOMPLETE"))
    finally:
        shutil.rmtree(tmp)


if __name__ == "__main__":
    main()
