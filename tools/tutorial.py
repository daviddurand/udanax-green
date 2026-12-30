#!/usr/bin/env python3
"""Build the enfilade tutorial: docs/tutorial/src/*.md -> docs/tutorial/*.html.

Standard library only, plus Graphviz (`dot`) for the figures.  The Markdown
is a subset: ATX headings, paragraphs, *emphasis*, **strong**, `code`,
[links](url), unordered and ordered lists (one level), fenced code blocks,
pipe tables, blockquotes (rendered as side notes) and raw HTML lines.

Two kinds of fenced block become figures:

```tree               a one-dimensional enfilade (section "Tree blocks")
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

Options (lines starting with "!"):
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


def render_dot(src):
    layout = 'neato' if re.search(r'\blayout\s*=\s*"?neato', src) else 'dot'
    r = subprocess.run([layout, '-Tsvg'], input=src.encode(),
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
         ('part3.md', 'part3.html', 'Part III: The algebra')]

CURRENT = ''


def build(check):
    global CURRENT
    stale = []
    nav = ' &middot; '.join('<a href="%s">%s</a>' % (h, t)
                            for _, h, t in PAGES)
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
