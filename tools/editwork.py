#!/usr/bin/env python3
"""Summarize the measurement build's stats files (TODO 67).

Usage:
  tools/editwork.py [--top N] [--sites] STATS.tsv...

Each STATS.tsv is a stats file of the measurement build (`make MEASURE=1`;
`tools/bench.py run --measure DIR` writes one per session, NAME.tsv, with
the backend's path in NAME.backend).  For each file it prints:

  * the work per request, by request type ("# work" lines, xustats.work[],
    headers/stats.h): what cutting does -- whereoncrum() calls, sons visited
    by setwispnd() and by sonsbytes(), displacements shifted, crums split,
    sliced and merged -- and the model of editing by descent run before
    each edit's cuts -- nodes visited, sons classified (and with the sons in
    V order, a binary search per knife), sons wholly past a knife, slices,
    nodes where a knife passed through more than one son;
  * the tumbler operations per request type (compares, additions,
    subtractions);
  * with --sites, the tumbler operations by call site ("# tumblerop"
    lines): the function that called the operation and its caller
    (symbolized with nm and atos from the backend named in NAME.backend),
    the calls, the mean digits handled, and the mean of them that were the
    same in both operands (a common prefix; for an addition, the augend's
    digits above the addend's level, copied unchanged).
"""

import argparse
import os
import re
import subprocess
import sys
from collections import defaultdict

REQUESTS = {0: "INSERT", 1: "RETRIEVEDOCVSPANSET", 2: "COPY", 3: "REARRANGE", 5: "RETRIEVEV",
            10: "SHOWRELATIONOF2VERSIONS", 11: "CREATENEWDOCUMENT", 12: "DELETEVSPAN",
            13: "CREATENEWVERSION", 14: "RETRIEVEDOCVSPAN", 16: "QUIT", 18: "FOLLOWLINK",
            22: "FINDDOCSCONTAINING", 27: "CREATELINK", 28: "RETRIEVEENDSETS", 35: "OPEN",
            36: "CLOSE"}
EDITS = (0, 2, 3, 12)  # the requests that cut


def read(path):
    work, ops, anchor = {}, [], None
    with open(path) as f:
        for line in f:
            if line.startswith("# work "):
                kv = dict(x.split("=", 1) for x in line.split()[2:])
                work[int(kv.pop("req"))] = {k: int(v) for k, v in kv.items()}
            elif line.startswith("# tumblerops "):
                anchor = int(dict(x.split("=", 1) for x in line.split()[2:])["anchor"], 16)
            elif line.startswith("# tumblerop "):
                kv = dict(x.split("=", 1) for x in line.split()[2:])
                ops.append((kv["op"], int(kv["ra0"], 16), int(kv["ra1"], 16), int(kv["calls"]),
                            [int(x) for x in kv["digits"].split(",")],
                            [int(x) for x in kv["shared"].split(",")]))
    return work, ops, anchor


def symbolizer(backend, anchor):
    """A function mapping a run-time return address to its function name."""
    nm = subprocess.run(["nm", backend], stdout=subprocess.PIPE, text=True, check=True).stdout
    static = None
    for line in nm.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[2] in ("_statsrequestend", "statsrequestend"):
            static = int(parts[0], 16)
    if static is None or anchor is None:
        return lambda a: "0x%x" % a
    slide = anchor - static
    cache = {}

    def resolve(addrs):
        todo = sorted({a for a in addrs if a and a not in cache})
        for i in range(0, len(todo), 500):
            chunk = todo[i:i + 500]
            out = subprocess.run(["atos", "-o", backend] + ["0x%x" % (a - slide - 1) for a in chunk],
                                 stdout=subprocess.PIPE, text=True).stdout.splitlines()
            for a, name in zip(chunk, out):
                cache[a] = re.sub(r" \(in [^)]*\)", "", name).split(" (")[0]
        cache[0] = "?"

    def name(a):
        return cache.get(a, "0x%x" % a)

    name.resolve = resolve
    return name


def per(n, d):
    return n / d if d else 0.0


