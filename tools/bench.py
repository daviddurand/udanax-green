#!/usr/bin/env python3
"""Production-size benchmarks of the backend (docs/storage.md 2.11, TODO 33).

Usage:
  tools/bench.py run [options]        build, run the suite, write JSON results
  tools/bench.py report RESULTS.json  print the results as Markdown tables
  tools/bench.py concurrent [options] concurrent clients of backenddaemon
  tools/bench.py relation [options]   SHOWRELATIONOF2VERSIONS of fragmented versions

Each configuration (block size x crum budget) is a timing build
(`make DEBUG=none CHECK=none BLOCKSIZE=N`, built on demand) run with
`-o memory.crum_budget=...`, `-o stats.file=...` (per-request counters,
src/stats.c) and, unless --sync, `-o disk.unsafe_nosync=true`: the syncs
(one per changing request, of the request log, ~4 ms here, and those of
the occasional checkpoint) would otherwise dominate.  The request log's
checkpoint triggers are the backend's defaults unless --set changes them
(e.g. --set log.checkpoint_requests=1: a checkpoint per changing request,
as before the log).

Sizes (--sizes):
  small   200 documents of 4 KB, 20 versions, 200 links
  medium  2,000 documents of 8 KB, 200 versions, 2,000 links
  long    one document, N inserts of 40 characters at random places, each
          followed by a retrieval (--long-n, default 8000); the session of
          the old tools/bench-inserts.py and of the tables in
          docs/history/storage.md section 6

For small and medium, a `load` session creates the documents (text in
800-character inserts, appended), the versions (each edited a little) and
the links, in a fresh directory; then each workload runs in its own
backend process on a copy of that enf.enf (so it starts with a cold cache):
  edit       5 requests per document: inserts, deletes, rearranges, copies
             (transclusions) and retrievals of 40 characters, on documents
             chosen with a Zipf distribution (a hot set)
  read-hot   10 retrievals of 200 characters per document, Zipf-distributed
             over the documents: mostly cache hits once warm
  read-cold  the same, uniform over the documents: with a working set larger
             than the budget, mostly misses
  links      follow every link and retrieve its target, find the documents
             containing random spans, compare every version with its original
Every reply is checked: a session with a failed request (a failure reply,
"?CODE~MESSAGE") or an incomplete one is reported as an error.  The report also gives the shape
of the trees in memory at the end of each session (heights, mean sons per
node; src/stats.c, "# trees").

Options for run:
  --sizes small,medium,long   --budgets 3,16,64,256 (MB)
  --blocks 1024,2048          --long-n 8000   --seed 1
  --sync                      keep the syncs (wall time then includes them)
  --out FILE                  results (JSON, default bench-results.json);
                              appended to, so runs can be split up
  --keep DIR                  keep the databases and stats files in DIR
  --set KEY=VALUE             another backend setting (-o), e.g.
                              memory.crum_low_water=90; repeatable, kept
                              with the results
  --word-bits 64              the digit width (64, the ordinary build, or 32)
  --places 20                 digits a tumbler holds (the Makefile's PLACES,
                              an even number from 12 to 32), kept with the
                              results with the word width
  --check AREAS               build with CHECK=AREAS (e.g. tumbler; the
                              consistency checks, headers/debug.h) instead
                              of CHECK=none, to measure what they cost;
                              kept with the results
  --measure DIR               run the measurement build (make MEASURE=1: the
                              work of the edits and the tumbler operations
                              by call site, TODO 67) and copy each session's
                              stats file to DIR, with the backend's path;
                              tools/editwork.py summarizes them.  Its
                              timings are not the engine's.
  --profile DIR               profile each session with macOS sample(1)
                              (every millisecond) into
                              DIR/SIZE-BLOCK-BUDGET-PHASE-wW-pP.txt;
                              summarize with tools/profile.py

Concurrent clients (TODO 51, group commit): `concurrent` starts the timing
build of backenddaemon (with its syncs: no disk.unsafe_nosync) in a fresh
directory on a free port, with -o stats.file=stats.tsv, once per client
count.  Each client is a thread with its own TCP connection: handshake,
login (XACCOUNT 0.1.1.0.1), then it creates --docs documents of its own,
opens them for writing and gives each 1,600 characters (not timed); then,
all clients starting together, --requests requests of the edit mix on its
own documents (inserts, deletes, rearranges, copies between them and
retrievals of 40 characters, in the proportions of `edit`), each sent when
the previous reply has come (a closed loop) and timed; every reply is
checked.  The daemon is then stopped with SIGINT, and the log's records
and syncs are read from its stats summary (`logged`, `logsyncs`, `syncs`;
whole run, setup included).  Before group commit the summary has no
`logsyncs`: the log was synced once per record (reported as n/a).
  --clients 1,4,16            client counts, one daemon run each
  --requests N                timed requests per client (default 200)
  --docs N                    documents per client (default 2, at least 2)
  --build-dir DIR             build the timing daemon in this source tree
                              (e.g. a git worktree of master) instead of
                              this one
  --daemon PATH               use this backenddaemon binary, unbuilt
  --label TEXT                name of the build in the results (default:
                              the source tree's commit)
  --json OUT                  results (JSON, appended to; default
                              bench-concurrent.json), printed as a table by
                              `report OUT`
  --set KEY=VALUE, --seed N, --word-bits, --keep DIR (as for run)

SHOWRELATIONOF2VERSIONS of large, fragmented versions (TODO 58):
`relation` runs the timing build of backend once per size N, in a fresh
directory (not timed: the setup).  S is 2N bytes typed in one insert; D
is every other byte of S, copied in one COPY of N V-spans (N pieces whose
I-addresses are not consecutive: D's POOM has N bottom crums); D.1 is a
version of D, into which a byte is then inserted after every other one of
its pieces (N/2 inserts).  Three requests are timed (run_us from the
stats file): D with S (N pieces with one, N pairs, none merged), D with a
version of D made first (N pieces with N, one pair: N merged), and D with
the edited D.1 (N with about 3N/2, N/2 pairs).  Every reply is checked
(the first two exactly).
  --pieces 1000,4000,16000    the sizes N
  --build-dir DIR, --backend PATH, --label TEXT
                              as --build-dir, --daemon and --label for
                              concurrent (the binary is backend)
"""
import argparse
import bisect
import json
import os
import random
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ACCOUNT = "0.1.1.0.1"
CHUNK = 800  # characters per insert: under GRANTEXTLENGTH at 1 KB blocks (863)
SIZES = {
    "small": dict(docs=200, kb=4),
    "medium": dict(docs=2000, kb=8),
}
REQNAMES = {0: "insert", 2: "copy", 3: "rearrange", 5: "retrieve", 10: "showrelation",
            11: "create", 12: "delete", 13: "version", 16: "quit", 18: "followlink",
            22: "finddocs", 27: "createlink", 35: "open", 36: "close"}


