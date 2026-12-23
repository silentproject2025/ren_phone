# Membuat berkas KiCad, PDF cetak 1:1, dan KONEKSI.md. Jalankan sesudah route2.py & export.py.
import pickle,math,os
import matplotlib; matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.backends.backend_pdf import PdfPages
from matplotlib.patches import Rectangle,Circle
exec(open("common.py").read())
tracks,vias,_=pickle.load(open("routed.pkl","rb")); silk,outline=pickle.load(open("silk.pkl","rb"))
os.makedirs("out/extra",exist_ok=True)
Y=lambda y:round(H-y,4)
names=sorted(nets); NID={n:i+1 for i,n in enumerate(names)}
o=['(kicad_pcb (version 20211014) (generator accretion_gen)','(general (thickness 1.6))','(paper "A4")',
 '(layers (0 "F.Cu" signal) (1 "In1.Cu" power) (2 "In2.Cu" power) (31 "B.Cu" signal) (34 "B.Paste" user) (35 "F.Paste" user) (36 "B.SilkS" user) (37 "F.SilkS" user) (38 "B.Mask" user) (39 "F.Mask" user) (44 "Edge.Cuts" user) (49 "F.Fab" user))','(net 0 "")']
o+=['(net %d "%s")'%(NID[n],n) for n in names]
for c in C:
    o.append('(footprint "accretion:%s" (layer "F.Cu") (at %s %s)'%(c["fp"],c["x"],Y(c["y"])))
    for kind,txt in (("reference",c["ref"]),("value",c["val"].replace('"',"'"))):
        o.append(' (fp_text %s "%s" (at 0 0) (layer "F.Fab") hide (effects (font (size 1 1) (thickness 0.15))))'%(kind,txt))
    for p in c["pads"]:
        at="(at %s %s)"%(round(p["x"]-c["x"],4),round(c["y"]-p["y"],4))
        net=' (net %d "%s")'%(NID[p["net"]],p["net"]) if p["net"] else ""
        d=p["drill"]
        if p["npth"]:
            sz=.65 if p["name"] in("N1","N2") else d
            o.append(' (pad "" np_thru_hole circle %s (size %s %s) (drill %s) (layers "*.Cu" "*.Mask"))'%(at,sz,sz,sz))
        elif d:
            shape="oval" if abs(p["w"]-p["h"])>1e-6 else ("rect" if p["name"]=="1" else "circle")
            dr="oval %s %s"%d if isinstance(d,tuple) else str(d)
            o.append(' (pad "%s" thru_hole %s %s (size %s %s) (drill %s) (layers "*.Cu" "*.Mask")%s)'%(p["name"],shape,at,p["w"],p["h"],dr,net))
        else:
            o.append(' (pad "%s" smd rect %s (size %s %s) (layers "F.Cu" %s"F.Mask")%s)'%(p["name"],at,p["w"],p["h"],'"F.Paste" ' if c["asm"] else "",net))
    o.append(')')
L={0:"F.Cu",1:"B.Cu"}
for n,l,x1,y1,x2,y2,w in tracks: o.append('(segment (start %s %s) (end %s %s) (width %s) (layer "%s") (net %d))'%(x1,Y(y1),x2,Y(y2),w,L[l],NID[n]))
for n,x,y,d,dr in sorted({(n,round(x,3),round(y,3),d,dr) for n,x,y,d,dr in vias}): o.append('(via (at %s %s) (size %s) (drill %s) (layers "F.Cu" "B.Cu") (net %d))'%(x,Y(y),d,dr,NID[n]))
def pts(r): a,b,c,d=r; return " ".join("(xy %s %s)"%(x,Y(y)) for x,y in((a,b),(c,b),(c,d),(a,d)))
def zone(n,layer,r,pr):
    o.append('(zone (net %d) (net_name "%s") (layer "%s") (hatch edge 0.5) (priority %d) (connect_pads yes (clearance 0.13)) (min_thickness 0.1) (fill yes (thermal_gap 0.2) (thermal_bridge_width 0.35)) (polygon (pts %s)))'%(NID[n],n,layer,pr,pts(r)))
for n,*r in POUR: zone(n,"F.Cu",r,2)
zone("GND","In1.Cu",(.4,.4,W-.4,H-.4),0)
for n,R in PLANE.items():
    for r in R: zone(n,"In2.Cu",(max(r[0],.4),max(r[1],.4),min(r[2],W-.4),min(r[3],H-.4)),1)
