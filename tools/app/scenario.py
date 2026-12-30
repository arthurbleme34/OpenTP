# scn.py sortie "c x y ; w n ; p nom ; t texte ; k code ; r x y (clic droit); g x1 y1 x2 y2 (glisser)"
import sys
f=40;o=[]
for s in sys.argv[2].split(';'):
    a=s.split()
    if not a: continue
    if a[0] in 'cr':
        d,u=('d','u') if a[0]=='c' else ('D','U')
        o+=[f'{f} m {a[1]} {a[2]}',f'{f+2} {d} {a[1]} {a[2]}',f'{f+4} {u} {a[1]} {a[2]}']; f+=12
    elif a[0]=='g':
        x,y,X,Y=map(int,a[1:]); o+=[f'{f} m {x} {y}',f'{f+2} d {x} {y}']; f+=3
        for i in range(21): o.append(f'{f} m {x+(X-x)*i//20} {y+(Y-y)*i//20}'); f+=2
        o.append(f'{f} u {X} {Y}'); f+=8
    elif a[0]=='m': o.append(f'{f} m {a[1]} {a[2]}'); f+=5
    elif a[0]=='w': f+=int(a[1])
    elif a[0]=='p': o.append(f'{f} p {a[1]} 0'); f+=2
    elif a[0]=='t': o.append(f'{f} t {a[1]} 0'); f+=2
    elif a[0]=='k': o+=[f'{f} k {a[1]} 0',f'{f+3} K {a[1]} 0']; f+=6
o.append(f'{f+2} q 0 0'); open(sys.argv[1],'w').write('\n'.join(o)+'\n')
