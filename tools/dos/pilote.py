import os, subprocess, struct, time
H=os.path.expanduser('~/dos')
class Dos:
    def __init__(s, cmd, cwd='GAME'):
        s.p=H+'/in%d'%os.getpid(); s.q=H+'/out%d'%os.getpid()
        for f in (s.p,s.q):
            if os.path.exists(f): os.remove(f)
            os.mkfifo(f)
        env=dict(os.environ,PILOT_IN=s.p,PILOT_OUT=s.q,SDL_VIDEODRIVER='dummy',SDL_AUDIODRIVER='dummy',LD_LIBRARY_PATH=H+'/root/usr/lib/aarch64-linux-gnu',HOME=H)
        a=[H+'/dosbox-0.74-3/src/dosbox','-conf',H+'/dosbox.conf','-c','mount c '+H+'/c','-c','c:','-c','cd \\'+cwd]
        for c in (cmd if isinstance(cmd,list) else [cmd]): a+=['-c',c]
        s.pr=subprocess.Popen(a,env=env,stdout=open(H+'/log.txt','w'),stderr=subprocess.STDOUT)
        s.r=open(s.q,'r'); s.w=open(s.p,'w')
    def c(s,l):
        s.w.write(l+'\n'); s.w.flush(); x=s.r.readline()
        if not x: raise EOFError('dosbox mort : '+open(H+'/log.txt').read()[-500:])
        return x.strip()
    def run(s,ms): return s.c('run %d'%ms)
    def shot(s,n):
        f=H+'/shots/%s.bmp'%n; s.c('shot '+f)
        from PIL import Image
        Image.open(f).convert('RGB').save(H+'/shots/%s.png'%n); os.remove(f)
    def rd(s,a,n=1): return [int(x,16) for x in s.c('r %x %d'%(a,n)).split()]
    def mem(s,a,n):
        f=H+'/m%d.bin'%os.getpid(); s.c('dump %x %d %s'%(a,n,f)); d=open(f,'rb').read(); os.remove(f); return d
    def find(s,b): return [int(x,16) for x in s.c('find '+b.hex()).split()]
    def key(s,k,ms=60): s.c('kd %d'%k); s.run(ms); s.c('ku %d'%k); s.run(ms)
    def click(s,b=0,ms=60): s.c('down %d'%b); s.run(ms); s.c('up %d'%b); s.run(ms)
    def quit(s):
        try: s.c('quit')
        except Exception: pass
        s.pr.wait(5)
        for f in (s.p,s.q):
            if os.path.exists(f): os.remove(f)
K=dict(zip('1234567890qwertyuiopasdfghjklzxcvbnm',range(1,37)))
K.update({'f%d'%i:36+i for i in range(1,13)}); K.update(esc=49,tab=50,bs=51,enter=52,space=53,lalt=54,lctrl=56,lshift=58)
CB=0x178000; DB=0x15d000
def planche(noms,cols=3,w=426):
    from PIL import Image
    im=[Image.open(H+'/shots/%s.png'%n) for n in noms]; im=[x.resize((w,w*x.size[1]//x.size[0])) for x in im]
    h=max(x.size[1] for x in im); r=(len(im)+cols-1)//cols; W=Image.new('RGB',(cols*w,r*h))
    for i,x in enumerate(im): W.paste(x,(i%cols*w,i//cols*h))
    W.save(os.path.expanduser('~/mnt/OpenTP/_tmp/vue.png'))
def demarre():
    d=Dos('main -cC:/game/ -dC:/THEME.CD/ -l0'); d.run(5000); d.click(); d.run(1500); return d
def tape(d,s):
    for ch in s: d.key(K[ch])
def charge(d,slot=0,nom='test'):
    tape(d,nom); d.key(K['enter']); d.run(1500); d.key(K['f2']); d.run(1500)
    for i in range(10): d.c('w8 %x 1'%(DB+0xd43f6+i))
    d.c('abs 0.515 %f'%((0x9a+slot*16+8)/400)); d.run(100); d.click()
def injecte(d,n):
    d.c('inject '+(n if n.startswith('/') else os.path.expanduser('~/mnt/OpenTP/dos_saves/'+n))); d.c('trace %s/x.trc 1'%H); os.remove(H+'/x.trc')
def horloge(d): return d.rd(DB+0xd3afc)[0]
