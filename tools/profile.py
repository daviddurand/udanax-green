#!/usr/bin/env python3
"""Summarize a macOS sample(1) report of the backend (TODO 71).

Usage:
  tools/profile.py [--top N] [--lines N] [--json | --table] REPORT.txt...

REPORT is the text sample(1) writes (`tools/bench.py run --profile DIR`
makes one per session).  The call graph is read back into a tree; each
node's self samples are its count less its children's.  The output gives,
per report:

  * the samples of the backend's main thread, and how many fell in the
    engine (under dorequest());
  * self time by category -- tumbler compare, arithmetic, packed size,
    pack, unpack, copy, clear, validate -- and the rest;
  * self and inclusive time of the top functions (inclusive: a function
    counted once per stack however often it recurs);
  * the callers of the tumbler functions (outermost tumbler call only);
  * the source lines of the tumbler functions that take their self time;
  * the lines whose samples are copies (memmove/memcpy called from them,
    or self time on a line that copies a tumbler).

--table prints one row per report instead: the categories' shares, the
tumbler total, and the inclusive shares of the per-son walks of TODO 69
(setwispnd, editdownpm, sonsbytes, recombinepm) and of insertnd and
retrievecrums.

Categories go by function, except that a self sample on a source line
that copies or clears a tumbler (movetumbler, tumblerclear: inlined
struct copies) is "copy" or "clear" whatever the function, and a sample
in memmove, memcpy,
memset or bzero is charged to the frame that called it: to "copy" or
"clear" when that frame is a tumbler function or its source line moves,
assigns or clears a tumbler (movetumbler, tumblerclear, a struct
assignment of a tumbler, dsp or wid), otherwise to "memmove (other)".
The source lines are read from the tree the report names (the path in
each frame is relative to the build: src/ is searched).  All shares are
of the main thread's samples.
"""

import argparse
import collections
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

CATEGORIES = {
    "compare": ["tumblercmp", "abscmp", "tumblereq", "intervalcmp", "tumbleraccounteq",
                "tumblermax", "subinverts", "tumblerneq"],
    "arithmetic": ["functiontumbleradd", "absadd", "strongsub", "weaksub", "tumblersub",
                   "digitsum", "tumblerincrement", "tumblerjustify", "partialtumblerjustify",
                   "justifiedexp", "prefixtumbler", "tumblertruncate", "beheadtumbler",
                   "tumblerappend", "docidandvstream2tumbler", "tumbleraddfits", "is1story",
                   "lockadd", "locksubtract", "dspadd", "dspsub"],
    "packed size": ["tumblerpackedsize", "nstories", "intlengthoflength",
                    "calculatetotallength", "tumblerlength"],
    "pack": ["tumblerfixedtoptr", "humberput", "humber64put", "humber3put"],
    "unpack": ["packedtumbler", "packedhumber", "packedhumber64", "humberbytes",
               "humber64get", "humberget"],
    "copy": ["tumblercopy", "movetumbler", "movewisp"],
    "validate": ["tumblerwellformed", "tumblercheck", "tumblercheckptr", "tumblerisvalid",
                 "isvalidiaddress", "isvalidvposition", "isvalidnode", "isvalididisplacement",
                 "isvalidvdisplacement", "isvalidspankey", "zerodigits"],
}
FUNC_CAT = {f: c for c, fs in CATEGORIES.items() for f in fs}
MEMCOPY = {"_platform_memmove", "memmove", "memcpy", "_platform_memcpy", "__memcpy_chk",
           "DYLD-STUB$$memcpy", "DYLD-STUB$$memmove"}
MEMCLEAR = {"_platform_memset", "memset", "bzero", "_platform_bzero", "__bzero",
            "DYLD-STUB$$memset", "DYLD-STUB$$bzero"}
COPYLINE = re.compile(r"movetumbler|tumblercopy|movewisp|\btumbler\s+\w+\s*=|"
                      r"\b(dsas|cdsp|cwid|dsp|wid|tumbler\w*)\b[^=;]*=\s*\*?\(?[\w.>-]+\)?\s*;")
CLEARLINE = re.compile(r"tumblerclear|clear\w*wisp|ZEROTUMBLER")

