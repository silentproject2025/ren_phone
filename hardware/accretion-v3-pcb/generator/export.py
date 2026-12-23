import pickle,math,os,csv,collections,zipfile
import numpy as np
from matplotlib.textpath import TextPath
from matplotlib.font_manager import FontProperties
exec(open("common.py").read())
tracks,vias,left=pickle.load(open("routed.pkl","rb")); assert not left
vias=list({(n,round(x,3),round(y,3),d,dr) for n,x,y,d,dr in vias})
O="out/gerber"; os.makedirs(O,exist_ok=True)
class Gb:
    def __init__(s,fn): s.fn=fn; s.ap={}; s.b=[]
    def a(s,k):
        if k not in s.ap: s.ap[k]=10+len(s.ap)
        return "D%d*"%s.ap[k]
    def xy(s,x,y,d): return "X%dY%dD0%d*"%(round(x*1e6),round(y*1e6),d)
    def flash(s,x,y,w,h=None):
        s.b.append(s.a(("C",w) if h is None else ("R",w,h))); s.b.append(s.xy(x,y,3))
    def line(s,pts,w):
        s.b.append(s.a(("C",w))); s.b.append(s.xy(*pts[0],2))
        for p in pts[1:]: s.b.append(s.xy(*p,1))
    def region(s,r):
        x1,y1,x2,y2=r
        s.b+=["G36*",s.xy(x1,y1,2),s.xy(x2,y1,1),s.xy(x2,y2,1),s.xy(x1,y2,1),s.xy(x1,y1,1),"G37*"]
    def pol(s,dark): s.b.append("%LPD*%" if dark else "%LPC*%")
    def save(s,func):
        h=["%%TF.FileFunction,%s*%%"%func,"%FSLAX46Y46*%","%MOMM*%","G01*","%LPD*%"]
        for k,n in s.ap.items():
            h.append("%%ADD%dC,%.4f*%%"%(n,k[1]) if k[0]=="C" else "%%ADD%dR,%.4fX%.4f*%%"%(n,k[1],k[2]))
        open(O+"/"+s.fn,"w").write("\n".join(h+s.b+["M02*"])+"\n")
def padflash(g,p,grow=0):
    if p["drill"] and abs(p["w"]-p["h"])<1e-6 and p["name"]!="1": g.flash(p["x"],p["y"],p["w"]+grow)
    else: g.flash(p["x"],p["y"],p["w"]+grow,p["h"]+grow)
def copper(l,fn,func):
    g=Gb(fn); sl=0 if l==0 else 1
    for n,x1,y1,x2,y2 in (POUR if l==0 else []): g.region((x1,y1,x2,y2))
    for n,tl,x1,y1,x2,y2,w in tracks:
        if tl==sl: g.line([(x1,y1),(x2,y2)],w)
    for p in allpads:
        if not p["npth"] and (l in layers(p) or (l==1 and p["drill"])): padflash(g,p)
    for n,x,y,d,dr in vias: g.flash(x,y,d)
    g.save(func)
PL={1:[("GND",(0.4,0.4,W-.4,H-.4))],2:[(n,r) for n,R in PLANE.items() for r in R]}
AC=0.2
def inner(l,fn,func):
    g=Gb(fn)
    for n,(a,b,c,d) in PL[l]: g.region((max(a,.4),max(b,.4),min(c,W-.4),min(d,H-.4)))
    g.pol(False)
    g.region(KEEPOUT)
    for p in allpads:
        if p["drill"]:
            x,y=p["x"],p["y"]
            if p["npth"]: g.flash(x,y,p["drill"]+0.5 if not isinstance(p["drill"],tuple) else 1.5)
            else: g.flash(x,y,p["w"]+2*AC,p["h"]+2*AC)
    for n,x,y,d,dr in vias: g.flash(x,y,d+2*AC)
    g.pol(True)
    pnet=lambda x,y:[n for n,r in PL[l] if inrect(x,y,r)]
    for n,x,y,d,dr in vias:
        if n in pnet(x,y): g.flash(x,y,d)
        else: g.pol(True); g.flash(x,y,d)
    for p in allpads:
        if p["drill"] and not p["npth"]:
            x,y,w,h=p["x"],p["y"],p["w"],p["h"]; padflash(g,p)
            if p["net"] in pnet(x,y):   # thermal spokes
                g.line([(x-w/2-AC-.05,y),(x+w/2+AC+.05,y)],.35); g.line([(x,y-h/2-AC-.05),(x,y+h/2+AC+.05)],.35)
    g.save(func)
