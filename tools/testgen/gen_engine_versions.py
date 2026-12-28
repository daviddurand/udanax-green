#!/usr/bin/env python3
"""Write tests/unit/data/engine-versions.txt: many versions of one document,
edited, checked step by step against a model.

The model keeps, for every document, its text as a list of atoms
(character, I-identity).  INSERT makes new atoms; DELETEVSPAN, REARRANGE,
COPY and CREATENEWVERSION only move or share existing ones.  After each
step the edited document's text (RETRIEVEV) and V-span set
(RETRIEVEDOCVSPANSET) are checked, and from time to time
SHOWRELATIONOF2VERSIONS between two of the documents: the pairs of
positions whose atoms are the same, sorted by the second position, then
the first, each merged into an earlier pair it continues in both documents
(docs/algorithms.md 5.9).

The scenarios: hand-designed ones (a long chain of versions, many sibling
versions, edits to an original after its versions were made, restarts in
the middle of a chain) and random ones with fixed seeds.  Usage:

    python3 tools/testgen/gen_engine_versions.py [OUT.txt]
"""
import os, random, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from model import esc  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'tests', 'unit', 'data', 'engine-versions.txt')
ACCOUNT = '1.1.0.1'
NPLACES = 16   # the cases are for the default tumbler length
# Durability is engine-crash.txt's business; without the syncs of every
# checkpoint these scenarios run several times faster.
NOSYNC = 'set disk.unsafe_nosync=true'
MAXPAIRS = 100  # longer SHOWRELATIONOF2VERSIONS replies are not checked
ALPHA = 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789'


def ft(t):
    """A tumbler without leading zeros (an address) in FEBE: 0.DIGITS."""
    return '0.' + t


def digits(d): return len(d.split('.'))


def caninsert(d):
    """Is there room for the I-address of text, d.0.1.N?  (A document deeper
    than that can be made, but INSERT into it aborts: src/granf2.c note.)"""
    return digits(d) + 3 <= NPLACES


def canversion(d):
    """Is there room for a version, d.N, with content?  Its spanfilade key,
    4.d.N, must fit too: a version of NPLACES digits aborts (the note in
    insertspanf(), src/spanf1.c), as does one beyond (src/tumble.c)."""
    return digits(d) + 2 <= NPLACES


def vpos(n): return '0.1.%d' % n   # V-position 1.n
def vwid(n): return '1.%d' % n     # V-width 0.n


