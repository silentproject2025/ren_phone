import heapq,math,pickle,time,collections
import numpy as np
exec(open("common.py").read())
pourn={p[0] for p in POUR}
fixed=[]
for c in C:
    for p in c["pads"]:
        if p["name"] in("EP","41") and p["net"]=="GND":
            s=p["w"]/2-.45; k=3 if p["w"]>2 else 2
            for i in range(k):
                for j in range(k): fixed.append(("GND",p["x"]-s+2*s*i/(k-1),p["y"]-s+2*s*j/(k-1),.6,.3))
fixed.append(("GND",47.3,35.65,.6,.3))
for net,x0,y0,nx,ny in [("SYS",35.9,27.3,5,3),("SYS",34.7,47.3,4,3),("5V",45.0,48.25,8,1),("VBUS",37.7,16.65,3,1)]:
    for i in range(nx):
        for j in range(ny): fixed.append((net,x0+i*.9,y0+j*.9,VD,VDR))
for n,x,y in [("VBUS",37.55,9.5),("VBUS",37.55,10.1),("VBUS",42.45,9.6),("VBUS",42.45,10.5),("3V3",29.98,58.6),("3V3",29.98,59.2)]:
    fixed.append((n,x,y,VD,VDR))
for n,(x,y) in FTV.items(): fixed.append((n,x,y,VD,VDR))
for x,y in [(46,42.8),(46.7,42.8),(49,42.8),(49.7,42.8),(51.3,42.8),(52,42.8),(32.9,19.5),(32.9,17.0),(32.9,18.25),(38.3,24.95),(39.0,24.95),(35.65,37.1),(35.65,37.9)]:
    fixed.append(("GND",x,y,VD,VDR))
def cells_in(r,l):
    return [(l,i,j) for j in range(int(math.ceil(r[1]/G-1e-6)),int(math.floor(r[3]/G+1e-6))+1)
                    for i in range(int(math.ceil(r[0]/G-1e-6)),int(math.floor(r[2]/G+1e-6))+1)]
# hard obstacles per (net,width)
HC={}
def hard(net,w):
    if (net,w) in HC: return HC[(net,w)]
    blk=[np.zeros((NY,NX),bool),np.zeros((NY,NX),bool)]; vblk=np.zeros((NY,NX),bool); m=w/2+CLR; mv=VD/2+CLR
    for a,hw in ((blk[0],w/2),(blk[1],w/2),(vblk,VD/2)):
        e=int(math.ceil((0.3+hw)/G)); a[:e,:]=True;a[-e:,:]=True;a[:,:e]=True;a[:,-e:]=True
        stamp(a,KEEPOUT,hw)
    for p in allpads:
        r=rect(p)
        if p["net"]!=net or p["npth"]:
            mm=0.25 if p["npth"] else 0
            for l in layers(p): stamp(blk[l],r,m+mm+0.022)
            stamp(vblk,r,mv+mm)
        else: stamp(vblk,r,VD/2+0.05)
    for (n,x1,y1,x2,y2) in POUR:
        if n!=net: stamp(blk[0],(x1,y1,x2,y2),m); stamp(vblk,(x1,y1,x2,y2),mv)
    for (n,x,y,d,dr) in fixed:
        r=(x-d/2,y-d/2,x+d/2,y+d/2)
        if n!=net:
            stamp(blk[0],r,m);stamp(blk[1],r,m);stamp(vblk,r,mv)
        else: stamp(vblk,r,VD/2+0.05)
    for n,segs in FT.items():
        if n!=net:
            for x1,y1,x2,y2 in segs:
                for i in range(41):
                    x=x1+(x2-x1)*i/40;y=y1+(y2-y1)*i/40; r_=(x-.075,y-.075,x+.075,y+.075)
                    stamp(blk[0],r_,m); stamp(vblk,r_,mv)
    HC[(net,w)]=(blk,vblk); return blk,vblk
OFF={}
def offs(R):
    k=round(R,4)
    if k not in OFF:
        n=int(R/G)+1
        OFF[k]=np.array([dy*NX+dx for dy in range(-n,n+1) for dx in range(-n,n+1) if math.hypot(dx*G,dy*G)<R-1e-6],int)
    return OFF[k]
class Conn:
    def __init__(s,net,idx): s.net,s.idx=net,idx; s.tracks=[];s.vias=[];s.cells=[[],[]];s.cache={}
    def stampset(s,w):
        if w not in s.cache:
            out=[]
            for l in (0,1):
                parts=[]
                for tw,arr in s.cells[l]: parts.append((arr[:,None]+offs(tw/2+w/2+CLR)[None,:]).ravel())
                for (n,x,y,d,dr) in s.vias:
                    parts.append(int(round(y/G))*NX+int(round(x/G))+offs(d/2+w/2+CLR))
                out.append(np.unique(np.clip(np.concatenate(parts),0,NX*NY-1)) if parts else np.zeros(0,int))
            vp=[]
            for l in (0,1):
                for tw,arr in s.cells[l]: vp.append((arr[:,None]+offs(tw/2+VD/2+CLR)[None,:]).ravel())
            for (n,x,y,d,dr) in s.vias: vp.append(int(round(y/G))*NX+int(round(x/G))+offs(d+CLR))
            out.append(np.unique(np.clip(np.concatenate(vp),0,NX*NY-1)) if vp else np.zeros(0,int))
            s.cache[w]=out
        return s.cache[w]
    def clear(s): s.tracks=[];s.vias=[];s.cells=[[],[]];s.cache={}