copper(0,"accretion_v3-F_Cu.gtl","Copper,L1,Top"); inner(1,"accretion_v3-In1_Cu_GND.g2","Copper,L2,Inr")
inner(2,"accretion_v3-In2_Cu_PWR.g3","Copper,L3,Inr"); copper(1,"accretion_v3-B_Cu.gbl","Copper,L4,Bot")
for side,fn,func in ((0,"accretion_v3-F_Mask.gts","Soldermask,Top"),(1,"accretion_v3-B_Mask.gbs","Soldermask,Bot")):
    g=Gb(fn)
    for p in allpads:
        if p["drill"] or side==0:
            if p["npth"]: g.flash(p["x"],p["y"],(p["drill"] if not isinstance(p["drill"],tuple) else .65)+0.2)
            else: padflash(g,p,0.1)
    g.save(func)
g=Gb("accretion_v3-F_Paste.gtp")
for c in C:
    if c["asm"]:
        for p in c["pads"]:
            if not p["drill"]:
                k=.65 if p["name"] in("EP","41") else 1
                g.flash(p["x"],p["y"],p["w"]*k,p["h"]*k)
g.save("Paste,Top")
# ---- silk
FP=FontProperties(family="DejaVu Sans")
def text_polys(t,x,y,size,mirror=False,rot=0):
    tp=TextPath((0,0),t,size=size/0.73,prop=FP); polys=tp.to_polygons(closed_only=False)
    if not len(polys): return [],(x,y,x,y)
    pts=np.vstack(polys); cx=(pts[:,0].min()+pts[:,0].max())/2; cy=(pts[:,1].min()+pts[:,1].max())/2
    out=[]
    for q in polys:
        a=q[:,0]-cx; b=q[:,1]-cy
        if rot==90: a,b=-b,a
        if mirror: a=-a
        out.append(list(zip(a+x,b+y)))
    P=np.vstack(out); return out,(P[:,0].min(),P[:,1].min(),P[:,0].max(),P[:,1].max())
silk=[[],[]]; used=[[],[]]
for p in allpads:
    r=rect(p)
    for s in ([0,1] if p["drill"] else [0]): used[s].append(r)
for n,x,y,d,dr in vias: pass
def free(s,b,m=.12):
    return b[0]>.2 and b[2]<W-.2 and b[1]>.2 and b[3]<H-.2 and not any(b[0]<u[2]+m and u[0]<b[2]+m and b[1]<u[3]+m and u[1]<b[3]+m for u in used[s])
def put(s,t,cands,size=.8):
    for x,y,rot in cands:
        polys,b=text_polys(t,x,y,size,s==1,rot)
        if free(s,b): silk[s]+=polys; used[s].append(b); return True
    return False
missed=[]
def around(x,y,off=(0,.3,.6,.9,1.3,1.8,2.4)):
    return [(x+dx,y+dy,r) for d in off for dx,dy,r in ((0,d,0),(0,-d,0),(d,0,0),(-d,0,0),(d,0,90),(-d,0,90))]
# pin labels
for c in C:
    if "labels" in c:
        horiz=abs(c["pads"][0]["y"]-c["pads"][-1]["y"])<.1
        for p,nm in zip(c["pads"],c["labels"]):
            cand=[(p["x"],p["y"]+d,90) for d in (-2.4,2.4,-3,3)] if horiz else [(p["x"]+d,p["y"],0) for d in (2,-2,2.6,-2.6)]
            if not put(0,nm,cand,.7): missed.append(c["ref"]+":"+nm)
for s,t,x,y,sz in [(0,"BAT+",50.5,31,1.1),(0,"BAT-",53.8,39.75,.8),(0,"POWER",50.3,51.4,.9),(0,"VOL+",50.3,79.5,.9),(0,"VOL-",50.3,69.5,.9),
   (0,"USB-C 3A",40,13,.9),(0,"ACCRETION v3  rev B",30,93,1.1),(0,"ANTENA - bebas logam",3.2,70,.8),
   (1,"ACCRETION v3  rev B",28,85,1.6),(1,"ESP32-CAM",15.5,42,1.0),(1,"Luckfox Pico Mini B",41.4,65,1.1),(1,"<< USB Luckfox",44,62,.9),(1,"LAYAR pin 1 = VCC",28,92,1)]:
    if not put(s,t,around(x,y)+([(x,y,90)]),sz): missed.append(t)
