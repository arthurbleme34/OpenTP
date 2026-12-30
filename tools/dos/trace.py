from pilote import *
import sys,shutil
n=sys.argv[1]; N=int(sys.argv[2])
d=demarre(); charge(d); d.run(1500)
d.c('inject '+os.path.expanduser('~/mnt/OpenTP/dos_saves/'+n)); t=time.time()
print(d.c('trace %s/%s.trc %d'%(H,n,N)),round(time.time()-t,1)); d.shot('fin'); planche(['fin'],1,640); d.quit()
