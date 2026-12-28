#!/usr/bin/env python3
"""Write the generated parts of docs/operations.md.

The operations reference has two generated parts, each between a
"<!-- generated: NAME -->" line and an "<!-- end generated -->" line; the
rest of the file is written by hand.

  table     the requests: number, name, summary -- from the request table
            of src/init.c (requestinfo[], which xumain's help prints too)
            and the numbers in headers/requests.h; the FEBE requests, then
            xumain's own
  examples  for each FEBE request, its arguments, its reply and an example
            -- from tests/unit/data/engine-operations.txt, whose scenarios
            engine_test runs (make check), so the examples are what the
            backend does

Usage (normally via 'make operations'):
    tools/operations.py            rewrite docs/operations.md
    tools/operations.py --check    exit 1 if docs/operations.md is not what
                                   would be written (make check)
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REQUESTS_H = os.path.join(ROOT, 'headers', 'requests.h')
INIT_C = os.path.join(ROOT, 'src', 'init.c')
DATA = os.path.join(ROOT, 'tests', 'unit', 'data', 'engine-operations.txt')
DOC = os.path.join(ROOT, 'docs', 'operations.md')
DATA_REL = 'tests/unit/data/engine-operations.txt'


class Error(Exception):
    pass


def read(path):
    with open(path, encoding='utf-8') as f:
        return f.read()


def request_numbers():
    """{name: number} from the #defines of headers/requests.h."""
    return {m.group(1): int(m.group(2))
            for m in re.finditer(r'^#define\s+(\w+)\s+(\d+)', read(REQUESTS_H), re.M)}


def c_string(literals):
    """The value of adjacent C string literals (only \\" and \\\\ escapes)."""
    parts = re.findall(r'"((?:[^"\\]|\\.)*)"', literals)
    return re.sub(r'\\(.)', r'\1', ''.join(parts))


def request_table():
    """[(number, name, summary, febe)] from requestinfo[] in src/init.c, by
    number."""
    src = read(INIT_C)
    m = re.search(r'\}\s*requestinfo\[NREQUESTS\]\s*=\s*\{(.*?)\n\};', src, re.S)
    if not m:
        raise Error('src/init.c: requestinfo[] not found')
    numbers = request_numbers()
    lit = r'((?:"(?:[^"\\]|\\.)*"\s*)+)'
    entry = re.compile(r'\[(\w+)\]\s*=\s*\{\s*' + lit + r',\s*' + lit + r',\s*(TRUE|FALSE)\s*\}')
    table = []
    for e in entry.finditer(m.group(1)):
        macro, name, summary, febe = e.group(1), c_string(e.group(2)), c_string(e.group(3)), e.group(4)
        if macro not in numbers:
            raise Error('src/init.c: %s is not in headers/requests.h' % macro)
        table.append((numbers[macro], name, summary, febe == 'TRUE'))
    if not table:
        raise Error('src/init.c: no entries in requestinfo[]')
    return sorted(table)


def unescape(s):
    """A data-file string: \\s is a space, \\n a newline, \\x is x."""
    return re.sub(r'\\(.)', lambda m: {'s': ' ', 'n': '\n'}.get(m.group(1), m.group(1)), s)


def frame(body):
    return '%d:%s' % (len(body.encode('utf-8')), body)


def scenarios():
    """[{name, args, reply, given, notes, steps: [(request, reply)], line}]
    from the data file."""
    result = []
    cur = None
    field = None
    for lineno, raw in enumerate(read(DATA).splitlines(), 1):
        line = raw.strip()
        where = '%s:%d' % (DATA_REL, lineno)
        if cur is None:
            if line.startswith('scenario '):
                cur = {'name': line.split()[1], 'args': '', 'reply': '', 'given': '',
                       'notes': [], 'steps': [], 'example': False, 'line': where}
                field = None
            continue
        if line == 'end':
            result.append(cur)
            cur = None
            continue
        if line.startswith('#'):
            text = line[1:]
            m = re.match(r'\s(args|reply|given):\s*(.*)', text)
            if m and not cur['example']:
                field = m.group(1)
                cur[field] = m.group(2)
            elif text.strip() == 'example':
                cur['example'] = True
                field = None
            elif text.startswith('  ') and field:
                cur[field] += ' ' + text.strip()
            elif cur['example'] and text.strip():
                cur['notes'].append(text.strip())
            elif text.strip():
                raise Error('%s: comment is not args:, reply:, given: or example' % where)
            continue
        if not line or not cur['example']:
            continue
        tokens = line.split()
        if tokens[0] != 'febe' or len(tokens) != 3:
            raise Error('%s: an example step must be "febe REQUEST REPLY"' % where)
        if re.search(r'(?<!\\)\|', tokens[1]):
            raise Error('%s: an example step has one request' % where)
        request, reply = unescape(tokens[1]), unescape(tokens[2])
        if '\n' in request + reply or reply.startswith('?'):
            raise Error('%s: an example has no newlines and succeeds' % where)
        cur['steps'].append((request, reply))
    if cur is not None:
        raise Error('%s: scenario %s has no end' % (DATA_REL, cur['name']))
    return result


