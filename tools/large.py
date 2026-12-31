#!/usr/bin/env python3
"""Large-scale tests of the backend (TODO 49; docs/storage.md 2.11).

Usage:
  tools/large.py [--tier small|medium] [--only A,B,...] [--json OUT] [--keep DIR]
                 [--work DIR]

`make large` runs the medium tier (about 3 minutes on a recent laptop, about
10 GiB of disk at the peak: the copies and uploads; the clones cost next to
nothing); `make large TIER=small` the small one; `make large-linux` the small
tier in the Linux container of `make check-linux`.
Each scenario runs the timing build (`make DEBUG=none CHECK=none`, built on
demand; tools/bench.py's helpers) in a fresh directory under --work (default
the system's temporary directory; it must be on the file system to test:
clones need APFS, btrfs or XFS, else imports are copied), removed at the end
unless --keep.  Every reply is checked, and content is checked byte for byte
at known places: the imported and uploaded files are sparse, zero bytes with
16-byte markers ("<M" + the offset in 13 digits + ">") at chosen offsets, such
as either side of each 4 GiB segment boundary.  The syncs are skipped
(disk.unsafe_nosync), as in the benchmarks.

Scenarios (sizes: small tier / medium tier):
  A  import by clone: a sparse file of 4 GiB + 4 KiB / 16 GiB + 4 KiB into a
     new document (IMPORTDOCUMENT) and into the middle of another (IMPORT);
     retrievals across the segment boundaries, a version, a link from one to
     the other, FINDDOCSCONTAINING and SHOWRELATIONOF2VERSIONS on spans across
     a boundary, text inserted after it (stream addresses past the import);
     the daemon killed (the inserts replayed from the log) and everything
     checked again
  B  import by copy (test.import_copy): 4 GiB + 4 KiB, as A without the
     IMPORT; the copy writes every byte
  C  uploads through the daemon: UPLOADDOCUMENT of 4 GiB + 4 KiB, crossing a
     segment boundary; with upload.max set to its size, one byte more is
     refused (code 3) and discarded, the connection still usable, nothing
     stored; then UPLOAD of the same into the middle of a document; killed
     and checked again
  D  many documents: 20,000 / 100,000 documents of 512 bytes, a version of
     every tenth (edited) and a link per ten documents, all in the request
     log (no checkpoint: a crum budget of 4 GB, so that memory forces none);
     then killed, and the log replayed (timed: opening the store) with the
     same budget, and a sample of the documents and versions retrieved; at a
     quarter and at the whole size, so that the growth with size is seen;
     and the whole size again with the default budget (128 MB), where memory
     forces checkpoints
  E  versions: 2,000 / 10,000 versions of one document, each edited, then
     every version compared with the original (SHOWRELATIONOF2VERSIONS); and
     a chain of versions of versions until the tumbler's places run out,
     which must be refused cleanly (code 2) with the chain intact
  F  a long session: 25,000 / 100,000 inserts of 40 bytes into one document,
     each retrieved (bench.py's `long`); the mean time per request in the
     last tenth against the first tenth
  G  the small build (WORD_BITS=32): an import of 2^31 bytes (one more than a
     document's I-addresses) refused with code 2, nothing stored; one of
     2^31 - 1 bytes accepted and its last bytes retrieved; one byte more in
     the same document refused
  H  retrievals of more than 2 GiB from one extent (an import of 4 GiB + 4
     KiB): 2^31 - 1 bytes and 2^31 + 16 bytes through the daemon, 2^31 + 16
     through `backend`, each reply checked whole.  Known bugs on macOS
     (REVIEW(c17) notes in socketbe.c and disk.c), so expected failures
     there (XFAIL; a pass is an XPASS, which fails), as the unit tests'
     xfail cases
Pass/fail: any wrong reply or content, a server that dies, or a bound
broken (BOUNDS: generous limits, about three times the figures measured
when they were set; the growth checks compare the two sizes of D and the
two ends of F).  As with `make check`, success means no bugs detected: the
run fails while expected failures remain unless KNOWN_BUGS_OK=1 (in the
environment; `make large KNOWN_BUGS_OK=1`).  The figures (time, crum memory, checkpoints, enf.enf and
segment sizes, disk blocks really used) are printed and written to --json
(default large-results.json, replaced per scenario).
"""
import argparse
import json
import os
import random
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bench  # noqa: E402

ROOT = bench.ROOT
GiB = 1 << 30
SEG = 1 << 32  # the segments' range of stream addresses
MARK = 16

TIERS = {
    "small": dict(clone=SEG + 4096, copy=SEG + 4096, upload=SEG + 4096, docs=20000,
                  versions=2000, long=25000),
    "medium": dict(clone=4 * SEG + 4096, copy=SEG + 4096, upload=SEG + 4096, docs=100000,
                   versions=10000, long=100000),
}

# Generous limits: about three times the figures measured when they were
# set (macOS on Apple silicon, APFS, 2026-12-31; docs/storage.md 2.11), the
# growth limits from what a tree's logarithm allows.
BOUNDS = dict(
    clone_import_s=1.0,          # A: IMPORTDOCUMENT by clone, any size (0.5 ms)
    copy_s_per_gib=1.0,          # A without clones, B: import by copy (0.21 s/GiB)
    upload_s_per_gib=3.0,        # C: upload, sending included (0.29 s/GiB; 1.2 in
                                 # the Linux container)
    docs_crum_bytes_per_doc=15000,  # D: peak crum memory per document (5,000)
    docs_us_per_request=120.0,   # D: mean microseconds per request (33 to 37)
    docs_growth=2.0,             # D: per-request time and replay time per record,
                                 # whole size over a quarter (1.13, 1.17)
    replay_us_per_record=160.0,  # D: replay, per record (46 to 54)
    versions_us_per_request=75.0,  # E (24)
    long_growth=4.0,             # F: mean time per request, last tenth over first
                                 # (2.0; 2.6 to 2.7 in the small tier)
)


