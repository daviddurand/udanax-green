#!/usr/bin/env python3
"""Write the generated parts of docs/operations.md.

The operations reference has two generated parts, each between a
"<!-- generated: NAME -->" line and an "<!-- end generated -->" line; the
rest of the file is written by hand.

  table     the requests: number, name, summary -- from the request table
            of src/requestinfo.c (requestinfo[], which xumain's help prints too)
            and the numbers in headers/requests.h; the FEBE requests, then
            xumain's own
  errors    the failure codes (the xu_status enum of headers/xuerror.h)
            and the messages any request can get: the xu_fail() and
            xu_refuse() calls of the backend's sources marked
            "/* failure: any request */" (the comment just before the call)
  examples  for each FEBE request, its arguments, its reply, an example
            and its own failures -- from
            tests/unit/data/engine-operations.txt, whose scenarios
            engine_test runs (make check), so the examples are what the
            backend does

Every failure message that is not marked must be shown by some
operation's failure case, and every failure case's message must come
from a call with its code: otherwise this fails, so neither list can go
stale.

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
REQUESTINFO_C = os.path.join(ROOT, 'src', 'requestinfo.c')
DATA = os.path.join(ROOT, 'tests', 'unit', 'data', 'engine-operations.txt')
DOC = os.path.join(ROOT, 'docs', 'operations.md')
DATA_REL = 'tests/unit/data/engine-operations.txt'
XUERROR_H = os.path.join(ROOT, 'headers', 'xuerror.h')
XUERROR_C = os.path.join(ROOT, 'src', 'xuerror.c')
SRC = os.path.join(ROOT, 'src')
# xumain's front end: its failures are not FEBE replies
NOT_BACKEND = {'get1.c', 'get2.c', 'put.c', 'xumain.c'}
GENERAL = 'failure: any request'
# steps among the failures that set up the next one (not shown): requests,
# settings and the files an import reads
SETUP_OPS = ('febe', 'set', 'file', 'sparsefile', 'symlink')
XUMAIN = 'failure: xumain only'  # not a FEBE reply: not listed
# Every message is "BASIC: DETAILS"; the basic messages of each code.
BASICS = {1: ('malformed request', 'bad argument'), 2: ('tumbler overflow',),
          3: ('limit exceeded',), 4: ('not found',), 5: ('not permitted',),
          6: ('unknown request',), 7: ('internal error',)}
# refusearg() (src/task.c) prefixes "BASIC: ARGUMENT[, item N]: " to its format
REFUSEARG_BASIC = {'XU_EINPUT': 'bad argument', 'XU_EOVERFLOW': 'tumbler overflow',
                   'XU_ELIMIT': 'limit exceeded'}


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
    """[(number, name, summary, febe)] from requestinfo[] in src/requestinfo.c, by
    number."""
    src = read(REQUESTINFO_C)
    m = re.search(r'\brequestinfo\[NREQUESTS\]\s*=\s*\{(.*?)\n\};', src, re.S)
    if not m:
        raise Error('src/requestinfo.c: requestinfo[] not found')
    numbers = request_numbers()
    lit = r'((?:"(?:[^"\\]|\\.)*"\s*)+)'
    entry = re.compile(r'\[(\w+)\]\s*=\s*\{\s*' + lit + r',\s*(?:' + lit + r'|NULL),\s*' + lit
                       + r',\s*([01])\s*,')
    table = []
    for e in entry.finditer(m.group(1)):
        macro, name, summary, febe = e.group(1), c_string(e.group(2)), c_string(e.group(4)), e.group(5)
        if macro not in numbers:
            raise Error('src/requestinfo.c: %s is not in headers/requests.h' % macro)
        table.append((numbers[macro], name, summary, febe == '1'))
    if not table:
        raise Error('src/requestinfo.c: no entries in requestinfo[]')
    return sorted(table)


def unescape(s):
    """A data-file string: \\s is a space, \\n a newline, \\x is x."""
    return re.sub(r'\\(.)', lambda m: {'s': ' ', 'n': '\n'}.get(m.group(1), m.group(1)), s)


def statuses():
    """[(code, macro, name, meaning)] from the xu_status enum (headers/xuerror.h)
    and the names of src/xuerror.c, without XU_OK."""
    h = read(XUERROR_H)
    m = re.search(r'typedef enum \{(.*?)\} xu_status;', h, re.S)
    if not m:
        raise Error('headers/xuerror.h: the xu_status enum not found')
    names = dict(re.findall(r'\[(XU_\w+)\]\s*=\s*"([^"]*)"', read(XUERROR_C)))
    out = []
    for e in re.finditer(r'(XU_\w+)\s*=\s*(\d+),?\s*(?:/\*(.*?)\*/)?', m.group(1), re.S):
        macro, code, meaning = e.group(1), int(e.group(2)), ' '.join((e.group(3) or '').split())
        if code == 0:
            continue
        if macro not in names:
            raise Error('src/xuerror.c: no name for %s' % macro)
        out.append((code, macro, names[macro], meaning))
    return out


def lex(src):
    """The source with comments and the contents of strings and character
    constants kept, as a list of (kind, text, line): 'code' (one character),
    'comment' (whole), 'string' (whole literal, quotes included)."""
    out = []
    i, line, n = 0, 1, len(src)
    while i < n:
        c = src[i]
        if src.startswith('/*', i):
            j = src.index('*/', i + 2) + 2
            out.append(('comment', src[i:j], line))
        elif src.startswith('//', i):
            j = src.find('\n', i)
            j = n if j < 0 else j
            out.append(('comment', src[i:j], line))
        elif c in '"\'':
            j = i + 1
            while src[j] != c:
                j += 2 if src[j] == '\\' else 1
            j += 1
            out.append(('string' if c == '"' else 'code', src[i:j], line))
        else:
            out.append(('code', c, line))
            j = i + 1
        line += src.count('\n', i, j)
        i = j
    return out


def c_literals(arg):
    """The format of a call's argument: adjacent string literals, with
    XU_PRId as "ld"; a ternary of such gives each alternative.  None if the
    argument is not of that form."""
    alts = re.split(r'\s[?:]\s', arg) if re.search(r'"\s*:\s*"', arg) else [arg]
    if len(alts) > 1:
        alts = alts[1:]  # drop the condition
    out = []
    for a in alts:
        a = a.strip()
        if not re.fullmatch(r'(?:"(?:[^"\\]|\\.)*"|XU_PRId|\s)+', a):
            return None
        out.append(c_string(a.replace('XU_PRId', '"ld"')))
    return out


def failure_calls():
    """[{file, line, code, formats, args, general}] for each xu_fail() and
    xu_refuse() call with an XU_ code in the backend's sources."""
    calls = []
    for fname in sorted(os.listdir(SRC)):
        if not fname.endswith('.c') or fname in NOT_BACKEND:
            continue
        toks = lex(read(os.path.join(SRC, fname)))
        code = ''.join(t[1] if t[0] != 'comment' else ' ' for t in toks)
        # map each character offset of code to its token
        offsets, pos = [], 0
        for k, t in enumerate(toks):
            text = t[1] if t[0] != 'comment' else ' '
            offsets.append(pos)
            pos += len(text)
        import bisect
        for m in re.finditer(r'(?<![\w.>])(xu_fail|xu_refuse|refusearg)\s*\(', code):
            k = bisect.bisect_right(offsets, m.start()) - 1
            if toks[k][0] != 'code':
                continue
            line = toks[k][2]
            # the arguments, split at top-level commas
            depth, j, args, start = 1, m.end(), [], m.end()
            while depth:
                ch = code[j]
                if ch == '"':
                    j = code.index('"', j + 1)
                    while code[j - 1] == '\\' and code[j - 2] != '\\':
                        j = code.index('"', j + 1)
                elif ch in '([{':
                    depth += 1
                elif ch in ')]}':
                    depth -= 1
                elif ch == ',' and depth == 1:
                    args.append(code[start:j].strip())
                    start = j + 1
                j += 1
            args.append(code[start:j - 1].strip())
            if not re.fullmatch(r'XU_\w+', args[0]):
                continue  # a definition or a forwarded code
            where = 'src/%s:%d' % (fname, line)
            formats = c_literals(args[1]) if len(args) > 1 else None
            if formats is None:
                raise Error('%s: the message of a failure is not a string literal' % where)
            # the marker: the comment just before the call's statement
            p = k - 1
            while p >= 0 and toks[p][0] == 'code' and toks[p][1].isspace():
                p -= 1
            marker = toks[p][1] if p >= 0 and toks[p][0] == 'comment' else ''
            if XUMAIN in marker:
                continue
            byarg = m.group(1) == 'refusearg'
            if byarg:
                if args[0] not in REFUSEARG_BASIC:
                    raise Error('%s: refusearg() with %s' % (where, args[0]))
                formats = ['%s: %s' % (REFUSEARG_BASIC[args[0]], f) for f in formats]
            calls.append({'file': fname, 'line': line, 'where': where, 'code': args[0],
                          'formats': formats, 'args': args[2:], 'general': GENERAL in marker,
                          'byarg': byarg})
    return calls


