from design import *
def box(c):
    xs=[(p["x"]-p["w"]/2,p["y"]-p["h"]/2,p["x"]+p["w"]/2,p["y"]+p["h"]/2) for p in c["pads"]]
    if c["body"] and c["side"]=="T" and c["ref"]!="J1":
        bw,bh=c["body"];xs.append((c["x"]-bw/2,c["y"]-bh/2,c["x"]+bw/2,c["y"]+bh/2))
    return xs
def hit(a,b,m): return a[0]<b[2]+m and b[0]<a[2]+m and a[1]<b[3]+m and b[1]<a[3]+m
for i,a in enumerate(C):
    for b in C[i+1:]:
        A=box(a) if a["side"]=="T" else box(a)[:len(a["pads"])]
        B=box(b) if b["side"]=="T" else box(b)[:len(b["pads"])]
        if any(hit(x,y,0.15) for x in A for y in B): print(a["ref"],b["ref"])
    for p in a["pads"]:
        if p["x"]-p["w"]/2<0 or p["x"]+p["w"]/2>W or p["y"]<0 or p["y"]>H: print("edge",a["ref"],p["name"])
        if KEEPOUT[0]<p["x"]<KEEPOUT[2] and KEEPOUT[1]<p["y"]<KEEPOUT[3]: print("ant",a["ref"],p["name"])
print("pour")
for n,x1,y1,x2,y2 in POUR:
    for c in C:
        for p in c["pads"]:
            if p["net"]!=n and hit((x1,y1,x2,y2),(p["x"]-p["w"]/2,p["y"]-p["h"]/2,p["x"]+p["w"]/2,p["y"]+p["h"]/2),0.13): print(n,x1,y1,c["ref"],p["name"],p["net"])
    for m in POUR:
        if m[0]!=n and hit((x1,y1,x2,y2),m[1:],0.13): print("pp",n,x1,y1,m)
