import os,struct
L=304668
def lit(n,etats=True):
    f=open(os.path.expanduser('~/dos/%s.trc'%n),'rb'); T=[]; cur=None
    while True:
        c=f.read(1)
        if not c: break
        if c==b'S': cur={'s':f.read(L) if etats else f.seek(L,1),'x':f.read(64),'o':[],'r':[]}; T.append(cur)
        elif c==b'O': i,s=struct.unpack('<HI',f.read(6)); cur['o'].append((i,s,len(cur['r'])))
        elif c==b'R': cur['r'].append(struct.unpack('<I',f.read(4))[0])
    return T
def clk(s): return struct.unpack('<I',s[0x41ede:0x41ee2])[0]