CONV = re.compile(r'%[-+ #0]*\d*(?:\.\d+)?(?:hh|h|ll|l|z|j|t)?([diouxXsc%])')


def render(fmt, args):
    """A message for the reader: each printf conversion shown by its
    argument -- a constant name or an expression of constants as code
    (`NPLACES - 3`), a request's name as *request*, anything else as *N*
    (a number) or *text*."""
    out, k, last = [], 0, 0
    for m in CONV.finditer(fmt):
        out.append(fmt[last:m.start()])
        last = m.end()
        if m.group(1) == '%':
            out.append('%')
            continue
        arg = args[k] if k < len(args) else ''
        k += 1
        bare = re.sub(r'\(\s*(?:INT|UINT|int|long|long long|unsigned)\s*\)', '', arg).strip()
        if re.fullmatch(r'[A-Z_][A-Z0-9_]*(?:\s*[-+]\s*(?:[A-Z_][A-Z0-9_]*|\d+))*', bare):
            out.append('`%s`' % bare)
        elif bare.startswith('requestname('):
            out.append('*request*')
        elif bare.startswith('tumblerstring('):
            out.append('*address*')
        elif m.group(1) == 's' and re.search(r'\?\s*"', bare):
            out.append(' or '.join('*%s*' % a for a in c_literals(bare)))
        elif m.group(1) == 's':
            out.append('*text*')
        else:
            out.append('*N*')
    out.append(fmt[last:])
    return ''.join(out)


