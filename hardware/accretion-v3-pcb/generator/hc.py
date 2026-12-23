# jalur arus besar HANYA lewat pour + via + plane (tanpa jalur tipis)
import pickle
exec(open("common.py").read())
t,v,l=pickle.load(open("routed.pkl","rb"))
def ov(a,b): return a[0]<=b[2] and b[0]<=a[2] and a[1]<=b[3] and b[1]<=a[3]
def check(net,pins):
    E=[("T",r) for n,*r in POUR if n==net]+[("P",r) for r in PLANE.get(net,[])]
    E+=[("V",(x-.3,y-.3,x+.3,y+.3)) for n,x,y,d,dr in v if n==net]
    E+=[("T",rect(p)) if not p["drill"] else ("V",rect(p)) for p in nets[net]]
    par=list(range(len(E)))
    def f(a):
        while par[a]!=a: par[a]=par[par[a]];a=par[a]
        return a
    for i,(k,a) in enumerate(E):
        for j,(m,b) in enumerate(E):
            if ov(a,b) and not {k,m}=={"T","P"}: par[f(i)]=f(j)
    base=len(E)-len(nets[net])
    r={p["ref"]+"."+p["name"]:f(base+i) for i,p in enumerate(nets[net])}
    g={r[x] for x in pins}; print(net,"OK" if len(g)==1 else "PUTUS %s"%{x:r[x] for x in pins})
check("VBUS",["J1.A4","J1.B4","U2.1","C1.1"])
check("PMID",["U2.23","C2.1","C3.1"])
check("SW1",["U2.19","U2.20","L1.1"])
check("SYS",["U2.15","U2.16","L1.2","L2.2","U4.1"])
check("BATS",["U2.13","U2.14","RS1.1","C8.1"])
check("BATP",["RS1.2","J5.1"])
check("SW2",["L2.1","U3.1","U3.2","D2.1"])
check("5V",["D2.2","C20.1","C21.1","C22.1"])
check("3V3",["U4.5","U1.2"]) 