class Store:
    """The model, and the data-file lines that drive and check the engine."""

    def __init__(self, rnd):
        self.rnd = rnd
        self.docs = {}       # address -> [(char, I-address)]
        self.order = []      # addresses in the order they were made
        self.nversions = {}  # address -> versions made of it
        self.ndocs = 0
        self.ntext = {}      # address -> characters typed into it so far
        self.probes = False  # check retrieve() after each edit
        self.lines = []

    def emit(self, s): self.lines.append('    ' + s)
    def comment(self, s): self.lines.append('    # ' + s)

    def atoms(self, d, text):
        """New atoms typed into d: their I-addresses d.0.1.N follow on."""
        out = []
        for ch in text:
            self.ntext[d] = self.ntext.get(d, 0) + 1
            out.append((ch, '%s.0.1.%d' % (d, self.ntext[d])))
        return out

    def randtext(self, k):
        return ''.join(self.rnd.choice(ALPHA) for _ in range(k))

    # ------------------------------------------------------------ requests
    def newdoc(self, text):
        self.ndocs += 1
        d = '%s.0.%d' % (ACCOUNT, self.ndocs)
        self.docs[d] = []
        self.order.append(d)
        self.nversions[d] = 0
        self.emit('febe 11~|35~%s~2~1~ 11~%s~35~%s~' % (ft(d), ft(d), ft(d)))
        if text:
            self.insert(d, 1, text, check=False)
        return d

    def insert(self, d, p, text, check=True):
        assert caninsert(d)
        self.emit('febe 0~%s~%s~1~t%d~%s~ 0~' % (ft(d), vpos(p), len(text), esc(text)))
        self.docs[d][p - 1:p - 1] = self.atoms(d, text)
        if check:
            self.check(d)

    def delete(self, d, p, w, check=True):
        self.emit('febe 12~%s~%s~%s~ 12~' % (ft(d), vpos(p), vwid(w)))
        del self.docs[d][p - 1:p - 1 + w]
        if check:
            self.check(d)

    def rearrange(self, d, cuts, check=True):
        self.emit('febe 3~%s~%d~%s~ 3~' % (ft(d), len(cuts), '~'.join(vpos(c) for c in cuts)))
        c = [x - 1 for x in sorted(cuts)]
        s = self.docs[d]
        if len(c) == 3:
            self.docs[d] = s[:c[0]] + s[c[1]:c[2]] + s[c[0]:c[1]] + s[c[2]:]
        else:
            self.docs[d] = s[:c[0]] + s[c[2]:c[3]] + s[c[1]:c[2]] + s[c[0]:c[1]] + s[c[3]:]
        if check:
            self.check(d)

    def copy(self, d, q, src, p, w, check=True):
        self.emit('febe 2~%s~%s~1~v~%s~1~%s~%s~ 2~' % (ft(d), vpos(q), ft(src), vpos(p), vwid(w)))
        self.docs[d][q - 1:q - 1] = self.docs[src][p - 1:p - 1 + w]
        if check:
            self.check(d)

    def version(self, d, check=True):
        assert canversion(d)
        self.nversions[d] += 1
        v = '%s.%d' % (d, self.nversions[d])
        self.docs[v] = list(self.docs[d])
        self.order.append(v)
        self.nversions[v] = 0
        self.emit('febe 13~%s~|35~%s~2~1~ 13~%s~35~%s~' % (ft(d), ft(v), ft(v), ft(v)))
        if check:
            self.check(v)
        return v

    def restart(self):
        """End the process; a new one reads enf.enf and reopens every document."""
        self.emit('restart')
        self.emit(NOSYNC)
        self.emit('init')
        reqs = '|'.join('35~%s~2~1~' % ft(d) for d in self.order)
        reps = ''.join('35~%s~' % ft(d) for d in self.order)
        self.emit('febe %s %s' % (reqs, reps))
        self.emit('checktrees')

    # -------------------------------------------------------------- checks
    def check(self, d):
        s = self.docs[d]
        n = len(s)
        if n:
            self.emit('febe 5~1~v~%s~1~%s~%s~ 5~1~t%d~%s' %
                      (ft(d), vpos(1), vwid(n), n, esc(''.join(c for c, _ in s))))
            self.emit('febe 1~%s~ 1~1~%s~%s~' % (ft(d), vpos(1), vwid(n)))
            if self.probes:
                self.probe(d)
        else:
            self.emit('febe 1~%s~ 1~0~' % ft(d))

    def probe(self, d):
        """retrieve() in d's POOM (findcbcnd(), driver op retrievend): a
        position maps to its atom's I-address; an I-address that appears
        once in d maps back to its position; the end of the text to
        nothing."""
        s = self.docs[d]
        n = len(s)
        if n == 0:
            return
        for p in sorted(set(self.rnd.randrange(1, n + 1) for _ in range(3))):
            self.emit('retrievend %s v 1.%d %s' % (d, p, s[p - 1][1]))
        count = {}
        for _, a in s:
            count[a] = count.get(a, 0) + 1
        once = [p for p in range(1, n + 1) if count[s[p - 1][1]] == 1]
        for p in sorted(set(self.rnd.choice(once) for _ in range(2))) if once else ():
            self.emit('retrievend %s i %s 1.%d' % (d, s[p - 1][1], p))
        self.emit('retrievend %s v 1.%d none' % (d, n + 1))

    def checkall(self):
        for d in self.order:
            self.check(d)
        self.emit('checktrees')

    def relation(self, d1, d2):
        """SHOWRELATIONOF2VERSIONS of the whole of d1 and the whole of d2."""
        s1, s2 = self.docs[d1], self.docs[d2]
        if not s1 or not s2:
            return
        where1 = {}
        for p, (_, a) in enumerate(s1, 1):
            where1.setdefault(a, []).append(p)
        raw = []
        for q, (_, a) in enumerate(s2, 1):
            for p in where1.get(a, ()):
                raw.append((q, p))
        raw.sort()
        pairs = []          # [p, q, width]
        ends = {}           # (p + width, q + width) -> index into pairs
        for q, p in raw:
            k = ends.pop((p, q), None)
            if k is None:
                k = len(pairs)
                pairs.append([p, q, 0])
            pairs[k][2] += 1
            ends[(pairs[k][0] + pairs[k][2], pairs[k][1] + pairs[k][2])] = k
        if len(pairs) > MAXPAIRS:
            return
        if pairs and not (caninsert(d1) and caninsert(d2)):
            # A position doc.0.1.N does not fit in NPLACES digits: the
            # request fails (overflow) before anything changes.
            out = '?2~'
        else:
            out = '10~%d~' % len(pairs) + ''.join(
                '%s~%s~%s~' % (ft('%s.0.1.%d' % (d1, p)), ft('%s.0.1.%d' % (d2, q)), vwid(w))
                for p, q, w in pairs)
        self.emit('febe 10~1~v~%s~1~%s~%s~1~v~%s~1~%s~%s~ %s' %
                  (ft(d1), vpos(1), vwid(len(s1)), ft(d2), vpos(1), vwid(len(s2)), out))

    # --------------------------------------------------------- random edits
    def randomedit(self, d, ops=('ins', 'del', 're3', 're4', 'copy')):
        rnd = self.rnd
        n = len(self.docs[d])
        if not caninsert(d):
            ops = [o for o in ops if o != 'ins']
        op = rnd.choice(ops)
        if n < 4 and caninsert(d):
            op = 'ins'
        elif n < 4:
            op = 'copy'
        if op == 'ins':
            self.insert(d, rnd.randrange(1, n + 2), self.randtext(rnd.randrange(1, 30)))
        elif op == 'del':
            p = rnd.randrange(1, n + 1)
            self.delete(d, p, rnd.randrange(1, min(n - p + 1, 40) + 1))
        elif op in ('re3', 're4'):
            self.rearrange(d, sorted(rnd.sample(range(1, n + 2), 3 if op == 're3' else 4)))
        else:
            src = rnd.choice([x for x in self.order if self.docs[x]])
            m = len(self.docs[src])
            p = rnd.randrange(1, m + 1)
            self.copy(d, rnd.randrange(1, n + 2), src, p, rnd.randrange(1, min(m - p + 1, 40) + 1))