for c in C:
    if c["ref"] in("J3","J4"):
        lab={"J3":{1:"5V",2:"G",6:"CS",7:"CLK",8:"MOSI",9:"MISO",16:"HS",21:"G"},"J4":{1:"5V",2:"G",4:"IO13",6:"IO14",11:"IO0",14:"U0R",15:"U0T"}}[c["ref"]]
        for p in c["pads"]:
            t=lab.get(int(p["name"]))
            if t:
                d=(1.9,-1.9,2.6,-2.6)
                cand=[(p["x"],p["y"]+k,90) for k in d] if c["ref"]=="J3" else [(p["x"]+k,p["y"],0) for k in (2.2,-2.2)]
                put(1,t,cand,.7)
                if c["ref"]=="J3": pass
    if c["asm"] and c["ref"][0] not in "H":
        b=[rect(p) for p in c["pads"]]; x1=min(r[0] for r in b);y1=min(r[1] for r in b);x2=max(r[2] for r in b);y2=max(r[3] for r in b)
        cx,cy=(x1+x2)/2,(y1+y2)/2; hw,hh=(x2-x1)/2+.6,(y2-y1)/2+.6
        if not put(0,c["ref"],[(cx,cy+hh,0),(cx,cy-hh,0),(cx-hw,cy,90),(cx+hw,cy,90),(cx-hw-.3,cy,0),(cx+hw+.3,cy,0)],.65): missed.append(c["ref"])
    if c["ref"] in("U2","U3","U5","U6","U7","U8","U4","U1","D5","Q1","Q2","Q3"):
        p=c["pads"][0]
        for dx,dy in ((-.7,.6),(-.7,-.6),(0,.9),(0,-.9),(-1.2,0)):
            b=(p["x"]+dx-.2,p["y"]+dy-.2,p["x"]+dx+.2,p["y"]+dy+.2)
            if free(0,b,.08): silk[0].append([(p["x"]+dx-.05,p["y"]+dy),(p["x"]+dx+.05,p["y"]+dy)]); used[0].append(b); break
# garis katoda dioda/LED
for ref,pin in (("D1","1"),("D2","2"),("D3","1"),("D4","2"),("LED1","1")):
    c=[c for c in C if c["ref"]==ref][0]; q=[p for p in c["pads"] if p["name"]==pin][0]
    dx,dy=q["x"]-c["x"],q["y"]-c["y"]
    if abs(dx)>abs(dy):
        x=q["x"]+math.copysign(q["w"]/2+.25,dx); silk[0].append([(x,q["y"]-q["h"]/2),(x,q["y"]+q["h"]/2)])
    else:
        y=q["y"]+math.copysign(q["h"]/2+.25,dy); silk[0].append([(q["x"]-q["w"]/2,y),(q["x"]+q["w"]/2,y)])
for s,fn,func in ((0,"accretion_v3-F_Silkscreen.gto","Legend,Top"),(1,"accretion_v3-B_Silkscreen.gbo","Legend,Bot")):
    g=Gb(fn)
    for q in silk[s]: g.line(q,.14)
    g.save(func)
r=2.0; out=[]
for cx,cy,a0 in ((W-r,r,-90),(W-r,H-r,0),(r,H-r,90),(r,r,180)):
    out+=[(cx+r*math.cos(math.radians(a0+a)),cy+r*math.sin(math.radians(a0+a))) for a in range(0,91,10)]
g=Gb("accretion_v3-Edge_Cuts.gm1"); g.line(out+[out[0]],.1); g.save("Profile,NP")
def drill(fn,items):
    tools={}
    for it in items: tools.setdefault(it[0],[]).append(it[1:])
    s=["M48","METRIC,TZ","FMAT,2"]+["T%dC%.3f"%(i+1,d) for i,d in enumerate(sorted(tools))]+["%","G90","G05"]
    for i,d in enumerate(sorted(tools)):
        s.append("T%d"%(i+1))
        for t in tools[d]:
            if len(t)==2: s.append("X%.3fY%.3f"%t)
            else: s.append("X%.3fY%.3fG85X%.3fY%.3f"%t)
    open(O+"/"+fn,"w").write("\n".join(s+["T0","M30"])+"\n")
P=[];N=[]
for p in allpads:
    if not p["drill"]: continue
    L=N if p["npth"] else P
    if isinstance(p["drill"],tuple):
        dw,dh=p["drill"]; e=(dh-dw)/2; L.append((dw,p["x"],p["y"]-e,p["x"],p["y"]+e))
    else: L.append((p["drill"],p["x"],p["y"]))
