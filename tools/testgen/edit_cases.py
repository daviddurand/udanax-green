scen('rearrange-sensible','''
Sensible rearrangements, one after another on the same document.''',[
 dict(cuts=[1,3,16],c='3 cuts at 1.1 1.3 1.16: swap "A " and "displacement "'),
 dict(cuts=[w('says'),w('says')+5,w('level'),w('level')+5],c='4 cuts, equal lengths: swap "says " and "level"'),
 dict(cuts=[w('Widths'),w('nodes'),w('nodes')+6],c='3 cuts: move "nodes " before "Widths of spans and of enfilade "'),
 dict(cuts=[w('(`cwid`)'),w('(`cwid`)')+8,w('(`cdsp`)'),w('(`cdsp`)')+8],c='4 cuts, equal lengths, far apart: swap "(`cwid`)" and "(`cdsp`)"'),
 dict(cuts=[1,14,16],c='undo the first step: swap "displacement " and "A " back'),
])
U='''
4 cuts swap sections 1 and 3 of unequal length.  makeoffsetsfor3or4cuts()
used to move section 1 by c2 - c0 instead of c3 - c1, so it landed short of
its place when it was the shorter one and past it when it was the longer.'''
scen('rearrange-4-cuts-first-shorter',U,[
 dict(cuts=[w('leading'),w('leading')+8,w('exponent'),w('exponent')+9],c='swap "leading " (8) and "exponent " (9)'),
])
scen('rearrange-4-cuts-first-longer','',[
 dict(cuts=[w('leading'),w('leading')+8,w('the exponent'),w('the exponent')+4],c='swap "leading " (8) and "the " (4)'),
])
scen('rearrange-4-cuts-whole-document','',[
 dict(cuts=[1,50,150,226],c='sections of 49, 100 and 76 characters cover the whole text'),
])
scen('rearrange-4-cuts-unequal-in-a-row','',[
 dict(cuts=[1,3,16,30],c='"A " (2) and 14 characters'),
 dict(cuts=[1,15,20,22],c='then 14 and 2 back to the front'),
 dict(cuts=[50,51,100,140],c='1 and 40 characters, far apart'),
 dict(cuts=[1,100,101,225],c='99 and 124 characters, the whole text but one'),
])
scen('rearrange-halves','''
Edge cases: cuts at the start and end of the text, empty sections, single
characters.''',[dict(cuts=[1,100,226],c='swap the two halves')])
scen('rearrange-empty-first-section','',[dict(cuts=[5,5,10],c='nothing to move')])
scen('rearrange-empty-second-section','',[dict(cuts=[5,10,10],c='nothing to move')])
scen('rearrange-all-cuts-equal','',[dict(cuts=[5,5,5])])
scen('rearrange-4-cuts-empty-middle','',[dict(cuts=[5,10,10,20],c='same as 3 cuts 1.5 1.10 1.20')])
scen('rearrange-4-cuts-empty-outer-sections','',[dict(cuts=[5,5,10,10],c='nothing to move')])
scen('rearrange-single-characters','',[
 dict(cuts=[1,2,3],c='the first two characters'),
 dict(cuts=[224,225,226],c='the last two characters')])
scen('rearrange-past-the-end','''
Cuts past the end of the text: the moved text leaves a gap (1.200 to
1.273 is empty afterwards), and the document's vspan covers the gap.  Odd
behaviour, kept for now (docs/TODO.md item 27).''',[dict(cuts=[200,226,300])])
scen('rearrange-all-past-the-end','',[dict(cuts=[300,400,500],c='no text in the sections')])
if STAGE>=2:
  S='''
  Cuts given out of order are sorted (rearrangend() calls sortknives()), so
  the result does not depend on the order.  (sortknives() used to leave some
  orders unsorted.)'''
  scen('rearrange-unsorted-3-cuts',S,[dict(cuts=[10,5,1],c='= 1.1 1.5 1.10')])
  scen('rearrange-unsorted-4-cuts','',[dict(cuts=[20,1,15,5],c='= 1.1 1.5 1.15 1.20')])
  scen('rearrange-unsorted-4-cuts-equal-sections','',[dict(cuts=[20,1,15,6],c='= 1.1 1.6 1.15 1.20')])
  scen('rearrange-duplicate-4-cuts','',[dict(cuts=[10,5,10,5],c='= 1.5 1.5 1.10 1.10: nothing to move')])
  scen('rearrange-reversed-3-cuts','',[dict(cuts=[16,3,1],c='= 1.1 1.3 1.16')])