SCENARIOS = []


def scenario(name, comment, seed=1, settings=()):
    def deco(f):
        SCENARIOS.append((name, comment, seed, f, settings))
        return f
    return deco


TEXT = ('A displacement says "move by N at level L": its leading zeros are the '
        'exponent (the level), not separators.')


@scenario('version-chain', '''
A chain of versions, each a version of the one before, each edited twice
(insert, delete, rearrange or a copy from an earlier version) before the
next is made: D1, D1.1, D1.1.1, ... as deep as 16 places allow (9
versions, the last of 15 digits; from the 8th on, 14 digits and more,
there is no room for new text, so those are edited by delete, rearrange
and copy only).  Every
version keeps its own text; SHOWRELATIONOF2VERSIONS relates the first and
the last, the last two, and every version to the original.''', seed=11)
def chain(st):
    d = st.newdoc(TEXT)
    st.check(d)
    while canversion(d):
        d = st.version(d)
        st.randomedit(d)
        st.randomedit(d)
    st.checkall()
    first, last = st.order[0], st.order[-1]
    st.relation(first, last)
    st.relation(last, first)
    st.relation(st.order[-2], last)
    for v in st.order[1:]:
        st.relation(first, v)


@scenario('version-chain-restarts', '''
The same with a restart after every third version: the versions' POOMs
are read back from enf.enf, and the next version's address follows on.''',
          seed=12)
def chainrestart(st):
    d = st.newdoc(TEXT)
    i = 0
    while canversion(d):
        d = st.version(d)
        st.randomedit(d)
        i += 1
        if i % 3 == 0:
            st.restart()
            st.checkall()
    st.relation(st.order[0], st.order[-1])
    st.relation(st.order[5], st.order[-1])


@scenario('sibling-versions', '''
50 versions of one document (D1.1 to D1.50: the version number passes 9
and 10 digits of a tumbler place stay one place), each edited differently;
the original is edited too, after the versions were made, which changes
none of them.''', seed=13)
def siblings(st):
    d = st.newdoc(TEXT)
    vs = [st.version(d, check=False) for _ in range(50)]
    st.checkall()
    for v in vs:
        st.randomedit(v)
    st.randomedit(d)
    st.randomedit(d)
    st.checkall()
    for v in vs[:10] + vs[-3:]:
        st.relation(d, v)
    st.relation(vs[0], vs[49])
    st.relation(vs[48], vs[9])


@scenario('versions-of-an-edited-original', '''
An original edited between versions: each version is a snapshot of the
original at the time it was made.''', seed=14)
def snapshots(st):
    d = st.newdoc(TEXT)
    for _ in range(12):
        st.version(d)
        st.randomedit(d)
        st.randomedit(d)
    st.checkall()
    for v in st.order[1:]:
        st.relation(v, d)
    st.relation(st.order[1], st.order[-1])


@scenario('versions-tree', '''
A tree of versions: versions of versions and of the original in turn,
edits copying between them, so that content is shared in several places.''',
          seed=15)
def tree(st):
    d = st.newdoc(TEXT)
    for _ in range(25):
        base = st.rnd.choice([x for x in st.order if canversion(x)])
        v = st.version(base)
        st.randomedit(v, ('copy', 'copy', 'ins', 'del', 're3', 're4'))
    st.checkall()
    for _ in range(15):
        a, b = st.rnd.sample(st.order, 2)
        st.relation(a, b)


