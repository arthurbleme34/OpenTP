# python3 cas.py <sauvegarde> <horloge de début, 0 = tout de suite> <tics> <nom de la trace> [usure150] [greve] : cas forcés
from pilote import *
import sys
n,cible,N,out=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]),sys.argv[4]
d=demarre(); charge(d); d.run(1500); injecte(d,n)
s=open(os.path.expanduser('~/mnt/OpenTP/dos_saves/'+n),'rb').read()      # 0xD77A2 (parcs créés) : pas dans la sauvegarde
k=sum(1 for i in range(25) if s[i*0x222]); d.c('w16 %x %d'%(DB+0xd77a2,k)); h=horloge(d)
O=d.rd(DB+0xd3b10)[0]
for a in sys.argv[5:]:
    if a=='greve': d.c('w8 %x 1'%(DB+0xd443c+0x681))
    elif a.startswith('usure'):
        n=0
        for i in range(1,1200):
            q=s[0x7552+200*i:][:200]
            if q[4]==4: n+=1; d.c('w16 %x %d'%(DB+O+200*i+0x2e if O<0x100000 else O+200*i+0x2e,int(a[5:])+7*n))
    else: d.c(a)
if cible>h: d.c('trace %s/x.trc %d 1000000'%(H,cible-h)); os.remove(H+'/x.trc')
print(horloge(d),k); print(d.c('trace %s/%s.trc %d'%(H,out,N))); d.shot(out); planche([out],1,640); d.quit()
