import heapq,math,pickle,sys,random
import numpy as np
from design import *
G=0.25; NX=int(round(W/G))+1; NY=int(round(H/G))+1
CLR=0.15; VD,VDR=0.6,0.3
PW={"VBUS":1.0,"5V":0.6,"3V3":0.5,"SYS":0.5,"LFX_5V":0.6,"SPK_P":0.6,"SPK_N":0.6,"VIB_D":0.4,"PMID":0.8,"SYS":0.6,"GND":0.3}
allpads=[p for c in C for p in c["pads"]]
for c in C:
    for p in c["pads"]: p["npth"]=c.get("npth",False) or p["name"] in("N1","N2")
def th(p): return p["drill"]!=0
def layers(p): return (0,1) if th(p) else (0,)
nets={}
for p in allpads:
    if p["net"]: nets.setdefault(p["net"],[]).append(p)
def inrect(x,y,r): return r[0]<=x<=r[2] and r[1]<=y<=r[3]
def rect(p): return (p["x"]-p["w"]/2,p["y"]-p["h"]/2,p["x"]+p["w"]/2,p["y"]+p["h"]/2)
def stamp(a,r,m):
    x1=max(0,int(math.floor((r[0]-m)/G+1e-6))+1); x2=min(NX-1,int(math.ceil((r[2]+m)/G-1e-6))-1)
    y1=max(0,int(math.floor((r[1]-m)/G+1e-6))+1); y2=min(NY-1,int(math.ceil((r[3]+m)/G-1e-6))-1)
    if x2>=x1 and y2>=y1: a[y1:y2+1,x1:x2+1]=True
