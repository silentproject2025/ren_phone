import pickle,math,collections
import numpy as np
from PIL import Image,ImageDraw
exec(open("common.py").read())
tracks,vias,left=pickle.load(open("routed.pkl","rb"))
vias=list({(n,round(x,3),round(y,3),d,dr) for n,x,y,d,dr in vias})
# shapes: (net, layerset, kind, data)
S=[]
for k,p in enumerate(allpads):
    if not p["npth"]: S.append((p["net"] or "nc%d"%k,(0,1) if p["drill"] else (0,),"r",rect(p)))
for n,l,x1,y1,x2,y2,w in tracks: S.append((n,(l,),"s",(x1,y1,x2,y2,w/2)))
for n,x,y,d,dr in vias: S.append((n,(0,1),"s",(x,y,x,y,d/2)))
for n,*r in POUR: S.append((n,(0,),"r",tuple(r)))
def bb(s):
    if s[2]=="r": return s[3]
    x1,y1,x2,y2,r=s[3]; return (min(x1,x2)-r,min(y1,y2)-r,max(x1,x2)+r,max(y1,y2)+r)
def pr(px,py,r): return math.hypot(max(r[0]-px,0,px-r[2]),max(r[1]-py,0,py-r[3]))
def ps(px,py,s):
    x1,y1,x2,y2,r=s; dx,dy=x2-x1,y2-y1; L=dx*dx+dy*dy
    t=0 if L==0 else max(0,min(1,((px-x1)*dx+(py-y1)*dy)/L))
    return math.hypot(px-x1-t*dx,py-y1-t*dy)
def samp(s):
    x1,y1,x2,y2,r=s; k=max(1,int(math.hypot(x2-x1,y2-y1)/.02)); return [(x1+(x2-x1)*i/k,y1+(y2-y1)*i/k) for i in range(k+1)]
def dist(a,b):
    if a[2]=="r" and b[2]=="r":
        A,B=a[3],b[3]; return math.hypot(max(A[0]-B[2],0,B[0]-A[2]),max(A[1]-B[3],0,B[1]-A[3]))
    if a[2]=="r": a,b=b,a
    if b[2]=="r": return min(pr(x,y,b[3]) for x,y in samp(a[3]))-a[3][4]
    A,B=a[3],b[3]
    if math.hypot(A[2]-A[0],A[3]-A[1])>math.hypot(B[2]-B[0],B[3]-B[1]): A,B=B,A
    return min(ps(x,y,B) for x,y in samp(A))-A[4]-B[4]
H_=collections.defaultdict(list)
for i,s in enumerate(S):
    b=bb(s)
    for x in range(int((b[0]-.2)//2),int((b[2]+.2)//2)+1):
        for y in range(int((b[1]-.2)//2),int((b[3]+.2)//2)+1): H_[(x,y)].append(i)
par={}
def f(a):
    par.setdefault(a,a)
    while par[a]!=a: par[a]=par[par[a]];a=par[a]
    return a
def U(a,b): par[f(a)]=f(b)
viol=[];seen=set();mind=9
for cell in H_.values():
    for ii,i in enumerate(cell):
        for j in cell[ii+1:]:
            if (i,j) in seen: continue
            seen.add((i,j)); a,b=S[i],S[j]
            if not set(a[1])&set(b[1]): continue
            A,B=bb(a),bb(b)
            if A[0]>B[2]+.2 or B[0]>A[2]+.2 or A[1]>B[3]+.2 or B[1]>A[3]+.2: continue
            d=dist(a,b)
            if a[0]==b[0]:
                if d<=1e-3: U(i,j)
            else:
                fine=False
                mind=min(mind,d)
                if d<0.0995: viol.append((round(d,3),a[0],b[0],[round(v,2) for v in A],[round(v,2) for v in B]))
# planes
R=0.05; sz=(int(W/R)+1,int(H/R)+1)
def raster(rects,foreign):
    im=Image.new("L",sz,0); d=ImageDraw.Draw(im)
    for r in rects: d.rectangle([r[0]/R,r[1]/R,r[2]/R,r[3]/R],fill=1)
    d.rectangle([v/R for v in KEEPOUT],fill=0)
    for x,y,w,h,circ in foreign:
        box=[(x-w/2)/R,(y-h/2)/R,(x+w/2)/R,(y+h/2)/R]
        d.ellipse(box,fill=0) if circ else d.rectangle(box,fill=0)
    return im
def label(im):
    a=np.array(im); 
    from scipy import ndimage
    return ndimage.label(a)[0]
plane_sets={"L2":{"GND":[(0.4,0.4,W-.4,H-.4)]},"L3":PLANE}
for lay,d in plane_sets.items():
    for net,rects in d.items():
        rects=[(max(a,.4),max(b,.4),min(c,W-.4),min(e,H-.4)) for a,b,c,e in rects]
        foreign=[(x,y,dd+.4,dd+.4,True) for n,x,y,dd,dr in vias if n!=net]
        foreign+=[(p["x"],p["y"],p["w"]+.4,p["h"]+.4,False) for p in allpads if p["drill"] and (p["net"]!=net or p["npth"])]
        lab=label(raster(rects,foreign))
        for i,s in enumerate(S):
            if s[0]!=net or (0,1)!=s[1]: continue
            x,y=(s[3][0],s[3][1]) if s[2]=="s" else ((s[3][0]+s[3][2])/2,(s[3][1]+s[3][3])/2)
            if any(inrect(x,y,r) for r in rects):
                if s[2]=="s": v=lab[int(y/R),int(x/R)]
                else:   # TH pad: spoke reaches plane
                    hw=(s[3][2]-s[3][0])/2+.25; vals=[lab[min(sz[1]-1,int((y+b)/R)),min(sz[0]-1,int((x+a)/R))] for a,b in ((hw,0),(-hw,0),(0,hw),(0,-hw))]
                    v=max(vals)
                if v: U(i,("P",lay,net,int(v)))
opens={}
for net,pads in nets.items():
    if len(pads)<2: continue
    roots=collections.defaultdict(list)
    for i,s in enumerate(S):
        if s[0]==net and s[2]=="r" and any(s[3]==rect(p) for p in pads): roots[f(i)].append([p["ref"]+"."+p["name"] for p in pads if rect(p)==s[3]][0])
    if len(roots)>1: opens[net]=sorted(roots.values(),key=len)[:-1]
print("violations",len(viol),sorted(viol)[:15]); print("min clearance",round(mind,3)); print("open nets",opens)
