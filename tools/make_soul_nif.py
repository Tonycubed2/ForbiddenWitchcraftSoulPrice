# Makes Meshes/ForbiddenWitchcraftSoulPrice/Soul.nif. Run from the repository folder.
import struct,math
H=lambda x:struct.pack('<e',x)
strs=[];S=lambda s:(strs.append(s) or len(strs)-1) if s not in strs else strs.index(s)
blocks=[]
def node(kind,name,children,scale=1.0,mode=None):
    b=struct.pack('<iIiI',S(name),0,-1,0x8000e)+struct.pack('<3f',0,0,0)+struct.pack('<9f',1,0,0,0,1,0,0,0,1)+struct.pack('<fi',scale,-1)
    b+=struct.pack('<I',len(children))+b''.join(struct.pack('<i',c) for c in children)+struct.pack('<I',0)
    if mode is not None:b+=struct.pack('<H',mode)
    return (kind,b)
def tri(name,verts,tris,shader,alpha,r):
    vb=b''
    for (x,y),(u,v),a in verts:
        vb+=struct.pack('<3f',x,y,0)+struct.pack('<f',1.0)+H(u)+H(v)+bytes([0x7f,0x7f,0xff,0x7f])+bytes([0x7f,0xff,0x7f,0x7f])+bytes([255,255,255,int(a*255)])
    tb=b''.join(struct.pack('<3H',*t) for t in tris)
    b=struct.pack('<iIiI',S(name),0,-1,0xe)+struct.pack('<3f',0,0,0)+struct.pack('<9f',1,0,0,0,1,0,0,0,1)+struct.pack('<fi',1,-1)
    b+=struct.pack('<4f',0,0,0,r)+struct.pack('<iii',-1,shader,alpha)+bytes.fromhex('0804650700b00300')+struct.pack('<HHI',len(tris),len(verts),len(vb)+len(tb))+vb+tb+struct.pack('<I',0)
    return ('BSTriShape',b)
def fx(tex,col,mul):
    t=('textures\\effects\\'+tex).encode()
    return ('BSEffectShaderProperty',struct.pack('<iIi',-1,0,-1)+struct.pack('<II',0xC0000008,0x30)+struct.pack('<4f',0,0,1,1)+struct.pack('<I',len(t))+t+bytes([3,255,0,0])+struct.pack('<4f',1,1,1,0)+struct.pack('<4f',*col)+struct.pack('<ff',mul,32.0)+struct.pack('<I',0))
al=('NiAlphaProperty',struct.pack('<iIi',-1,0,-1)+struct.pack('<HB',0x100D,0))
def quad(r): return [((-r,-r),(0,1),1),((r,-r),(1,1),1),((r,r),(1,0),1),((-r,r),(0,0),1)],[(0,1,2),(0,2,3)]
def disc(r,n=24):
    v=[((0,0),(.5,.5),1.0)]
    for ring,a in((.55,.8),(1,0)):
        for i in range(n):
            t=2*math.pi*i/n;v.append(((r*ring*math.cos(t),r*ring*math.sin(t)),(.5+.42*ring*math.cos(t),.5-.42*ring*math.sin(t)),a))
    T=[(0,1+i,1+(i+1)%n) for i in range(n)]
    for i in range(n):
        j=(i+1)%n;T+=[(1+i,1+n+i,1+n+j),(1+i,1+n+j,1+j)]
    return v,T
N=14
parts=[]  # name, [(shape,geo,r,tex,col,mul)]
parts.append(('Core',[('CoreGlow',quad(26),37,'FXGlowSpotLinearAlpha.dds',(.08,.85,.30,.85),1.2),('CoreHeart',quad(9),13,'FXGlowSpotLinearAlpha.dds',(.70,1,.80,1),1.5)]))
parts.append(('Swirl',[('SwirlDisc',disc(24),24,'DarkSwirls.dds',(.30,1,.50,1),1.8)]))
for i in range(N):
    f=1-i/N; parts.append((f'Tail{i:02d}',[(f'TailGlow{i:02d}',quad(6+15*f),(6+15*f)*1.42,'FXGlowSpotLinearAlpha.dds',(.05,.75,.27,.12+.43*f),1.0)]))
idx=1;kids=[];B=[None]
for nm,shapes in parts:
    me=len(B);B.append(None);kids.append(me);ch=[]
    for (sn,(v,t),r,tex,col,mul) in shapes:
        i=len(B);ch.append(i);B.append(tri(sn,v,t,i+1,i+2,r));B.append(fx(tex,col,mul));B.append(al)
    B[me]=node('NiBillboardNode',nm,ch,mode=2)
B[0]=node('BSFadeNode','FWSPSoul',kids)
types=[];ti=[]
for t,_ in B:
    if t not in types:types.append(t)
    ti.append(types.index(t))
z=lambda s:struct.pack('<I',len(s))+s.encode()
o=b'Gamebryo File Format, Version 20.2.0.7\n'+struct.pack('<IBIII',0x14020007,1,12,len(B),100)
for s in('tonycubed2','',''): o+=bytes([len(s)+1])+s.encode()+b'\0'
o+=struct.pack('<H',len(types))+b''.join(z(t) for t in types)+b''.join(struct.pack('<H',i) for i in ti)+b''.join(struct.pack('<I',len(b)) for _,b in B)
o+=struct.pack('<II',len(strs),max(map(len,strs)))+b''.join(z(s) for s in strs)+struct.pack('<I',0)
o+=b''.join(b for _,b in B)+struct.pack('<II',1,0)
import os
p='Meshes/ForbiddenWitchcraftSoulPrice';os.makedirs(p,exist_ok=True);open(p+'/Soul.nif','wb').write(o);print(len(o),len(B))