def pattern(fmt, byarg=False):
    """A regular expression for the messages a format can make; with byarg,
    of refusearg(), the argument's name after the basic message."""
    out, last = [], 0
    if byarg:
        basic, fmt = fmt.split(': ', 1)
        out.append(re.escape(basic + ': ') + '(?:[^:]*: )?')
    for m in CONV.finditer(fmt):
        out.append(re.escape(fmt[last:m.start()]))
        last = m.end()
        out.append('%' if m.group(1) == '%' else ('.*?' if m.group(1) == 's' else '-?\\d+'))
    out.append(re.escape(fmt[last:]))
    return re.compile(''.join(out), re.S)


def frame(body):
    if re.match(r'\d+/\d+:', body):  # an upload, framed already (no request starts so)
        return body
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
                       'notes': [], 'steps': [], 'example': False, 'failing': False,
                       'failures': [], 'line': where}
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
            elif text.strip() == 'failures' and cur['example']:
                cur['failing'] = True
            elif cur['failing']:
                raise Error('%s: no comments among the failures' % where)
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
        if cur['failing']:
            while tokens and re.fullmatch(r'[wp]\d+', tokens[0]):
                tokens = tokens[1:]  # the doc shows the default build
            if tokens[0] in SETUP_OPS:
                continue  # setup for the next failure, not shown
            # (an upload's frame, "LEN/SIZE:", has a body after the request)
            m = (re.fullmatch(r'(\d+)(?:/(\d+))?:(.*)', unescape(tokens[1]), re.S)
                 if len(tokens) == 3 and tokens[0] == 'feberaw' else None)
            r = re.fullmatch(r'(\d+):\?(\d+)~(.*)', unescape(tokens[2]), re.S) if m else None
            if not (m and r and int(m.group(1)) + int(m.group(2) or 0)
                    == len(m.group(3).encode('utf-8'))
                    and int(r.group(1)) == len(unescape(tokens[2]).split(':', 1)[1].encode('utf-8'))):
                raise Error('%s: a failure step must be "feberaw LEN:REQUEST LEN:?CODE~MESSAGE", '
                            'one framed request and its failure reply' % where)
            request = unescape(tokens[1]) if m.group(2) else m.group(3)
            cur['failures'].append((request, int(r.group(2)), r.group(3), where))
            continue
        if tokens[0] == 'feberaw' and len(tokens) == 3:
            # an upload's example: "LEN/SIZE:" and the request and its body,
            # shown as it is sent; the reply framed
            m = re.fullmatch(r'(\d+)/(\d+):(.*)', unescape(tokens[1]), re.S)
            r = re.fullmatch(r'(\d+):(.*)', unescape(tokens[2]), re.S)
            if not (m and r and int(m.group(1)) + int(m.group(2)) == len(m.group(3).encode('utf-8'))
                    and int(r.group(1)) == len(r.group(2).encode('utf-8'))):
                raise Error('%s: an upload example must be "feberaw LEN/SIZE:REQUEST LEN:REPLY"'
                            % where)
            cur['steps'].append((unescape(tokens[1]), r.group(2)))
            continue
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