def summarize(path, top, sites):
    work, ops, anchor = read(path)
    print("## %s" % os.path.basename(path))
    print()
    print("Work per request (cutting; then the model of editing by descent):")
    print()
    cols = ["where", "wispstep", "sizestep", "shift", "cutsplit", "slice", "merge", "split",
            "m_nodes", "m_sons", "m_log2", "m_sect1", "m_sect2", "m_slices", "m_overlap",
            "m_unread"]
    print("| request | n | " + " | ".join(cols) + " |")
    print("|---|---|" + "---|" * len(cols))
    for r in sorted(work):
        w = work[r]
        if not any(w.get(c, 0) for c in cols):
            continue
        n = w["requests"]
        print("| %s | %d | " % (REQUESTS.get(r, r), n) +
              " | ".join("%.1f" % per(w.get(c, 0), n) for c in cols) + " |")
    print()
    print("Sons touched per edit: by cutting (whereoncrum + setwispnd + sonsbytes + shifts)")
    print("and by descent (classified + wholly past a knife + slices + one wisp per node;")
    print("with V order a binary search per knife instead of classifying every son):")
    print()
    print("| request | cutting | descent | descent, V order | ratio | ratio, V order |")
    print("|---|---|---|---|---|---|")
    for r in EDITS:
        w = work.get(r)
        if not w or not w.get("m_edits"):
            continue
        n = w["requests"]
        cut = w["where"] + w["wispstep"] + w["sizestep"] + w["shift"]
        moved = w["m_sect1"] + w["m_sect2"] + w["m_slices"] + w["m_nodes"]
        desc = w["m_sons"] + moved
        descv = w["m_log2"] + moved
        print("| %s | %.0f | %.0f | %.0f | %.1f | %.1f |" % (
            REQUESTS.get(r, r), per(cut, n), per(desc, n), per(descv, n), per(cut, desc),
            per(cut, descv)))
    print()
    print("Tumbler operations per request:")
    print()
    print("| request | n | compares | additions | subtractions |")
    print("|---|---|---|---|---|")
    for r in sorted(work):
        w = work[r]
        n = w["requests"]
        if w.get("t_cmp", 0) + w.get("t_add", 0) + w.get("t_sub", 0) == 0:
            continue
        print("| %s | %d | %.0f | %.0f | %.0f |" % (REQUESTS.get(r, r), n, per(w["t_cmp"], n),
                                                    per(w["t_add"], n), per(w["t_sub"], n)))
    print()
    if not ops:
        return
    # by operation: digits handled and shared, all call sites
    print("Tumbler operations, all call sites: mean digits handled, mean of them shared")
    print("with the other operand, and the distribution of the digits handled:")
    print()
    print("| op | calls | digits | shared | shared % | 0 | 1 | 2 | 3-4 | 5-8 | 9+ |")
    print("|---|---|---|---|---|---|---|---|---|---|---|")
    for op in ("cmp", "add", "sub"):
        calls = sum(o[3] for o in ops if o[0] == op)
        dig = [0] * len(ops[0][4])
        sh = [0] * len(ops[0][5])
        for o in ops:
            if o[0] == op:
                dig = [a + b for a, b in zip(dig, o[4])]
                sh = [a + b for a, b in zip(sh, o[5])]
        md = per(sum(i * c for i, c in enumerate(dig)), calls)
        ms = per(sum(i * c for i, c in enumerate(sh)), calls)
        buckets = [dig[0], dig[1], dig[2], sum(dig[3:5]), sum(dig[5:9]), sum(dig[9:])]
        print("| %s | %d | %.2f | %.2f | %.0f%% | " % (op, calls, md, ms, 100 * per(ms, md)) +
              " | ".join("%.0f%%" % (100 * per(b, calls)) for b in buckets) + " |")
    print()
    if not sites:
        return
    bpath = os.path.splitext(path)[0] + ".backend"
    if not os.path.exists(bpath):
        print("(no %s: call sites not symbolized)" % bpath)
        return
    backend = open(bpath).read().strip()
    name = symbolizer(backend, anchor)
    name.resolve([o[1] for o in ops] + [o[2] for o in ops])
    agg = defaultdict(lambda: [0, 0, 0])
    for op, ra0, ra1, calls, dig, sh in ops:
        a = agg[(op, name(ra0), name(ra1))]
        a[0] += calls
        a[1] += sum(i * c for i, c in enumerate(dig))
        a[2] += sum(i * c for i, c in enumerate(sh))
    total = sum(a[0] for a in agg.values())
    print("Tumbler operations by call site (the caller, and its caller), the top %d:" % top)
    print()
    print("| op | caller | its caller | calls | % of all | digits | shared |")
    print("|---|---|---|---|---|---|---|")
    for (op, f0, f1), (calls, d, s) in sorted(agg.items(), key=lambda x: -x[1][0])[:top]:
        print("| %s | %s | %s | %d | %.1f%% | %.2f | %.2f |" % (
            op, f0, f1, calls, 100 * per(calls, total), per(d, calls), per(s, calls)))
    print()


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--sites", action="store_true")
    ap.add_argument("stats", nargs="+")
    a = ap.parse_args()
    for p in a.stats:
        summarize(p, a.top, a.sites)


if __name__ == "__main__":
    sys.exit(main())