LINE = re.compile(r"^(?P<prefix>[ +!:|]*)(?P<count>\d+) (?P<name>.+?)  \(in (?P<lib>[^)]*)\)"
                  r"(?: \+ [\d,.]+)?(?:\s+\[[0-9a-fx,.]+\])?(?:\s+(?P<file>[\w./-]+):(?P<line>\d+))?")


class Node:
    __slots__ = ("name", "lib", "file", "line", "count", "children", "parent")

    def __init__(self, name, lib, file, line, count, parent):
        self.name, self.lib, self.file, self.line = name, lib, file, line
        self.count, self.children, self.parent = count, [], parent


def parse(path):
    """The main thread's call tree (the thread with the most samples)."""
    roots, stack = [], []
    in_graph = False
    with open(path, errors="replace") as f:
        for raw in f:
            if raw.startswith("Call graph:"):
                in_graph = True
                continue
            if not in_graph:
                continue
            if not raw.strip():
                if roots:
                    break
                continue
            if not raw.startswith("    "):
                break
            body = raw[4:].rstrip("\n")
            m = LINE.match(body)
            if not m:
                t = re.match(r"^(?P<prefix>[ +!:|]*)(?P<count>\d+) (?P<name>\S+)", body)
                if not t:
                    continue
                m, file, line, lib = t, None, None, ""
            else:
                file, line, lib = m.group("file"), m.group("line"), m.group("lib")
            depth = len(m.group("prefix"))
            while stack and stack[-1][0] >= depth:
                stack.pop()
            parent = stack[-1][1] if stack else None
            n = Node(m.group("name"), lib, file, int(line) if line else None,
                     int(m.group("count")), parent)
            (parent.children if parent else roots).append(n)
            stack.append((depth, n))
    if not roots:
        return None
    return max(roots, key=lambda r: r.count)


_src = {}


def source_line(file, line):
    if not file or not line:
        return ""
    if file not in _src:
        text = None
        for d in ("src", "headers", ""):
            p = os.path.join(ROOT, d, os.path.basename(file))
            if os.path.exists(p):
                with open(p, errors="replace") as f:
                    text = f.read().split("\n")
                break
        _src[file] = text
    text = _src[file]
    return text[line - 1] if text and 0 < line <= len(text) else ""


def categorize(node):
    """(category, charged frame) for the self samples of NODE."""
    if node.name in MEMCOPY or node.name in MEMCLEAR:
        caller = node.parent
        while caller and caller.lib and caller.lib != "backend":
            caller = caller.parent
        if not caller:
            return "memmove (other)", node
        src = source_line(caller.file, caller.line)
        if node.name in MEMCLEAR:
            if FUNC_CAT.get(caller.name) or CLEARLINE.search(src):
                return "clear", caller
            if COPYLINE.search(src):
                return "copy", caller
            return "memset (other)", caller
        if FUNC_CAT.get(caller.name) or COPYLINE.search(src):
            return "copy", caller
        return "memmove (other)", caller
    if node.lib == "backend":
        src = source_line(node.file, node.line)
        if re.search(r"movetumbler|tumblercopy", src):
            return "copy", node
        if CLEARLINE.search(src):
            return "clear", node
    if node.name in FUNC_CAT:
        return FUNC_CAT[node.name], node
    if node.lib == "backend":
        return "other engine", node
    return "system", node


