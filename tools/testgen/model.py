"""Shared by the generators: the test text (the first paragraph of
docs/tumblers.md section 3), escaping for the data files, and a model of
REARRANGE on a {V-position: char} map."""
P=('A displacement says "move by N at level L": its leading zeros are the '
   'exponent (the level), not separators.  Widths of spans and of enfilade '
   'nodes (`cwid`) and node offsets relative to their parent (`cdsp`) are '
   'displacements.')
def esc(s): return s.replace('\\','\\\\').replace(' ','\\s').replace('\n','\\n')
DOC='0.1.1.0.1'
def vt(n): return '0.1.%d'%n          # V-position 1.n
def wd(n): return '1.%d'%n            # width 0.n
def setup():
    return ['    init',
     '    febe 11~35~%s~2~1~0~%s~0.1.1~1~t%d~%s 11~%s~35~%s~0~'%(DOC,DOC,len(P),esc(P),DOC,DOC)]
def status(text):
    return ['    febe 1~%s~ ?7~'%DOC,
            '    febe 5~1~v~%s~1~0.1.1~%s~ ?7~'%(DOC,wd(len(text)))]

# model: {pos: char}, positions are V-positions 1.pos in subspace 1
def model(): return {i+1:c for i,c in enumerate(P)}
def rearr(m, cuts):
    c=sorted(cuts); n={}
    for p,ch in m.items():
        if len(c)==3:
            if c[0]<=p<c[1]: p+=c[2]-c[1]
            elif c[1]<=p<c[2]: p-=c[1]-c[0]
        else:
            if c[0]<=p<c[1]: p+=c[3]-c[1]
            elif c[1]<=p<c[2]: p+=(c[3]-c[2])-(c[1]-c[0])
            elif c[2]<=p<c[3]: p-=c[2]-c[0]
        n[p]=ch
    return n
