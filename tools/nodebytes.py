#!/usr/bin/env python3
"""The bytes of the nodes in memory, as they are packed (TODO 70).

Usage:
  tools/nodebytes.py STATS.tsv...

Each STATS.tsv is a stats file (-o stats.file=..., e.g. kept by
`tools/bench.py run --keep DIR`); its "# nodebytes" line (src/stats.c,
statsnodebytes()) gives, for the nodes in memory at exit, per tree and
bottom or upper son: the sons, their packed bytes (packedsonsize()), the
bytes of each field's tumblers (dsp0, dsp1, wid0, wid1, and a 2D bottom
crum's homedoc), of zero tumblers and of a homedoc equal to the previous
brother's; and the nodes by how full they are, in tenths of SONSPAYLOAD.
The report gives per tree and son the bytes per son and each part's
share ("rest": the disk pointer of an upper son, the info of a
granfilade bottom crum -- a text extent or an orgl's apex record), and
the nodes by fill.
"""
import sys


def report(path):
    lines = [l for l in open(path) if l.startswith('# nodebytes')]
    if not lines:
        print(f'{path}: no "# nodebytes" line, skipped')
        return
    kv = {k: int(v) for k, v in (x.split('=') for x in lines[0].split()[2:])}
    print(f'## {path}: payload {kv["payload"]} bytes\n')
    print('| tree | son | sons | bytes/son | dsp0 | dsp1 | wid0 | wid1 | home | rest | zero | home = previous |')
    print('|---|---|---|---|---|---|---|---|---|---|---|---|')
    for t in ('gran', 'poom', 'span'):
        for b in ('bottom', 'upper'):
            n = kv.get(f'{t}.{b}.sons')
            if not n:
                continue
            total = kv[f'{t}.{b}.bytes']
            fields = [kv.get(f'{t}.{b}.{f}', 0) for f in ('dsp0', 'dsp1', 'wid0', 'wid1', 'home')]
            parts = fields + [total - sum(fields), kv[f'{t}.{b}.zero'], kv[f'{t}.{b}.homerepeat']]
            print(f'| {t} | {b} | {n} | {total / n:.1f} | ' +
                  ' | '.join(f'{100 * p / total:.0f}%' for p in parts) + ' |')
    print()
    for t in ('gran', 'poom', 'span'):
        fill = [kv.get(f'{t}.fill.{k}', 0) for k in range(11)]
        if any(fill):
            print(f'{t} nodes by fill (tenths of the payload, 0 to 10): ' +
                  ' '.join(str(x) for x in fill))
    print()


if __name__ == '__main__':
    if len(sys.argv) < 2 or sys.argv[1] in ('-h', '--help'):
        print(__doc__)
        sys.exit(0 if len(sys.argv) > 1 else 2)
    for p in sys.argv[1:]:
        report(p)