@scenario('version-after-many-edits', '''
A version of a document fragmented by 60 edits (many POOM crums, a tree
of several levels): the version is copied one V-span at a time
(docreatenewversion()) and must have the same text and relate to the
original as one pair.''', seed=16)
def fragmented(st):
    d = st.newdoc(TEXT)
    for _ in range(60):
        st.randomedit(d)
    v = st.version(d)
    st.relation(d, v)
    st.relation(v, d)
    st.restart()
    st.checkall()
    w = st.version(v)
    st.relation(d, w)


def randomscenario(seed, steps):
    def run(st):
        st.probes = True
        st.newdoc(st.randtext(st.rnd.randrange(5, 60)))
        for i in range(steps):
            if st.rnd.random() < 0.1:
                st.version(st.rnd.choice([x for x in st.order if canversion(x)]))
            else:
                st.randomedit(st.rnd.choice(st.order))
            if st.rnd.random() < 0.1 and len(st.order) > 1:
                st.relation(*st.rnd.sample(st.order, 2))
            if i % 10 == 9:
                st.emit('checktrees')
        st.checkall()
        for _ in range(5):
            if len(st.order) > 1:
                st.relation(*st.rnd.sample(st.order, 2))
    return run


for seed in range(1, 9):
    SCENARIOS.append(('random-%d' % seed, '' if seed > 1 else '''
Random edits (insert, delete, 3- and 4-cut rearrange, copy from any of the
documents) and versions of any of them, 80 steps each with fixed seeds;
after every edit retrieve() is checked too (retrievend).''',
                      100 + seed, randomscenario(100 + seed, 80), ()))


def overfull(build, narrow, nedits):
    def run(st):
        st.probes = True
        d = st.newdoc(TEXT)
        for _ in range(build):  # many small pieces, unchecked
            st.insert(d, st.rnd.randrange(1, len(st.docs[d]) + 2),
                      st.randtext(st.rnd.randrange(1, 4)), check=False)
        st.check(d)
        v = st.version(d)
        st.emit('set test.max_sons=%d' % narrow)
        for _ in range(nedits):
            st.randomedit(st.rnd.choice((d, v)), ('del', 're3', 're4'))
        st.emit('set test.max_sons=0')
        st.checkall()
        st.relation(d, v)
    return run


OVERFULL = '''
Cuts through crums that are already over-full: the POOMs are built with
a wide fan-out, then test.max_sons is lowered, so that crums the next
edits do not otherwise touch have too many sons when a cut reaches them
(makecutsbackuptohere() peels sons off to brothers or a new uncle,
peeloffcorrectson(): its loop over the brothers used to step the wrong
pointer).  Deletes and rearrangements only, each checked, and retrieve()
after each.'''
SCENARIOS.append(('cuts-through-over-full-crums-8-3', OVERFULL, 21,
                  overfull(60, 3, 25), ('test.max_sons=8',)))
SCENARIOS.append(('cuts-through-over-full-crums-6-4', '', 22,
                  overfull(80, 4, 25), ('test.max_sons=6',)))
SCENARIOS.append(('cuts-through-over-full-crums-bytes-3', '''
The same from the fan-out by bytes (about 80 sons a crum) down to 3.''', 23,
                  overfull(250, 3, 30), ()))


HEADER = '''\
# Many versions of one document, edited, through FEBE requests:
# CREATENEWVERSION and INSERT, DELETEVSPAN, REARRANGE and COPY on the
# versions and their originals, RETRIEVEV, RETRIEVEDOCVSPANSET and
# SHOWRELATIONOF2VERSIONS.  Generated by tools/testgen/gen_engine_versions.py
# from a model of the text (each character's I-identity): do not edit; add
# scenarios there and regenerate.  Run by build/.../engine_test (format and
# operations as in engine.txt).
#
# A version of D is D.1, D.2, ...; a version of D.1 is D.1.1.  In FEBE a
# document address is written with its number of leading zeros first:
# 1.1.0.1.0.1 is 0.1.1.0.1.0.1.  After every edit the edited document's
# text and V-span set are checked; SHOWRELATIONOF2VERSIONS gives triples
# doc1.0.vpos1, doc2.0.vpos2, width (docs/algorithms.md 5.9).
'''


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else OUT
    lines = [HEADER]
    for name, comment, seed, f, settings in SCENARIOS:
        st = Store(random.Random(seed))
        if comment:
            lines.append('\n'.join('# ' + l if l else '#' for l in comment.strip('\n').split('\n')))
        lines.append('scenario ' + name)
        lines.append('    ' + NOSYNC)
        for kv in settings:
            lines.append('    set ' + kv)
        lines.append('    init')
        f(st)
        lines.extend(st.lines)
        lines.append('end')
        lines.append('')
    with open(out, 'w') as fh:
        fh.write('\n'.join(lines))


main()