def gen_examples(table, scens, statusnames):
    byname = {s['name']: s for s in scens}
    febe = [(n, name, summary) for n, name, summary, f in table if f]
    names = {name for _, name, _ in febe}
    for s in scens:
        if s['name'] not in names:
            raise Error('%s: scenario %s is not a FEBE request of src/requestinfo.c'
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
        if s['failures']:
            out += ['Its own failures (the general ones are under [Errors](#errors)):', '']
            out += ['* %d: %s -- `> %s`' % (code, message, frame(request))
                    for request, code, message, _ in sorted(s['failures'], key=lambda f: f[1])]
            out += ['']
    while out and out[-1] == '':
        out.pop()
    return out


def gen_errors(stats, calls):
    bymacro = {macro: code for code, macro, _, _ in stats}
    out = ['| Code | Name | Basic messages | Meaning |', '|---:|---|---|---|']
    out += ['| %d | %s | %s | %s |' % (code, name, ', '.join('`%s`' % b for b in BASICS[code]),
                                      meaning) for code, _, name, meaning in stats]
    out += ['', 'The details any request can get, by basic message (*argument* names the '
            'argument, and the item of a set: `text set, item 2`):', '']
    details = {}
    for c in calls:
        if not c['general']:
            continue
        for f in c['formats']:
            basic, rest = f.split(': ', 1)
            d = ('*argument*: ' if c['byarg'] else '') + render(rest, c['args'])
            details.setdefault((bymacro[c['code']], basic), [])
            if d not in details[(bymacro[c['code']], basic)]:
                details[(bymacro[c['code']], basic)].append(d)
    for (code, basic), ds in sorted(details.items()):
        out.append('* %d `%s:`' % (code, basic))
        out += ['  * %s' % d for d in sorted(ds, key=lambda d: (not d.startswith('*argument*'), d))]
    return out


def check_failures(stats, calls, scens):
    """Every message no call marks general is shown by a failure case, and
    every failure case's message comes from a call with its code."""
    bymacro = {macro: code for code, macro, _, _ in stats}
    cases = [f for s in scens for f in s['failures']]
    problems = []
    for c in calls:
        if c['code'] not in bymacro:
            problems.append('%s: %s is not a failure code' % (c['where'], c['code']))
            continue
        for f in c['formats']:
            basic = f.split(': ', 1)[0] if ': ' in f else None
            if basic not in BASICS.get(bymacro[c['code']], ()):
                problems.append('%s: "%s" does not start with a basic message of code %d (%s)'
                                % (c['where'], f, bymacro[c['code']],
                                   ', '.join(BASICS.get(bymacro[c['code']], ()))))
        if c['general']:
            continue
        for f in c['formats']:
            if not any(code == bymacro[c['code']] and pattern(f, c['byarg']).fullmatch(msg)
                       for _, code, msg, _ in cases):
                problems.append('%s: "%s" is neither marked "/* %s */" nor shown by a failure '
                                'case of %s' % (c['where'], f, GENERAL, DATA_REL))
    for request, code, msg, where in cases:
        if not any(bymacro.get(c['code']) == code and pattern(f, c['byarg']).fullmatch(msg)
                   for c in calls for f in c['formats']):
            problems.append('%s: no failure call with code %d makes "%s"' % (where, code, msg))
    if problems:
        raise Error('\n  '.join(['failure messages and failure cases disagree:'] + problems))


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
        stats, calls, scens = statuses(), failure_calls(), scenarios()
        check_failures(stats, calls, scens)
        names = {code: name for code, _, name, _ in stats}
        parts = {'table': gen_table(table), 'errors': gen_errors(stats, calls),
                 'examples': gen_examples(table, scens, names)}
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