def fr(req):
    return "%d:%s" % (len(req), req)


class Text:
    """Random lowercase text, sliced from a pool (fast for megabytes)."""

    def __init__(self, rnd):
        self.rnd = rnd
        self.pool = "".join(rnd.choice("abcdefghijklmnopqrstuvwxyz     ") for _ in range(1 << 16))

    def get(self, n):
        out = []
        while n > 0:
            k = min(n, 4096)
            i = self.rnd.randrange(len(self.pool) - k)
            out.append(self.pool[i:i + k])
            n -= k
        return "".join(out)


class Zipf:
    def __init__(self, n, s, rnd):
        self.rnd = rnd
        self.perm = list(range(n))
        rnd.shuffle(self.perm)  # which documents are hot
        acc, self.cum = 0.0, []
        for k in range(1, n + 1):
            acc += 1.0 / k ** s
            self.cum.append(acc)

    def pick(self):
        return self.perm[bisect.bisect_left(self.cum, self.rnd.random() * self.cum[-1])]


class Session:
    """A FEBE session as one input; documents opened as needed."""

    def __init__(self):
        self.reqs = ["\nP2~"]
        self.open = {}  # doc -> 1 (read) or 2 (write)
        self.n = 0

    def req(self, r):
        self.reqs.append(fr(r))
        self.n += 1

    def ensure(self, doc, mode):
        have = self.open.get(doc)
        if have is not None and have >= mode:
            return
        if have is not None:
            self.req("36~%s~" % doc)
        self.req("35~%s~%d~1~" % (doc, mode))
        self.open[doc] = mode

    def close(self, doc):
        if doc in self.open:
            self.req("36~%s~" % doc)
            del self.open[doc]

    def data(self):
        return ("".join(self.reqs) + fr("16~")).encode()


def vspec(doc, start, width):
    return "v~%s~1~0.1.%d~1.%d~" % (doc, start, width)


# ---------------------------------------------------------------------------
# Workloads.  The state of a database (documents and their lengths, versions,
# links) is kept by the harness: everything is generated deterministically.
# ---------------------------------------------------------------------------

def load_session(size, rnd):
    p = SIZES[size]
    text = Text(rnd)
    s = Session()
    docs, lengths = [], []
    for i in range(p["docs"]):
        doc = "%s.0.%d" % (ACCOUNT, i + 1)
        s.req("11~")
        s.ensure(doc, 2)
        n = p["kb"] * 1024
        pos = 1
        while n > 0:
            k = min(n, CHUNK)
            s.req("0~%s~0.1.%d~1~t%d~%s" % (doc, pos, k, text.get(k)))
            pos += k
            n -= k
        s.close(doc)
        docs.append(doc)
        lengths.append(pos - 1)
    versions = []  # (version, original index)
    for i in range(0, len(docs), 10):
        doc = docs[i]
        s.req("13~%s~" % doc)
        ver = doc + ".1"
        s.ensure(ver, 2)
        for _ in range(3):
            s.req("0~%s~0.1.%d~1~t40~%s" % (ver, rnd.randint(1, lengths[i]), text.get(40)))
        s.close(ver)
        versions.append((ver, i))
    links = []  # (link, from index, to index, from start, to start)
    nlinks = [0] * len(docs)
    for _ in range(len(docs)):
        a = rnd.randrange(len(docs))
        b = rnd.randrange(len(docs))
        fa = rnd.randint(1, lengths[a] - 20)
        fb = rnd.randint(1, lengths[b] - 20)
        s.ensure(docs[a], 2)
        s.req("27~%s~1~%s1~%s0~" % (docs[a], vspec(docs[a], fa, 20), vspec(docs[b], fb, 20)))
        nlinks[a] += 1
        links.append(("%s.0.2.%d" % (docs[a], nlinks[a]), a, b, fa, fb))
        s.close(docs[a])
    state = dict(docs=docs, lengths=lengths, versions=versions, links=links)
    return s, state


def edit_session(state, rnd):
    docs, lengths = state["docs"], list(state["lengths"])
    text = Text(rnd)
    z = Zipf(len(docs), 1.1, rnd)
    s = Session()
    for _ in range(5 * len(docs)):
        i = z.pick()
        doc = docs[i]
        s.ensure(doc, 2)
        L = lengths[i]
        op = rnd.random()
        if op < 0.50 or L < 200:
            s.req("0~%s~0.1.%d~1~t40~%s" % (doc, rnd.randint(1, L + 1), text.get(40)))
            lengths[i] += 40
        elif op < 0.70:
            s.req("12~%s~0.1.%d~1.40~" % (doc, rnd.randint(1, L - 40)))
            lengths[i] -= 40
        elif op < 0.80:
            a, b, c = sorted(rnd.sample(range(1, L + 1), 3))
            s.req("3~%s~3~0.1.%d~0.1.%d~0.1.%d~" % (doc, a, b, c))
        elif op < 0.85:
            j = z.pick()
            if j == i:
                j = (i + 1) % len(docs)
            s.ensure(docs[j], 2)
            s.req("2~%s~0.1.%d~1~%s" % (doc, rnd.randint(1, L + 1),
                                        vspec(docs[j], rnd.randint(1, lengths[j] - 40), 40)))
            lengths[i] += 40
        else:
            s.req("5~1~%s" % vspec(doc, rnd.randint(1, L - 40), 40))
    return s


def read_session(state, rnd, hot):
    docs, lengths = state["docs"], state["lengths"]
    z = Zipf(len(docs), 1.1, rnd) if hot else None
    s = Session()
    for _ in range(10 * len(docs)):
        i = z.pick() if hot else rnd.randrange(len(docs))
        s.ensure(docs[i], 1)
        s.req("5~1~%s" % vspec(docs[i], rnd.randint(1, lengths[i] - 200), 200))
    return s