def summarize(path, top, nlines):
    root = parse(path)
    if root is None:
        print("%s: no call graph (a run too short to sample), skipped" % path, file=sys.stderr)
        return None
    total = root.count
    self_fn = collections.Counter()
    incl_fn = collections.Counter()
    cat = collections.Counter()
    copylines = collections.Counter()
    hotlines = collections.Counter()
    callers = collections.defaultdict(collections.Counter)
    engine = 0

    def walk(n, ancestors):
        nonlocal engine
        if n.name == "dorequest" and "dorequest" not in ancestors:
            engine += n.count
        if n.name not in ancestors:
            incl_fn[n.name] += n.count
            if n.name in FUNC_CAT and n.parent and n.parent.name not in FUNC_CAT:
                callers[n.name][n.parent.name] += n.count
        s = n.count - sum(c.count for c in n.children)
        if s > 0:
            c, charged = categorize(n)
            cat[c] += s
            self_fn[n.name] += s
            if c in CATEGORIES and charged is n:
                hotlines["%s %s:%s" % (n.name, os.path.basename(n.file or "?"), n.line)] += s
            if c in ("copy", "clear"):
                copylines["%s %s:%s" % (charged.name, os.path.basename(charged.file or "?"),
                                        charged.line)] += s
        anc = ancestors | {n.name}
        for ch in n.children:
            walk(ch, anc)

    walk(root, frozenset())
    tumbler = sum(cat[c] for c in list(CATEGORIES) + ["clear"])
    return dict(report=os.path.basename(path), samples=total, engine=engine,
                categories=dict(cat), tumbler=tumbler,
                self=self_fn.most_common(top),
                inclusive_all=list(incl_fn.items()),
                inclusive=[(f, incl_fn[f]) for f, _ in incl_fn.most_common(top + 12)
                           if f not in ("start", "main", "xanadu")][:top],
                copylines=copylines.most_common(nlines),
                callers={f: callers[f].most_common(6)
                         for f, _ in sorted(((f, incl_fn[f]) for f in callers),
                                            key=lambda x: -x[1])[:8]},
                hotlines=[(k, v, source_line(k.split(" ")[1].split(":")[0],
                                             int(k.split(":")[1]) if k.split(":")[1] != "None"
                                             else None).strip())
                          for k, v in hotlines.most_common(nlines)])


def pct(n, d):
    return "%5.1f%%" % (100.0 * n / d) if d else "  -  "


WALKS = ["setwispnd", "editdownpm", "sonsbytes", "recombinepm", "insertnd", "retrievecrums"]


def table(out):
    """One row per report: the categories' self shares, the tumbler total
    and the inclusive shares of the per-son walks (TODO 69)."""
    cats = list(CATEGORIES)[:-1] + ["clear"]
    print("| report | samples | " + " | ".join(cats) + " | tumbler, all | " +
          " | ".join(WALKS) + " |")
    print("|---" * (3 + len(cats) + len(WALKS)) + "|")
    for s in out:
        t = s["samples"]
        incl = dict(s["inclusive_all"])
        print("| %s | %d | %s | %s | %s |" % (
            s["report"].replace(".txt", ""), t,
            " | ".join(pct(s["categories"].get(c, 0), t).strip() for c in cats),
            pct(s["tumbler"], t).strip(),
            " | ".join(pct(incl.get(w, 0), t).strip() for w in WALKS)))


def main():
    ap = argparse.ArgumentParser(usage=__doc__)
    ap.add_argument("reports", nargs="+")
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--lines", type=int, default=15)
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--table", action="store_true")
    a = ap.parse_args()
    out = [s for s in (summarize(p, a.top, a.lines) for p in a.reports) if s]
    if a.table:
        table(out)
        return
    if a.json:
        json.dump(out, sys.stdout, indent=1)
        print()
        return
    order = list(CATEGORIES) + ["clear", "memmove (other)", "memset (other)", "other engine",
                                "system"]
    for s in out:
        t = s["samples"]
        print("## %s: %d samples, %s in requests" % (s["report"], t, pct(s["engine"], t)))
        print()
        print("self time by category:")
        for c in order:
            if s["categories"].get(c):
                print("  %-16s %7d %s" % (c, s["categories"][c], pct(s["categories"][c], t)))
        print("  %-16s %7d %s" % ("tumbler, all", s["tumbler"], pct(s["tumbler"], t)))
        print()
        print("top functions, self:")
        for f, n in s["self"]:
            print("  %-32s %7d %s" % (f, n, pct(n, t)))
        print()
        print("top functions, inclusive:")
        for f, n in s["inclusive"]:
            print("  %-32s %7d %s" % (f, n, pct(n, t)))
        print()
        print("tumbler functions' self time by line:")
        for f, n, src in s["hotlines"]:
            print("  %-36s %6d %s  %s" % (f, n, pct(n, t), src[:60]))
        print()
        print("callers of the tumbler functions (inclusive, outermost call):")
        for f, cs in s["callers"].items():
            print("  %-20s %s" % (f, ", ".join("%s %s" % (c, pct(n, t).strip()) for c, n in cs)))
        print()
        print("copies and clears by line:")
        for f, n in s["copylines"]:
            print("  %-48s %7d %s" % (f, n, pct(n, t)))
        print()


if __name__ == "__main__":
    main()