class Failure(Exception):
    pass


def check(cond, what):
    if not cond:
        raise Failure(what)


# ---------------------------------------------------------------------------
# Sparse files with markers
# ---------------------------------------------------------------------------

def marker(off):
    return b"<M%013d>" % off


def markers_for(size):
    """Offsets of the markers in a file of SIZE bytes: the start, either
    side of every segment boundary within it, the middle of each segment,
    and the end."""
    offs = {0, size - MARK}
    b = SEG
    while b < size:
        offs |= {b - MARK, b, b - MARK // 2}
        b += SEG
    for s in range(0, size, SEG):
        offs.add(min(s + SEG // 2, size - MARK))
    offs.add(min(GiB * 2 - MARK // 2, size - MARK))  # across 2^31
    return sorted(o for o in offs if 0 <= o <= size - MARK)


def expected(size, offs, start, n):
    """The bytes START .. START+N-1 of such a file (markers may overlap:
    later offsets win, as they are written in order)."""
    out = bytearray(n)
    for o in offs:
        lo, hi = max(o, start), min(o + MARK, start + n)
        if lo < hi:
            m = marker(o)
            out[lo - start:hi - start] = m[lo - o:hi - o]
    return bytes(out)


def make_sparse(path, size):
    offs = markers_for(size)
    with open(path, "wb") as f:
        f.truncate(size)
        for o in offs:
            f.seek(o)
            f.write(marker(o))
    return offs


def body_chunks(size, offs, chunk=1 << 20):
    zero = bytes(chunk)
    pos = 0
    while pos < size:
        n = min(chunk, size - pos)
        if any(pos - MARK < o < pos + n for o in offs):
            yield expected(size, offs, pos, n)
        else:
            yield zero[:n]
        pos += n


def disk_bytes(path):
    """Bytes of disk really used by a file or the files of a directory."""
    if os.path.isdir(path):
        return sum(disk_bytes(os.path.join(path, f)) for f in os.listdir(path))
    return os.stat(path).st_blocks * 512


def tree_bytes(path):
    if os.path.isdir(path):
        return sum(tree_bytes(os.path.join(path, f)) for f in os.listdir(path))
    return os.path.getsize(path)


# ---------------------------------------------------------------------------
# The daemon
# ---------------------------------------------------------------------------

class Daemon:
    def __init__(self, binary, d, settings):
        self.binary, self.d, self.settings = binary, d, list(settings)
        self.proc = self.port = None

    def start(self):
        err = os.path.join(self.d, "backenderror")  # (start_daemon() looks for its line)
        if os.path.exists(err):
            self.starts = getattr(self, "starts", 0) + 1
            os.rename(err, "%s.%d" % (err, self.starts))
            st = os.path.join(self.d, "stats.tsv")
            if os.path.exists(st):
                os.rename(st, "%s.%d" % (st, self.starts))
        self.proc, self.port = bench.start_daemon(self.binary, self.d, self.settings)

    def conn(self):
        c = bench.Conn(self.port)
        c.sock.settimeout(600)
        check(c.req("34~%s~" % bench.ACCOUNT) == b"34~", "login refused")
        return c

    def kill(self):
        self.proc.kill()
        self.proc.wait()

    def stop(self):
        if self.proc and self.proc.poll() is None:
            self.proc.send_signal(signal.SIGINT)
            try:
                self.proc.wait(timeout=600)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()
                raise Failure("daemon did not stop after SIGINT")
            check(self.proc.returncode == 0, "daemon exit %d: %s" % (
                self.proc.returncode, bench.readfile(os.path.join(self.d, "backenderror"))[-500:]))

    def stats(self):
        """The rows of every run (killed ones included) and the last
        run's summary."""
        rows = []
        for k in range(1, getattr(self, "starts", 0) + 1):
            rows += killed_stats(os.path.join(self.d, "stats.tsv.%d" % k))
        cfg, last, sm = bench.parse_stats(os.path.join(self.d, "stats.tsv"))
        return cfg, rows + last, sm


def killed_stats(path):
    """The rows of the stats file of a server that was killed: its last
    line may be cut off (and the summary is missing)."""
    with open(path, "rb+") as f:
        data = f.read()
        if b"\n" not in data:
            return []
        f.truncate(data.rindex(b"\n") + 1)
    return [x for x in bench.parse_stats(path)[1] if "logged" in x]


def req(c, r, want=None):
    """Request R on connection C: its reply (failures raise)."""
    try:
        reply = c.req(r)
    except RuntimeError as e:
        raise Failure(str(e))
    if want is not None:
        check(reply == want, "request %s: reply %r, expected %r" % (r[:80], reply[:200], want))
    return reply


def req_any(c, r):
    """Request R: its reply, a failure reply included."""
    c.sock.sendall(bench.fr(r).encode())
    try:
        return c.frame()
    except RuntimeError as e:
        raise Failure(str(e))


def retrieve(c, doc, start, n):
    reply = req(c, "5~1~" + bench.vspec(doc, start, n))
    head = b"5~1~t%d~" % n
    check(reply.startswith(head) and len(reply) == len(head) + n,
          "retrieve %s %d+%d: reply %r" % (doc, start, n, reply[:80]))
    return reply[len(head):]


def check_bytes(c, doc, vstart, size, offs, fstart, n, what):
    """N bytes of document DOC from V-position VSTART hold the file's bytes
    from FSTART."""
    got = retrieve(c, doc, vstart, n)
    want = expected(size, offs, fstart, n)
    if got != want:
        i = next(k for k in range(n) if got[k] != want[k])
        raise Failure("%s: byte %d of %d at V %d differs: %r, expected %r"
                      % (what, i, n, vstart + i, got[i:i + 20], want[i:i + 20]))


def check_file_in(c, doc, vbase, size, offs, what):
    """Every marker of the file, and 64 bytes across every segment boundary
    and 1 MiB across the first, read from DOC where the file starts at
    V-position VBASE."""
    for o in offs:
        lo = max(0, o - 8)
        check_bytes(c, doc, vbase + lo, size, offs, lo, min(MARK + 16, size - lo), what)
    b = SEG
    while b < size:
        check_bytes(c, doc, vbase + b - 32, size, offs, b - 32, 64, what)
        b += SEG
    if size > SEG:  # (within the file)
        lo = SEG - (1 << 19)
        n = min(1 << 20, size - lo)
        check_bytes(c, doc, vbase + lo, size, offs, lo, n, what)


def newdoc(c):
    reply = req(c, "11~").decode()
    check(reply.startswith("11~"), "create: %s" % reply)
    return reply[3:].rstrip("~")


def summary_of(rows, sm):
    return dict(
        requests=len(rows),
        checkpoints=int(sm.get("checkpoints", 0)),
        crum_peak_mb=max([x["crum_peak"] for x in rows] or [0]) / 1e6,
        max_ckpt_ms=max([x["ckpt_us"] for x in rows if x.get("ckpts")] or [0]) / 1e3,
        rss_mb=int(sm.get("max_rss", 0)) / 1e6,
        cpu_s=float(sm.get("user_s", 0)) + float(sm.get("sys_s", 0)))


def store_sizes(d):
    seg = os.path.join(d, "enf.seg")
    return dict(enf_mb=os.path.getsize(os.path.join(d, "enf.enf")) / 1e6,
                seg_gb=tree_bytes(seg) / 1e9 if os.path.isdir(seg) else 0,
                seg_disk_gb=disk_bytes(seg) / 1e9 if os.path.isdir(seg) else 0,
                segfiles=len(os.listdir(seg)) if os.path.isdir(seg) else 0)


# ---------------------------------------------------------------------------
# A, B: imports
# ---------------------------------------------------------------------------

def scenario_import(ctx, size, copy):
    d = ctx.dir("import-copy" if copy else "import-clone")
    drop = os.path.join(d, "drop")
    os.mkdir(drop)
    offs = make_sparse(os.path.join(drop, "big"), size)
    settings = ["import.directory=" + drop, "stats.file=stats.tsv", "disk.unsafe_nosync=true",
                "log.checkpoint_idle=0"]
    if copy:
        settings.append("test.import_copy=true")
    dm = Daemon(ctx.daemon(64), d, settings)
    dm.start()
    res = {}
    try:
        c = dm.conn()
        t = time.monotonic()
        reply = req(c, "40~t3~big").decode()
        res["import_s"] = time.monotonic() - t
        check(reply.startswith("40~") and reply.endswith("~%d~" % size),
              "IMPORTDOCUMENT: reply %s" % reply)
        d1 = reply[3:].split("~")[0]
        req(c, "35~%s~2~1~" % d1, ("35~%s~" % d1).encode())
        req(c, "14~%s~" % d1, ("14~0.1.1~1.%d~" % size).encode())
        check_file_in(c, d1, 1, size, offs, "D1")
        res.update(store_sizes(d))
        res["seg_disk_after_import_gb"] = res["seg_disk_gb"]
        # text after the import: stream addresses past it
        req(c, "0~%s~0.1.%d~1~t5~tail." % (d1, size + 1), b"0~")
        doc2 = None
        if not copy:
            doc2 = newdoc(c)
            req(c, "35~%s~2~1~" % doc2)
            req(c, "0~%s~0.1.1~1~t11~hello world" % doc2, b"0~")
            t = time.monotonic()
            req(c, "39~%s~0.1.6~t3~big" % doc2, ("39~%d~" % size).encode())
            res["import2_s"] = time.monotonic() - t
        ver = req(c, "13~%s~" % d1).decode()[3:].rstrip("~")
        if doc2:
            # a link from D2's span across the first boundary to D1's
            a, b = SEG - 10, SEG - 10
            r = req(c, "27~%s~1~%s1~%s0~" % (doc2, bench.vspec(doc2, 5 + a + 1, 20),
                                             bench.vspec(d1, b + 1, 20))).decode()
            link = r[3:].rstrip("~")
            check(r.startswith("27~"), "createlink: %s" % r)
            # a transclusion of D1's bytes across the first boundary, after
            # D2's " world"
            req(c, "2~%s~0.1.%d~1~%s" % (doc2, 6 + size + 6, bench.vspec(d1, SEG - 99, 200)),
                b"2~")
        else:
            link = None
        res["store"] = store_sizes(d)

        def verify(c):
            req(c, "35~%s~1~1~" % d1)
            req(c, "14~%s~" % d1, ("14~0.1.1~1.%d~" % (size + 5)).encode())
            check_file_in(c, d1, 1, size, offs, "D1")
            check(retrieve(c, d1, size - 2, 8) == expected(size, offs, size - 3, 3) + b"tail.",
                  "D1: the text after the import")
            req(c, "35~%s~1~1~" % ver)
            check_file_in(c, ver, 1, size, offs, "the version")
            # what the version shares with D1, across a boundary
            if size > SEG:
                r = req(c, "10~1~%s1~%s" % (bench.vspec(d1, SEG - 99, 200),
                                            bench.vspec(ver, SEG - 99, 200))).decode()
                check(r.startswith("10~1~"), "showrelation: %s" % r)
            r = req(c, "22~1~%s" % bench.vspec(d1, SEG - 9, 20)).decode()
            check(ver in r and d1 in r and (doc2 is None or doc2 in r),
                  "finddocs across the boundary: %s" % r)
            if doc2:
                req(c, "35~%s~1~1~" % doc2)
                check(retrieve(c, doc2, 1, 5) == b"hello", "D2: the text before the import")
                check_file_in(c, doc2, 6, size, offs, "D2")
                check(retrieve(c, doc2, 6 + size, 6) == b" world", "D2: the text after it")
                check_bytes(c, doc2, 6 + size + 6, size, offs, SEG - 100, 200, "D2's copy")
                r = req(c, "18~2~%s~" % link).decode()
                check(r.startswith("18~") and d1 in r, "followlink: %s" % r)
            req(c, "36~%s~" % d1)
            req(c, "36~%s~" % ver)
            if doc2:
                req(c, "36~%s~" % doc2)

        req(c, "36~%s~" % d1)
        if doc2:
            req(c, "36~%s~" % doc2)
        verify(c)
        # killed: the inserts after the last import come from the log
        dm.kill()
        dm.start()
        t = time.monotonic()
        c = dm.conn()
        res["reopen_s"] = time.monotonic() - t
        verify(c)
        c.close()
        dm.stop()
        _, rows, sm = dm.stats()
        res.update(summary_of(rows, sm))
    finally:
        if dm.proc and dm.proc.poll() is None:
            dm.kill()
    gib = size / GiB
    res["cloned"] = res["seg_disk_after_import_gb"] * 1e9 < size / 2
    check(not (copy and res["cloned"]), "test.import_copy: the import used no disk space")
    if copy or not res["cloned"]:  # (no clones on this file system: copied)
        check(res["import_s"] / gib <= BOUNDS["copy_s_per_gib"],
              "copy took %.1f s per GiB (bound %.1f)" % (res["import_s"] / gib,
                                                          BOUNDS["copy_s_per_gib"]))
    else:
        check(res["import_s"] <= BOUNDS["clone_import_s"],
              "clone import took %.1f s (bound %.1f)" % (res["import_s"], BOUNDS["clone_import_s"]))
    res["size_gib"] = gib
    return res


# ---------------------------------------------------------------------------
# C: uploads
# ---------------------------------------------------------------------------

def send_upload(c, request, size, offs):
    c.sock.sendall(("%d/%d:%s" % (len(request), size, request)).encode())
    for chunk in body_chunks(size, offs):
        c.sock.sendall(chunk)
    try:
        return c.frame()
    except RuntimeError as e:
        raise Failure(str(e))


def scenario_upload(ctx, size):
    d = ctx.dir("upload")
    offs = markers_for(size)
    dm = Daemon(ctx.daemon(64), d, ["upload.max=%d" % size, "stats.file=stats.tsv",
                                    "disk.unsafe_nosync=true", "log.checkpoint_idle=0"])
    dm.start()
    res = {}
    try:
        c = dm.conn()
        t = time.monotonic()
        reply = send_upload(c, "42~", size, offs).decode()
        res["upload_s"] = time.monotonic() - t
        check(reply.startswith("42~") and reply.endswith("~%d~" % size),
              "UPLOADDOCUMENT: reply %s" % reply)
        d1 = reply[3:].split("~")[0]
        res.update(store_sizes(d))
        # one byte over upload.max: refused, discarded, nothing stored
        segs = sorted(os.listdir(os.path.join(d, "enf.seg")))
        t = time.monotonic()
        reply = send_upload(c, "42~", size + 1, markers_for(size + 1)).decode()
        res["refused_upload_s"] = time.monotonic() - t
        check(reply.startswith("?3~"), "an upload over upload.max: reply %s" % reply)
        check(sorted(os.listdir(os.path.join(d, "enf.seg"))) == segs,
              "a refused upload left files: %s" % os.listdir(os.path.join(d, "enf.seg")))
        doc2 = newdoc(c)
        check(doc2 != d1, "a new document")
        req(c, "35~%s~2~1~" % doc2)
        req(c, "0~%s~0.1.1~1~t11~hello world" % doc2, b"0~")
        t = time.monotonic()
        reply = send_upload(c, "41~%s~0.1.6~" % doc2, size, offs).decode()
        res["upload2_s"] = time.monotonic() - t
        check(reply == "41~%d~" % size, "UPLOAD: reply %s" % reply)
        req(c, "0~%s~0.1.%d~1~t5~tail." % (doc2, size + 12), b"0~")
        req(c, "36~%s~" % doc2)

        def verify(c):
            req(c, "35~%s~1~1~" % d1)
            req(c, "14~%s~" % d1, ("14~0.1.1~1.%d~" % size).encode())
            check_file_in(c, d1, 1, size, offs, "D1")
            req(c, "35~%s~1~1~" % doc2)
            req(c, "14~%s~" % doc2, ("14~0.1.1~1.%d~" % (size + 16)).encode())
            check(retrieve(c, doc2, 1, 5) == b"hello", "D2: before the upload")
            check_file_in(c, doc2, 6, size, offs, "D2")
            check(retrieve(c, doc2, size + 6, 11) == b" worldtail.", "D2: after the upload")
            req(c, "36~%s~" % d1)
            req(c, "36~%s~" % doc2)

        verify(c)
        res["store"] = store_sizes(d)
        dm.kill()
        dm.start()
        c = dm.conn()
        verify(c)
        c.close()
        dm.stop()
        _, rows, sm = dm.stats()
        res.update(summary_of(rows, sm))
    finally:
        if dm.proc and dm.proc.poll() is None:
            dm.kill()
    gib = size / GiB
    check(res["upload_s"] / gib <= BOUNDS["upload_s_per_gib"],
          "upload took %.1f s per GiB (bound %.1f)" % (res["upload_s"] / gib,
                                                        BOUNDS["upload_s_per_gib"]))
    res["size_gib"] = gib
    return res


# ---------------------------------------------------------------------------
# D, E, F: sessions on `backend`, all in the request log
# ---------------------------------------------------------------------------

NOCKPT = ["log.checkpoint_requests=1000000000", "log.checkpoint_bytes=%d" % (1 << 40),
          "log.checkpoint_idle=0"]


def run_session(ctx, d, data, nreplies, settings, kill, failures_ok=False):
    """Run DATA (a session of NREPLIES requests, without its QUIT) on
    `backend` in D, until its last reply.  KILL: then SIGKILL it (what is
    not checkpointed is in the log), else QUIT.  Returns the wall time and
    the replies."""
    args = [ctx.backend(64), "-o", "stats.file=stats.tsv", "-o", "disk.unsafe_nosync=true"]
    for kv in settings:
        args += ["-o", kv]
    proc = subprocess.Popen(args, cwd=d, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                            stderr=subprocess.DEVNULL)
    t = time.monotonic()
    out = bytearray()
    got = threading.Event()

    def reader():
        pos, count = 4, 0  # (after the handshake's answer)
        while True:
            b = proc.stdout.read1(1 << 20)
            if not b:
                got.set()
                return
            out.extend(b)
            while True:  # count the whole frames
                colon = out.find(b":", pos)
                if colon < 0 or colon + 1 + int(out[pos:colon]) > len(out):
                    break
                pos = colon + 1 + int(out[pos:colon])
                count += 1
            if count >= nreplies:
                got.set()

    th = threading.Thread(target=reader)
    th.start()
    proc.stdin.write(data)
    proc.stdin.flush()
    if not got.wait(3600) or proc.poll() is not None:
        proc.kill()
        th.join()
        raise Failure("backend: exit %s before the last reply: %s" % (
            proc.returncode, bench.readfile(os.path.join(d, "backenderror"))[-500:]))
    wall = time.monotonic() - t
    if kill:
        proc.kill()
    else:
        proc.stdin.write(bench.fr("16~").encode())
    proc.stdin.close()
    proc.wait()
    th.join()
    if not kill:
        check(proc.returncode == 0, "backend exit %d" % proc.returncode)
    frames = bench.replies(bytes(out))
    check(frames is not None, "replies do not parse")
    bad = [f for f in frames if f.startswith(b"?")]
    check(failures_ok or not bad, "%d failed requests, the first %r" % (len(bad), bad[:1]))
    return wall, frames


def doc_text(i, n):
    r = random.Random(i)
    return "".join(r.choice("abcdefghijklmnopqrstuvwxyz ") for _ in range(n))


def docs_session(ndocs):
    s = bench.Session()
    docs, vers = [], []
    for i in range(ndocs):
        doc = "%s.0.%d" % (bench.ACCOUNT, i + 1)
        s.req("11~")
        s.req("35~%s~2~1~" % doc)
        s.req("0~%s~0.1.1~1~t512~%s" % (doc, doc_text(i, 512)))
        s.req("36~%s~" % doc)
        docs.append(doc)
    for i in range(0, ndocs, 10):
        s.req("13~%s~" % docs[i])
        ver = docs[i] + ".1"
        s.req("35~%s~2~1~" % ver)
        s.req("0~%s~0.1.257~1~t8~VERSION!" % ver)
        s.req("36~%s~" % ver)
        vers.append(i)
        j = (i * 7919 + 13) % ndocs
        s.req("35~%s~2~1~" % docs[i])
        s.req("27~%s~1~%s1~%s0~" % (docs[i], bench.vspec(docs[i], 11, 20),
                                    bench.vspec(docs[j], 101, 20)))
        s.req("36~%s~" % docs[i])
    s.req("35~%s~1~1~" % docs[-1])
    s.req("14~%s~" % docs[-1])
    data = "".join(s.reqs).encode()
    return data, s.n, docs


def verify_docs_session(docs, rnd, k=200):
    s = bench.Session()
    picks = rnd.sample(range(len(docs)), min(k, len(docs)))
    want = []
    for i in picks:
        s.req("35~%s~1~1~" % docs[i])
        s.req("5~1~%s" % bench.vspec(docs[i], 1, 512))
        s.req("36~%s~" % docs[i])
        want.append(b"5~1~t512~" + doc_text(i, 512).encode())
        if i % 10 == 0:
            ver = docs[i] + ".1"
            s.req("35~%s~1~1~" % ver)
            s.req("5~1~%s" % bench.vspec(ver, 1, 520))
            s.req("36~%s~" % ver)
            t = doc_text(i, 512)
            want.append(b"5~1~t520~" + (t[:256] + "VERSION!" + t[256:]).encode())
    s.req("16~")
    return "".join(s.reqs).encode(), want


BIGBUDGET = "memory.crum_budget=4000000000"  # D: nothing checkpointed for memory


def scenario_docs_one(ctx, ndocs, budget):
    """D at one size: the load (all in the log with BUDGET, a crum budget
    setting, unless memory forces checkpoints), killed, then reopened with
    the same budget -- the log replayed -- and sampled."""
    d = ctx.dir("docs-%d" % ndocs)
    data, nreq, docs = docs_session(ndocs)
    wall, _ = run_session(ctx, d, data, nreq, NOCKPT + [budget], kill=True)
    rows = killed_stats(os.path.join(d, "stats.tsv"))
    res = dict(docs=ndocs, requests=nreq, wall_s=wall, us_per_request=1e6 * wall / nreq,
               crum_peak_mb=max(x["crum_peak"] for x in rows) / 1e6,
               checkpoints=sum(x.get("ckpts", 0) for x in rows),
               records=sum(x["logged"] for x in rows),
               log_mb=os.path.getsize(os.path.join(d, "enf.log")) / 1e6)
    # replay: the log, then the sample checked, then QUIT (checkpoint)
    os.rename(os.path.join(d, "stats.tsv"), os.path.join(d, "stats-load.tsv"))
    vdata, want = verify_docs_session(docs, random.Random(ndocs))
    t = time.monotonic()
    proc = subprocess.run([ctx.backend(64), "-o", "stats.file=stats.tsv", "-o", budget,
                           "-o", "disk.unsafe_nosync=true"], cwd=d, input=vdata,
                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    total = time.monotonic() - t
    check(proc.returncode == 0, "backend after the kill: exit %d: %s" % (
        proc.returncode, bench.readfile(os.path.join(d, "backenderror"))[-500:]))
    frames = bench.replies(proc.stdout) or []
    got = [f for f in frames if f.startswith(b"5~")]
    check(got == want, "the documents after the replay differ (%d of %d retrievals match)"
          % (sum(a == b for a, b in zip(got, want)), len(want)))
    _, rows, sm = bench.parse_stats(os.path.join(d, "stats.tsv"))
    serve = sum(x["run_us"] + x["ckpt_us"] + x["reap_us"] for x in rows) / 1e6
    res["replay_s"] = total - serve  # (opening and the replay, the verification excluded)
    res["replay_us_per_record"] = 1e6 * res["replay_s"] / max(res["records"], 1)
    res["budget"] = budget
    res["ckpt_writes"] = int(sm.get("writes", 0))
    res["store"] = store_sizes(d)
    res["crum_bytes_per_doc"] = res["crum_peak_mb"] * 1e6 / ndocs
    return res


def scenario_docs(ctx, ndocs):
    small = scenario_docs_one(ctx, ndocs // 4, BIGBUDGET)
    big = scenario_docs_one(ctx, ndocs, BIGBUDGET)
    check(big["checkpoints"] == 0,
          "%d documents: memory forced %d checkpoints with a budget of 4 GB" % (
              ndocs, big["checkpoints"]))
    deflt = scenario_docs_one(ctx, ndocs, "memory.crum_budget=128000000")
    for r in (small, big):
        check(r["crum_bytes_per_doc"] <= BOUNDS["docs_crum_bytes_per_doc"],
              "%d documents: %.0f bytes of crums per document (bound %d)"
              % (r["docs"], r["crum_bytes_per_doc"], BOUNDS["docs_crum_bytes_per_doc"]))
        check(r["us_per_request"] <= BOUNDS["docs_us_per_request"],
              "%d documents: %.0f us per request (bound %.0f)"
              % (r["docs"], r["us_per_request"], BOUNDS["docs_us_per_request"]))
        check(r["replay_us_per_record"] <= BOUNDS["replay_us_per_record"],
              "%d documents: replay %.0f us per record (bound %.0f)"
              % (r["docs"], r["replay_us_per_record"], BOUNDS["replay_us_per_record"]))
    g1 = big["us_per_request"] / small["us_per_request"]
    g2 = big["replay_us_per_record"] / max(small["replay_us_per_record"], 1e-9)
    check(g1 <= BOUNDS["docs_growth"], "per-request time grows %.2fx from %d to %d documents"
          % (g1, small["docs"], big["docs"]))
    check(g2 <= BOUNDS["docs_growth"], "replay time per record grows %.2fx from %d to %d "
          "documents" % (g2, small["docs"], big["docs"]))
    return dict(quarter=small, whole=big, default_budget=deflt, growth_request=g1,
                growth_replay=g2)



def scenario_versions(ctx, nver):
    d = ctx.dir("versions")
    s = bench.Session()
    doc = "%s.0.1" % bench.ACCOUNT
    base = doc_text(1, 1000)
    s.req("11~")
    s.req("35~%s~2~1~" % doc)
    s.req("0~%s~0.1.1~1~t1000~%s" % (doc, base))
    s.req("36~%s~" % doc)
    for k in range(1, nver + 1):
        s.req("13~%s~" % doc)
        ver = "%s.%d" % (doc, k)
        s.req("35~%s~2~1~" % ver)
        s.req("0~%s~0.1.%d~1~t6~v%05d" % (ver, 1 + (k * 37) % 1000, k % 100000))
        s.req("36~%s~" % ver)
    nmade = s.n
    s.req("35~%s~1~1~" % doc)
    for k in range(1, nver + 1):
        ver = "%s.%d" % (doc, k)
        s.req("35~%s~1~1~" % ver)
        s.req("10~1~%s1~%s" % (bench.vspec(doc, 1, 1000), bench.vspec(ver, 1, 1006)))
        s.req("36~%s~" % ver)
    # a chain of versions of versions (from the first version, which has
    # none) until the tumbler's places run out
    chain = [doc + ".1"]
    for _ in range(16):
        s.req("13~%s~" % chain[-1])
        chain.append(chain[-1] + ".1")
    s.req("14~%s~" % doc)
    wall, frames = run_session(ctx, d, "".join(s.reqs).encode(), s.n, NOCKPT, kill=False,
                               failures_ok=True)
    made = frames[:nmade]
    bad = [f for f in made if f.startswith(b"?")]
    check(not bad, "making the versions: %d failed, the first %r" % (len(bad), bad[:1]))
    rel = frames[nmade + 2:nmade + 1 + 3 * nver:3]  # (open, then per version open, 10, close)
    check(len(rel) == nver and all(f.startswith(b"10~") for f in rel),
          "SHOWRELATIONOF2VERSIONS: %r" % [f for f in rel if not f.startswith(b"10~")][:1])
    cr = [f for f in frames if f.startswith(b"13~") or f.startswith(b"?")][-16:]
    ok = 0
    for f, want in zip(cr, chain[1:]):
        if f != ("13~%s~" % want).encode():
            break
        ok += 1
    # (then refused with code 2; the versions after it do not exist: code 4)
    check(ok >= 1 and ok < 16 and cr[ok].startswith(b"?2~") and
          all(f.startswith(b"?") for f in cr[ok:]),
          "the chain of versions: %d made, then %r (expected code 2)" % (ok, cr[ok:ok + 1]))
    _, rows, sm = bench.parse_stats(os.path.join(d, "stats.tsv"))
    res = dict(versions=nver, chain_depth=ok, requests=len(rows), wall_s=wall,
               us_per_request=1e6 * wall / len(rows))
    res.update(summary_of(rows, sm))
    res["store"] = store_sizes(d)
    check(res["us_per_request"] <= BOUNDS["versions_us_per_request"],
          "versions: %.0f us per request (bound %.0f)" % (res["us_per_request"],
                                                          BOUNDS["versions_us_per_request"]))
    return res


def scenario_long(ctx, n):
    d = ctx.dir("long")
    wall, _ = _run_long(ctx, d, bench.long_session(n, random.Random(1)), n)
    _, rows, sm = bench.parse_stats(os.path.join(d, "stats.tsv"))
    k = len(rows) // 10
    first = sum(x["run_us"] + x["ckpt_us"] for x in rows[2:k]) / max(k - 2, 1)
    last = sum(x["run_us"] + x["ckpt_us"] for x in rows[-k:]) / k
    res = dict(inserts=n, requests=len(rows), wall_s=wall,
               first_tenth_us=first, last_tenth_us=last, growth=last / first)
    res.update(summary_of(rows, sm))
    res["store"] = store_sizes(d)
    check(res["growth"] <= BOUNDS["long_growth"],
          "long session: the last tenth's requests take %.2fx the first's (bound %.1f)"
          % (res["growth"], BOUNDS["long_growth"]))
    return res


def _run_long(ctx, d, data, n):
    args = [ctx.backend(64), "-o", "stats.file=stats.tsv", "-o", "disk.unsafe_nosync=true"]
    t = time.monotonic()
    proc = subprocess.run(args, cwd=d, input=data,
                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    wall = time.monotonic() - t
    check(proc.returncode == 0, "backend exit %d" % proc.returncode)
    frames = bench.replies(proc.stdout)
    check(frames is not None and frames[-1] == b"16~", "long session: replies incomplete")
    bad = [f for f in frames if f.startswith(b"?")]
    check(not bad, "long session: %d failed requests, the first %r" % (len(bad), bad[:1]))
    check(len(frames) == 2 * n + 3, "long session: %d replies" % len(frames))
    return wall, frames


# ---------------------------------------------------------------------------
# G: the small build
# ---------------------------------------------------------------------------

def scenario_small_build(ctx):
    d = ctx.dir("small-build")
    drop = os.path.join(d, "drop")
    os.mkdir(drop)
    imax = (1 << 31) - 2  # a new document's room (doimportdocument(): XU_INT_MAX - 1)
    make_sparse(os.path.join(drop, "over"), imax + 1)
    offs = make_sparse(os.path.join(drop, "max"), imax)
    with open(os.path.join(drop, "one"), "wb") as f:
        f.write(b"x")
    dm = Daemon(ctx.daemon(32), d, ["import.directory=" + drop, "stats.file=stats.tsv",
                                    "disk.unsafe_nosync=true"])
    dm.start()
    res = {}
    try:
        c = dm.conn()
        r = req_any(c, "40~t4~over").decode()
        check(r.startswith("?2~"), "an import of 2^31 - 1 bytes in the small build: %s" % r)
        check(not os.path.isdir(os.path.join(d, "enf.seg")) or
              tree_bytes(os.path.join(d, "enf.seg")) == 0,
              "a refused import left bytes: %s" % store_sizes(d))
        t = time.monotonic()
        r = req(c, "40~t3~max").decode()
        res["import_s"] = time.monotonic() - t
        check(r.startswith("40~") and r.endswith("~%d~" % imax), "an import of 2^31 - 2: %s" % r)
        doc = r[3:].split("~")[0]
        req(c, "35~%s~2~1~" % doc)
        check_file_in(c, doc, 1, imax, offs, "the small build's document")
        r = req_any(c, "39~%s~0.1.%d~t3~one" % (doc, imax + 1)).decode()
        check(r.startswith("?2~"), "one byte more in the small build: %s" % r)
        res["one_more"] = r
        r = req_any(c, "0~%s~0.1.1~1~t2~yz" % doc).decode()
        check(r.startswith("?2~"), "an insert into the full document: %s" % r)
        res["insert"] = r
        res["store"] = store_sizes(d)
        c.close()
        dm.stop()
    finally:
        if dm.proc and dm.proc.poll() is None:
            dm.kill()
    return res


# ---------------------------------------------------------------------------
# H: retrievals of more than 2 GiB
# ---------------------------------------------------------------------------

# Known bugs (REVIEW(c17) notes) that H shows, by platform: an xfail case
# as in the unit tests -- its failure is expected (XFAIL), a pass is an
# XPASS (the note to be replaced by a fix).
XFAIL = {
    "daemon-reply": ("darwin", "NEW-socketbe.c:write-over-INT_MAX"),
    "daemon-read": ("darwin", "NEW-disk.c:pread-over-INT_MAX"),
    "backend-read": ("darwin", "NEW-disk.c:pread-over-INT_MAX"),
}


def check_big_reply(reply, n, size, offs, what):
    head = b"5~1~t%d~" % n
    check(reply.startswith(head) and len(reply) == len(head) + n,
          "%s: reply of %d bytes: %r" % (what, len(reply), reply[:80]))
    want = expected(size, offs, 0, n)  # (markers may overlap: in their order)
    if memoryview(reply)[len(head):] != want:
        i = next(k for k in range(0, n, 1 << 20)
                 if reply[len(head) + k:len(head) + k + (1 << 20)] != want[k:k + (1 << 20)])
        raise Failure("%s: the bytes differ in the MiB from %d" % (what, i))


def scenario_big_retrieve(ctx):
    """One retrieval of 2^31 - 1 bytes and one of 2^31 + 16, from one
    extent (an import of 4 GiB + 4 KiB), through the daemon and `backend`;
    each reply checked whole."""
    d = ctx.dir("big-retrieve")
    drop = os.path.join(d, "drop")
    os.mkdir(drop)
    size = SEG + 4096
    offs = make_sparse(os.path.join(drop, "big"), size)
    outcomes = {}
    dm = Daemon(ctx.daemon(64), d, ["import.directory=" + drop, "disk.unsafe_nosync=true"])
    dm.start()
    try:
        c = dm.conn()
        r = req(c, "40~t3~big").decode()
        doc = r[3:].split("~")[0]
        req(c, "35~%s~1~1~" % doc)
        for case, n in (("daemon-reply", (1 << 31) - 1), ("daemon-read", (1 << 31) + 16)):
            try:
                if c is None:
                    c = dm.conn()
                    req(c, "35~%s~1~1~" % doc)
                check_big_reply(req_any(c, "5~1~" + bench.vspec(doc, 1, n)), n, size, offs,
                                "%s: %d bytes" % (case, n))
                outcomes[case] = None
            except Failure as e:
                outcomes[case] = str(e)
                c = None  # (dropped, or the engine restarted)
            check(dm.proc.poll() is None, "the daemon died")
        if c is not None:
            c.close()
        dm.stop()
    finally:
        if dm.proc and dm.proc.poll() is None:
            dm.kill()
    n = (1 << 31) + 16
    sess = (b"\nP2~" + bench.fr("35~%s~1~1~" % doc).encode() +
            bench.fr("5~1~" + bench.vspec(doc, 1, n)).encode() + bench.fr("16~").encode())
    p = subprocess.run([ctx.backend(64), "-o", "disk.unsafe_nosync=true"], cwd=d, input=sess,
                       stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    try:
        frames = bench.replies(p.stdout) or []
        check(p.returncode == 0 and len(frames) == 3, "backend: exit %d, %d replies"
              % (p.returncode, len(frames)))
        check_big_reply(frames[1], n, size, offs, "backend-read: %d bytes" % n)
        outcomes["backend-read"] = None
    except Failure as e:
        outcomes["backend-read"] = str(e)
    return outcomes


# ---------------------------------------------------------------------------

class Context:
    def __init__(self, a):
        self.a = a
        self.work = tempfile.mkdtemp(prefix="xularge.", dir=a.work)
        self._bin = {}

    def dir(self, name):
        d = os.path.join(self.work, name)
        shutil.rmtree(d, ignore_errors=True)
        os.mkdir(d)
        return d

    def daemon(self, bits):
        if ("d", bits) not in self._bin:
            self._bin[("d", bits)] = bench.daemon_for(ROOT, bits)
        return self._bin[("d", bits)]

    def backend(self, bits):
        if ("b", bits) not in self._bin:
            self._bin[("b", bits)] = bench.backend_for(2048, bits)
        return self._bin[("b", bits)]

    def done(self, name):
        if self.a.keep:
            k = os.path.join(self.a.keep, name)
            shutil.rmtree(k, ignore_errors=True)
            shutil.move(os.path.join(self.work, name), k)
        else:
            shutil.rmtree(os.path.join(self.work, name), ignore_errors=True)


def main():
    ap = argparse.ArgumentParser(usage=__doc__)
    ap.add_argument("--tier", choices=sorted(TIERS), default="medium")
    ap.add_argument("--only", default="A,B,C,D,E,F,G,H")
    ap.add_argument("--json", default="large-results.json")
    ap.add_argument("--keep")
    ap.add_argument("--work")
    a = ap.parse_args()
    t = TIERS[a.tier]
    ctx = Context(a)
    plan = {
        "A": ("import-clone", lambda: scenario_import(ctx, t["clone"], copy=False)),
        "B": ("import-copy", lambda: scenario_import(ctx, t["copy"], copy=True)),
        "C": ("upload", lambda: scenario_upload(ctx, t["upload"])),
        "D": ("docs", lambda: scenario_docs(ctx, t["docs"])),
        "E": ("versions", lambda: scenario_versions(ctx, t["versions"])),
        "F": ("long", lambda: scenario_long(ctx, t["long"])),
        "G": ("small-build", lambda: scenario_small_build(ctx)),
        "H": ("big-retrieve", lambda: scenario_big_retrieve(ctx)),
    }
    results = {}
    if os.path.exists(a.json):
        with open(a.json) as f:
            results = json.load(f)
    rev = bench.tree_label(ROOT)
    failed, xfailed = [], []
    try:
        for key in a.only.split(","):
            name, fn = plan[key]
            t0 = time.monotonic()
            print("%s %-13s ..." % (key, name), end="", flush=True)
            try:
                res = fn()
                err = None
                if key == "H":  # known bugs: XFAIL / XPASS, as in the unit tests
                    res, cases, bad = {}, res, []
                    for case, why in cases.items():
                        plat, ref = XFAIL[case]
                        if why and plat == sys.platform:
                            res[case] = "XFAIL %s: %s" % (ref, why)
                            xfailed.append(ref)
                        elif why:
                            res[case] = "FAIL: " + why
                            bad.append(res[case])
                        elif plat == sys.platform:
                            res[case] = "XPASS %s (the bug seems fixed: drop the xfail)" % ref
                            bad.append(res[case])
                        else:
                            res[case] = "PASS"
                    err = "; ".join(bad) or None
            except (Failure, OSError, RuntimeError, ValueError, KeyError) as e:
                res, err = {}, "%s: %s" % (type(e).__name__, e)
            res.update(error=err, tier=a.tier, commit=rev, seconds=time.monotonic() - t0,
                       date=time.strftime("%Y-%m-%d"), platform=sys.platform)
            results["%s/%s" % (a.tier, name)] = res
            with open(a.json, "w") as f:
                json.dump(results, f, indent=1, sort_keys=True)
            print(" %s (%.0f s)" % ("FAIL: " + err if err else "ok", res["seconds"]), flush=True)
            if err:
                failed.append(key)
            for dname in os.listdir(ctx.work):
                ctx.done(dname)
            if not err:
                print("   " + json.dumps({k: v for k, v in res.items() if k not in (
                    "error", "tier", "commit", "date", "platform", "seconds")}, sort_keys=True))
    finally:
        shutil.rmtree(ctx.work, ignore_errors=True)
    if failed:
        sys.exit("large: %d scenario(s) failed: %s" % (len(failed), ",".join(failed)))
    if xfailed and os.environ.get("KNOWN_BUGS_OK") != "1":
        sys.exit("large: every scenario passed apart from %d expected failure(s) (known bugs: "
                 "%s); KNOWN_BUGS_OK=1 accepts them" % (len(xfailed), ", ".join(sorted(set(xfailed)))))
    print("large: all %d scenarios passed%s" % (len(a.only.split(",")), " (%d expected failures)"
                                                 % len(xfailed) if xfailed else ""))


if __name__ == "__main__":
    main()