if STAGE>=3:
  R='''
  Odd cuts: not V-positions of one subspace (rearranging across subspaces
  is not supported).  The request fails (code 1, as for a cut that does
  not parse) and the document is unchanged.  (Nothing checked them: they
  moved text to positions such as 1.0 or 0, corrupting the document, or
  aborted the backend.)'''
  scen('rearrange-cut-before-the-text',R,[dict(cuts=['0.1',5,10],reject=1,c='1 (= 1.0) is before 1.1')])
  scen('rearrange-cut-at-zero','',[dict(cuts=['0.0',5,10],reject=1,c='0')])
  scen('rearrange-cut-is-a-displacement','',[dict(cuts=['1.5',10,20],reject=1,c='0.5, a displacement')])
  scen('rearrange-cut-in-the-link-subspace','',[dict(cuts=[5,10,'0.2.1'],reject=1,c='2.1, in the link subspace')])
  scen('rearrange-cut-below-a-character','',[dict(cuts=['0.1.5.3',10,20],reject=1,c='1.5.3, below a character (used to abort in slicecbcpm())')])
  scen('rearrange-negative-cut','',[dict(cuts=['-0.1.5',10,20],reject=1)])
  scen('rearrange-4-cuts-one-bad','',[dict(cuts=[5,10,15,'0.1.15.1'],reject=1)])
  scen('rearrange-all-in-another-subspace','''
  All cuts in the link subspace, where this document has nothing: allowed,
  and nothing moves.''',[dict(cuts=['0.2.1','0.2.5','0.2.9'],nomove=1)])
if STAGE>=4:
  scen('rearrange-two-cuts','''
  Only 3 or 4 cuts are accepted.  getcutseq() fails after reading the count;
  the rest of the request is discarded (it used to be read as further
  requests).''',[dict(cuts=[5,10],reject=1)])
  