def gen_table(table):
    out = ['| Code | Name | What it does |', '|---:|---|---|']
    out += ['| %d | [%s](#%d-%s) | %s |' % (n, name, n, name.lower(), summary)
            for n, name, summary, febe in table if febe]
    out += ['', "xumain's own requests (debugging; over FEBE they are unknown requests,"
            ' code 6):', '', '| Code | Name | What it does |', '|---:|---|---|']
    out += ['| %d | %s | %s |' % (n, name, summary) for n, name, summary, febe in table if not febe]
    return out


def sentence(s):
    s = s.strip()
    return s if s.endswith('.') else s + '.'


def gen_examples(table, scens):
    byname = {s['name']: s for s in scens}
    febe = [(n, name, summary) for n, name, summary, f in table if f]
    names = {name for _, name, _ in febe}
    for s in scens:
        if s['name'] not in names:
            raise Error('%s: scenario %s is not a FEBE request of src/init.c'
                        % (s['line'], s['name']))
    out = []
    for n, name, summary in febe:
        s = byname.get(name)
        if s is None:
            raise Error('%s: no scenario for %s (%d)' % (DATA_REL, name, n))
        for f in ('args', 'reply', 'given'):
            if not s[f]:
                raise Error('%s: scenario %s has no "# %s:"' % (s['line'], name, f))
        if not s['steps']:
            raise Error('%s: scenario %s has no example steps' % (s['line'], name))
        out += ['### %d %s' % (n, name), '', sentence(summary[0].upper() + summary[1:]), '',
                '* Arguments: ' + sentence(s['args']),
                '* Reply: ' + sentence(s['reply']),
                '* Given: ' + sentence(s['given']), '']
        if s['notes']:
            note = ' '.join(s['notes'])
            if note.startswith('(') and note.endswith(')'):
                note = sentence(note[1].upper() + note[2:-1])
            out += [note, '']
        out += ['```text']
        for request, reply in s['steps']:
            out += ['> ' + frame(request), '< ' + frame(reply)]
        out += ['```', '']
    while out and out[-1] == '':
        out.pop()
    return out


def generate(doc, parts):
    lines = doc.split('\n')
    out = []
    i = 0
    seen = set()
    while i < len(lines):
        m = re.match(r'<!-- generated: (\w+) -->$', lines[i])
        out.append(lines[i])
        i += 1
        if not m:
            continue
        name = m.group(1)
        if name not in parts:
            raise Error('docs/operations.md: unknown generated part %s' % name)
        while i < len(lines) and lines[i] != '<!-- end generated -->':
            i += 1
        if i == len(lines):
            raise Error('docs/operations.md: generated part %s has no end' % name)
        out += [''] + parts[name] + ['']
        seen.add(name)
    missing = set(parts) - seen
    if missing:
        raise Error('docs/operations.md: no generated part %s' % ', '.join(sorted(missing)))
    return '\n'.join(out)


def main():
    check = sys.argv[1:] == ['--check']
    if sys.argv[1:] and not check:
        sys.exit(__doc__)
    try:
        table = request_table()
        parts = {'table': gen_table(table), 'examples': gen_examples(table, scenarios())}
        doc = read(DOC)
        new = generate(doc, parts)
    except Error as e:
        print('operations.py: %s' % e, file=sys.stderr)
        sys.exit(1)
    if check:
        if new != doc:
            print('docs/operations.md is out of date: run make operations', file=sys.stderr)
            sys.exit(1)
        return
    if new != doc:
        with open(DOC, 'w', encoding='utf-8') as f:
            f.write(new)
        print('wrote docs/operations.md')


if __name__ == '__main__':
    main()
