import pickle,math,collections
exec(open("common.py").read())
t,v,l=pickle.load(open("routed.pkl","rb"))
v=list({(n,round(x,3),round(y,3),d,dr) for n,x,y,d,dr in v})
mw={}
for n,l_,x1,y1,x2,y2,w in t:
    if n in("VBUS","PMID","SYS","5V","3V3","LFX_5V","BATS","BATP","SW1","SW2","SPK_P","SPK_N"):
        L=math.hypot(x2-x1,y2-y1); mw.setdefault(n,collections.Counter())[w]+=round(L,1)
print({k:{w:round(x,1) for w,x in c.items()} for k,c in mw.items()})
for n,x,y,d,dr in v:
    for p in allpads:
        if not p["drill"] and p["name"] not in("EP","41") and abs(x-p["x"])<p["w"]/2+dr/2-.02 and abs(y-p["y"])<p["h"]/2+dr/2-.02: print("viapad",n,x,y,p["ref"],p["name"])
        if p["drill"] and not isinstance(p["drill"],tuple) and math.hypot(x-p["x"],y-p["y"])<(dr+p["drill"])/2+.2: print("viahole",n,x,y,p["ref"])
for i,a in enumerate(v):
    for b in v[i+1:]:
        dd=math.hypot(a[1]-b[1],a[2]-b[2])
        if 0.01<dd<0.45 : print("viavia",a[:3],b[:3])
