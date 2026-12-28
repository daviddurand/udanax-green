def chunk(k, n=60):
    s='[chunk %02d: ' % k
    body='abcdefghijklmnopqrstuvwxyz0123456789'
    while len(s) < n-1: s += body[(len(s)+k) % len(body)]
    return s+']'
scen('read-back','''
Write-and-read-back: the document and its version are written to enf.enf
and a new process reads them (restart), twice.''',[('restart',),('restart',)])
scen('edits-across-restarts','''
Every kind of edit, each followed by a restart: what is read back must be
the edited document.''',[
 ('rearrange',[1,3,16],{'c':'swap "A " and "displacement "'}),('restart',),
 ('insert',w('says'),'clearly '),('restart',),
 ('delete',w('zeros'),6),('restart',),
 ('rearrange',[w('Widths'),w('Widths')+6,w('nodes'),w('nodes')+6],{'c':'4 cuts, equal sections'}),('restart',),
 ('insert',1,'Note: '),('restart',),
 ('delete',1,6,{'c':'delete "Note: " again'}),('restart',),
])
scen('edit-loaded-crums','''
Crums read back from enf.enf are edited and written again: the new copies
replace the old ones on disk (deletefullcrumandgarbageddescendents()).''',[
 ('restart',),('rearrange',[1,3,16]),('flush',),('rearrange',[1,14,16],{'c':'swap back'}),('restart',),
 ('insert',100,'(inserted) '),('flush',),('delete',100,11),('flush',),('restart',),
])
scen('reap','''
The grim reaper frees crums; later requests read them back from enf.enf.''',[
 ('reap',10),('rearrange',[1,3,16]),('reap',100),('insert',50,'(more) '),('reap',1000),
 ('delete',10,20),('reap',1000),('restart',),('reap',1000),('restart',),
])
big=[]
for k in range(30):
    big.append(('insert',226+60*k if k%3 else 1+60*(k//3),chunk(k),{'nostat':1}))
scen('large-document','''
A larger document: 30 inserts of 60 characters, at the end and at the
front, so the enfilades have several levels and blocks; then restarts,
reaping, a large delete and a rearrangement across the whole text.''',
 big+[('restart',),('reap',1000),('delete',300,500),('restart',),
      ('rearrange',[1,700,1500]),('reap',1000),('restart',)])
scen('delete-all-but-one-character','',[('delete',1,224),('restart',)])
scen('flush-cycles','''
diskflush() between edits (everything written, all crums freed and
read back as needed), then a restart.''',[
 ('flush',),('rearrange',[1,3,16]),('flush',),('insert',20,'(x) '),('flush',),('delete',5,5),('flush',),('restart',),
])
out.extend('''
# The reaper used to increment the age of every crum it could not reap; an
# age of 0xff meant RESERVED, so after enough fruitless runs crums became
# RESERVED for good and writing them out aborted ("freecrum called with
# RESERVED crum").  Reserved is now a separate flag.
scenario reaper-ages-into-reserved
    init
    febe 11~ 11~0.1.1.0.1.0.1~
    reap 1000
    flush
    febe 11~ 11~0.1.1.0.1.0.2~
end'''.split('\n'))
out.extend('''
# The reaper's unit is a node (the sons of a crum, or a POOM's whole orgl),
# and a node is freed only once nothing below its sons is in memory
# (TODO 35, docs/storage.md 2.8): reaping long enough frees every tree
# from the bottom up, all but the granfilade's and spanfilade's apexes,
# and everything reads back.  (A POOM a few levels deep: 40 inserts at
# random places.)
scenario reaper-frees-whole-trees
    init
    febe 11~|35~0.1.1.0.1.0.1~2~1~ 11~0.1.1.0.1.0.1~35~0.1.1.0.1.0.1~
    febe 0~0.1.1.0.1.0.1~0.1.1~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.4~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.19~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.18~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.9~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.24~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.59~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.61~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.81~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.75~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.9~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.78~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.2~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.121~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.67~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.142~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.60~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.50~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.121~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.139~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.141~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.122~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.102~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.164~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.221~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.39~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.119~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.78~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.268~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.200~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.8~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.33~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.82~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.303~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.22~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.155~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.16~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.138~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.243~1~t10~abcdefghij~ 0~
    febe 0~0.1.1.0.1.0.1~0.1.305~1~t10~abcdefghij~ 0~
    checktrees
    reap 100000
    w32 crummemory 1024              # the two apexes
    w64 crummemory 1536
    febe 5~1~v~0.1.1.0.1.0.1~1~0.1.1~1.400~ 5~1~t400~aabcdefabcdefghabcdefghijijghijabcdefghijbcabcdeabcdabcdefghijefghijabcdefghijabcdefghijfghijabcdefababcdefghijcdefghijghijdefgabcdefghijabcdefghijababcdefghijcdefghiabcdefghabcdefghijijjhabcabcdefgabcdefghijhijdefghijababcdefgabcaabcdefghijbabcdefghijcdefghijdefghijhababcabcdefabcdefghijghijdefghijcdefabcdefghijghijijcdefabcdefghijghijijabcdefghijabcdefghijaaabcdefghijbcdefabcdefghijghijbcdefghij
    checktrees
    reap 100000
    w32 crummemory 1024
    w64 crummemory 1536
end'''.split('\n'))
out.extend('''
# Deleting all of a document's text leaves an empty document, which survives
# a restart and can be written into again.  (This used to abort: deletend()
# freed every son of the apex and setwispnd() then found none.)  The V-span
# set of an empty document is a failure, code 7 (doretrievedocvspanset()
# fails on an empty orgl, as for a new document).
scenario delete-everything
    init
    febe 11~ 11~0.1.1.0.1.0.1~
    febe 35~0.1.1.0.1.0.1~2~1~|0~0.1.1.0.1.0.1~0.1.1~1~t5~hello 35~0.1.1.0.1.0.1~0~
    febe 12~0.1.1.0.1.0.1~0.1.1~1.5~ 12~
    checktrees
    febe 1~0.1.1.0.1.0.1~|5~1~v~0.1.1.0.1.0.1~1~0.1.1~1.5~ ?7~5~0~
    restart
    init
    febe 35~0.1.1.0.1.0.1~2~1~|1~0.1.1.0.1.0.1~ 35~0.1.1.0.1.0.1~?7~
    febe 0~0.1.1.0.1.0.1~0.1.1~1~t5~again|5~1~v~0.1.1.0.1.0.1~1~0.1.1~1.5~ 0~5~1~t5~again
    checktrees
    febe 12~0.1.1.0.1.0.1~0.1.1~1.5~|0~0.1.1.0.1.0.1~0.1.1~1~t4~once|1~0.1.1.0.1.0.1~ 12~0~1~1~0.1.1~1.4~
    checktrees
    restart
    init
    febe 35~0.1.1.0.1.0.1~1~1~|5~1~v~0.1.1.0.1.0.1~1~0.1.1~1.4~ 35~0.1.1.0.1.0.1~5~1~t4~once
end'''.split('\n'))
def rearrs(n, k0=0):
    r=[]
    for k in range(k0, k0+n):
        r += [('rearrange',[1,3,16] if k%2==0 else [1,14,16],{'nostat':1}),('flush',{'nostat':1})]
    return r
scen('disk-space-is-reused','''
Rewriting a modified document must free the blocks of its old copy:
rearrangements (swapped and swapped back, so no content is added), each
written out, must not make enf.enf grow.  At most 4 sons per crum
(test.max_sons), so that the document's POOM takes several nodes.  With one
node per block (TODO 36b) a rewritten node's block dies with it, so no
rearrangement leaves dead space: 10, 20 more, a restart and 10 more use no
more blocks.  (With loaves packed into blocks, the first 10 left 2 blocks
of dead space in partly live blocks: NEW-diskspace.c:space-leaks.)  Two
owners hold blocks: the granfilade and the spanfilade; the POOMs of the
account 1.1.0.1, the document and its version are small enough to be
inline in their orgl crums (TODO 41; five owners before).  (Old loaves
were never freed before the space accounting of docs/storage.md.)''',
 [('flush',),('owners',2),('mark',)]+rearrs(10)+[('grown',0),('mark',)]+rearrs(20,10)+[('grown',0),('restart',)]+rearrs(10,30)+[('grown',0),('orphans',0)],
 settings=['test.max_sons=4'])
scen('small-pooms-are-inline','''
A small POOM is kept inline in its orgl crum in the granfilade (TODO 41,
docs/storage.md 2.4): only the granfilade and the spanfilade own blocks,
not the account, the document or its version, while the version is
edited, written, reaped and read back.  (test.max_sons=0 also for the
run with a narrow fan-out, which would give the version a second
level.)''',
 [('owners',2),('pooms',3,0),('restart',),('owners',2),('rearrange',[1,3,16]),('owners',2),('restart',),
  ('insert',50,'(more text) '),('reap',1000),('owners',2),('delete',100,20),('flush',),
  ('owners',2),('pooms',3,0),('restart',),('orphans',0)],
 settings=['test.max_sons=0'])
scen('poom-moves-to-a-block-and-back','''
A POOM moves out of its orgl crum into a block of its own when it grows
and back when it shrinks (TODO 41): with test.inline_bytes=60 the
version's POOM of one crum is inline, the rearrangement makes it three
crums, too many, so it takes a block (a third owner); deleting the first
15 characters leaves one crum, inline again, and its block is freed.  The
moves survive restarts and the reaper.''',
 [('owners',2),('pooms',3,0),('rearrange',[1,3,16]),('owners',3),('pooms',2,1),('restart',),('owners',3),
  ('delete',1,15),('owners',2),('pooms',3,0),('orphans',0),('restart',),('owners',2),
  ('rearrange',[1,3,16]),('owners',3),('reap',1000),('delete',1,15),('owners',2),
  ('flush',),('rearrange',[1,3,16]),('owners',3),('restart',),('orphans',0)],
 settings=['test.inline_bytes=60'])
tall=[]
for k in range(8):
    tall.append(('insert',1+37*k,chunk(k,30),{'nostat':1}))
scen('tall-poom-with-inline-apex','''
A POOM of several levels (at most 4 sons per crum, test.max_sons) whose
apex node is small: the apex node is inline in the orgl crum and the
nodes below it are in blocks of the version's own (TODO 41: the apex node
goes inline at any height), so three owners hold blocks.  Written, read
back, reaped and edited again.''',
 tall+[('restart',),('owners',3),('pooms',3,0),('reap',1000),('delete',20,100),('restart',),
       ('owners',3),('pooms',3,0),('orphans',0)],
 settings=['test.max_sons=4'])
out.extend('''
# A link's POOM is small and kept inline in its orgl crum like a
# document's (TODO 41): making a link adds no owner of blocks, and the link
# is followed after a restart.
scenario links-are-inline
    init
    febe 11~ 11~0.1.1.0.1.0.1~
    febe 35~0.1.1.0.1.0.1~2~1~|0~0.1.1.0.1.0.1~0.1.1~1~t11~hello\\sworld~ 35~0.1.1.0.1.0.1~0~
    febe 27~0.1.1.0.1.0.1~1~v~0.1.1.0.1.0.1~1~0.1.1~1.5~1~v~0.1.1.0.1.0.1~1~0.1.1~1.1~0~ 27~0.1.1.0.1.0.1.0.2.1~
    owners 2
    pooms 3 0
    checktrees
    restart
    init
    febe 18~1~0.1.1.0.1.0.1.0.2.1~|18~2~0.1.1.0.1.0.1.0.2.1~ 18~1~v~0.1.1.0.1.0.1~1~0.1.1~1.5~18~1~v~0.1.1.0.1.0.1~1~0.1.1~1.1~
    owners 2
    checktrees
end'''.split('\n'))
X200='x'*200
def churn(n):
    r=[]
    for k in range(n):
        r += [('insert',226,X200,{'nostat':1}),('flush',{'nostat':1}),('delete',226,200,{'nostat':1}),('flush',{'nostat':1})]
    return r
scen('deleted-text-leaves-no-orphans','''
Text inserted and deleted again, each written out: the file grows by the
text (the granfilade keeps all content, deleted or not), but no node is
left that no tree reaches.''',
 [('flush',)]+churn(5)+[('flush',),('orphans',0)])
scen('delete-everything-of-a-large-document','''
All the text of a document whose enfilade has several levels.  Deleting it
orphans the nodes of the POOM's subtrees: no tree reaches them.
deletend() releases them as it frees the subtrees (releaseorphans(),
disksweep.c).''',
 big+[('restart',),('delete',1,2025),('restart',),('orphans',0),('insert',1,'fresh start'),('restart',),('orphans',0)])
out.append('')
out.extend('''# With a small crum budget (16 KB) the grim reaper runs during edits.  It
# used to write out a granfilade crum insertseq() had adopted but not filled
# in (abort), and to free orgls a request was using (wrong text).  (The 30
# inserts of large-document are one step here.)  It also freed the
# sons of a crum while inloaf() was still reading them (text lost; see
# small-pool-reap-while-reading).
scenario large-document-small-pool'''.split('\\n'))
out.append('    set memory.crum_budget=16384')
out.append('    set memory.crum_low_water=50')
out.extend(setup())
reqs=[]; m={p:(c,p) for p,c in enumerate(P,1)}
for k in range(30):
    at=226+60*k if k%3 else 1+60*(k//3); t=chunk(k)
    m=insert(m,at,t); reqs.append('0~%s~0.1.%d~1~t%d~%s'%(V,at,len(t),esc(t)))
out.append('    febe %s %s'%('|'.join(reqs),'0~'*30))
st=stat(m)
out.append(st[0]); out.append(st[1])
out.extend(st[2:])
out.append('end')
out.append('')
out.extend('# The grim reaper freed the sons of a crum while inloaf() was reading them:\n# each son varunpackloaf() creates can run the reaper, which aged the sons\n# already read until they could be reaped and freed them with the rest of\n# the family; the father kept only the sons read afterwards.  Here the 29th\n# insert (its own request) fills a text crum and pushes the granfilade a\n# level; later a height-2 granfilade crum was read back with one son instead\n# of two, and the text from I-address 1089 on retrieved as nothing.\nscenario small-pool-reap-while-reading\n    set memory.crum_budget=16384\n    set memory.crum_low_water=50\n    init\n    febe 11~ 11~0.1.1.0.1.0.1~\n    febe 35~0.1.1.0.1.0.1~2~1~|0~0.1.1.0.1.0.1~0.1.1~1~t225~A\\sdisplacement\\ssays\\s"move\\sby\\sN\\sat\\slevel\\sL":\\sits\\sleading\\szeros\\sare\\sthe\\sexponent\\s(the\\slevel),\\snot\\sseparators.\\s\\sWidths\\sof\\sspans\\sand\\sof\\senfilade\\snodes\\s(`cwid`)\\sand\\snode\\soffsets\\srelative\\sto\\stheir\\sparent\\s(`cdsp`)\\sare\\sdisplacements. 35~0.1.1.0.1.0.1~0~\n    febe 13~0.1.1.0.1.0.1~|35~0.1.1.0.1.0.1.1~2~1~ 13~0.1.1.0.1.0.1.1~35~0.1.1.0.1.0.1.1~\n    febe 0~0.1.1.0.1.0.1.1~0.1.1~1~t60~[chunk\\s00:\\slmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvw]|0~0.1.1.0.1.0.1.1~0.1.286~1~t60~[chunk\\s01:\\smnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwx]|0~0.1.1.0.1.0.1.1~0.1.346~1~t60~[chunk\\s02:\\snopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxy]|0~0.1.1.0.1.0.1.1~0.1.61~1~t60~[chunk\\s03:\\sopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz]|0~0.1.1.0.1.0.1.1~0.1.466~1~t60~[chunk\\s04:\\spqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0]|0~0.1.1.0.1.0.1.1~0.1.526~1~t60~[chunk\\s05:\\sqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz01]|0~0.1.1.0.1.0.1.1~0.1.121~1~t60~[chunk\\s06:\\srstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz012]|0~0.1.1.0.1.0.1.1~0.1.646~1~t60~[chunk\\s07:\\sstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123]|0~0.1.1.0.1.0.1.1~0.1.706~1~t60~[chunk\\s08:\\stuvwxyz0123456789abcdefghijklmnopqrstuvwxyz01234]|0~0.1.1.0.1.0.1.1~0.1.181~1~t60~[chunk\\s09:\\suvwxyz0123456789abcdefghijklmnopqrstuvwxyz012345]|0~0.1.1.0.1.0.1.1~0.1.826~1~t60~[chunk\\s10:\\svwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456]|0~0.1.1.0.1.0.1.1~0.1.886~1~t60~[chunk\\s11:\\swxyz0123456789abcdefghijklmnopqrstuvwxyz01234567]|0~0.1.1.0.1.0.1.1~0.1.241~1~t60~[chunk\\s12:\\sxyz0123456789abcdefghijklmnopqrstuvwxyz012345678]|0~0.1.1.0.1.0.1.1~0.1.1006~1~t60~[chunk\\s13:\\syz0123456789abcdefghijklmnopqrstuvwxyz0123456789]|0~0.1.1.0.1.0.1.1~0.1.1066~1~t60~[chunk\\s14:\\sz0123456789abcdefghijklmnopqrstuvwxyz0123456789a]|0~0.1.1.0.1.0.1.1~0.1.301~1~t60~[chunk\\s15:\\s0123456789abcdefghijklmnopqrstuvwxyz0123456789ab]|0~0.1.1.0.1.0.1.1~0.1.1186~1~t60~[chunk\\s16:\\s123456789abcdefghijklmnopqrstuvwxyz0123456789abc]|0~0.1.1.0.1.0.1.1~0.1.1246~1~t60~[chunk\\s17:\\s23456789abcdefghijklmnopqrstuvwxyz0123456789abcd]|0~0.1.1.0.1.0.1.1~0.1.361~1~t60~[chunk\\s18:\\s3456789abcdefghijklmnopqrstuvwxyz0123456789abcde]|0~0.1.1.0.1.0.1.1~0.1.1366~1~t60~[chunk\\s19:\\s456789abcdefghijklmnopqrstuvwxyz0123456789abcdef]|0~0.1.1.0.1.0.1.1~0.1.1426~1~t60~[chunk\\s20:\\s56789abcdefghijklmnopqrstuvwxyz0123456789abcdefg]|0~0.1.1.0.1.0.1.1~0.1.421~1~t60~[chunk\\s21:\\s6789abcdefghijklmnopqrstuvwxyz0123456789abcdefgh]|0~0.1.1.0.1.0.1.1~0.1.1546~1~t60~[chunk\\s22:\\s789abcdefghijklmnopqrstuvwxyz0123456789abcdefghi]|0~0.1.1.0.1.0.1.1~0.1.1606~1~t60~[chunk\\s23:\\s89abcdefghijklmnopqrstuvwxyz0123456789abcdefghij]|0~0.1.1.0.1.0.1.1~0.1.481~1~t60~[chunk\\s24:\\s9abcdefghijklmnopqrstuvwxyz0123456789abcdefghijk]|0~0.1.1.0.1.0.1.1~0.1.1726~1~t60~[chunk\\s25:\\sabcdefghijklmnopqrstuvwxyz0123456789abcdefghijkl]|0~0.1.1.0.1.0.1.1~0.1.1786~1~t60~[chunk\\s26:\\sbcdefghijklmnopqrstuvwxyz0123456789abcdefghijklm]|0~0.1.1.0.1.0.1.1~0.1.541~1~t60~[chunk\\s27:\\scdefghijklmnopqrstuvwxyz0123456789abcdefghijklmn] 0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~0~\n    checktrees\n    febe 0~0.1.1.0.1.0.1.1~0.1.1906~1~t60~[chunk\\s28:\\sdefghijklmnopqrstuvwxyz0123456789abcdefghijklmno] 0~\n    febe 5~1~v~0.1.1.0.1.0.1.1~1~0.1.1~1.25~ 5~1~t25~[chunk\\s00:\\slmnopqrstuvwxy\n    febe 5~1~v~0.1.1.0.1.0.1.1~1~0.1.601~1.25~ 5~1~t25~A\\sdisplacement\\ssays\\s"move\n    febe 5~1~v~0.1.1.0.1.0.1.1~1~0.1.1101~1.25~ 5~1~t25~ghijklmnopqrstuvwxyz0123]\n    febe 5~1~v~0.1.1.0.1.0.1.1~1~0.1.1726~1.25~ 5~1~t25~[chunk\\s23:\\s89abcdefghijkl\n    febe 5~1~v~0.1.1.0.1.0.1.1~1~0.1.1951~1.25~ 5~1~t15~bcdefghijklmno]\nend'.split('\n'))
out.append('')
out.extend('''# The same 30 inserts with a small crum budget, each its own request: the
# grim reaper frees the version's POOM between requests and the next
# request reads it back.  After writing everything out and reading it back, the crums of
# the original text had lost their I-addresses (text empty, no shared
# content with the original) with 64-bit words and addresses; fixed with
# the reaper bug of small-pool-reap-while-reading.
scenario large-document-small-budget-many-requests'''.split('\\n'))
out.append('    set memory.crum_budget=16384')
out.append('    set memory.crum_low_water=50')
out.extend(setup())
m={p:(c,p) for p,c in enumerate(P,1)}
for k in range(30):
    at=226+60*k if k%3 else 1+60*(k//3); t=chunk(k)
    m=insert(m,at,t); out.append('    febe 0~%s~0.1.%d~1~t%d~%s 0~'%(V,at,len(t),esc(t)))
out+=['    restart','    init','    febe 35~%s~1~1~|35~%s~1~1~ 35~%s~35~%s~'%(A,V,A,V)]
st=stat(m)   # checktrees, vspanset, windows, relation
out.append(st[0]); out.append(st[1])
X='    '
out.append(X+st[2].strip()); out.append(X+st[3].strip())
out.append('end')

out.append('')
out.extend('''# Large deletes, each its own request, with a small crum budget (the reaper
# frees crums between requests): each removes whole subtrees of the POOM,
# whose blocks deletend() releases as it frees them (releaseorphans(),
# disksweep.c).  Every checkpoint checks (CHECK_DISK) that no node block
# is left that no tree reaches.
scenario large-deletes-of-subtrees-on-disk'''.split('\n'))
out.append('    set memory.crum_budget=16384')
out.append('    set memory.crum_low_water=50')
out.extend(setup())
m={p:(c,p) for p,c in enumerate(P,1)}
for k in range(30):
    at=226+60*k if k%3 else 1+60*(k//3); t=chunk(k)
    m=insert(m,at,t); out.append('    febe 0~%s~0.1.%d~1~t%d~%s 0~'%(V,at,len(t),esc(t)))
for at,w in [(100,500),(1,300),(400,600),(50,200)]:
    m=delete(m,at,w); out.append('    febe 12~%s~0.1.%d~1.%d~ 12~'%(V,at,w))
    st=stat(m); out.append(st[0]); out.append(st[1]); out.append(st[2])
out+=['    restart','    init','    febe 35~%s~1~1~|35~%s~1~1~ 35~%s~35~%s~'%(A,V,A,V),'    orphans 0']
st=stat(m)
out.append(st[0]); out.append(st[1])
X='    '
out.append(X+st[2].strip()); out.append(X+st[3].strip())
out.append('end')

# a hand-written scenario (the granfaddress() bug), kept verbatim
out.append("\n# A document and four versions of it: the granfilade grows to height 3.\n# granfaddress() (diskspace.c) gave version 4 the owner of version 3, so\n# the checkpoint's sweep (CHECK_DISK) found its POOM loaves in another\n# owner's blocks and aborted.  The POOMs are kept in blocks\n# (test.inline_bytes=1): small ones would be inline (TODO 41).\nscenario versions-are-their-own-owners\n    set test.inline_bytes=1\n    init\n    febe 11~|35~0.1.1.0.1.0.1~2~1~|0~0.1.1.0.1.0.1~0.1.1~1~t5~hello~|36~0.1.1.0.1.0.1~ 11~0.1.1.0.1.0.1~35~0.1.1.0.1.0.1~0~36~\n    febe 13~0.1.1.0.1.0.1~|13~0.1.1.0.1.0.1~|13~0.1.1.0.1.0.1~|13~0.1.1.0.1.0.1~ 13~0.1.1.0.1.0.1.1~13~0.1.1.0.1.0.1.2~13~0.1.1.0.1.0.1.3~13~0.1.1.0.1.0.1.4~\n    restart\n    init\n    febe 35~0.1.1.0.1.0.1.4~1~1~|5~1~v~0.1.1.0.1.0.1.4~1~0.1.1~1.5~ 35~0.1.1.0.1.0.1.4~5~1~t5~hello\n    owners 8                        # granf, spanf, the account, the document, 4 versions\nend")
