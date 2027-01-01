import socket,struct,subprocess,time,os,sys
D="96"
xp=subprocess.Popen(["Xvfb",":"+D,"-screen","0","800x600x24","-ac","-nolisten","tcp"],stderr=subprocess.DEVNULL)
p=f"/tmp/.X11-unix/X{D}"
for _ in range(50):
    if os.path.exists(p): break
    time.sleep(.1)
time.sleep(.3)
try:
    r=subprocess.run(["setxkbmap","-display",":"+D,"se"],capture_output=True,text=True); print("setxkbmap se:",r.returncode,r.stderr[:100])
except OSError as e: print(e)
class X:
    def __init__(s):
        s.f=socket.socket(socket.AF_UNIX); s.f.connect(p); s.f.sendall(struct.pack("<BxHHHHxx",ord('l'),11,0,0,0))
        h=s.rd(8); b=s.rd(struct.unpack_from("<H",h,6)[0]*4)
        s.base=struct.unpack_from("<I",b,4)[0]; s.mink,s.maxk=b[26],b[27]
        vl=struct.unpack_from("<H",b,16)[0]; o=32+(vl+3)//4*4+8*b[21]; s.root=struct.unpack_from("<I",b,o)[0]; s.q=[]
    def rd(s,n):
        b=b""
        while len(b)<n:
            k=s.f.recv(n-len(b)); assert k; b+=k
        return b
    def rep(s):
        while 1:
            e=s.rd(32)
            if e[0]==1: return e+s.rd(struct.unpack_from("<I",e,4)[0]*4)
            s.q.append(e)
    def ext(s,n):
        s.f.sendall(struct.pack("<BxHHxx",98,2+(len(n)+3)//4,len(n))+n.encode()+b"\0"*(-len(n)%4)); r=s.rep(); return r[8],r[9]
a=X(); print("keycodes",a.mink,a.maxk)
xkb=a.ext("XKEYBOARD"); xt=a.ext("XTEST"); print("XKB",xkb,"XTEST",xt,"SHM",a.ext("MIT-SHM"))
n=a.maxk-a.mink+1
a.f.sendall(struct.pack("<BxHBBxx",101,2,a.mink,n)); r=a.rep(); per=r[1]; print("keymap reply",len(r),"per",per)
ks=lambda c,i=0: struct.unpack_from("<I",r,32+((c-a.mink)*per+i)*4)[0]
print("keycode 34:",[hex(ks(34,i)) for i in range(min(per,4))]," 38:",[hex(ks(38,i)) for i in range(2)],"113 left:",hex(ks(113)),"space",hex(ks(65)),"lshift",hex(ks(50)))
win=a.base|1
def mk():
    a.f.sendall(struct.pack("<BBHIIhhHHHHIII",1,0,9,win,a.root,0,0,200,200,0,1,0,0x800,0x1|0x2|0x4|0x8|0x40|0x8000|0x20000|0x200000))
    a.f.sendall(struct.pack("<BxHI",8,2,win)); a.f.sendall(struct.pack("<BxH",43,1)); a.rep()
    a.f.sendall(struct.pack("<BBHII",42,1,3,win,0)); a.f.sendall(struct.pack("<BxH",43,1)); a.rep()
mk()
def fake(t,d,x=0,y=0):
    a.f.sendall(struct.pack("<BBHBBHIIIIhhIHBB",xt[1],2,9,t,d,0,0,0,0,0,x,y,0,0,0,0)[:36])
def drain(t):
    a.f.settimeout(t); out=a.q; a.q=[]
    end=time.time()+t
    try:
        while time.time()<end: out.append(a.rd(32))
    except (TimeoutError,socket.timeout): pass
    a.f.settimeout(None); return out
N={2:"down",3:"up",4:"btn+",5:"btn-",6:"move",9:"focusin",10:"focusout",12:"expose",19:"map",22:"conf",0:"ERROR"}
show=lambda l:[(N.get(e[0]&127,e[0]&127),e[1],struct.unpack_from("<I",e,4)[0]) for e in l]
print("start",show(drain(.3)))
fake(2,38); l=drain(1.2); fake(3,38); l+=drain(.2); s=show(l); print("held 1.2s, plain:",len(s),s[:7])
a.f.sendall(struct.pack("<BBHHHHHHHHH",xkb[1],0,6,0x100,0,0,0,0,0,0,0)[:8+16].ljust(24,b"\0"))
a.f.sendall(struct.pack("<BBHHH",xkb[1],0,2,1,0)) ; 
r2=None
drain(.2)
print("UseExtension errors/other",show(a.q))
a.f.sendall(struct.pack("<BBHHxxIIIII",xkb[1],21,7,0x100,1,1,0,0,0)); rr=a.rep(); print("PerClientFlags supported/value",struct.unpack_from("<II",rr,8))
fake(2,38); l=drain(1.2); fake(3,38); l+=drain(.2); s=show(l); print("held 1.2s, detectable:",len(s),s[:4],s[-1:])
fake(2,50);fake(2,34);fake(3,34);fake(3,50);print("shift+aring",[(x,hex(ks(x[1]))) for x in show(drain(.2))])
fake(6,0,50,60); fake(4,1);fake(5,1);fake(4,4);fake(5,4); print("mouse",show(drain(.2)))
xp.kill()
