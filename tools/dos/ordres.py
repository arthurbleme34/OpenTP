# python3 ord.py <sauvegarde> <trace> <fichier d'ordres> : un ordre par ligne « code x y [param] [shop=n] [dec=n] [ori=n] »
from pilote import *
import sys
n,out,fo=sys.argv[1:4]; L=[l.split('#')[0].split() for l in open(fo)]; L=[l for l in L if l]
d=demarre(); charge(d); d.run(1500); injecte(d,n)
def p(k,n,a,v): assert d.c('poke %d %d %x %d'%(k,n,a,v))=='ok'
J=lambda off:0x80000000|(off<<20)|0xd3b00
p(0,4,J(10),1000000); p(0,2,0xd6670,0)
k=2
for l in L:
    kw=dict(x.split('=') for x in l if '=' in x); q=[int(x,0) for x in l if '=' not in x]
    p(k,1,0xd4401,0)
    if 'ori' in kw: p(k-1,1,0x80000000|(0x680<<20)|0xd3814,int(kw['ori']))
    if 'shop' in kw: p(k,2,0xd664a,int(kw['shop'])); p(k,1,0xd441e,int(kw['shop']))
    if 'dec' in kw: p(k,2,0xd6646,int(kw['dec']))
    if 'cam' not in kw: p(k,2,0xd6676,q[2]*64+q[1]); p(k,2,0xd4420,q[2]*64+q[1]); p(k,2,0xd4422,q[3] if len(q)>3 else 0); p(k,1,0xd441f,q[0])
    k+=2
    p(k-1,2,0xd6670,0)
if len(sys.argv)>5:                                      # usure forcée : ticks de rodage, usure
    d.c('trace %s/x.trc %d 1000000'%(H,int(sys.argv[4]))); d.c('nopoke'); O=d.rd(DB+0xd3b10)[0]
    for i in range(1,1200):
        a=(DB+O if O<0x100000 else O)+200*i
        if d.rd(a+4)[0]&0xff==4 and (d.rd(a+0xc)[0]&0xff) in (4,28): d.c('w16 %x %s'%(a+0x2e,sys.argv[5])); print('usée',i)
    print(d.c('trace %s/%s.trc 1200'%(H,out)))
else: print(d.c('trace %s/%s.trc %d'%(H,out,k+int(kw.get('fin',20)))))
d.shot(out); planche([out],1,640); d.quit()
