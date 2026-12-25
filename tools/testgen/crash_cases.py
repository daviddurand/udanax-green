E=[('rearrange',[1,3,16]),('insert',50,'(more text) '),('delete',100,20)]
E2=[('rearrange',[1,14,16]),('insert',200,'(phase two) ')]
import os
NMAX=int(os.environ.get('NMAX','16'))  # the checkpoints take 7, 12 and 8 writes
for k,e in enumerate(E):
    for N in range(0,NMAX):
        scen('crash-in-%s-after-%d-writes'%(e[0],N), '', N, E, k, edits2=E2)
