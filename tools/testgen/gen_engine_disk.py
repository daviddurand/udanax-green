"""Generates tests/unit/data/engine-disk.txt (see tools/testgen/README.md)."""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, '..', '..', 'tests', 'unit', 'data')
sys.path.insert(0, HERE)
from model import P, esc
A='0.1.1.0.1.0.1'; V='0.1.1.0.1.0.1.1'; W=25
out=[]

def setup():
    return ['    init',
     '    febe 11~ 11~%s~'%A,
     '    febe 35~%s~2~1~|0~%s~0.1.1~1~t%d~%s 35~%s~0~'%(A,A,len(P),esc(P),A),
     '    febe 13~%s~|35~%s~2~1~ 13~%s~35~%s~'%(A,V,V,V)]
def runs(m):
    o=[]
    for np_ in sorted(m):
        op=m[np_][1]
        if op is None: continue
        if o and o[-1][1]+o[-1][2]==np_ and o[-1][0]+o[-1][2]==op: o[-1][2]+=1
        else: o.append([op,np_,1])
    return o
def stat(m, x=''):
    r=['    %schecktrees'%x]
    if not m:
        r.append('    %sfebe 1~%s~ 1~0~'%(x,V)); return r
    lo,hi=min(m),max(m)
    r.append('    %sfebe 1~%s~ 1~1~0.1.%d~1.%d~'%(x,V,lo,hi-lo+1))
    reqs=[];outs=[]
    for s in range(1,hi+1,W):
        reqs.append('5~1~v~%s~1~0.1.%d~1.%d~'%(V,s,W))
        t=''.join(m[p][0] for p in range(s,s+W) if p in m)
        outs.append('5~1~t%d~%s'%(len(t),esc(t)) if t else '5~0~')
    r.append('    %sfebe %s %s'%(x,'|'.join(reqs),''.join(outs)))
    rs=runs(m)
    rel=''.join('%s.0.1.%d~%s.0.1.%d~1.%d~'%(A,o,V,n,w) for o,n,w in rs)
    r.append('    %sfebe 10~1~v~%s~1~0.1.1~1.%d~1~v~%s~1~0.1.1~1.%d~ 10~%d~%s'%(x,A,len(P),V,hi,len(rs),rel))
    return r
def rearr(m, c):
    c=sorted(c); n={}
    for p,v in m.items():
        if len(c)==3:
            if c[0]<=p<c[1]: p+=c[2]-c[1]
            elif c[1]<=p<c[2]: p-=c[1]-c[0]
        else:
            if c[0]<=p<c[1]: p+=c[3]-c[1]
            elif c[1]<=p<c[2]: p+=(c[3]-c[2])-(c[1]-c[0])
            elif c[2]<=p<c[3]: p-=c[2]-c[0]
        n[p]=v
    return n
def insert(m, at, text):
    n={}
    for p,v in m.items():
        n[p+len(text) if p>=at else p]=v
    for k,ch in enumerate(text): n[at+k]=(ch,None)
    return n
def delete(m, at, w):
    n={}
    for p,v in m.items():
        if at<=p<at+w: continue
        n[p-w if p>=at+w else p]=v
    return n

def scen(name, comment, steps, settings=()):
    # settings: "KEY=VALUE"s set before each init (a restart starts a new
    # process, which has the defaults again)
    sets=['    set '+kv for kv in settings]
    out.append('')
    out.extend('# '+l.strip() if l.strip() else '#' for l in comment.strip().split('\n'))
    out.append('scenario '+name); out.extend(sets); out.extend(setup())
    m={p:(c,p) for p,c in enumerate(P,1)}; out.extend(stat(m))
    for st in steps:
        kind=st[0]; x=''
        if isinstance(st[-1],dict):
            if 'xfail' in st[-1]: x='xfail %s '%st[-1]['xfail']
            if 'c' in st[-1]: out.append('    # '+st[-1]['c'])
        if kind=='restart':
            out.append('    restart'); out.extend(sets); out.append('    init')
            out.append('    febe 35~%s~1~1~|35~%s~2~1~ 35~%s~35~%s~'%(A,V,A,V))
        elif kind=='flush':
            out.append('    flush')
        elif kind=='mark':
            out.append('    markblocks')
        elif kind=='grown':
            out.append('    %sblocksgrown %d'%(x,st[1]))
        elif kind=='orphans':
            out.append('    %sorphans %d'%(x,st[1]))
        elif kind=='owners':
            out.append('    %sowners %d'%(x,st[1]))
        elif kind=='pooms':
            out.append('    %spooms %d %d'%(x,st[1],st[2]))
        elif kind=='reap':
            out.append('    reap %d'%st[1])
        elif kind=='rearrange':
            cs=st[1]; m=rearr(m,cs)
            out.append('    %sfebe 3~%s~%d~%s~ 3~'%(x,V,len(cs),'~'.join('0.1.%d'%c for c in cs)))
        elif kind=='insert':
            at,text=st[1],st[2]; m=insert(m,at,text)
            out.append('    %sfebe 0~%s~0.1.%d~1~t%d~%s 0~'%(x,V,at,len(text),esc(text)))
        elif kind=='delete':
            at,w=st[1],st[2]; m=delete(m,at,w)
            out.append('    %sfebe 12~%s~0.1.%d~1.%d~ 12~'%(x,V,at,w))
        if kind in ('restart','flush','reap','rearrange','insert','delete') and not (isinstance(st[-1],dict) and st[-1].get('nostat')):
            out.extend(stat(m,x))
    out.append('end')
w=lambda s: P.index(s)+1
if __name__ == '__main__':
    exec(open(os.path.join(HERE, 'disk_cases.py')).read())
    open(sys.argv[-1] if len(sys.argv) > 1 and sys.argv[-1].endswith('.txt') else os.path.join(DATA, 'engine-disk.txt'), 'w').write(open(os.path.join(HERE, 'disk_header.txt')).read()+'\n'.join(out)+'\n')
