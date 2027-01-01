#!/usr/bin/env python3
"""The sizes of the tumblers the engine holds (TODO 71, docs/history/tumblers.md).

Usage:
  tools/tumblersizes.py [--backend PATH] [--json] SOURCE...

Each SOURCE is either
  * a stats file (stats.tsv, written by the backend with -o stats.file=...,
    e.g. kept by `tools/bench.py run --keep DIR`): its "# tumblers" line; or
  * an engine test data file (tests/unit/data/engine-*.txt): every scenario
    is replayed through a backend (the default build's, or --backend) in a
    fresh directory -- its `set` settings and the requests of its `febe`
    steps, in order, the replies not checked -- with -o stats.file, and
    the "# tumblers" lines of the scenarios are added up.  The other steps
    (checks, restarts, crashes) are skipped, so a scenario that relies on
    them is only approximated.  The report says how many replies were
    failures (some scenarios expect them).

The "# tumblers" line (src/stats.c) counts, for the crums in memory at
exit, the tumblers by tree (gran, poom, span), bottom or upper crum, field
(dsp0, dsp1, wid0, wid1, home) and number of significant digits (0 for
zero).  The report gives, per source, the count, mean and largest number
of digits per tree and field, and the share of all tumblers (and of the
non-zero ones) that an inline form of N digits would hold.
"""

import argparse
import collections
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INLINE = (1, 2, 4, 6, 8, 10, 12, 16)


def unescape(s):
    """The engine tests' escapes (tests/unit/engine_test.c unescapeto())."""
    out, i = [], 0
    while i < len(s):
        c = s[i]
        if c != "\\" or i + 1 >= len(s):
            out.append(c)
            i += 1
            continue
        i += 1
        c = s[i]
        m = re.match(r"\*(\d+):(.)", s[i:])
        if m:
            out.append(m.group(2) * int(m.group(1)))
            i += len(m.group(0))
            continue
        if c == "x" and re.match(r"x[0-9a-fA-F]{2}", s[i:i + 3]):
            out.append(chr(int(s[i + 1:i + 3], 16)))
            i += 3
            continue
        out.append(" " if c == "s" else "\n" if c == "n" else c)
        i += 1
    return "".join(out)


def requests(field):
    """The requests of a febe step: split at unescaped '|'."""
    parts, cur, i = [], [], 0
    while i < len(field):
        if field[i] == "\\" and i + 1 < len(field):
            cur.append(field[i:i + 2])
            i += 2
        elif field[i] == "|":
            parts.append("".join(cur))
            cur = []
            i += 1
        else:
            cur.append(field[i])
            i += 1
    parts.append("".join(cur))
    return [unescape(p) for p in parts]


def scenarios(path):
    """(name, settings, requests) for each scenario of an engine data file."""
    out, cur = [], None
    with open(path) as f:
        for line in f:
            w = line.split()
            if not w or w[0].startswith("#"):
                continue
            if w[0] == "scenario":
                cur = (w[1] if len(w) > 1 else "?", [], [])
                out.append(cur)
            elif cur is None:
                continue
            elif w[0] == "set" and len(w) > 1:
                cur[1].append(w[1])
            elif w[0] in ("febe", "xfail") and len(w) > 1:
                k = 1
                if w[0] == "xfail":  # xfail REF febe ...
                    if len(w) < 4 or w[2] != "febe":
                        continue
                    k = 3
                cur[2].extend(requests(w[k]))
            elif w[0] == "end":
                cur = None
    return out


def parse_line(line):
    h = collections.Counter()
    for kv in line.split()[2:]:
        k, v = kv.split("=")
        if k.count(".") == 3:
            tree, level, field, n = k.split(".")
            h[(tree, level, field, int(n))] += int(v)
    return h


def from_stats(path):
    with open(path) as f:
        for line in f:
            if line.startswith("# tumblers"):
                return parse_line(line)
    sys.exit("%s: no '# tumblers' line" % path)


def default_backend():
    subprocess.run(["make", "-s", "-C", ROOT, "-j8"], check=True, stdout=subprocess.DEVNULL)
    d = subprocess.run(["make", "-s", "-C", ROOT, "build-dir"], check=True,
                       stdout=subprocess.PIPE, text=True).stdout.strip()
    return os.path.join(ROOT, d, "backend")