hist=np.zeros((3,NX*NY),np.float32)
def astar(src,tgt,blk,vblk,plane,soft,vsoft):
    pq=[];best={};par={}
    B=(blk[0].ravel().tolist(),blk[1].ravel().tolist()); vb=vblk.ravel().tolist()
    S=(soft[0].tolist(),soft[1].tolist()); VS=vsoft.tolist()
    for s in src:
        u=(s[0],s[2]*NX+s[1])
        if not B[u[0]][u[1]]: best[u]=S[u[0]][u[1]];heapq.heappush(pq,(best[u],best[u],u))
    T={(t[0],t[2]*NX+t[1]) for t in tgt}
    if T:
        tx=sum(t[1]%NX for t in T)/len(T); ty=sum(t[1]//NX for t in T)/len(T)
    n=0
    while pq:
        _,g,u=heapq.heappop(pq)
        if g>best[u]: continue
        l,k=u; j,i=divmod(k,NX)
        if u in T or (plane and not vb[k] and VS[k]==0 and plane(i*G,j*G)):
            isplane=u not in T
            path=[(l,i,j)]
            while u in par: u=par[u];path.append((u[0],u[1]%NX,u[1]//NX))
            return path[::-1],isplane
        n+=1
        if n>150000: return None
        nb=((l,k+1,1),(l,k-1,1),(l,k+NX,1),(l,k-NX,1),(l,k+NX+1,1.414),(l,k+NX-1,1.414),(l,k-NX+1,1.414),(l,k-NX-1,1.414))
        if not vb[k]: nb=nb+((1-l,k,6+VS[k]),)
        for l2,k2,c in nb:
            if B[l2][k2]: continue
            v=(l2,k2); g2=g+c+S[l2][k2]*(c if c<2 else 1)
            if g2<best.get(v,1e18):
                best[v]=g2;par[v]=u
                h=0
                if T and not plane:
                    j2,i2=divmod(k2,NX); dx=abs(i2-tx);dy=abs(j2-ty); h=max(dx,dy)+.414*min(dx,dy)
                heapq.heappush(pq,(g2+h,g2,v))
    return None
def emit(cn,path,w,drop):
    net=cn.net;k=0
    pts={0:[],1:[]}
    for l,i,j in path: pts[l].append(j*NX+i)
    for l in (0,1):
        if pts[l]: cn.cells[l].append((w,np.array(pts[l])))
    while k<len(path)-1:
        a=path[k];b=path[k+1]
        if a[0]!=b[0]: cn.vias.append((net,a[1]*G,a[2]*G,VD,VDR));k+=1;continue
        d=(b[1]-a[1],b[2]-a[2]); e=k+1
        while e+1<len(path) and path[e+1][0]==a[0] and (path[e+1][1]-path[e][1],path[e+1][2]-path[e][2])==d: e+=1
        cn.tracks.append((net,a[0],a[1]*G,a[2]*G,path[e][1]*G,path[e][2]*G,w));k=e
    if drop: cn.vias.append((net,path[-1][1]*G,path[-1][2]*G,VD,VDR))
    cn.cache={}
# connection list
conns=[]
for net,pads in nets.items():
    if net=="GND" or net in PLANE:
        for i,p in enumerate(pads):
            if th(p) and (net=="GND" or any(inrect(p["x"],p["y"],r) for r in PLANE[net])): continue
            if p["name"] in("EP","41"): continue
            if any(n==net and inrect(p["x"],p["y"],(x1,y1,x2,y2)) and any(v[0]==net and inrect(v[1],v[2],(x1,y1,x2,y2)) for v in fixed) for n,x1,y1,x2,y2 in POUR): continue
            conns.append((0 if p["ref"] in("U2","U6","U8","U7","U5","J1") else 3, Conn(net,i)))
    else:
        if net in pourn:
            for i,p in enumerate(pads):
                if not any(n==net and inrect(p["x"],p["y"],(x1,y1,x2,y2)) for n,x1,y1,x2,y2 in POUR): conns.append((1,Conn(net,i)))
        else:
            if net in FT:
                for i,p in enumerate(pads):
                    if p["ref"]!="U2": conns.append((0.5,Conn(net,i)))
                continue
            done=[0];rest=list(range(1,len(pads)))
            while rest:
                d,i=min((min(math.hypot(pads[i]["x"]-pads[j]["x"],pads[i]["y"]-pads[j]["y"]) for j in done),i) for i in rest)
                done.append(i);rest.remove(i)
                fine=pads[i]["ref"] in("U2","U8","U6","U7") or any(q["ref"] in("U2","U8") for q in pads)
                conns.append((1+(0 if fine else 1)+d/1000,Conn(net,i)))
conns=[c for _,c in sorted(conns,key=lambda t:t[0])]
bynet=collections.defaultdict(list)
for c in conns: bynet[c.net].append(c)
routed=set()
def isplane(n): return n=="GND" or n in PLANE
def try_route(cn,pen):
    net=cn.net;p=nets[net][cn.idx]
    w0=PW.get(net,0.15); widths=[w0]+([x for x in (0.3,0.2,0.15) if x<w0])
    for w in widths:
        blk,vblk=hard(net,w)
        soft=[np.zeros(NX*NY,np.float32),np.zeros(NX*NY,np.float32)]; vsoft=np.zeros(NX*NY,np.float32)
        for o in routed:
            if o.net==net: continue
            a,b,v=o.stampset(w)
            if pen is None: pass
            soft[0][a]=1;soft[1][b]=1;vsoft[v]=1
        if pen is None:
            blk=[blk[0]|(soft[0]>0).reshape(NY,NX),blk[1]|(soft[1]>0).reshape(NY,NX)]; vblk=vblk|(vsoft>0).reshape(NY,NX)
            soft=[np.zeros(NX*NY,np.float32),np.zeros(NX*NY,np.float32)]; vsoft=np.zeros(NX*NY,np.float32)
        else:
            soft=[soft[l]*(pen+hist[l]) for l in (0,1)]; vsoft=vsoft*(pen*3+hist[2])
        src=[c for l in layers(p) for c in cells_in(rect(p),l)]
        tgt=set();plane=None
        if net=="GND": plane=lambda x,y:True
        elif net in PLANE: plane=lambda x,y,R=PLANE[net]: any(a+.3<=x<=c-.3 and b+.3<=y<=d-.3 for a,b,c,d in R)
        else:
            base=[nets[net][0]] if net not in pourn and net not in FT else []
            if net in FTV:
                x,y=FTV[net]; tgt.update(cells_in((x-.2,y-.2,x+.2,y+.2),0)); tgt.update(cells_in((x-.2,y-.2,x+.2,y+.2),1))
            for q in base+[nets[net][o.idx] for o in bynet[net] if o in routed]:
                for l in layers(q): tgt.update(cells_in(rect(q),l))
            for o in bynet[net]:
                if o in routed:
                    for l in (0,1):
                        for tw,arr in o.cells[l]: tgt.update((l,int(k)%NX,int(k)//NX) for k in arr)
            for (n,x1,y1,x2,y2) in POUR:
                if n==net: tgt.update(cells_in((x1+.1,y1+.1,x2-.1,y2-.1),0))
            if any(s in tgt for s in src): return True
        res=astar(src,tgt,blk,vblk,plane,soft,vsoft)
        if res:
            path,drop=res
            conflicts=set()
            if pen is not None:
                ks=[[],[]];vk=[]
                for a,b in zip(path,path[1:]):
                    if a[0]!=b[0]: vk.append(a[2]*NX+a[1])
                for l,i,j in path: ks[l].append(j*NX+i)
                if drop: vk.append(path[-1][2]*NX+path[-1][1])
                for o in routed:
                    if o.net==net: continue
                    a,b,v=o.stampset(w)
                    hit=False
                    for l,s in ((0,a),(1,b)):
                        h=np.intersect1d(ks[l],s)
                        if len(h): hist[l][h]+=4;hit=True
                    h=np.intersect1d(vk,v)
                    if len(h): hist[2][h]+=4;hit=True
                    if hit: conflicts.add(o)
            emit(cn,path,w,drop); return conflicts if conflicts else True
    return False
queue=collections.deque(conns); T0=time.time(); n=0; dead=[]; tries=collections.Counter()
while queue and time.time()-T0<270:
    cn=queue.popleft(); n+=1
    r=try_route(cn,None)
    if r is False:
        tries[cn]+=1
        r=try_route(cn,12+4*min(tries[cn],10))
    if r is False: dead.append(cn); continue
    routed.add(cn)
    if isinstance(r,set):
        ripnets=set()
        for o in r:
            if isplane(o.net):
                if o in routed: routed.discard(o);o.clear();queue.appendleft(o)
            else: ripnets.add(o.net)
        for nn in ripnets:
            for o in bynet[nn]:
                if o in routed: routed.discard(o);o.clear();queue.append(o)
    if n%100==0: print(n,"done",len(routed),"queue",len(queue),int(time.time()-T0),flush=True)
left=list(queue)+dead
print("total",len(conns),"routed",len(routed),"left",[(c.net,nets[c.net][c.idx]["ref"],nets[c.net][c.idx]["name"]) for c in left])
tracks=[t for c in routed for t in c.tracks]; vias=fixed+[v for c in routed for v in c.vias]
tracks+=[(n,0,a,b,c,d,.15) for n,segs in FT.items() for a,b,c,d in segs]
kept=[]
for q in vias:
    if not any(q[0]==k[0] and math.hypot(q[1]-k[1],q[2]-k[2])<0.45 for k in kept): kept.append(q)
vias=kept
pickle.dump((tracks,vias,left and [(c.net,c.idx) for c in left] or []),open("routed.pkl","wb"))
