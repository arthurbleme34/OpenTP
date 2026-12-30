from pilote import *
import sys,json
n='MATT.G1'; m=int(sys.argv[1]); out=sys.argv[2]
d=demarre(); charge(d); d.run(1500); injecte(d,n)
J=lambda off:0x80000000|(off<<20)|0xd3b00
W=lambda a:d.rd(DB+a)[0]&0xffff
def cur(x,y): d.c('abs %f %f'%(x/640,y/400)); d.run(400); t=W(0xd6676); return t%64,t//64
for p in ((400,60),(500,100),(560,60),(500,160),(450,200)): print(p,cur(*p))
cx,cy=cur(500,120); cx,cy=(31,48)
def tr(k,name): r=d.c('trace %s/%s.trc %d'%(H,name,k)); 
d.c('nopoke'); 
for a in ((0,4,J(10),1000000),(1,1,0xd4401,0),(1,2,0xd4420,cy*64+cx),(1,2,0xd4422,m),(1,1,0xd441f,10)): d.c('poke %d %d %x %d'%a)
tr(4,'p0'); d.c('nopoke'); d.run(300); S=[]; d.shot('p0'); S.append('p0'); print('outil',W(0xd6670))
log=[]
clicks=eval(sys.argv[3])
for k,(x,y) in enumerate(clicks):
    t=cur(x,y); d.run(6000); t=(W(0xd6676)%64,W(0xd6676)//64); d.shot('q%d'%k); S.append('q%d'%k); d.click(0,400); d.run(6000); log.append(t); print('clic',t,'outil',W(0xd6670))
tr(3,'p1'); d.shot('p1'); S.append('p1'); planche(S,2,640); print(cx,cy,log); json.dump([m,cx,cy,log],open(out,'w')); d.quit()