def from_engine_file(path, backend):
    total = collections.Counter()
    n = failed = sent = 0
    for name, settings, reqs in scenarios(path):
        if not reqs:
            continue
        work = tempfile.mkdtemp(prefix="xusizes.")
        try:
            args = [backend, "-o", "stats.file=stats.tsv", "-o", "disk.unsafe_nosync=true"]
            for kv in settings:
                if not kv.startswith("stats."):
                    args += ["-o", kv]
            data = "\nP2~" + "".join("%d:%s" % (len(r.encode("latin-1")), r) for r in reqs) \
                + "3:16~"
            r = subprocess.run(args, input=data.encode("latin-1"), cwd=work,
                               stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=600)
            failed += len(re.findall(rb"(?:^|~)\d+:\?", r.stdout))
            sent += len(reqs)
            sp = os.path.join(work, "stats.tsv")
            if os.path.exists(sp):
                with open(sp) as f:
                    for line in f:
                        if line.startswith("# tumblers"):
                            total.update(parse_line(line))
                            n += 1
        finally:
            shutil.rmtree(work, ignore_errors=True)
    return total, n, sent, failed


def summary(h):
    rows = {}
    for (tree, level, field, n), c in h.items():
        r = rows.setdefault((tree, level, field), collections.Counter())
        r[n] += c
    out = []
    for key in sorted(rows):
        r = rows[key]
        cnt = sum(r.values())
        out.append(dict(tree=key[0], level=key[1], field=key[2], count=cnt,
                        mean=sum(n * c for n, c in r.items()) / cnt, max=max(r),
                        zero=r[0] / cnt))
    alln = collections.Counter()
    for (_, _, _, n), c in h.items():
        alln[n] += c
    cnt = sum(alln.values())
    nz = cnt - alln[0]
    fit = {k: sum(c for n, c in alln.items() if n <= k) / cnt for k in INLINE} if cnt else {}
    fitnz = {k: sum(c for n, c in alln.items() if 0 < n <= k) / nz for k in INLINE} if nz else {}
    return dict(rows=out, count=cnt, digits=dict(sorted(alln.items())), fit=fit, fit_nonzero=fitnz,
                mean=sum(n * c for n, c in alln.items()) / cnt if cnt else 0,
                max=max(alln) if alln else 0)


def main():
    ap = argparse.ArgumentParser(usage=__doc__)
    ap.add_argument("sources", nargs="+")
    ap.add_argument("--backend")
    ap.add_argument("--json", action="store_true")
    a = ap.parse_args()
    backend = None
    results = []
    for src in a.sources:
        if src.endswith(".txt") and "data" in src:
            backend = backend or a.backend or default_backend()
            h, n, sent, failed = from_engine_file(src, backend)
            label = "%s (%d scenarios, %d requests, %d failure replies)" % (
                os.path.basename(src), n, sent, failed)
        else:
            h = from_stats(src)
            label = src
        s = summary(h)
        s["source"] = label
        results.append(s)
    if a.json:
        json.dump(results, sys.stdout, indent=1, default=str)
        print()
        return
    for s in results:
        print("## %s: %d tumblers, mean %.2f digits, largest %d" % (s["source"], s["count"],
                                                                   s["mean"], s["max"]))
        print()
        print("| tree | crum | field | count | mean digits | largest | zero |")
        print("|---|---|---|---|---|---|---|")
        for r in s["rows"]:
            print("| %s | %s | %s | %d | %.2f | %d | %.0f%% |" % (
                r["tree"], r["level"], r["field"], r["count"], r["mean"], r["max"],
                100 * r["zero"]))
        print()
        print("digits: " + ", ".join("%d: %d" % kv for kv in s["digits"].items()))
        print("held inline with N digits (all / non-zero): " + ", ".join(
            "%d: %.1f%% / %.1f%%" % (k, 100 * s["fit"][k], 100 * s["fit_nonzero"].get(k, 0))
            for k in INLINE))
        print()


if __name__ == "__main__":
    main()
