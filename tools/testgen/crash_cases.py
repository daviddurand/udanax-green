E=[('rearrange',[1,3,16]),('insert',50,'(more text) '),('delete',100,20)]
E2=[('rearrange',[1,14,16]),('insert',200,'(phase two) ')]
import os
NMAX=int(os.environ.get('NMAX','9'))  # the checkpoints take 6, 8 and 6 writes
for k,e in enumerate(E):
    for N in range(0,NMAX):
        scen('crash-in-%s-after-%d-writes'%(e[0],N), '', N, E, k, edits2=E2)
# The same with a space map of leaves of 2 blocks and index blocks of 2
# children: its root is at level 4, and the checkpoints take 16, 22 and 16
# writes, most of them map blocks, so crashes hit every level.
NMAXSMALL=int(os.environ.get('NMAXSMALL','23'))
for k,e in enumerate(E):
    for N in range(0,NMAXSMALL):
        scen('crash-in-%s-after-%d-writes-small-map'%(e[0],N), '', N, E, k, edits2=E2,
             geometry=(2,2))
