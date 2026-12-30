#!/usr/bin/env python3
"""Build the enfilade tutorial: docs/tutorial/src/*.md -> docs/tutorial/*.html.

Standard library only, plus Graphviz (`dot`) for the figures.  The Markdown
is a subset: ATX headings, paragraphs, *emphasis*, **strong**, `code`,
[links](url), unordered and ordered lists (one level), fenced code blocks,
pipe tables, blockquotes (rendered as side notes) and raw HTML lines.

In running text, `@1.1.0.1` (inline code starting with @) is a tumbler
coloured by field.

Fenced blocks of these kinds become figures:

```tree               a one-dimensional enfilade (section "Tree blocks")
```poom               a two-dimensional enfilade: the I x V plane and the tree
```tumbler            one tumbler, its fields bracketed (tumbler_figure())
```line               tumblers on a line, with brackets (line_figure())
```refs               rows of I-spans (the spanfilade): "LABEL: START+LEN ..."
```dot                Graphviz source, laid out by dot (or by neato with
                      "layout=neato" inside the graph)

and both take a caption from a line "caption: ..." at their start.

Tree blocks
-----------

One node per line, indented by two spaces per level:

    caption: "hello big world" in three leaves
    !positions
    node
      "hello "
      node
        "big "
        "world"

A leaf is a quoted text (its width is its length) or "leaf N" (width N,
drawn as N blank cells).  An upper node is "node".  Each line may end with
attributes: name=X (shown in the node), dsp=N and wid=N (checked against
the computed values, or, with !raw, taken as given), hl (drawn highlighted:
a node that the operation made or changed), gone (drawn faded).

The script computes every width and displacement: a child's dsp is where it
starts relative to its parent's start (the first child at 0, each next one
where its left sibling ends, unless dsp= says otherwise); a parent's wid
is the largest dsp + wid of its children; and a parent whose children' smallest
dsp is not 0 is normalized -- unless !raw, in which case the figure shows
the tree as written (a state in the middle of an operation).

POOM blocks are trees of the same form whose leaves are runs,
'run v=V i=I "text"' (or n=N instead of a text): V-positions V.. show
I-addresses I..; the script computes every box (corner, dsp and wid per
dimension, written (I, V)).  !noplane and !notree leave out one drawing.

Options of tree blocks (lines starting with "!"):
  !positions   draw the positions the leaves cover on a number line
  !start=N     the root's absolute position (default 0), its dsp, shown on
               an edge coming into the root
  !raw         do not normalize; dsp= and wid= are taken as given
  !nodsp       do not label the edges (widths only)
"""

import html
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "docs", "tutorial", "src")
OUT = os.path.join(ROOT, "docs", "tutorial")

# Colours (also in style.css): upper nodes blue, leaves sand, highlighted
# nodes green, displacements teal, negative ones red.
C_UPPER = ('#e8eef7', '#4a6a9a')
C_LEAF = ('#fbf0dc', '#a07830')
C_HL = ('#dff3e0', '#2e7d32')
C_GONE = ('#f4f4f4', '#bbbbbb')
C_DSP = '#1f6f8b'
C_NEG = '#c0392b'


class Node:
    def __init__(self, depth, line, lineno):
        self.depth = depth
        self.lineno = lineno
        self.children = []
        self.text = None
        self.leafwid = None
        self.attrs = {}
        self.flags = set()
        m = re.match(r'"((?:[^"\\]|\\.)*)"\s*(.*)$', line)
        if m:
            self.text = m.group(1).replace('\\"', '"')
            self.leafwid = len(self.text)
            rest = m.group(2)
        else:
            parts = line.split(None, 1)
            kind = parts[0]
            rest = parts[1] if len(parts) > 1 else ''
            if kind == 'leaf':
                n, _, rest = rest.partition(' ')
                self.leafwid = int(n)
            elif kind != 'node':
                fail(lineno, 'expected "text", leaf N or node: ' + line)
        for tok in rest.split():
            if '=' in tok:
                k, v = tok.split('=', 1)
                self.attrs[k] = v
            else:
                self.flags.add(tok)
        self.dsp = None
        self.wid = None
        self.abs = None

    @property
    def isleaf(self):
        return self.leafwid is not None


def fail(lineno, msg):
    sys.exit('%s: line %d: %s' % (CURRENT, lineno, msg))