P+=[(dr,x,y) for n,x,y,d,dr in vias]
drill("accretion_v3-PTH.drl",P); drill("accretion_v3-NPTH.drl",N)
# ---- BOM & CPL
# Nomor LCSC per designator (dipakai BOM JLCPCB). SW1-3 disolder tangan.
LCSC={"C1":"C15849","C12":"C15849","C24":"C15849","C10":"C19702","C11":"C14663","C9":"C14663","C28":"C14663","C31":"C14663","C32":"C14663","C33":"C14663","C34":"C14663","C2":"C15850","C3":"C15850","C6":"C15850","C7":"C15850","C8":"C15850","C26":"C15850","C30":"C15850","C20":"C12891","C21":"C12891","C22":"C12891","C23":"C12891","C25":"C18203142","C27":"C45783","C29":"C45783","C4":"C1622","C5":"C1779","D1":"C19077497","D2":"C22452","D3":"C81598","D4":"C81598","D5":"C22466350","J1":"C165948","L1":"C112125","L2":"C408445","LED1":"C125099","LED2":"C2874885","Q1":"C15127","Q2":"C8545","Q3":"C20917","R1":"C23186","R2":"C23186","R10":"C25804","R7":"C25804","R14":"C25804","R34":"C25804","R35":"C25804","R38":"C25804","R39":"C25804","R6":"C25804","R11":"C2930090","R12":"C3152123","R13":"C25803","R15":"C25803","R18":"C25803","R16":"C22935","R17":"C22775","R20":"C23140","R21":"C23140","R22":"C23140","R23":"C23140","R24":"C23140","R3":"C22787","R30":"C23162","R31":"C23162","R32":"C23162","R33":"C23162","R36":"C21190","R37":"C21190","R4":"C23068","R5":"C137745","R8":"C21189","R9":"C4190","RS1":"C470050","U1":"C2913202","U2":"C165480","U3":"C2687446","U4":"C485517","U5":"C7519","U6":"C910544","U7":"C87469","U8":"C967633"}
for c in C:
    c["lcsc"]=LCSC.get(c["ref"],c["lcsc"])
    if c["ref"].startswith("SW"): c["asm"]=False
grp=collections.defaultdict(list)
def spec(v,fp):
    if fp.startswith("C0") or fp.startswith("C1"): return v+" X5R/X7R, min "+("25V" if "25V" in v or v in("1uF","47nF","100nF") else "10V")
    if fp.startswith("R0"): return v+(" 1%" )
    return {"IND-7x7":"cek datasheet: pad 3.0x2.2 mm, jarak pusat 5.6 mm; Isat sesuai nilai di kolom Comment","SW-SIDE-SMD":"BELUM DIPILIH: saklar side-push, pad 1.6x1.2 mm, jarak pusat 4.5 mm",
      "CP-6.3":"220uF >=10V low-ESR 6.3mm","R2512":"10 mOhm 1% >=2W"}.get(fp,v)
for c in C:
    if c["ref"][0]!="H": grp[(c["val"],c["fp"],c["lcsc"],c["asm"])].append(c["ref"])
with open("out/BOM_JLCPCB.csv","w",newline="") as f:
    w=csv.writer(f); w.writerow(["Comment","Designator","Footprint","LCSC Part #","Qty","MPN / spesifikasi"])
    for (v,fp,l,a),refs in sorted(grp.items(),key=lambda k:k[1][0]):
        if a: w.writerow([v,",".join(refs),fp,l,len(refs),spec(v,fp)])
with open("out/BOM_modul_dan_solder_tangan.csv","w",newline="") as f:
    w=csv.writer(f); w.writerow(["Komponen","Designator","Qty","Catatan"])
    for (v,fp,l,a),refs in grp.items():
        if not a: w.writerow([v,",".join(refs),len(refs),fp])
    for row in [("Modul layar MSP3526 3.5 ST7796 + FT6336","-",1,""),("Header female 1x14 2.54 (layar)","J2",1,"sesuaikan tinggi"),("Header female 1x8 2.54","J4",2,""),("Header female 1x11 2.54","J3",2,""),
       ("ESP32-CAM AI-Thinker + OV2640","J4",1,""),("Luckfox Pico Mini B","J3",1,""),("Modul mikrofon INMP441","J11",1,""),("Speaker 4-8 ohm 1-2W","J7",1,""),("Motor getar koin 3V","J8",1,""),
       ("Baterai LiPo 1S >=3000mAh, ADA proteksi, >=5A","J5/J6",1,""),("Spacer M3 + baut","H1-H4",4,"")]: w.writerow(row)
with open("out/CPL_JLCPCB.csv","w",newline="") as f:
    w=csv.writer(f); w.writerow(["Designator","Mid X","Mid Y","Layer","Rotation"])
    for c in C:
        if c["asm"]: w.writerow([c["ref"],"%.3fmm"%c["x"],"%.3fmm"%c["y"],"Top",{"D2":180,"D4":180}.get(c["ref"],c["rot"])])
with open("out/netlist.csv","w",newline="") as f:
    w=csv.writer(f); w.writerow(["Net","Komponen.Pin"])
    for n,ps in sorted(nets.items()): w.writerow([n," ".join(p["ref"]+"."+p["name"] for p in ps)])
pickle.dump((silk,out),open("silk.pkl","wb"))
print("silk missed",missed)