def links_session(state, rnd):
    docs, lengths = state["docs"], state["lengths"]
    s = Session()
    for link, a, b, fa, fb in state["links"]:
        s.req("18~2~%s~" % link)
        s.ensure(docs[b], 1)
        s.req("5~1~%s" % vspec(docs[b], fb, 20))
    for _ in range(len(docs) // 5):
        i = rnd.randrange(len(docs))
        s.req("22~1~%s" % vspec(docs[i], rnd.randint(1, lengths[i] - 20), 20))
    for ver, i in state["versions"]:
        s.ensure(docs[i], 1)
        s.ensure(ver, 1)
        s.req("10~1~%s1~%s" % (vspec(docs[i], 1, lengths[i]), vspec(ver, 1, lengths[i])))
    return s


def long_session(n, rnd):
    """The session of the old tools/bench-inserts.py (same requests for a
    seed): N inserts of 40 characters at random places, each retrieved."""
    doc = "0.1.1.0.1.0.1~"
    out = ["\nP2~", fr("11~"), fr("35~%s2~1~" % doc)]
    length = 0
    for _ in range(n):
        pos = rnd.randint(1, length + 1)
        text = "".join(rnd.choice("abcdefghijklmnopqrstuvwxyz ") for _ in range(39))
        text = "%-39s\n" % text[:39]
        out.append(fr("0~%s0.1.%d~1~t%d~%s" % (doc, pos, len(text), text)))
        out.append(fr("5~1~v~%s1~0.1.%d~1.%d~" % (doc, pos, len(text))))
        length += len(text)
    out.append(fr("16~"))
    return "".join(out).encode()


# ---------------------------------------------------------------------------
# Running
# ---------------------------------------------------------------------------

def timing_build(tree, *settings):
    """Build the timing build (DEBUG=none CHECK=none, the default) of source
    tree TREE with SETTINGS (e.g. "WORD_BITS=64") and return its build
    directory.  A tree older than `make build-dir` builds into the
    directory such a tree used, w<W>-anative[-b<N>]-dnone-cnone."""
    make = ["make", "-s", "-C", tree, "DEBUG=none", "CHECK=none", *settings]
    subprocess.run(make + ["-j8"], check=True, stdout=subprocess.DEVNULL)
    r = subprocess.run(make + ["build-dir"], stdout=subprocess.PIPE,
                       stderr=subprocess.DEVNULL, text=True)
    if r.returncode == 0 and r.stdout.strip():
        return os.path.join(tree, r.stdout.strip())
    s = dict(x.split("=", 1) for x in settings)
    block = int(s.get("BLOCKSIZE", 2048))
    return os.path.join(tree, "build", "w%s-anative%s-dnone-cnone"
                        % (s.get("WORD_BITS", 64), "" if block == 2048 else "-b%d" % block))


def backend_for(block, word_bits, places=20, measure=False, check="none"):
    return os.path.join(timing_build(ROOT, "WORD_BITS=%d" % word_bits, "BLOCKSIZE=%d" % block,
                                     "PLACES=%d" % places, *(["MEASURE=1"] if measure else []),
                                     *(["CHECK=%s" % check] if check != "none" else [])),
                        "backend")


def parse_stats(path):
    rows, summary, config = [], {}, {}
    with open(path) as f:
        header = None
        for line in f:
            line = line.rstrip("\n")
            if line.startswith("# summary"):
                summary.update(kv.split("=") for kv in line.split()[2:])
            elif line.startswith("# layout"):
                summary.update(kv.split("=") for kv in line.split()[2:])
            elif line.startswith("# trees"):
                summary.update(kv.split("=") for kv in line.split()[2:])
            elif line.startswith("# tumblers"):
                summary.update(("tumblers:" + k, v) for k, v in
                               (kv.split("=") for kv in line.split()[2:]))
            elif line.startswith("# xanadu stats:"):
                config = dict(kv.split("=") for kv in line.split()[3:])
            elif line.startswith("#"):
                continue
            elif header is None:
                header = line.split("\t")
            else:
                rows.append(dict(zip(header, map(int, line.split("\t")))))
    return config, rows, summary


def replies(out):
    """The replies in a session's output: the handshake answer ("\nP2~"
    and the store's default account, "0.1.1.0.1~"), then frames, "LENGTH:"
    and the reply.  None if the output does not parse (a reply cut off)."""
    if not out.startswith(b"\nP2~"):
        return None
    tilde = out.find(b"~", 4)
    if tilde < 0:
        return None
    pos, frames = tilde + 1, []
    while pos < len(out):
        colon = out.find(b":", pos)
        if colon < 0 or not out[pos:colon].isdigit():
            return None
        end = colon + 1 + int(out[pos:colon])
        if end > len(out):
            return None
        frames.append(out[colon + 1:end])
        pos = end
    return frames


def run_backend(backend, data, cwd, budget, sync, extra, profile=None):
    args = [backend, "-o", "memory.crum_budget=%d" % budget, "-o", "stats.file=stats.tsv"]
    for kv in extra:
        args += ["-o", kv]
    if not sync:
        args += ["-o", "disk.unsafe_nosync=true"]
    start = time.monotonic()
    if profile:
        # macOS sample(1) on the running backend, every millisecond, until it
        # exits; the report goes to PROFILE (summarized by tools/profile.py).
        p = subprocess.Popen(args, cwd=cwd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE)
        sampler = subprocess.Popen(["sample", str(p.pid), "3600", "1", "-mayDie",
                                    "-file", profile],
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        out, err = p.communicate(data)
        sampler.wait()
        proc = subprocess.CompletedProcess(args, p.returncode, out, err)
    else:
        proc = subprocess.run(args, input=data, cwd=cwd, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE)
    wall = time.monotonic() - start
    frames = replies(proc.stdout)
    complete = bool(frames) and frames[-1] == b"16~"
    failed = [r for r in frames or [] if r.startswith(b"?")]
    error = None
    if proc.returncode != 0 or not complete:
        error = "exit %d, %s" % (proc.returncode, "complete" if complete else "incomplete")
    elif failed:
        error = "%d failed requests (first: %s)" % (len(failed), failed[0].decode(errors="replace"))
    if error:
        try:
            with open(os.path.join(cwd, "backenderror"), errors="replace") as f:
                error += ": " + f.read()[-500:]
        except OSError:
            pass
    config, rows, summary = parse_stats(os.path.join(cwd, "stats.tsv"))
    segdir = os.path.join(cwd, "enf.seg")
    seg = sum(os.path.getsize(os.path.join(segdir, f)) for f in os.listdir(segdir)) \
        if os.path.isdir(segdir) else 0
    return dict(wall=wall, error=error, rows=rows, summary=summary, config=config, frames=frames,
                enf=os.path.getsize(os.path.join(cwd, "enf.enf")), seg=seg)


def layout(rows, sm, cfg):
    """Where the checkpoints' blocks went (stats.c: wruns, wspan, free_*,
    "# layout"): runs of consecutive blocks per checkpoint, the gaps
    between them, and the free stretches of enf.enf."""
    ckpts = [x for x in rows if x.get("wruns", 0) > 0]
    if not ckpts:
        return {}
    blocks = sum(x["wblocks"] for x in ckpts)
    runs = sum(x["wruns"] for x in ckpts)
    hist = {}
    for k, v in sm.items():
        name, _, size = k.rpartition("_")
        if name in ("wrun", "wgap", "freeckpt", "freeend"):
            hist.setdefault(name, {})[int(size)] = int(v)
    return dict(
        ckpts=len(ckpts), blocks_per_ckpt=blocks / len(ckpts), runs_per_ckpt=runs / len(ckpts),
        blocks_per_run=blocks / runs,
        kb_per_ckpt=blocks * int(cfg.get("blocksize", 1024)) / 1024 / len(ckpts),
        pages4k_per_ckpt=sum(x.get("w4k", 0) for x in ckpts) / len(ckpts),
        pages16k_per_ckpt=sum(x.get("w16k", 0) for x in ckpts) / len(ckpts),
        one_run_pct=100.0 * sum(1 for x in ckpts if x["wruns"] == 1) / len(ckpts),
        span_per_ckpt=sum(x["wspan"] for x in ckpts) / len(ckpts),
        free_ext_mean=sum(x["free_ext"] for x in ckpts) / len(ckpts),
        free_pct_mean=sum(100.0 * x["free_blocks"] / x["highwater"] for x in ckpts) / len(ckpts),
        highwater=int(sm.get("highwater", 0)), free_ext=int(sm.get("free_ext", 0)),
        free_blocks=int(sm.get("free_blocks", 0)), free_max=int(sm.get("free_max", 0)),
        hist=hist)


def summarize(r):
    rows, sm = r["rows"], r["summary"]
    if rows and "logged" in rows[0]:
        changing = [x for x in rows if x["logged"] or x["ckpts"]]
    else:  # results from before the request log (TODO 4)
        changing = [x for x in rows if x["ckpt_us"] > 0]
    checkpoints = int(sm.get("checkpoints", len(changing)))
    syncs = int(sm.get("syncs", 0))
    reaping = [x for x in rows if x["reaps"] > 0]
    times = sorted(x["run_us"] + x["ckpt_us"] + x["reap_us"] for x in rows) or [0]
    byreq = {}
    for x in rows:
        name = REQNAMES.get(x["req"], str(x["req"]))
        b = byreq.setdefault(name, [0, 0, 0])
        b[0] += 1
        b[1] += x["run_us"]
        b[2] += x["reads"]
    return dict(
        requests=len(rows), changing=len(changing), error=r["error"],
        wall_s=r["wall"], cpu_s=float(sm.get("user_s", 0)) + float(sm.get("sys_s", 0)),
        run_s=sum(x["run_us"] for x in rows) / 1e6,
        ckpt_s=sum(x["ckpt_us"] for x in rows) / 1e6,
        reap_s=sum(x["reap_us"] for x in rows) / 1e6,
        reap_events=len(reaping),
        max_reap_ms=max([x["reap_us"] for x in rows] or [0]) / 1e3,
        mean_reap_ms=(sum(x["reap_us"] for x in reaping) / len(reaping) / 1e3) if reaping else 0,
        visits=sum(x["visits"] for x in rows), reaps=sum(x["reaps"] for x in rows),
        p50_ms=times[len(times) // 2] / 1e3, p99_ms=times[len(times) * 99 // 100] / 1e3,
        max_ms=times[-1] / 1e3,
        reads=sum(x["reads"] for x in rows),
        writes=sum(x["writes"] for x in rows),
        writes_per_ckpt=(int(sm.get("writes", sum(x["writes"] for x in rows))) / checkpoints)
        if checkpoints else 0,
        checkpoints=checkpoints, syncs=syncs,
        syncs_per_change=(syncs / len(changing)) if changing else 0,
        wall_ms_per_change=(1000.0 * r["wall"] / len(changing)) if changing else 0,
        crum_peak_mb=max([x["crum_peak"] for x in rows] or [0]) / 1e6,
        crum_end_mb=(rows[-1]["crum_after"] / 1e6) if rows else 0,
        rss_mb=int(sm.get("max_rss", 0)) / 1e6, enf_mb=r["enf"] / 1e6, seg_mb=r.get("seg", 0) / 1e6,
        byreq={k: dict(n=v[0], mean_us=v[1] / v[0], reads=v[2]) for k, v in byreq.items()},
        layout=layout(rows, sm, r["config"]),
        trees={k: int(v) for k, v in sm.items()
               if k.endswith("_height") or k.endswith("_height_max") or k.endswith("_nodes")
               or k.endswith("_sons")},
        tumblers={k[len("tumblers:"):]: int(v) for k, v in sm.items()
                  if k.startswith("tumblers:")},
    )


def run_suite(a):
    rnd_seed = a.seed
    results = []
    if os.path.exists(a.out):
        with open(a.out) as f:
            results = json.load(f)
    work = tempfile.mkdtemp(prefix="xubench.")
    try:
        for block in a.blocks:
            backend = backend_for(block, a.word_bits, a.places, bool(a.measure), a.check)
            for budget_mb in a.budgets:
                budget = budget_mb * 1000000
                for size in a.sizes:
                    if size == "long":
                        phases = [("long", lambda: long_session(a.long_n, random.Random(rnd_seed)))]
                        base = None
                    else:
                        lrnd = random.Random(rnd_seed)
                        ls, state = load_session(size, lrnd)
                        phases = [("load", lambda: ls.data())]
                        base = os.path.join(work, "%s-%d-%d" % (size, block, budget_mb))
                    for phase, make in phases + ([] if size == "long" else [
                            ("edit", lambda: edit_session(state, random.Random(rnd_seed + 1)).data()),
                            ("read-hot", lambda: read_session(state, random.Random(rnd_seed + 2), True).data()),
                            ("read-cold", lambda: read_session(state, random.Random(rnd_seed + 3), False).data()),
                            ("links", lambda: links_session(state, random.Random(rnd_seed + 4)).data())]):
                        d = os.path.join(work, "run")
                        shutil.rmtree(d, ignore_errors=True)
                        os.mkdir(d)
                        if phase not in ("load", "long"):
                            shutil.copy(os.path.join(base, "enf.enf"), d)
                            if os.path.isdir(os.path.join(base, "enf.seg")):  # content (TODO 43)
                                shutil.copytree(os.path.join(base, "enf.seg"), os.path.join(d, "enf.seg"))
                        prof = None
                        if a.profile:
                            os.makedirs(a.profile, exist_ok=True)
                            prof = os.path.join(a.profile, "%s-%d-%dMB-%s-w%d-p%d.txt" % (
                                size, block, budget_mb, phase, a.word_bits, a.places))
                        r = run_backend(backend, make(), d, budget, a.sync, a.set, prof)
                        if phase == "load":
                            shutil.rmtree(base, ignore_errors=True)
                            shutil.copytree(d, base)
                        if a.measure:
                            os.makedirs(a.measure, exist_ok=True)
                            m = os.path.join(a.measure, "%s-%d-%dMB-%s" % (size, block, budget_mb, phase))
                            shutil.copyfile(os.path.join(d, "stats.tsv"), m + ".tsv")
                            with open(m + ".backend", "w") as f:
                                f.write(backend + "\n")
                        if a.keep:
                            k = os.path.join(a.keep, "%s-%d-%dMB-%s" % (size, block, budget_mb, phase))
                            shutil.rmtree(k, ignore_errors=True)
                            shutil.copytree(d, k)
                        s = summarize(r)
                        s.update(size=size, block=block, budget_mb=budget_mb, phase=phase,
                                 word_bits=a.word_bits, places=a.places,
                                 sync=a.sync, seed=a.seed, settings=" ".join(a.set),
                                 measure=bool(a.measure), check=a.check,
                                 long_n=a.long_n if size == "long" else None)
                        results = [x for x in results if not (
                            x["size"] == size and x["block"] == block and x["budget_mb"] == budget_mb
                            and x["phase"] == phase and x["sync"] == a.sync
                            and x.get("word_bits", 64) == a.word_bits
                            and x.get("places", 16) == a.places  # before TODO 9: 16
                            and x.get("measure", False) == bool(a.measure)
                            and x.get("check", "none") == a.check
                            and x.get("settings", "") == " ".join(a.set))]
                        results.append(s)
                        with open(a.out, "w") as f:
                            json.dump(results, f, indent=1)
                        print(("%s " % " ".join(a.set) if a.set else "") + "%-6s %5d B %4d MB %-9s %7d req  wall %7.1f s  cpu %6.1f s  "
                              "reap %6.2f s (max %7.1f ms)  crum %6.1f MB  rss %6.1f MB  "
                              "enf %6.1f MB%s" % (size, block, budget_mb, phase, s["requests"],
                                                  s["wall_s"], s["cpu_s"], s["reap_s"],
                                                  s["max_reap_ms"], s["crum_peak_mb"], s["rss_mb"],
                                                  s["enf_mb"],
                                                  "  ERROR " + s["error"] if s["error"] else ""),
                              flush=True)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def report(path):
    with open(path) as f:
        results = json.load(f)
    conc = [x for x in results if x.get("mode") == "concurrent"]
    results = [x for x in results if x.get("mode") != "concurrent"]
    if conc:
        report_concurrent(conc)
    if not results:
        return
    order = {"load": 0, "edit": 1, "read-hot": 2, "read-cold": 3, "links": 4, "long": 5}
    for x in results:
        x.setdefault("settings", "")
    results.sort(key=lambda x: (x["sync"], x["settings"], ["small", "medium", "long"].index(x["size"]),
                                order[x["phase"]], x["block"], x["budget_mb"]))
    cols = [("size", "%s"), ("phase", "%s"), ("settings", "%s"), ("block", "%d"), ("budget MB", "%d"),
            ("requests", "%d"), ("changing", "%d"), ("checkpoints", "%d"), ("syncs/change", "%.2f"),
            ("wall ms/change", "%.2f"), ("wall s", "%.1f"), ("CPU s", "%.1f"), ("reap s", "%.2f"),
            ("reaps", "%d"), ("max reap ms", "%.1f"), ("p99 ms", "%.2f"),
            ("block reads", "%d"), ("writes/ckpt", "%.1f"), ("crum peak MB", "%.1f"),
            ("RSS MB", "%.1f"), ("enf.enf MB", "%.1f"), ("segments MB", "%.1f")]
    for x in results:
        for k in ("checkpoints", "syncs", "syncs_per_change", "wall_ms_per_change"):
            x.setdefault(k, 0)
    keys = ["size", "phase", "settings", "block", "budget_mb", "requests", "changing", "checkpoints",
            "syncs_per_change", "wall_ms_per_change", "wall_s", "cpu_s", "reap_s",
            "reap_events", "max_reap_ms", "p99_ms", "reads", "writes_per_ckpt", "crum_peak_mb",
            "rss_mb", "enf_mb", "seg_mb"]
    sync = None
    for x in results:
        if x["sync"] != sync:
            sync = x["sync"]
            print("\n%s\n" % ("With the syncs:" if sync else "Without the syncs (disk.unsafe_nosync):"))
            print("| " + " | ".join(c for c, _ in cols) + " |")
            print("|" + "---|" * len(cols))
        print("| " + " | ".join(fmt % x[k] for (c, fmt), k in zip(cols, keys)) + " |"
              + (" ERROR: %s" % x["error"][:80] if x["error"] else ""))
    report_layout(results)
    shaped = [x for x in results if x.get("trees")]
    if shaped:
        # The trees in memory at the end of each session (stats.c: "# trees"):
        # heights, and the mean sons per node in memory, leaves (height 1)
        # and upper nodes apart.
        print("\nTrees in memory at the end (heights; mean sons per node, leaf / upper):\n")
        print("| size | phase | settings | sync | block | budget MB | granf | spanf | tallest POOM "
              "| granf sons | spanf sons | POOM sons |")
        print("|" + "---|" * 12)

        def mean(t, e, kind):
            n = t.get("%s_%s_nodes" % (e, kind), 0)
            return ("%.1f" % (t.get("%s_%s_sons" % (e, kind), 0) / n)) if n else "--"
        for x in shaped:
            t = x["trees"]
            print("| %s | %s | %s | %s | %d | %d | %d | %d | %d | %s | %s | %s |" % (
                x["size"], x["phase"], x["settings"], "yes" if x["sync"] else "no", x["block"],
                x["budget_mb"], t.get("gran_height", 0), t.get("span_height", 0),
                t.get("poom_height_max", 0),
                *("%s / %s" % (mean(t, e, "leaf"), mean(t, e, "upper"))
                  for e in ("gran", "span", "poom"))))


# ---------------------------------------------------------------------------
# Concurrent clients of backenddaemon (TODO 51: group commit)
# ---------------------------------------------------------------------------

def daemon_for(tree, word_bits):
    """The timing build of backenddaemon in source tree TREE."""
    return os.path.join(timing_build(tree, "WORD_BITS=%d" % word_bits, "BLOCKSIZE=2048"),
                        "backenddaemon")


def tree_label(tree):
    try:
        rev = subprocess.run(["git", "-C", tree, "rev-parse", "--short", "HEAD"], check=True,
                             capture_output=True, text=True).stdout.strip()
        branch = subprocess.run(["git", "-C", tree, "rev-parse", "--abbrev-ref", "HEAD"],
                                check=True, capture_output=True, text=True).stdout.strip()
        dirty = subprocess.run(["git", "-C", tree, "status", "--porcelain", "--untracked-files=no"],
                               check=True, capture_output=True, text=True).stdout.strip()
        return "%s %s%s" % (branch, rev, "+changes" if dirty else "")
    except (OSError, subprocess.CalledProcessError):
        return tree


class Conn:
    """A FEBE connection to the daemon: framed requests, replies read by
    their length, each checked."""

    def __init__(self, port):
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=60)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.buf = bytearray()
        self.sock.sendall(b"\nP2~")
        if self.read(4) != b"\nP2~":
            raise RuntimeError("bad handshake answer")
        while self.read(1) != b"~":  # the store's default account
            pass

    def read(self, n):
        while len(self.buf) < n:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise RuntimeError("connection closed by the daemon")
            self.buf += chunk
        out = bytes(self.buf[:n])
        del self.buf[:n]
        return out

    def frame(self):
        while True:
            colon = self.buf.find(b":")
            if colon >= 0:
                break
            if len(self.buf) > 32:
                raise RuntimeError("bad frame: %r" % bytes(self.buf[:32]))
            chunk = self.sock.recv(65536)
            if not chunk:
                raise RuntimeError("connection closed by the daemon")
            self.buf += chunk
        head = bytes(self.buf[:colon])
        if not head.isdigit():
            raise RuntimeError("bad frame: %r" % head)
        del self.buf[:colon + 1]
        return self.read(int(head))

    def req(self, r):
        """Send request R, return its reply (checked: no failure, and the
        request's number)."""
        self.sock.sendall(fr(r).encode())
        reply = self.frame()
        num = r[:r.index("~") + 1].encode()
        if not reply.startswith(num):
            raise RuntimeError("request %s: reply %s" % (r[:60], reply[:200].decode(errors="replace")))
        return reply

    def close(self):
        try:
            self.req("16~")
        finally:
            self.sock.close()


def edit_request(rnd, text, docs, lengths):
    """One request of the edit mix (as edit_session()) on the client's own
    documents; returns it and whether it changes anything."""
    i = rnd.randrange(len(docs))
    doc, L = docs[i], lengths[i]
    op = rnd.random()
    if op < 0.50 or L < 200:
        lengths[i] += 40
        return "0~%s~0.1.%d~1~t40~%s" % (doc, rnd.randint(1, L + 1), text.get(40)), True
    if op < 0.70:
        lengths[i] -= 40
        return "12~%s~0.1.%d~1.40~" % (doc, rnd.randint(1, L - 40)), True
    if op < 0.80:
        a, b, c = sorted(rnd.sample(range(1, L + 1), 3))
        return "3~%s~3~0.1.%d~0.1.%d~0.1.%d~" % (doc, a, b, c), True
    if op < 0.85:
        j = (i + 1 + rnd.randrange(len(docs) - 1)) % len(docs)
        lengths[i] += 40
        return "2~%s~0.1.%d~1~%s" % (doc, rnd.randint(1, L + 1),
                                    vspec(docs[j], rnd.randint(1, lengths[j] - 40), 40)), True
    return "5~1~%s" % vspec(doc, rnd.randint(1, L - 40), 40), False


def concurrent_client(port, k, a, barrier, out):
    rnd = random.Random(a.seed * 1000003 + k)
    text = Text(rnd)
    lat, changing, conn = [], 0, None
    try:
        try:
            conn = Conn(port)
            if conn.req("34~%s~" % ACCOUNT) != b"34~":
                raise RuntimeError("login refused")
            docs, lengths = [], []
            for _ in range(a.docs):
                reply = conn.req("11~").decode()
                doc = reply[3:].rstrip("~")
                conn.req("35~%s~2~1~" % doc)
                for pos in (1, CHUNK + 1):
                    conn.req("0~%s~0.1.%d~1~t%d~%s" % (doc, pos, CHUNK, text.get(CHUNK)))
                docs.append(doc)
                lengths.append(2 * CHUNK)
        finally:
            barrier.wait()  # (a failed setup still releases the others)
        for _ in range(a.requests):
            r, ch = edit_request(rnd, text, docs, lengths)
            t = time.perf_counter()
            conn.req(r)
            lat.append(time.perf_counter() - t)
            changing += ch
        conn.close()
        conn = None
        out[k] = dict(lat=lat, changing=changing, error=None, end=time.perf_counter())
    except (OSError, RuntimeError, threading.BrokenBarrierError) as e:
        out[k] = dict(lat=lat, changing=changing, error="client %d: %s" % (k, e),
                      end=time.perf_counter())
        if conn is not None:
            conn.sock.close()


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def readfile(path):
    try:
        with open(path, errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def start_daemon(daemon, d, extra):
    """Start DAEMON in directory D on a free port; return it and the port."""
    for _ in range(20):
        port = free_port()
        args = [daemon, "-o", "daemon.port=%d" % port, "-o", "stats.file=stats.tsv"]
        for kv in extra:
            args += ["-o", kv]
        with open(os.path.join(d, "daemon.stderr"), "w") as errf:  # (before backenderror)
            proc = subprocess.Popen(args, cwd=d, stdin=subprocess.DEVNULL,
                                    stdout=subprocess.DEVNULL, stderr=errf)
        deadline = time.monotonic() + 15
        while time.monotonic() < deadline:
            if "listening on " in readfile(os.path.join(d, "backenderror")):
                return proc, port
            if proc.poll() is not None:
                break
            time.sleep(0.02)
        if proc.poll() is None:
            proc.kill()
            proc.wait()
            raise RuntimeError("backenddaemon did not start listening in 15 s")
        err = readfile(os.path.join(d, "daemon.stderr")) + readfile(os.path.join(d, "backenderror"))
        if "bind()" not in err:
            raise RuntimeError("backenddaemon exited with %d: %s" % (proc.returncode, err[-500:]))
    raise RuntimeError("backenddaemon could not bind a port in 20 tries")


def run_concurrent_one(daemon, clients, a, work):
    d = os.path.join(work, "c%d" % clients)
    shutil.rmtree(d, ignore_errors=True)
    os.mkdir(d)
    proc, port = start_daemon(daemon, d, a.set)
    out = [None] * clients
    barrier = threading.Barrier(clients + 1, timeout=120)
    threads = [threading.Thread(target=concurrent_client, args=(port, k, a, barrier, out))
               for k in range(clients)]
    errors = []
    try:
        for t in threads:
            t.start()
        try:
            barrier.wait()
        except threading.BrokenBarrierError:
            errors.append("setup did not finish")
        t0 = time.perf_counter()
        for t in threads:
            t.join()
        wall = max([o["end"] for o in out if o] or [t0]) - t0
    finally:
        if proc.poll() is None:
            proc.send_signal(signal.SIGINT)
            try:
                proc.wait(timeout=60)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
                errors.append("daemon did not stop after SIGINT")
    errors += [o["error"] for o in out if o and o["error"]]
    if proc.returncode != 0:
        errors.append("daemon exit %d: %s" % (proc.returncode,
                                              readfile(os.path.join(d, "backenderror"))[-300:]))
    if a.keep:
        k = os.path.join(a.keep, "concurrent-c%d" % clients)
        shutil.rmtree(k, ignore_errors=True)
        shutil.copytree(d, k)
    try:
        _, rows, sm = parse_stats(os.path.join(d, "stats.tsv"))
    except OSError as e:
        rows, sm = [], {}
        errors.append("no stats: %s" % e)
    lat = sorted(x for o in out if o for x in o["lat"])
    n = len(lat)
    logged = int(sm.get("logged", 0))
    logsyncs = int(sm["logsyncs"]) if "logsyncs" in sm else None
    return dict(
        mode="concurrent", label=a.label, clients=clients, requests_per_client=a.requests,
        docs=a.docs, seed=a.seed, settings=" ".join(a.set), error="; ".join(errors) or None,
        requests=n, timed_changing=sum(o["changing"] for o in out if o),
        wall_s=wall, req_per_s=(n / wall) if wall > 0 else 0,
        daemon_requests=int(sm.get("requests", len(rows))), logged=logged, logsyncs=logsyncs,
        syncs=int(sm.get("syncs", 0)), checkpoints=int(sm.get("checkpoints", 0)),
        logsyncs_per_logged=(logsyncs / logged) if logsyncs is not None and logged else None,
        p50_ms=lat[n // 2] * 1e3 if n else 0, p99_ms=lat[n * 99 // 100] * 1e3 if n else 0,
        max_ms=lat[-1] * 1e3 if n else 0, mean_ms=sum(lat) / n * 1e3 if n else 0,
        cpu_s=float(sm.get("user_s", 0)) + float(sm.get("sys_s", 0)))


def run_concurrent(a):
    if a.daemon:
        daemon = os.path.abspath(a.daemon)
        if not os.access(daemon, os.X_OK):
            sys.exit("%s: not an executable" % daemon)
        label = a.label or daemon
    else:
        tree = os.path.abspath(a.build_dir or ROOT)
        daemon = daemon_for(tree, a.word_bits)
        label = a.label or tree_label(tree)
    a.label = label
    results = []
    if os.path.exists(a.json):
        with open(a.json) as f:
            results = json.load(f)
    work = tempfile.mkdtemp(prefix="xubench.")
    try:
        for clients in a.clients:
            try:
                s = run_concurrent_one(daemon, clients, a, work)
            except RuntimeError as e:
                sys.exit("%s: %s" % (daemon, e))
            results = [x for x in results if not (
                x.get("mode") == "concurrent" and x["label"] == label and x["clients"] == clients
                and x["requests_per_client"] == a.requests and x["docs"] == a.docs
                and x["settings"] == s["settings"])]
            results.append(s)
            with open(a.json, "w") as f:
                json.dump(results, f, indent=1)
            print("%s  %3d clients  %6d req  %6.2f s  %8.1f req/s  logged %6d  log syncs %6s  "
                  "syncs/change %5s  p50 %6.2f ms  p99 %7.2f ms%s"
                  % (label, clients, s["requests"], s["wall_s"], s["req_per_s"], s["logged"],
                     "n/a" if s["logsyncs"] is None else s["logsyncs"],
                     "n/a" if s["logsyncs_per_logged"] is None else "%.3f" % s["logsyncs_per_logged"],
                     s["p50_ms"], s["p99_ms"], "  ERROR " + s["error"] if s["error"] else ""),
                  flush=True)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def report_concurrent(results):
    print("\nConcurrent clients of backenddaemon (with the syncs; log records and syncs "
          "over the whole run, setup included):\n")
    print("| build | settings | clients | requests | wall s | requests/s | changing (logged) "
          "| log syncs | log syncs/change | all syncs | p50 ms | p99 ms | max ms |")
    print("|" + "---|" * 13)
    results.sort(key=lambda x: (x["settings"], x["label"], x["requests_per_client"], x["clients"]))
    for x in results:
        print("| %s | %s | %d | %d | %.2f | %.1f | %d | %s | %s | %d | %.2f | %.2f | %.2f |%s" % (
            x["label"], x["settings"], x["clients"], x["requests"], x["wall_s"], x["req_per_s"],
            x["logged"], "n/a" if x["logsyncs"] is None else "%d" % x["logsyncs"],
            "n/a" if x["logsyncs_per_logged"] is None else "%.3f" % x["logsyncs_per_logged"],
            x["syncs"], x["p50_ms"], x["p99_ms"], x["max_ms"],
            " ERROR: %s" % x["error"][:80] if x["error"] else ""))


def histtext(h):
    return " ".join("%s:%d" % (k, h[k]) for k in sorted(h, key=int)) if h else "--"


def report_layout(results):
    laid = [x for x in results if x.get("layout")]
    if not laid:
        return
    print("\nWhere each checkpoint's blocks go (nodes and space map; runs of consecutive "
          "block numbers):\n")
    print("| size | phase | settings | sync | block | budget MB | checkpoints | blocks/ckpt | runs/ckpt "
          "| blocks/run | one run % | KB/ckpt | 4K pages/ckpt | 16K pages/ckpt | span/ckpt | free stretches (mean) | free % (mean) "
          "| blocks at end | free at end | longest free |")
    print("|" + "---|" * 20)
    for x in laid:
        l = x["layout"]
        print("| %s | %s | %s | %s | %d | %d | %d | %.1f | %.1f | %.2f | %.1f | %.1f | %.1f | %.1f | %.0f | %.1f | %.1f "
              "| %d | %d | %d |" % (
                  x["size"], x["phase"], x["settings"], "yes" if x["sync"] else "no", x["block"],
                  x["budget_mb"], l["ckpts"], l["blocks_per_ckpt"], l["runs_per_ckpt"],
                  l["blocks_per_run"], l["one_run_pct"], l.get("kb_per_ckpt", 0),
                  l.get("pages4k_per_ckpt", 0), l.get("pages16k_per_ckpt", 0), l["span_per_ckpt"], l["free_ext_mean"],
                  l["free_pct_mean"], l["highwater"], l["free_blocks"], l["free_max"]))
    print("\nHistograms (K:N = N sizes from K to 2K-1 blocks): runs written, gaps between "
          "the runs of a checkpoint, free stretches after each checkpoint and at the end:\n")
    print("| size | phase | settings | block | budget MB | runs | gaps | free (each ckpt) "
          "| free (end) |")
    print("|" + "---|" * 9)
    for x in laid:
        h = x["layout"]["hist"]
        print("| %s | %s | %s | %d | %d | %s | %s | %s | %s |" % (
            x["size"], x["phase"], x["settings"], x["block"], x["budget_mb"], histtext(h.get("wrun")),
            histtext(h.get("wgap")), histtext(h.get("freeckpt")), histtext(h.get("freeend"))))


def relation_session(n):
    s = Session()
    src, d = ACCOUNT + ".0.1", ACCOUNT + ".0.2"
    v1, v2 = d + ".1", d + ".2"
    s.req("11~")
    s.ensure(src, 2)
    s.req("0~%s~0.1.1~1~t%d~%s" % (src, 2 * n, "ab" * n))
    s.req("11~")
    s.ensure(d, 2)
    s.req("2~%s~0.1.1~1~v~%s~%d~%s" % (d, src, n, "".join("0.1.%d~1.1~" % (2 * i + 1)
                                                         for i in range(n))))
    s.req("13~%s~" % d)
    s.req("13~%s~" % d)
    s.ensure(v2, 2)
    for i in range(n // 2):  # after its pieces 2, 4, ...: positions 3, 6, ...
        s.req("0~%s~0.1.%d~1~t1~x" % (v2, 3 * (i + 1)))
    for x in (src, d, v1, v2):
        s.close(x)
    for x in (src, d, v1, v2):
        s.ensure(x, 1)
    timed = [("D with S", vspec(d, 1, n) + "1~" + vspec(src, 1, 2 * n)),
             ("D with its version", vspec(d, 1, n) + "1~" + vspec(v1, 1, n)),
             ("D with the edited version", vspec(d, 1, n) + "1~" + vspec(v2, 1, n + n // 2))]
    for _, spec in timed:
        s.req("10~1~" + spec)
    return s, timed


def run_relation(a):
    if a.backend:
        backend = os.path.abspath(a.backend)
        label = a.label or backend
    else:
        tree = os.path.abspath(a.build_dir or ROOT)
        backend = os.path.join(timing_build(tree, "WORD_BITS=%d" % a.word_bits), "backend")
        label = a.label or tree_label(tree)
    print("| build | N | request | pairs | run ms |")
    print("|---|---|---|---|---|")
    work = tempfile.mkdtemp(prefix="xubench.")
    try:
        for n in a.pieces:
            s, timed = relation_session(n)
            d = os.path.join(work, "relation-%d" % n)
            os.mkdir(d)
            r = run_backend(backend, s.data(), d, 1 << 30, False, a.set)
            if not a.keep:
                shutil.rmtree(d, ignore_errors=True)
            if r["error"]:
                sys.exit("%s, N = %d: %s" % (label, n, r["error"]))
            rows = [x for x in r["rows"] if x["req"] == 10]
            got = [f for f in r["frames"] if f.startswith(b"10~")]
            src, dd, v1 = ACCOUNT + ".0.1", ACCOUNT + ".0.2", ACCOUNT + ".0.2.1"
            want = ["10~%d~" % n + "".join("%s.0.1.%d~%s.0.1.%d~1.1~" % (dd, i + 1, src, 2 * i + 1)
                                          for i in range(n)),
                    "10~1~%s.0.1.1~%s.0.1.1~1.%d~" % (dd, v1, n), None]
            if len(rows) != 3 or len(got) != 3:
                sys.exit("%s, N = %d: %d requests timed, %d replies" % (label, n, len(rows), len(got)))
            for k, (name, _) in enumerate(timed):
                pairs = int(got[k].split(b"~")[1])
                if (want[k] is not None and got[k] != want[k].encode()) or \
                        (want[k] is None and pairs != n // 2):
                    sys.exit("%s, N = %d, %s: wrong reply %r" % (label, n, name, got[k][:200]))
                print("| %s | %d | %s | %d | %.1f |" % (label, n, name, pairs,
                                                       rows[k]["run_us"] / 1000.0), flush=True)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser(usage=__doc__)
    ap.add_argument("cmd", choices=["run", "report", "concurrent", "relation"])
    ap.add_argument("results", nargs="?")
    ap.add_argument("--sizes", default="small,medium,long")
    ap.add_argument("--budgets", default="3,16,64,256")
    ap.add_argument("--blocks", default="1024,2048")
    ap.add_argument("--word-bits", type=int, choices=[32, 64], default=64,
                    help="64: the ordinary build; 32: the small build")
    ap.add_argument("--places", type=int, default=20,
                    help="digits a tumbler holds (the Makefile's PLACES, even, 12 to 32)")
    ap.add_argument("--profile")
    ap.add_argument("--measure")
    ap.add_argument("--check", default="none")
    ap.add_argument("--long-n", type=int, default=8000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--sync", action="store_true")
    ap.add_argument("--out", default="bench-results.json")
    ap.add_argument("--keep")
    ap.add_argument("--set", action="append", default=[])
    ap.add_argument("--clients", default="1,4,16")
    ap.add_argument("--requests", type=int, default=200)
    ap.add_argument("--docs", type=int, default=2)
    ap.add_argument("--build-dir")
    ap.add_argument("--daemon")
    ap.add_argument("--label")
    ap.add_argument("--json", default="bench-concurrent.json")
    ap.add_argument("--pieces", default="1000,4000,16000")
    ap.add_argument("--backend")
    a = ap.parse_args()
    if a.cmd == "report":
        report(a.results or a.out)
        return
    if a.cmd == "relation":
        a.pieces = [int(x) for x in a.pieces.split(",")]
        run_relation(a)
        return
    if a.cmd == "concurrent":
        a.clients = [int(x) for x in a.clients.split(",")]
        if a.docs < 2 or a.requests < 1 or min(a.clients) < 1:
            sys.exit("--docs must be at least 2, --requests and --clients at least 1")
        if any("unsafe_nosync" in kv for kv in a.set):
            sys.exit("concurrent measures the syncs: no disk.unsafe_nosync")
        a.json = os.path.abspath(a.json)
        run_concurrent(a)
        return
    a.sizes = a.sizes.split(",")
    for s in a.sizes:
        if s not in SIZES and s != "long":
            sys.exit("unknown size %s" % s)
    a.budgets = [int(x) for x in a.budgets.split(",")]
    a.blocks = [int(x) for x in a.blocks.split(",")]
    a.out = os.path.abspath(a.out)
    run_suite(a)


if __name__ == "__main__":
    main()