def parse_tree(lines, lineno0):
    opts = {}
    caption = ''
    roots = []
    stack = []
    for i, raw in enumerate(lines):
        lineno = lineno0 + i
        if not raw.strip():
            continue
        if raw.startswith('caption:'):
            caption = raw[len('caption:'):].strip()
            continue
        if raw.startswith('!'):
            k, _, v = raw[1:].strip().partition('=')
            opts[k] = v or True
            continue
        indent = len(raw) - len(raw.lstrip(' '))
        if indent % 2:
            fail(lineno, 'odd indentation')
        node = Node(indent // 2, raw.strip(), lineno)
        while stack and stack[-1].depth >= node.depth:
            stack.pop()
        if stack:
            if stack[-1].depth != node.depth - 1 or stack[-1].isleaf:
                fail(lineno, 'bad nesting')
            stack[-1].children.append(node)
        else:
            roots.append(node)
        stack.append(node)
    if len(roots) != 1:
        fail(lineno0, 'a tree needs exactly one root')
    return roots[0], opts, caption


def compute(node, raw):
    """Fill in dsp (relative) and wid bottom-up; normalize unless raw."""
    if node.isleaf:
        node.wid = node.leafwid
        if 'wid' in node.attrs and int(node.attrs['wid']) != node.wid:
            fail(node.lineno, 'wid=%s, but the text is %d long'
                 % (node.attrs['wid'], node.wid))
        return
    if not node.children:
        fail(node.lineno, 'a node without children')
    at = 0
    for s in node.children:
        compute(s, raw)
        if 'dsp' in s.attrs:
            s.dsp = int(s.attrs['dsp'])
        else:
            s.dsp = at
        at = s.dsp + s.wid
    lo = min(s.dsp for s in node.children)
    if lo != 0 and not raw:
        fail(node.lineno, 'children start at %d, not 0: normalize (move %d into '
             'this node\'s dsp) or use !raw' % (lo, lo))
    node.wid = max(s.dsp + s.wid for s in node.children) - (0 if raw else lo)
    if 'wid' in node.attrs:
        given = int(node.attrs['wid'])
        if raw:
            node.wid = given
        elif given != node.wid:
            fail(node.lineno, 'wid=%d, but the children give %d' % (given, node.wid))
    for s in node.children:
        if 'dsp' in s.attrs and not raw:
            pass  # an explicit dsp places a child (a gap); it is checked above


def place(node, start):
    node.abs = start
    for s in node.children:
        place(s, start + s.dsp)


def walk(node):
    yield node
    for s in node.children:
        yield from walk(s)


def q(s):
    """Escape for a Graphviz HTML-like label."""
    return html.escape(s, quote=True)


def tree_to_dot(root, opts):
    raw = 'raw' in opts
    compute(root, raw)
    start = int(opts.get('start', 0)) if opts.get('start') is not True else 0
    if 'dsp' in root.attrs:
        start = int(root.attrs['dsp'])
    place(root, start)
    nodes = list(walk(root))
    for i, n in enumerate(nodes):
        n.id = 'n%d' % i
    out = ['digraph T {',
           'graph [fontname="Helvetica", nodesep=0.35, ranksep=0.45, '
           'bgcolor="transparent"];',
           'node [shape=plaintext, fontname="Helvetica", fontsize=11];',
           'edge [fontname="Helvetica-Oblique", fontsize=10, color="#777777", '
           'arrowhead=none];']
    for n in nodes:
        fill, line = C_LEAF if n.isleaf else C_UPPER
        if 'hl' in n.flags:
            fill, line = C_HL
        if 'gone' in n.flags:
            fill, line = C_GONE
        rows = []
        name = n.attrs.get('name')
        if name:
            rows.append('<b>%s</b>' % q(name))
        if n.text is not None:
            rows.append('<font face="Menlo">&quot;%s&quot;</font>'
                        % q(n.text).replace(' ', '&#183;'))
        rows.append('wid %d' % n.wid)
        label = '<br/>'.join(rows)
        out.append('%s [label=<<table border="1" cellborder="0" '
                   'cellpadding="5" style="rounded" bgcolor="%s" color="%s">'
                   '<tr><td>%s</td></tr></table>>];'
                   % (n.id, fill, line, label))
    # The root's dsp (its absolute position) on an edge from nowhere.
    if 'nodsp' not in opts:
        out.append('top [shape=point, style=invis, width=0.01];')
        out.append('top -> %s [label=" dsp %d", fontcolor="%s", minlen=1];'
                   % (root.id, start, C_NEG if start < 0 else C_DSP))
    for n in nodes:
        for s in n.children:
            attrs = ''
            if 'nodsp' not in opts:
                colour = C_NEG if s.dsp < 0 else C_DSP
                attrs = ' [label=" dsp %s", fontcolor="%s"]' % (
                    ('%+d' % s.dsp) if s.dsp else '0', colour)
            out.append('%s -> %s%s;' % (n.id, s.id, attrs))
    if 'positions' in opts:
        leaves = [n for n in nodes if n.isleaf and 'gone' not in n.flags]
        lo = min(n.abs for n in leaves)
        hi = max(n.abs + n.wid for n in leaves)
        lo = min(lo, start)
        cells = {}
        for n in leaves:
            for k in range(n.wid):
                p = n.abs + k
                if p in cells:
                    fail(n.lineno, 'two leaves cover position %d' % p)
                ch = n.text[k] if n.text is not None else ''
                cells[p] = (ch, n)
        tops, nums = [], []
        for p in range(lo, hi):
            ch, n = cells.get(p, ('', None))
            shown = '&#183;' if ch == ' ' else q(ch)
            bg = (C_HL[0] if n is not None and 'hl' in n.flags else C_LEAF[0]) \
                if n is not None else '#ffffff'
            cell = '<font face="Menlo">%s</font>' % shown if shown else ' '
            tops.append('<td port="p%d" width="20" height="22" bgcolor="%s">'
                        '%s</td>' % (p, bg, cell))
            nums.append('<td><font point-size="9" color="#777777">%d</font>'
                        '</td>' % p)
        out.append('line [label=<<table border="0" cellborder="1" '
                   'cellspacing="0" color="#a07830"><tr>%s</tr><tr>%s</tr>'
                   '</table>>];' % (''.join(tops),
                                    ''.join(nums).replace('<td>', '<td border="0">')))
        out.append('{rank=sink; line;}')
        for n in leaves:
            mid = n.abs + (n.wid - 1) // 2
            out.append('%s -> line:p%d:n [style=dashed, color="#a07830", '
                       'label=""];' % (n.id, mid))
    out.append('}')
    return '\n'.join(out)


# ------------------------------------------------------------ POOM blocks

class PNode:
    """A node of a two-dimensional tree: a run (leaf) or an upper node."""

    def __init__(self, depth, line, lineno):
        self.depth = depth
        self.lineno = lineno
        self.children = []
        self.attrs = {}
        self.flags = set()
        self.text = None
        m = re.match(r'(run|node)\b\s*(.*)$', line)
        if not m:
            fail(lineno, 'expected run or node: ' + line)
        self.isleaf = m.group(1) == 'run'
        rest = m.group(2)
        mt = re.search(r'"((?:[^"\\]|\\.)*)"', rest)
        if mt:
            self.text = mt.group(1).replace('\\"', '"')
            rest = rest[:mt.start()] + rest[mt.end():]
        for tok in rest.split():
            if '=' in tok:
                k, v = tok.split('=', 1)
                self.attrs[k] = v
            else:
                self.flags.add(tok)
        if self.isleaf:
            if 'v' not in self.attrs or 'i' not in self.attrs:
                fail(lineno, 'a run needs v= and i=')
            n = len(self.text) if self.text is not None else \
                int(self.attrs.get('n', 0))
            if n <= 0:
                fail(lineno, 'a run needs a text or n=')
            self.corner = (int(self.attrs['i']), int(self.attrs['v']))
            self.wid = (n, n)


def parse_poom(lines, lineno0):
    opts, caption, roots, stack = {}, '', [], []
    for k, raw in enumerate(lines):
        lineno = lineno0 + k
        if not raw.strip():
            continue
        if raw.startswith('caption:'):
            caption = raw[len('caption:'):].strip()
            continue
        if raw.startswith('!'):
            key, _, v = raw[1:].strip().partition('=')
            opts[key] = v or True
            continue
        indent = len(raw) - len(raw.lstrip(' '))
        node = PNode(indent // 2, raw.strip(), lineno)
        while stack and stack[-1].depth >= node.depth:
            stack.pop()
        if stack:
            if stack[-1].isleaf:
                fail(lineno, 'a run cannot have children')
            stack[-1].children.append(node)
        else:
            roots.append(node)
        stack.append(node)
    if len(roots) != 1:
        fail(lineno0, 'a tree needs exactly one root')
    return roots[0], opts, caption


def pcompute(node):
    """Bounding boxes, bottom-up: a node's corner is the smallest corner
    of its children in each dimension, its wid the largest reach."""
    if node.isleaf:
        return
    for c in node.children:
        pcompute(c)
    node.corner = tuple(min(c.corner[d] for c in node.children)
                        for d in (0, 1))
    node.wid = tuple(max(c.corner[d] + c.wid[d] for c in node.children)
                     - node.corner[d] for d in (0, 1))
    for c in node.children:
        c.dsp = (c.corner[0] - node.corner[0], c.corner[1] - node.corner[1])
    for d, name in ((0, 'iwid'), (1, 'vwid')):
        if name in node.attrs and int(node.attrs[name]) != node.wid[d]:
            fail(node.lineno, '%s=%s, but the children give %d'
                 % (name, node.attrs[name], node.wid[d]))


def pwalk(node):
    yield node
    for c in node.children:
        yield from pwalk(c)


def pair(t):
    return '(%d, %d)' % t


def poom_tree_dot(root):
    nodes = list(pwalk(root))
    for k, n in enumerate(nodes):
        n.id = 'n%d' % k
    out = ['digraph T {',
           'graph [fontname="Helvetica", nodesep=0.3, ranksep=0.45, '
           'bgcolor="transparent"];',
           'node [shape=plaintext, fontname="Helvetica", fontsize=11];',
           'edge [fontname="Helvetica-Oblique", fontsize=10, color="#777777", '
           'arrowhead=none, fontcolor="%s"];' % C_DSP,
           'top [shape=point, style=invis, width=0.01];',
           'top -> %s [label=" dsp %s"];' % (root.id, pair(root.corner))]
    for n in nodes:
        fill, line = C_LEAF if n.isleaf else C_UPPER
        if 'hl' in n.flags:
            fill, line = C_HL
        rows = []
        if n.attrs.get('name'):
            rows.append('<b>%s</b>' % q(n.attrs['name']))
        if n.text is not None:
            rows.append('<font face="Menlo">&quot;%s&quot;</font>'
                        % q(n.text).replace(' ', '&#183;'))
        rows.append('wid %s' % pair(n.wid))
        out.append('%s [label=<<table border="1" cellborder="0" '
                   'cellpadding="5" style="rounded" bgcolor="%s" color="%s">'
                   '<tr><td>%s</td></tr></table>>];'
                   % (n.id, fill, line, '<br/>'.join(rows)))
    for n in nodes:
        for c in n.children:
            out.append('%s -> %s [label=" dsp %s"];' % (n.id, c.id,
                                                        pair(c.dsp)))
    out.append('}')
    return '\n'.join(out)


def poom_plane_dot(root, opts):
    """The I x V plane: I across, V down; each run a diagonal of cells,
    each upper node a dashed box (pinned positions, neato -n2)."""
    U = 16.0  # points per unit
    nodes = list(pwalk(root))
    imax = max(n.corner[0] + n.wid[0] for n in nodes)
    vmax = max(n.corner[1] + n.wid[1] for n in nodes)
    imax = max(imax, int(opts.get('imax', 0)))
    vmax = max(vmax, int(opts.get('vmax', 0)))
    def xy(i, v):  # centre of cell (i, v); Graphviz's y goes up
        return (60 + i * U + U / 2, -(30 + v * U + U / 2))
    out = ['digraph P {', 'layout=neato;',
           'graph [bgcolor="transparent", fontname="Helvetica"];',
           'node [fontname="Helvetica", fontsize=9, shape=plaintext, '
           'label=""];']
    k = [0]
    def put(attrs, x, y):
        k[0] += 1
        out.append('p%d [%s, pos="%.1f,%.1f!"];' % (k[0], attrs, x, y))
    # grid lines and axis numbers
    for i in range(imax + 1):
        x, _ = xy(i, 0)
        if i < imax:
            put('label="%d", fontcolor="#777777"' % i, x, -(30 - U * 1.2))
    for v in range(vmax + 1):
        _, y = xy(0, v)
        if v < vmax:
            put('label="%d", fontcolor="#777777"' % v, 60 - U * 1.5, y)
    put('label="I", fontsize=11, fontname="Helvetica-Bold"',
        60 + imax * U + U, -(30 - U * 1.2))
    put('label="V", fontsize=11, fontname="Helvetica-Bold"',
        60 - U * 1.5, -(30 + vmax * U + U))
    # boxes of the upper nodes, a higher node with a wider margin
    def height(n):
        return 0 if n.isleaf else 1 + max(height(c) for c in n.children)
    for n in nodes:
        if n.isleaf:
            continue
        x0, y0 = 60 + n.corner[0] * U, -(30 + n.corner[1] * U)
        w, h = n.wid[0] * U, n.wid[1] * U
        pad = 4 * height(n)
        colour = C_HL[1] if 'hl' in n.flags else C_UPPER[1]
        put('shape=box, style="dashed,rounded", color="%s", penwidth=1.2, '
            'fixedsize=true, width=%.3f, height=%.3f'
            % (colour, (w + 2 * pad) / 72, (h + 2 * pad) / 72),
            x0 + w / 2, y0 - h / 2)
        if n.attrs.get('name'):
            put('label="%s", fontcolor="%s", fontsize=10, '
                'fontname="Helvetica-Bold"' % (q(n.attrs['name']), colour),
                x0 - pad + 8, y0 - h - pad + 8)
    # the runs: one cell per atom, on the diagonal
    for n in nodes:
        if not n.isleaf:
            continue
        fill, line = C_HL if 'hl' in n.flags else C_LEAF
        for t in range(n.wid[0]):
            ch = n.text[t] if n.text is not None else ''
            label = '&#183;' if ch == ' ' else q(ch)
            x, y = xy(n.corner[0] + t, n.corner[1] + t)
            put('shape=box, style=filled, fillcolor="%s", color="%s", '
                'fixedsize=true, width=%.3f, height=%.3f, fontname="Menlo", '
                'fontsize=10, label=<%s>' % (fill, line, U / 72, U / 72,
                                              label or ' '), x, y)
    out.append('}')
    return '\n'.join(out)


def poom_figure(body, lineno0):
    root, opts, cap = parse_poom(body, lineno0)
    pcompute(root)
    root.dsp = root.corner
    parts = []
    if 'noplane' not in opts:
        parts.append(render_dot(poom_plane_dot(root, opts), args=['-n2']))
    if 'notree' not in opts:
        parts.append(render_dot(poom_tree_dot(root)))
    return figure('\n'.join('<div class="pane">%s</div>' % p for p in parts),
                  cap)


# ----------------------------------------------------------- refs blocks

def refs_figure(body, lineno0):
    """Rows of I-spans: 'LABEL: START+LEN ...' per row, I across.
    Options: !query=START+LEN (a shaded band), !imax=N."""
    U = 16.0
    rows, opts, cap = [], {}, ''
    for k, raw in enumerate(body):
        if not raw.strip():
            continue
        if raw.startswith('caption:'):
            cap = raw[len('caption:'):].strip()
            continue
        if raw.startswith('!'):
            key, _, v = raw[1:].strip().partition('=')
            opts[key] = v or True
            continue
        label, _, spans = raw.partition(':')
        hl = label.endswith('*')
        segs = []
        for tok in spans.split():
            a, _, b = tok.partition('+')
            if not b:
                fail(lineno0 + k, 'expected START+LEN: ' + tok)
            segs.append((int(a), int(b)))
        rows.append((label.rstrip('*').strip(), segs, hl))
    imax = max([a + b for _, segs, _ in rows for a, b in segs] +
               [int(opts.get('imax', 0))])
    left = 110
    out = ['digraph R {', 'layout=neato;',
           'graph [bgcolor="transparent", fontname="Helvetica"];',
           'node [fontname="Helvetica", fontsize=9, shape=plaintext, '
           'label=""];']
    n = [0]
    def put(attrs, x, y):
        n[0] += 1
        out.append('r%d [%s, pos="%.1f,%.1f!"];' % (n[0], attrs, x, y))
    top = -30.0
    rowh = U * 1.5
    if 'query' in opts:
        a, _, b = str(opts['query']).partition('+')
        a, b = int(a), int(b)
        h = rowh * len(rows) + U * 0.5
        put('shape=box, style=filled, fillcolor="#fff3c4", color="#e0b000", '
            'fixedsize=true, width=%.3f, height=%.3f' % (b * U / 72, h / 72),
            left + (a + b / 2) * U, top - U * 0.25 - h / 2)
    for i in range(imax):
        put('label="%d", fontcolor="#777777"' % i, left + (i + .5) * U,
            top + U * 0.7)
    put('label="I", fontsize=11, fontname="Helvetica-Bold"',
        left + (imax + 1) * U, top + U * 0.7)
    for r, (label, segs, hl) in enumerate(rows):
        y = top - rowh * (r + .5)
        put('label="%s", fontsize=11, fontname="%s"'
            % (q(label), 'Helvetica-Bold' if hl else 'Helvetica'), left - 50, y)
        fill, line = C_HL if hl else C_LEAF
        for a, b in segs:
            put('shape=box, style="filled,rounded", fillcolor="%s", '
                'color="%s", fixedsize=true, width=%.3f, height=%.3f'
                % (fill, line, b * U / 72, U * 0.8 / 72),
                left + (a + b / 2) * U, y)
    out.append('}')
    return figure(render_dot('\n'.join(out), args=['-n2']), cap)


# ----------------------------------------------------------- line blocks

LINE_COLOURS = ['#1d3557', '#2e7d32', '#a07830', '#1f6f8b', '#7b3f8c']

# The four fields of an I-address.  Blue is an ownership context (node,
# account), orange the contents in it (document, element); within each
# pair the subordinate field (node, element) is italic, so that the
# fields differ in form as well as colour (for readers who do not tell
# the colours apart).  The digits after a field's first (sub-nodes,
# sub-accounts, versions, positions) take a lighter tint.  Zeros, the
# separators, are black.
FIELDS = ['node', 'account', 'document', 'element']
FIELD_COLOURS = {
    'node': ('#1d4e89', '#6b9bd6'),
    'account': ('#1d4e89', '#6b9bd6'),
    'document': ('#b35c00', '#e8964a'),
    'element': ('#b35c00', '#e8964a'),
}
FIELD_ITALIC = {'node': True, 'account': False, 'document': False,
                'element': True}
# Abbreviations used in the pictures: the field each stands for (the
# digits after it continue in the next field after a 0).
ABBREV = {'A': 1, 'D': 2}


def field_colour(spec):
    """'node', 'node.sub', ... -> colour."""
    name, _, sub = spec.partition('.')
    if name not in FIELD_COLOURS:
        fail(0, 'unknown field colour: ' + spec)
    return FIELD_COLOURS[name][1 if sub else 0]


def field_italic(spec):
    return FIELD_ITALIC[spec.partition('.')[0]]


def styled_label(text, italic, size=None):
    """A Graphviz HTML-like label, italic or not."""
    t = q(text)
    if italic:
        t = '<i>%s</i>' % t
    return t


def tumbler_parts(t):
    """Split a tumbler (possibly starting with an abbreviation A or D)
    into (text, colour, italic) parts: each digit styled by its field,
    the first digit of a field in the field's colour, later ones in its
    tint, zeros black, dots grey."""
    parts = []
    toks = t.split('.')
    field, first = 0, True
    if toks and toks[0] in ABBREV:
        field = ABBREV[toks[0]]
        parts.append((toks[0], field_colour(FIELDS[field]),
                      field_italic(FIELDS[field])))
        toks = toks[1:]
        first = False
        if toks:
            parts.append(('.', '#999999', False))
    for k, tok in enumerate(toks):
        if k:
            parts.append(('.', '#999999', False))
        if tok == '0':
            parts.append(('0', '#000000', False))
            field += 1
            first = True
            continue
        name = FIELDS[min(field, 3)]
        parts.append((tok, field_colour(name if first else name + '.sub'),
                      field_italic(name)))
        first = False
    return parts


def tumbler_html(t):
    return '<code class="tumbler">%s</code>' % ''.join(
        '<span style="color:%s%s">%s</span>'
        % (c, '; font-style:italic' if i else '', html.escape(x))
        for x, c, i in tumbler_parts(t))


def tumbler_label(t, bold=False):
    """A Graphviz HTML-like label of a coloured tumbler."""
    face = 'Menlo-Bold' if bold else 'Menlo'
    return '<font face="%s" point-size="10">%s</font>' % (face, ''.join(
        '<font color="%s">%s</font>' % (c, styled_label(x, i))
        for x, c, i in tumbler_parts(t)))



def line_figure(body, lineno0):
    """Tumblers on a line, with brackets under it.

    items: T | T | ... | T          (in order; "..." is an ellipsis;
                                     a trailing * marks an item bold)
    bracket A-B row=N [field=F] "label"
                                    (items A to B, numbered from 1, cover
                                     the line from A up to the item after B;
                                     F: node, account, document, element,
                                     or one of them with .sub for a tint)
    """
    items, brackets, cap = [], [], ''
    for k, raw in enumerate(body):
        line = raw.strip()
        if not line:
            continue
        if line.startswith('caption:'):
            cap = line[len('caption:'):].strip()
        elif line.startswith('items:'):
            items = [t.strip() for t in line[len('items:'):].split('|')]
        elif line.startswith('bracket'):
            m = re.match(r'bracket\s+(\d+)-(\d+)\s+row=(\d+)'
                         r'(?:\s+field=([\w.]+))?\s+"(.*)"$', line)
            if not m:
                fail(lineno0 + k, 'bad bracket: ' + line)
            a, b, row = int(m.group(1)), int(m.group(2)), int(m.group(3))
            if not 1 <= a <= b <= len(items):
                fail(lineno0 + k, 'bracket items out of range')
            colour = (field_colour(m.group(4)) if m.group(4) else
                      LINE_COLOURS[(row - 1) % len(LINE_COLOURS)])
            italic = field_italic(m.group(4)) if m.group(4) else False
            brackets.append((a - 1, b - 1, row, m.group(5), (colour, italic)))
        else:
            fail(lineno0 + k, 'expected items:, bracket or caption:')
    xs, x = [], 20.0
    widths = []
    for t in items:
        label = t.rstrip('*')
        w = 26.0 if label == '...' else max(len(label) * 7.0 + 16, 30.0)
        widths.append(w)
    for i, w in enumerate(widths):
        if i:
            x += (widths[i - 1] + w) / 2
        xs.append(x)
    # widen the line where a bracket is too short for its label
    tail = widths[-1] / 2 + 10
    for _ in range(3):
        for a, b, row, label, _ in brackets:
            need = len(label) * 5.8 + 16
            x2 = xs[b + 1] - 6 if b + 1 < len(xs) else xs[-1] + tail - 4
            short = need - (x2 - (xs[a] - 3))
            if short > 0:
                if b + 1 < len(xs):
                    for j in range(b + 1, len(xs)):
                        xs[j] += short
                else:
                    tail += short
    xend = xs[-1] + tail
    out = ['digraph L {', 'layout=neato;',
           'graph [bgcolor="transparent", fontname="Helvetica"];',
           'node [shape=point, width=0.01, style=invis, label=""];',
           'edge [arrowhead=none, color="#555555"];']
    n = [0]
    def pt(x, y, attrs=''):
        n[0] += 1
        out.append('l%d [pos="%.1f,%.1f!"%s];' % (n[0], x, y, attrs))
        return 'l%d' % n[0]
    def seg(x1, y1, x2, y2, attrs=''):
        out.append('%s -> %s [%s];' % (pt(x1, y1), pt(x2, y2), attrs))
    seg(xs[0] - 14, 0, xend, 0, 'arrowhead=normal, arrowsize=0.6')
    for t, x in zip(items, xs):
        label = t.rstrip('*')
        bold = t.endswith('*')
        if label == '...':
            pt(x, 9, ', style="", shape=plaintext, fontname="Helvetica", '
               'fontsize=11, label="&#8230;"')
            continue
        seg(x, -4, x, 4)
        pt(x, 14, ', style="", shape=plaintext, label=<%s>'
           % tumbler_label(label, bold))
    for a, b, row, label, (colour, italic) in brackets:
        x1 = xs[a] - 3
        x2 = xs[b + 1] - 6 if b + 1 < len(xs) else xend - 4
        y = -(row * 30)
        style = 'color="%s", penwidth=1.4' % colour
        seg(x1, y, x2, y, style)
        seg(x1, y, x1, y + 7, style)
        seg(x2, y, x2, y + 7, style)
        pt((x1 + x2) / 2, y - 10, ', style="", shape=plaintext, '
           'fontname="Helvetica", fontsize=10, fontcolor="%s", label=<%s>'
           % (colour, styled_label(label, italic)))
    out.append('}')
    return figure(render_dot('\n'.join(out), args=['-n2']), cap)


# -------------------------------------------------------- tumbler blocks

def tumbler_figure(body, lineno0):
    """One tumbler, digit by digit, with a bracket under each field and,
    on a second row, 'sub I-J "label"' brackets over digits I to J
    (counted from 1, separators included)."""
    t, subs, cap = None, [], ''
    for k, raw in enumerate(body):
        line = raw.strip()
        if not line:
            continue
        if line.startswith('caption:'):
            cap = line[len('caption:'):].strip()
        elif line.startswith('sub'):
            m = re.match(r'sub\s+(\d+)-(\d+)\s+"(.*)"$', line)
            if not m:
                fail(lineno0 + k, 'bad sub: ' + line)
            subs.append((int(m.group(1)) - 1, int(m.group(2)) - 1,
                         m.group(3)))
        else:
            t = line
    digits = t.split('.')
    W = 13.0  # points per character
    out = ['digraph T {', 'layout=neato;',
           'graph [bgcolor="transparent"];',
           'node [shape=point, width=0.01, style=invis, label=""];',
           'edge [arrowhead=none];']
    n = [0]
    def pt(x, y, attrs=''):
        n[0] += 1
        out.append('t%d [pos="%.1f,%.1f!"%s];' % (n[0], x, y, attrs))
        return 't%d' % n[0]
    def seg(x1, y1, x2, y2, attrs):
        out.append('%s -> %s [%s];' % (pt(x1, y1), pt(x2, y2), attrs))
    xs, x = [], 20.0
    for k, d in enumerate(digits):
        if k:
            pt(x + W * 0.5, 0, ', style="", shape=plaintext, fontname="Menlo",'
               ' fontsize=18, fontcolor="#999999", label="."')
            x += W * 1.0
        w = len(d) * W
        xs.append((x, x + w))
        x += w
    field, first, spans = 0, True, []
    for k, d in enumerate(digits):
        x0, x1 = xs[k]
        italic = False
        if d == '0':
            colour = '#000000'
            field += 1
            first = True
        else:
            name = FIELDS[min(field, 3)]
            colour = field_colour(name if first else name + '.sub')
            italic = field_italic(name)
            if first:
                spans.append([name, k, k])
            else:
                spans[-1][2] = k
            first = False
        pt((x0 + x1) / 2, 0, ', style="", shape=plaintext, fontname="Menlo",'
           ' fontsize=18, fontcolor="%s", label=<%s>'
           % (colour, styled_label(d, italic)))
    def bracket(a, b, y, colour, label, drop=0, italic=False):
        x1, x2 = xs[a][0] - 2, xs[b][1] + 2
        style = 'color="%s", penwidth=1.5' % colour
        seg(x1, y, x2, y, style)
        seg(x1, y, x1, y + 6, style)
        seg(x2, y, x2, y + 6, style)
        if drop:  # a leader down to a label on a lower line
            seg((x1 + x2) / 2, y, (x1 + x2) / 2, y - drop, 'color="%s", '
                'penwidth=0.6, style=dotted' % colour)
        pt((x1 + x2) / 2, y - 11 - drop, ', style="", shape=plaintext, '
           'fontname="Helvetica", fontsize=11, fontcolor="%s", label=<%s>'
           % (colour, styled_label(label, italic)))
    for name, a, b in spans:
        bracket(a, b, -20, field_colour(name), name,
                italic=field_italic(name))
    for k, (a, b, label) in enumerate(subs):
        name = None
        for nm, sa, sb in spans:
            if sa <= a <= sb:
                name = nm
        bracket(a, b, -52, field_colour((name or 'node') + '.sub'), label,
                drop=18 * (k % 2), italic=field_italic(name or 'node'))
    out.append('}')
    return figure(render_dot('\n'.join(out), args=['-n2']), cap)


def render_dot(src, args=()):
    layout = 'neato' if re.search(r'\blayout\s*=\s*"?neato', src) else 'dot'
    r = subprocess.run([layout, *args, '-Tsvg'], input=src.encode(),
                       capture_output=True)
    if r.returncode:
        sys.exit('%s: %s failed:\n%s\n%s' % (CURRENT, layout,
                                             r.stderr.decode(), src))
    svg = r.stdout.decode()
    svg = svg[svg.index('<svg'):]
    # Drop Graphviz's comments and title tooltips; keep the size.
    svg = re.sub(r'<!--.*?-->\n?', '', svg, flags=re.S)
    svg = re.sub(r'<title>.*?</title>\n?', '', svg)
    return svg


FIGNO = [0]


def figure(svg, caption):
    FIGNO[0] += 1
    cap = ''
    if caption:
        cap = '<figcaption>Figure %d. %s</figcaption>' % (FIGNO[0],
                                                        inline(caption))
    return '<figure>\n%s\n%s</figure>' % (svg, cap)


# ---------------------------------------------------------------- Markdown

def inline(s):
    parts = re.split(r'(`[^`]*`)', s)
    res = []
    for p in parts:
        if p.startswith('`@') and p.endswith('`'):
            res.append(tumbler_html(p[2:-1]))
            continue
        if p.startswith('`') and p.endswith('`') and len(p) >= 2:
            res.append('<code>%s</code>' % html.escape(p[1:-1]))
            continue
        p = html.escape(p, quote=False)
        p = re.sub(r'\[([^\]]+)\]\(([^)]+)\)', r'<a href="\2">\1</a>', p)
        p = re.sub(r'\*\*(.+?)\*\*', r'<strong>\1</strong>', p)
        p = re.sub(r'(?<![\w*])\*(?!\s)(.+?)(?<!\s)\*(?![\w*])', r'<em>\1</em>', p)
        p = p.replace(' -- ', ' &ndash; ').replace('--', '&ndash;')
        res.append(p)
    return ''.join(res)


def slug(s):
    return re.sub(r'[^a-z0-9]+', '-', s.lower()).strip('-')


def convert(text):
    lines = text.split('\n')
    out = []
    toc = []
    i = 0
    para = []

    def flush():
        if para:
            out.append('<p>%s</p>' % inline(' '.join(para)))
            para.clear()

    while i < len(lines):
        line = lines[i]
        m = re.match(r'```(\w*)\s*$', line)
        if m:
            flush()
            kind = m.group(1)
            j = i + 1
            while j < len(lines) and not lines[j].startswith('```'):
                j += 1
            body = lines[i + 1:j]
            if kind == 'tree':
                root, opts, cap = parse_tree(body, i + 2)
                out.append(figure(render_dot(tree_to_dot(root, opts)), cap))
            elif kind == 'tumbler':
                out.append(tumbler_figure(body, i + 2))
            elif kind == 'line':
                out.append(line_figure(body, i + 2))
            elif kind == 'refs':
                out.append(refs_figure(body, i + 2))
            elif kind == 'poom':
                out.append(poom_figure(body, i + 2))
            elif kind == 'dot':
                cap = ''
                if body and body[0].startswith('caption:'):
                    cap = body[0][len('caption:'):].strip()
                    body = body[1:]
                out.append(figure(render_dot('\n'.join(body)), cap))
            else:
                out.append('<pre><code>%s</code></pre>'
                           % html.escape('\n'.join(body)))
            i = j + 1
            continue
        m = re.match(r'(#{1,4})\s+(.*)$', line)
        if m:
            flush()
            level = len(m.group(1))
            title = m.group(2).strip()
            anchor = slug(title)
            if level == 2:
                toc.append((anchor, title))
            out.append('<h%d id="%s">%s</h%d>' % (level, anchor, inline(title),
                                                  level))
            i += 1
            continue
        if re.match(r'\s*[-*]\s+|\s*\d+\.\s+', line) and not para:
            ordered = bool(re.match(r'\s*\d+\.', line))
            items = []
            while i < len(lines) and lines[i].strip():
                l = lines[i]
                mm = re.match(r'\s*(?:[-*]|\d+\.)\s+(.*)$', l)
                if mm:
                    items.append(mm.group(1))
                else:
                    items[-1] += ' ' + l.strip()
                i += 1
            tag = 'ol' if ordered else 'ul'
            out.append('<%s>%s</%s>' % (tag, ''.join(
                '<li>%s</li>' % inline(it) for it in items), tag))
            continue
        if line.startswith('|'):
            flush()
            rows = []
            while i < len(lines) and lines[i].startswith('|'):
                rows.append([c.strip() for c in lines[i].strip().strip('|')
                             .split('|')])
                i += 1
            head, body = rows[0], [r for r in rows[2:]]
            t = ['<table><thead><tr>%s</tr></thead><tbody>' % ''.join(
                '<th>%s</th>' % inline(c) for c in head)]
            for r in body:
                t.append('<tr>%s</tr>' % ''.join('<td>%s</td>' % inline(c)
                                                for c in r))
            t.append('</tbody></table>')
            out.append(''.join(t))
            continue
        if line.startswith('>'):
            flush()
            note = []
            while i < len(lines) and lines[i].startswith('>'):
                note.append(lines[i][1:].strip())
                i += 1
            out.append('<aside class="note">%s</aside>' % inline(' '.join(note)))
            continue
        if line.startswith('<'):
            flush()
            out.append(line)
            i += 1
            continue
        if not line.strip():
            flush()
            i += 1
            continue
        para.append(line.strip())
        i += 1
    flush()
    return '\n'.join(out), toc


PAGE = '''<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title}</title>
<link rel="stylesheet" href="style.css">
</head>
<body>
<nav class="top">{nav}</nav>
{toc}
{body}
<nav class="bottom">{nav}</nav>
<footer>Generated from <code>docs/tutorial/src/{src}</code> by
<code>tools/tutorial.py</code> (<code>make tutorial</code>); do not edit.</footer>
</body>
</html>
'''

PAGES = [('index.md', 'index.html', 'Contents'),
         ('part1.md', 'part1.html', 'Part I: Enfilades'),
         ('part2.md', 'part2.html', 'Part II: Documents and links'),
         ('part3.md', 'part3.html', 'Part III: Tumblers'),
         ('appendix.md', 'appendix.html', 'Appendix: The theory of enfilades')]

CURRENT = ''


def build(check):
    global CURRENT
    stale = []
    nav = ' &middot; '.join('<a href="%s">%s</a>' % (h, t)
                            for src, h, t in PAGES
                            if os.path.exists(os.path.join(SRC, src)))
    for src, dst, title in PAGES:
        path = os.path.join(SRC, src)
        if not os.path.exists(path):
            continue
        CURRENT = os.path.relpath(path, ROOT)
        FIGNO[0] = 0
        with open(path, encoding='utf-8') as f:
            body, toc = convert(f.read())
        tochtml = ''
        if len(toc) > 2:
            tochtml = '<nav class="toc"><ol>%s</ol></nav>' % ''.join(
                '<li><a href="#%s">%s</a></li>' % (a, inline(t)) for a, t in toc)
        h1 = re.search(r'<h1[^>]*>(.*?)</h1>', body)
        if h1:  # the contents list goes after the page's title
            body = body.replace(h1.group(0), h1.group(0) + '\n' + tochtml, 1)
            tochtml = ''
        page = PAGE.format(title=html.escape(title), nav=nav, toc=tochtml,
                           body=body, src=src)
        out = os.path.join(OUT, dst)
        old = open(out, encoding='utf-8').read() if os.path.exists(out) else None
        if old != page:
            if check:
                stale.append(os.path.relpath(out, ROOT))
            else:
                with open(out, 'w', encoding='utf-8') as f:
                    f.write(page)
                print('wrote', os.path.relpath(out, ROOT))
    if stale:
        sys.exit('out of date (make tutorial): ' + ', '.join(stale))


if __name__ == '__main__':
    build('--check' in sys.argv[1:])
