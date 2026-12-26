E=[('rearrange',[1,3,16]),('insert',50,'(more text) '),('delete',100,20)]
E2=[('rearrange',[1,14,16]),('insert',200,'(phase two) ')]
import os
NMAX=int(os.environ.get('NMAX','5'))  # the checkpoints take 3, 4 and 3 writes
for k,e in enumerate(E):
    for N in range(0,NMAX):
        scen('crash-in-%s-after-%d-writes'%(e[0],N), '', N, E, k, edits2=E2)
# The same with a space map of leaves of 2 blocks and index blocks of 2
# children: its root is at level 4, and the checkpoints take 5, 8 and 5
# writes, most of them map blocks, so crashes hit every level.
NMAXSMALL=int(os.environ.get('NMAXSMALL','9'))
for k,e in enumerate(E):
    for N in range(0,NMAXSMALL):
        scen('crash-in-%s-after-%d-writes-small-map'%(e[0],N), '', N, E, k, edits2=E2,
             geometry=(2,2))
# A POOM that moves out of its orgl crum into a block of its own and back
# (TODO 41): with test.inline_bytes=60 the version's POOM of one crum is
# inline, the rearrangement makes it three crums, too big, so its
# checkpoint writes it to a new block, and deleting the first 15
# characters leaves one crum again, inline, and kills that block.  The
# checkpoints take 4 and 3 writes (8 and 6 with the tiny space map).
E3=[('rearrange',[1,3,16]),('delete',1,15)]
NMAXINLINE=int(os.environ.get('NMAXINLINE','5'))
for k,e in enumerate(E3):
    for N in range(0,NMAXINLINE):
        scen('crash-moving-poom-in-%s-after-%d-writes'%(e[0],N), '', N, E3, k, edits2=E2,
             settings='test.inline_bytes=60')
NMAXINLINESMALL=int(os.environ.get('NMAXINLINESMALL','9'))
for k,e in enumerate(E3):
    for N in range(0,NMAXINLINESMALL):
        scen('crash-moving-poom-in-%s-after-%d-writes-small-map'%(e[0],N), '', N, E3, k,
             edits2=E2, geometry=(2,2), settings='test.inline_bytes=60')