if STAGE>=5:
  out.extend('''
# COPY (2~doc~vsa~specset~) puts the content of the specset into doc at
# vsa, sharing it (it was missing from the request table until the fix).
# "hello" of 1.1.0.1.0.1 is copied to the end of 1.1.0.1.0.2, then "world"
# to its start; a copy from a document that does not exist fails.
scenario copy
    init
    febe 11~ 11~0.1.1.0.1.0.1~
    febe 35~0.1.1.0.1.0.1~2~1~|0~0.1.1.0.1.0.1~0.1.1~1~t11~hello\\sworld 35~0.1.1.0.1.0.1~0~
    febe 11~|35~0.1.1.0.1.0.2~2~1~|0~0.1.1.0.1.0.2~0.1.1~1~t4~say\\s 11~0.1.1.0.1.0.2~35~0.1.1.0.1.0.2~0~
    febe 2~0.1.1.0.1.0.2~0.1.5~1~v~0.1.1.0.1.0.1~1~0.1.1~1.5~ 2~
    febe 5~1~v~0.1.1.0.1.0.2~1~0.1.1~1.9~ 5~1~t9~say\\shello
    febe 10~1~v~0.1.1.0.1.0.1~1~0.1.1~1.11~1~v~0.1.1.0.1.0.2~1~0.1.1~1.9~ 10~1~0.1.1.0.1.0.1.0.1.1~0.1.1.0.1.0.2.0.1.5~1.5~
    febe 2~0.1.1.0.1.0.2~0.1.1~1~v~0.1.1.0.1.0.1~1~0.1.7~1.5~ 2~
    febe 5~1~v~0.1.1.0.1.0.2~1~0.1.1~1.14~ 5~1~t14~worldsay\\shello
    febe 10~1~v~0.1.1.0.1.0.1~1~0.1.1~1.11~1~v~0.1.1.0.1.0.2~1~0.1.1~1.14~ 10~2~0.1.1.0.1.0.1.0.1.7~0.1.1.0.1.0.2.0.1.1~1.5~0.1.1.0.1.0.1.0.1.1~0.1.1.0.1.0.2.0.1.10~1.5~
    febe 2~0.1.1.0.1.0.2~0.1.1~1~v~0.1.1.0.1.0.9~1~0.1.1~1.5~ ?4~
    febe 5~1~v~0.1.1.0.1.0.2~1~0.1.1~1.14~ 5~1~t14~worldsay\\shello
end'''.split('\n'))
if STAGE>=6:
  out.extend('''
# A rearrangement that fails -- no such document, or one not open for
# writing -- fails (code 5; it used to answer "3~" before trying).
scenario rearrange-reports-failure
    init
    febe 11~ 11~0.1.1.0.1.0.1~
    febe 3~0.1.1.0.1.0.9~3~0.1.1~0.1.3~0.1.16~ ?5~
    febe 3~0.1.1.0.1.0.1~3~0.1.1~0.1.3~0.1.16~ ?5~
    febe 35~0.1.1.0.1.0.1~2~1~|0~0.1.1.0.1.0.1~0.1.1~1~t11~hello\\sworld 35~0.1.1.0.1.0.1~0~
    febe 3~0.1.1.0.1.0.1~3~0.1.1~0.1.7~0.1.12~ 3~
    febe 5~1~v~0.1.1.0.1.0.1~1~0.1.1~1.11~ 5~1~t11~worldhello\\s
end'''.split('\\n'))
if STAGE>=7:
  A='0.1.1.0.1.0.1'; B='0.1.1.0.1.0.2'; Bv='0.1.1.0.1.0.2.1'
  out.extend(('''
# SHOWRELATIONOF2VERSIONS over content from two I-spans: "say " typed into
# 1.1.0.1.0.2 and "hello" copied from 1.1.0.1.0.1, then a version.  The two
# are sequential in both documents, so they are one triple; after swapping
# "sa" and "y " in the version there are three.  (Pairs of all but the
# last ispan used to be lost when an ispan gave more than one pair.)
scenario relation-across-ispans
    init
    febe 11~ 11~A~
    febe 35~A~2~1~|0~A~0.1.1~1~t11~hello\\sworld 35~A~0~
    febe 11~|35~B~2~1~|0~B~0.1.1~1~t4~say\\s 11~B~35~B~0~
    febe 2~B~0.1.5~1~v~A~1~0.1.1~1.5~ 2~
    febe 13~B~|35~Bv~2~1~ 13~Bv~35~Bv~
    febe 10~1~v~B~1~0.1.1~1.9~1~v~Bv~1~0.1.1~1.9~ 10~1~B.0.1.1~Bv.0.1.1~1.9~
    febe 3~Bv~3~0.1.1~0.1.3~0.1.5~ 3~
    febe 5~1~v~Bv~1~0.1.1~1.9~ 5~1~t9~y\\ssahello
    febe 10~1~v~B~1~0.1.1~1.9~1~v~Bv~1~0.1.1~1.9~ 10~3~B.0.1.3~Bv.0.1.1~1.2~B.0.1.1~Bv.0.1.3~1.2~B.0.1.5~Bv.0.1.5~1.5~
end''').replace('Bv',Bv).replace('A~',A+'~').replace('A.',A+'.').replace('B~',B+'~').replace('B.',B+'.').split('\n'))
