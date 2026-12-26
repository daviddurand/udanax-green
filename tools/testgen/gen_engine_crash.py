"""Generates tests/unit/data/engine-crash.txt (see tools/testgen/README.md)."""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, '..', '..', 'tests', 'unit', 'data')
sys.path.insert(0, HERE)
import gen_engine_disk as gen5
from gen_engine_disk import P, A, V, setup, stat, rearr, insert, delete, esc
out=[]
QSTART=50; QWIDTH=12
def combined(m):
    # one request line with everything stat() checks, and its expected output
    reqs=[]; outs=[]
    for line in stat(m)[1:]:            # skip checktrees
        parts=line.split()
        reqs.append(parts[1]); outs.append(parts[2])
    return '|'.join(reqs), ''.join(outs)
def model0(): return {p:(c,p) for p,c in enumerate(P,1)}
def apply(m, ops):
    lines=[]
    for op in ops:
        if op[0]=='rearrange':
            m=rearr(m,op[1]); lines.append('    febe 3~%s~%d~%s~ 3~'%(V,len(op[1]),'~'.join('0.1.%d'%c for c in op[1])))
        elif op[0]=='insert':
            m=insert(m,op[1],op[2]); lines.append('    febe 0~%s~0.1.%d~1~t%d~%s 0~'%(V,op[1],len(op[2]),esc(op[2])))
        elif op[0]=='delete':
            m=delete(m,op[1],op[2]); lines.append('    febe 12~%s~0.1.%d~1.%d~ 12~'%(V,op[1],op[2]))
    return m, lines
def scen(name, comment, N, edits, k, xfail='', edits2=None, geometry=None, settings=None):
    # edits[:k] are done and checkpointed; edits[k] runs with the writes
    # cut off after N blocks (a crash in its checkpoint).  settings: KEY=VALUE
    # set in every process of the scenario (a restart or a crash starts a
    # new one, with the default settings)
    m0=model0()
    sets=['    set %s'%settings] if settings else []
    out.append('')
    if comment: out.extend('# '+l for l in comment.split('\n'))
    out.append('scenario %s'%name)
    out.extend(sets)
    if geometry: out.append('    mapgeometry %d %d'%geometry)
    out.extend(setup())
    out.append('    restart')
    out.extend(sets)
    out.append('    init')
    out.append('    febe 35~%s~1~1~|35~%s~2~1~ 35~%s~35~%s~'%(A,V,A,V))
    mb,lines=apply(m0, edits[:k])
    out.extend(lines)
    ma,last=apply(mb, edits[k:k+1])
    req=last[0].split()[1]
    out.append('    crash %d %s'%(N,req))
    out.extend(sets)
    out.append('    init')
    out.append('    febe 35~%s~1~1~|35~%s~1~1~ 35~%s~35~%s~'%(A,V,A,V))
    r0,_=combined(mb); r1,_=combined(ma)
    req = r0 if max(mb)>=max(ma) else r1   # the longer state: its spans cover both
    req += '|22~1~v~%s~1~0.1.%d~1.%d~'%(V,QSTART,QWIDTH)
    out.append('    checktrees')
    out.append('    febeoneof %s %s %s'%(req,combined_for(mb,req),combined_for(ma,req)))
    if edits2:
        out.append('    febe 36~%s~|35~%s~2~1~ 36~35~%s~'%(V,V,V))
        a0,l0=apply(mb, edits2); a1,l1=apply(ma, edits2)
        assert l0==l1
        out.extend('    %s'%l.strip() for l in l0)
        out.append('    restart'); out.extend(sets); out.append('    init')
        out.append('    febe 35~%s~1~1~|35~%s~1~1~ 35~%s~35~%s~'%(A,V,A,V))
        r0,_=combined(a0); r1,_=combined(a1)
        req2 = r0 if max(a0)>=max(a1) else r1
        out.append('    checktrees')
        out.append('    febeoneof %s %s %s'%(req2,combined_for(a0,req2),combined_for(a1,req2)))
    out.append('end')
def combined_for(m, req):
    # expected output of the request line req for state m
    W=gen5.W; outs=[]
    for r in req.split('|'):
        f=r.split('~')
        if f[0]=='1':
            lo,hi=min(m),max(m); outs.append('1~1~0.1.%d~1.%d~'%(lo,hi-lo+1))
        elif f[0]=='5':
            s=int(f[5].split('.')[2]); t=''.join(m[p][0] for p in range(s,s+W) if p in m)
            outs.append('5~1~t%d~%s'%(len(t),esc(t)) if t else '5~0~')
        elif f[0]=='22':
            s=int(f[5].split('.')[2]); wd=int(f[6].split('.')[1])
            docs=[V]
            if any(m[p][1] is not None for p in range(s,s+wd) if p in m): docs=[A,V]
            outs.append('22~%d~%s'%(len(docs),''.join(d+'~' for d in docs)))
        elif f[0]=='10':
            hi=max(m); rs=gen5.runs(m)
            outs.append('10~%d~%s'%(len(rs),''.join('%s.0.1.%d~%s.0.1.%d~1.%d~'%(A,o,V,n,w) for o,n,w in rs)))
    return ''.join(outs)
exec(open(os.path.join(HERE, 'crash_cases.py')).read())
open(sys.argv[-1] if len(sys.argv) > 1 and sys.argv[-1].endswith('.txt') else os.path.join(DATA, 'engine-crash.txt'), 'w').write(open(os.path.join(HERE, 'crash_header.txt')).read()+'\n'.join(out)+'\n')
