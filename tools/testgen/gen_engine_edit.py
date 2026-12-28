"""Generates tests/unit/data/engine-edit.txt (see tools/testgen/README.md)."""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, '..', '..', 'tests', 'unit', 'data')
sys.path.insert(0, HERE)
from model import P, esc, model, rearr
A='0.1.1.0.1.0.1'; V='0.1.1.0.1.0.1.1'; W=25
def setup():
    return ['    init',
     '    febe 11~ 11~%s~'%A,
     '    febe 35~%s~2~1~|0~%s~0.1.1~1~t%d~%s 35~%s~0~'%(A,A,len(P),esc(P),A),
     '    febe 13~%s~|35~%s~2~1~ 13~%s~35~%s~'%(A,V,V,V)]
CUTS=[]   # every cut so far, in the coordinates of the step it was made
def runs(m):  # m: newpos -> (char, origpos, piece id)
    out=[]
    for np_ in sorted(m):
        op,pc=m[np_][1],m[np_][2]
        if out and out[-1][1]+out[-1][2]==np_ and out[-1][0]+out[-1][2]==op: out[-1][2]+=1
        else: out.append([op,np_,1,pc])
    return [r[:3] for r in out]
def split(m, cs):  # pieces split at cuts: a new piece id starts at each cut
    ids={}
    for p in sorted(m):
        c,o,pc=m[p]
        sec=sum(1 for x in cs if x<=p)
        m[p]=(c,o,(pc,sec))
    return m
def stat(m, x=''):
    lo,hi=min(m),max(m)
    r=['    %schecktrees'%x]+['    %sfebe 1~%s~ 1~1~0.1.%d~1.%d~'%(x,V,lo,hi-lo+1)]
    reqs=[];outs=[]
    for s in range(1,hi+1,W):
        reqs.append('5~1~v~%s~1~0.1.%d~1.%d~'%(V,s,W))
        t=''.join(m[p][0] for p in range(s,s+W) if p in m)
        outs.append('5~1~t%d~%s'%(len(t),esc(t)) if t else '5~0~')
    r.append('    %sfebe %s %s'%(x,'|'.join(reqs),''.join(outs)))
    rs=runs(m)
    r.append('    %sfebe 10~1~v~%s~1~0.1.1~1.%d~1~v~%s~1~0.1.1~1.%d~ 10~%d~%s'%(x,A,len(P),V,hi,len(rs),
        ''.join('%s.0.1.%d~%s.0.1.%d~1.%d~'%(A,o,V,n,w) for o,n,w in rs)))
    return r
def cutstr(cs): return '~'.join(c if isinstance(c,str) else '0.1.%d'%c for c in cs)
out=[]
def scen(name, comment, steps):
    out.append('')
    if comment.strip(): out.extend('# '+l.strip() if l.strip() else '#' for l in comment.strip().split('\n'))
    out.append('scenario '+name); out.extend(setup())
    m={p:(c,p,0) for p,c in model().items()}; out.extend(stat(m))
    for st in steps:
        cs=st['cuts']; tag=st.get('xfail',''); x='xfail %s '%tag if tag else ''
        if 'c' in st: out.append('    # '+st['c'])
        if st.get('nomove'):
            out.append('    %sfebe 3~%s~%d~%s~ 3~'%(x,V,len(cs),cutstr(cs)))
        elif st.get('reject'):
            out.append('    %sfebe 3~%s~%d~%s~ ?%d~'%(x,V,len(cs),cutstr(cs),st['reject']))
        else:
            m=rearr(split(m,cs),cs)
            out.append('    %sfebe 3~%s~%d~%s~ 3~'%(x,V,len(cs),cutstr(cs)))
        out.extend(stat(m, x))
    out.append('end')
w=lambda s: P.index(s)+1
STAGE=int(sys.argv[1]) if len(sys.argv)>1 and sys.argv[1].isdigit() else 9
exec(open(os.path.join(HERE, 'edit_cases.py')).read())
open(sys.argv[-1] if len(sys.argv) > 1 and sys.argv[-1].endswith('.txt') else os.path.join(DATA, 'engine-edit.txt'), 'w').write(open(os.path.join(HERE, 'edit_header.txt')).read()+'\n'.join(out)+'\n'
    # hand-written scenarios, kept verbatim
    +open(os.path.join(HERE, 'edit_extra.txt')).read())