o.append('(zone (net 0) (net_name "") (layers "F.Cu" "In1.Cu" "In2.Cu" "B.Cu") (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25) (keepout (tracks not_allowed) (vias not_allowed) (pads allowed) (copperpour not_allowed) (footprints allowed)) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts %s)))'%pts(KEEPOUT))
def line(a,b,lay,w): o.append('(gr_line (start %.4f %.4f) (end %.4f %.4f) (layer "%s") (width %s))'%(a[0],Y(a[1]),b[0],Y(b[1]),lay,w))
for a,b in zip(outline,outline[1:]+outline[:1]): line(a,b,"Edge.Cuts",.1)
for s,lay in((0,"F.SilkS"),(1,"B.SilkS")):
    for p in silk[s]:
        for a,b in zip(p,p[1:]): line(a,b,lay,.14)
o.append(')')
open("out/extra/accretion_v3.kicad_pcb","w").write("\n".join(o)+"\n")
PW_,PH_=210,297
with PdfPages("out/extra/cetak_1banding1.pdf") as pdf:
    for side,title in((0,"DEPAN (sisi layar)"),(1,"BELAKANG (Luckfox + ESP32-CAM)")):
        fig=plt.figure(figsize=(PW_/25.4,PH_/25.4)); ax=fig.add_axes([0,0,1,1]); ax.set_xlim(0,PW_); ax.set_ylim(0,PH_); ax.axis("off")
        ox,oy=(PW_-W)/2,140
        X=lambda x:ox+(x if side==0 else W-x); Yy=lambda y:oy+y
        ax.plot([X(x) for x,y in outline+outline[:1]],[Yy(y) for x,y in outline+outline[:1]],"k",lw=.6)
        for c in C:
            for p in c["pads"]:
                if side==1 and not p["drill"]: continue
                if p["drill"]:
                    r=(p["w"] if not p["npth"] else (3.2 if c["ref"][0]=="H" else .65))/2
                    ax.add_patch(Circle((X(p["x"]),Yy(p["y"])),r,fill=False,lw=.4))
                    ax.plot(X(p["x"]),Yy(p["y"]),"k.",ms=1)
                else: ax.add_patch(Rectangle((X(p["x"])-p["w"]/2,Yy(p["y"])-p["h"]/2),p["w"],p["h"],color="0.55",lw=0))
            if c["body"] and c["side"]==("T" if side==0 else "B"):
                bw,bh=c["body"]; ax.add_patch(Rectangle((X(c["x"])-bw/2,Yy(c["y"])-bh/2),bw,bh,fill=False,lw=.4,ls="--"))
        for p in silk[side]: ax.plot([X(x) for x,y in p],[Yy(y) for x,y in p],"k",lw=.25)
        ax.text(PW_/2,oy+H+12,"Accretion v3 rev B - "+title,ha="center",fontsize=12)
        ax.text(PW_/2,oy+H+6,"Cetak 100% / Actual size. JANGAN 'fit to page'.",ha="center",fontsize=9)
        x0=PW_/2-25; ax.plot([x0,x0+50],[95,95],"k",lw=1)
        for x in(x0,x0+50): ax.plot([x,x],[92,98],"k",lw=1)
        ax.text(PW_/2,86,"garis ini harus tepat 50 mm (ukur dulu)",ha="center",fontsize=9)
        ax.text(PW_/2,78,"ukuran papan 55,5 x 98 mm",ha="center",fontsize=9)
        pdf.savefig(fig); plt.close(fig)
def fmt(net,skip): return ", ".join("%s.%s"%(p["ref"],p["name"]) for p in nets.get(net,[]) if p["ref"]!=skip) or "-"
def rows(ref):
    c=[c for c in C if c["ref"]==ref][0]
    return ["| %s | %s | %s |"%(p["name"],p["net"],"bidang ground" if p["net"]=="GND" else "rail 3V3" if p["net"]=="3V3" else fmt(p["net"],ref)) for p in c["pads"] if p["net"]]
s=["# Tabel koneksi (dibuat otomatis dari desain)"]
for ref,title in(("U1","ESP32-S3"),("J2","Header layar"),("J3","Luckfox Pico Mini B"),("J4","ESP32-CAM"),("J11","Mikrofon INMP441"),("J10","Pad flash ESP32-CAM")):
    s+=["","## %s (%s)"%(title,ref),"","| Pin | Net | Tersambung ke |","|---|---|---|"]+rows(ref)
open("out/extra/KONEKSI.md","w").write("\n".join(s)+"\n")
