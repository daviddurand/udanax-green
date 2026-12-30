#!/usr/bin/env python3
"""Production-size benchmarks of the backend (docs/storage.md 2.11, TODO 33).

Usage:
  tools/bench.py run [options]        build, run the suite, write JSON results
  tools/bench.py report RESULTS.json  print the results as Markdown tables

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
"""
import argparse
import bisect
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile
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

def backend_for(block, word_bits):
    tag = "" if block == 2048 else "-b%d" % block
    path = os.path.join(ROOT, "build", "w%d-anative%s-dnone-cnone" % (word_bits, tag), "backend")
    subprocess.run(["make", "-s", "-C", ROOT, "-j8", "DEBUG=none", "CHECK=none",
                    "WORD_BITS=%d" % word_bits, "BLOCKSIZE=%d" % block],
                   check=True, stdout=subprocess.DEVNULL)
    return path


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
    """The replies in a session's output: the handshake answer, then
    frames, "LENGTH:" and the reply.  None if the output does not parse
    (a reply cut off)."""
    if not out.startswith(b"\nP2~"):
        return None
    pos, frames = 4, []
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


def run_backend(backend, data, cwd, budget, sync, extra):
    args = [backend, "-o", "memory.crum_budget=%d" % budget, "-o", "stats.file=stats.tsv"]
    for kv in extra:
        args += ["-o", kv]
    if not sync:
        args += ["-o", "disk.unsafe_nosync=true"]
    start = time.monotonic()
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
    return dict(wall=wall, error=error, rows=rows, summary=summary, config=config,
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
            backend = backend_for(block, a.word_bits)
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
                        r = run_backend(backend, make(), d, budget, a.sync, a.set)
                        if phase == "load":
                            shutil.rmtree(base, ignore_errors=True)
                            shutil.copytree(d, base)
                        if a.keep:
                            k = os.path.join(a.keep, "%s-%d-%dMB-%s" % (size, block, budget_mb, phase))
                            shutil.rmtree(k, ignore_errors=True)
                            shutil.copytree(d, k)
                        s = summarize(r)
                        s.update(size=size, block=block, budget_mb=budget_mb, phase=phase,
                                 sync=a.sync, seed=a.seed, settings=" ".join(a.set),
                                 long_n=a.long_n if size == "long" else None)
                        results = [x for x in results if not (
                            x["size"] == size and x["block"] == block and x["budget_mb"] == budget_mb
                            and x["phase"] == phase and x["sync"] == a.sync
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


def main():
    ap = argparse.ArgumentParser(usage=__doc__)
    ap.add_argument("cmd", choices=["run", "report"])
    ap.add_argument("results", nargs="?")
    ap.add_argument("--sizes", default="small,medium,long")
    ap.add_argument("--budgets", default="3,16,64,256")
    ap.add_argument("--blocks", default="1024,2048")
    ap.add_argument("--word-bits", type=int, choices=[32, 64], default=64,
                    help="64: the ordinary build; 32: the small build")
    ap.add_argument("--long-n", type=int, default=8000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--sync", action="store_true")
    ap.add_argument("--out", default="bench-results.json")
    ap.add_argument("--keep")
    ap.add_argument("--set", action="append", default=[])
    a = ap.parse_args()
    if a.cmd == "report":
        report(a.results or a.out)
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
