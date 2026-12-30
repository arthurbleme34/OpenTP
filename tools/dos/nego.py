from pilote import *
import sys,struct
# neg.py <kind 2|4> <pas d'offre par image> : négociation forcée ; état avant / après + relevé des tours
kind,step=int(sys.argv[1]),int(sys.argv[2]); n='FN.G1'
d=demarre(); charge(d); d.run(1500); injecte(d,n)
B=DB+0xd443c
d.c('w8 %x 1'%(B+(0x682 if kind==2 else 0x683))); d.c('w32 %x 0'%(DB+0xd3bb0)); d.c('w32 %x 0'%(DB+0xd3bac))
J=lambda a:struct.unpack('<i',struct.pack('<I',d.rd(DB+a)[0]))[0]
h0=horloge(d)
for k in range(2000):
    d.run(20)
    if J(0xd77f4)>300 and J(0xd7804)!=0: break
print('etat',hex(d.rd(DB+0xd6652)[0]&0xffff),'horloge',h0,horloge(d)); 
d.c('rec %x %s/neg.rec %x 4 %x 4 %x 4 %x 4 %x 4 %x 2 %x 4 %x 2 %x 2 %x 1 %x 1'%((DB+0xd3af4,H)+tuple(DB+a for a in (0xd3af4,0xd7804,0xd77fc,0xd77f8,0xd7800,0xd7808,0xd77d4))+(0,0,0,0)) if 0 else 'rec %x %s/neg.rec %s'%(DB+0xd3af4,H,' '.join('%x %d'%(DB+a,k) for a,k in ((0xd3af4,4),(0xd7804,4),(0xd77fc,4),(0xd77f8,4),(0xd7800,4),(0xd7808,2),(0xd77d4,4)))))
hn=horloge(d); d.c('abs 0.5 0.5'); d.run(300); d.shot('n0'); S=['n0']; last=None
for k in range(4000):
    d.run(30); o=J(0xd77fc)
    if step and k%6==0 and o+step<J(0xd7804): d.c('w32 %x %d'%(DB+0xd77fc,o+step))
    if k in(60,200): d.shot('n%d'%k); S.append('n%d'%k)
    if horloge(d)!=hn: break
    if k%400==399: d.click()
print('fin',k,horloge(d),J(0xd77fc),J(0xd7804)); d.c('rec 0 /dev/null')
d.c('trace %s/ng.trc 400'%H); d.shot('nf'); S.append('nf'); planche(S,2,640); d.quit()
