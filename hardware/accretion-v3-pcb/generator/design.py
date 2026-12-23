W,H=55.5,98.0
C=[]   # components
def add(ref,val,fp,x,y,pads,nets,rot=0,lcsc="",mpn="",asm=True,side="T",body=None):
    P=[]
    for p in pads:
        n,px,py,w,h=p[:5]; drill=p[5] if len(p)>5 else 0
        for _ in range((rot//90)%4):
            px,py,w,h=-py,px,h,w
            if isinstance(drill,tuple): drill=(drill[1],drill[0])
        P.append(dict(ref=ref,name=n,x=round(x+px,3),y=round(y+py,3),w=w,h=h,drill=drill,net=nets.get(n)))
    if body and rot%180: body=(body[1],body[0])
    C.append(dict(ref=ref,val=val,fp=fp,x=x,y=y,rot=rot,pads=P,lcsc=lcsc,mpn=mpn or val,asm=asm,side=side,body=body))
def two(dx,w,h): return [("1",-dx,0,w,h),("2",dx,0,w,h)]
def R(ref,val,x,y,a,b,rot=0): add(ref,val,"R0603",x,y,two(.8,.9,.95),{"1":a,"2":b},rot,body=(1.6,.8))
def Cap(ref,val,x,y,a,b="GND",rot=0,size="0603"):
    d={"0603":(.8,.9,.95,(1.6,.8)),"0805":(.95,1.0,1.4,(2,1.25)),"1206":(1.5,1.2,1.8,(3.2,1.6))}[size]
    add(ref,val,"C"+size,x,y,two(d[0],d[1],d[2]),{"1":a,"2":b},rot,body=d[3])
def sot23(ref,val,x,y,g,s,d,**k): add(ref,val,"SOT-23",x,y,[("1",-1,.95,1.2,.7),("2",-1,-.95,1.2,.7),("3",1,0,1.2,.7)],{"1":g,"2":s,"3":d},body=(1.3,2.9),**k)
def hdr(ref,val,x,y,dx,dy,names,nets,side="T",drill=1.0,dia=1.7,**k):
    add(ref,val,"HDR-1x%d-2.54"%len(names),x,y,[(str(i+1),i*dx,i*dy,dia,dia,drill) for i in range(len(names))],{str(i+1):n for i,n in enumerate(nets)},side=side,asm=False,**k)
    C[-1]["labels"]=names

# ---- display header (module MSP3526), pin1 at right in top view
hdr("J2","LCD 14p (pin male/female 2.54)",44.26,96,-2.54,0,
 ["VCC","GND","CS","RST","DC","MOSI","SCK","LED","MISO","TSCL","TRST","TSDA","TINT","SDCS"],
 ["5V","GND","LCD_CS","LCD_RST","LCD_DC","LCD_MOSI","LCD_SCK","LCD_BL","LCD_MISO","T_SCL","T_RST","T_SDA",None,None])
for i,(x,y) in enumerate([(3,3),(52.5,3),(3,95),(52.5,95)]):
    add("H%d"%(i+1),"M3 hole","MountingHole",x,y,[("1",0,0,3.2,3.2,3.2)],{},asm=False); C[-1]["npth"]=True
# ---- ESP32-S3-WROOM-1
pm=["GND","3V3","EN","SNS_SCL","SNS_SDA","T_SDA","T_SCL","SPK_DIN","SPK_BCLK","SPK_LRC","VIB","HS_S3","USB_DN","USB_DP",
 "LFX_EN","MIC_WS","CS_S3","LCD_CS","LCD_MOSI","LCD_SCK","LCD_MISO","LCD_RST","LCD_BL","MIC_SCK","NPX","MIC_SD","BOOT",
 None,None,None,"MOSI_S3","CLK_S3","MISO_S3","CAM_RXD","CAM_TXD","VOLM_IO","VOLP_IO","LCD_DC","PWR_KEY","GND"]
w=[]
for i in range(14): w.append((str(i+1),-8.75,5.26-1.27*i,1.5,.9))
for i in range(12): w.append((str(15+i),-6.985+1.27*i,-12.5,.9,1.5))
for i in range(14): w.append((str(27+i),8.75,-11.25+1.27*i,1.5,.9))
w.append(("41",-1.5,-2.46,3.9,3.9))
n={str(i+1):v for i,v in enumerate(pm)}; n["41"]="GND"
add("U1","ESP32-S3-WROOM-1-N16R8","ESP32-S3-WROOM-1",12.75,70,w,n,90,lcsc="C2913202",body=(18,25.5))
Cap("C10","10uF",9,58.5,"3V3"); Cap("C11","100nF",12,58.5,"3V3")
R("R10","10k",15,58.5,"3V3","EN"); Cap("C12","1uF",18,58.5,"EN")
hdr("J9","RESET/BOOT pads",9,82,2.54,0,["EN","GND","BOOT"],["EN","GND","BOOT"])
# ---- Luckfox Pico Mini B (mounted on BOTTOM), USB toward x=55.5
LX,LY=41.4,65.0
ln={1:"LFX_5V",2:"GND",6:"CS_LFX",7:"CLK_LFX",8:"MOSI_LFX",9:"MISO_LFX",16:"HS_LFX",21:"GND"}
lp=[]
for i in range(1,23):
    x0,y0=(-8.89,12.7-2.54*(i-1)) if i<=11 else (8.89,-12.7+2.54*(i-12))
    lp.append((str(i),y0,x0,1.6,1.6,1.0))
add("J3","Luckfox Pico Mini B (header 2x11)","LUCKFOX-PICO-MINI",LX,LY,lp,{str(k):v for k,v in ln.items()},asm=False,side="B",body=(28.14,21))
for k,(a,b) in enumerate([("CS_S3","CS_LFX"),("CLK_S3","CLK_LFX"),("MOSI_S3","MOSI_LFX"),("MISO_S3","MISO_LFX"),("HS_S3","HS_LFX")]):
    R("R%d"%(20+k),"33R",29.5+3*k if k<4 else 37.5,61 if k<4 else 70,a,b,90)
# ---- ESP32-CAM (BOTTOM), rows 22.86
CX,CY=15.5,30.0
cp=[]
for i in range(8): cp.append((str(i+1),11.43,8.89-2.54*i,1.7,1.7,1.0))
for i in range(8): cp.append((str(9+i),-11.43,8.89-2.54*i,1.7,1.7,1.0))
add("J4","ESP32-CAM AI-Thinker (header 2x8)","ESP32-CAM",CX,CY,cp,{"1":"5V","2":"GND","4":"CAM_RXD","6":"CAM_TXD","11":"CAM_IO0","12":"GND","14":"CAM_U0R","15":"CAM_U0T","16":"GND"},asm=False,side="B",body=(27,40.5))
hdr("J10","CAM flash pads",11,13,2.54,0,["U0T","U0R","IO0","GND"],["CAM_U0T","CAM_U0R","CAM_IO0","GND"])
# ---- USB-C (HRO TYPE-C-31-M-12)
u=[]
for nm,x,wd in [("A1",-3.25,.6),("A4",-2.45,.6),("B8",-1.75,.3),("A5",-1.25,.3),("B7",-.75,.3),("A6",-.25,.3),("A7",.25,.3),("B6",.75,.3),("A8",1.25,.3),("B5",1.75,.3),("B4",2.45,.6),("B1",3.25,.6)]:
    u.append((nm,x,4.045,wd,1.45))
u+=[("S1",-4.32,3.13,1.0,2.1,(.6,1.7)),("S2",4.32,3.13,1.0,2.1,(.6,1.7)),("S3",-4.32,-1.05,1.0,1.6,(.6,1.2)),("S4",4.32,-1.05,1.0,1.6,(.6,1.2)),
    ("N1",-2.89,2.6,.65,.65,.65),("N2",2.89,2.6,.65,.65,.65)]
add("J1","TYPE-C-31-M-12","USB-C-HRO-31-M-12",40,3.65,u,{"A1":"GND","B1":"GND","A4":"VBUS","B4":"VBUS","A5":"CC1","B5":"CC2","A6":"USB_DP","B6":"USB_DP","A7":"USB_DN","B7":"USB_DN","S1":"GND","S2":"GND","S3":"GND","S4":"GND"},lcsc="C165948",body=(8.94,7.3))
R("R1","5.1k",34.5,9,"CC1","GND",90); R("R2","5.1k",47,9,"CC2","GND",90)
add("U5","USBLC6-2SC6","SOT-23-6",39,12.5,[(str(i+1),x,y,.6,1.1) for i,(x,y) in enumerate([(-.95,-1.3),(0,-1.3),(.95,-1.3),(.95,1.3),(0,1.3),(-.95,1.3)])],
 {"1":"USB_DN","2":"GND","3":"USB_DP","4":"USB_DP","5":"VBUS","6":"USB_DN"},lcsc="C7519",body=(2.9,1.6))
add("D1","SMF5.0A","SOD-123FL",45,13.5,two(1.6,1.2,1.3),{"1":"VBUS","2":"GND"},body=(2.8,1.8))
# ---- charger BQ25892
def qfn(n,pitch,r,pl,pw,ep):
    side=n//4; out=[]; off=(side-1)*pitch/2
    for i in range(side): out.append((str(1+i),-r,off-i*pitch,pl,pw))
    for i in range(side): out.append((str(1+side+i),-off+i*pitch,-r,pw,pl))
    for i in range(side): out.append((str(1+2*side+i),r,-off+i*pitch,pl,pw))
    for i in range(side): out.append((str(1+3*side+i),off-i*pitch,r,pw,pl))
    out.append(("EP",0,0,ep,ep)); return out
b={1:"VBUS",2:"PSEL",4:"STAT",5:"SNS_SCL",6:"SNS_SDA",7:"CHG_INT",8:"GND",9:"GND",10:"ILIM",11:"TS",12:"QON",13:"BATS",14:"BATS",15:"SYS",16:"SYS",17:"GND",18:"GND",19:"SW1",20:"SW1",21:"BTST",22:"REGN",23:"PMID"}
bn={str(k):v for k,v in b.items()}; bn["EP"]="GND"
add("U2","BQ25892RTWR","WQFN-24-4x4-EP2.6",40,22,qfn(24,.5,1.95,.75,.27,2.6),bn,90,body=(4,4))
add("L1","1uH >=6A shielded 7x7","IND-7x7",33.5,25.25,[("1",0,-2.8,3.0,2.2),("2",0,2.8,3.0,2.2)],{"1":"SW1","2":"SYS"},body=(7,7))
Cap("C1","1uF 25V",38.5,17.75,"VBUS")
Cap("C2","10uF 25V",35,19.5,"PMID",size="0805",rot=180); Cap("C3","10uF 25V",35,17,"PMID",size="0805",rot=180)
Cap("C4","47nF",35.5,31,"BTST","SW1"); Cap("C5","4.7uF 10V",31,19.5,"REGN",rot=90,size="0805")
Cap("C6","10uF",36,32.75,"SYS",size="0805"); Cap("C7","10uF",40,32.75,"SYS",size="0805"); Cap("C8","10uF",43.5,30.5,"BATS",size="0805")
R("R3","120R",45.5,21,"ILIM","GND"); R("R4","5.23k",45.5,23,"REGN","TS"); R("R5","30.1k",49,21,"TS","GND"); R("R6","10k NTC/TH",49,23,"TS","GND")
R("R7","10k",45.5,19,"CHG_INT","3V3"); R("R8","0R",36,14.5,"PSEL","GND")
add("LED1","LED merah 0603","LED0603",53,11,two(.8,.9,.95),{"1":"STAT","2":"LEDA"},90,body=(1.6,.8))
R("R9","2.2k",50.5,11,"LEDA","SYS",90)
# shunt + battery
add("RS1","10mR 1% 2W 2512","R2512",47,27,two(2.9,1.8,3.3),{"1":"BATS","2":"BATP"},body=(6.35,3.2))
add("J5","BAT+ (LiPo 1S, ada proteksi)","SOLDERPAD",50.5,34,[("1",0,0,3.2,4)],{"1":"BATP"},asm=False)
add("J6","BAT-","SOLDERPAD",50.5,39.75,[("1",0,0,3.2,4)],{"1":"GND"},asm=False)
add("U7","INA219AIDCNR","SOT-23-8",45,35,[(str(i+1),x,y,1.0,.4) for i,(x,y) in enumerate([(-1.3,.975),(-1.3,.325),(-1.3,-.325),(-1.3,-.975),(1.3,-.975),(1.3,-.325),(1.3,.325),(1.3,.975)])],
 {"1":"BATP","2":"BATS","3":"GND","4":"3V3","5":"SNS_SCL","6":"SNS_SDA","7":"GND","8":"GND"},body=(1.6,2.9))
Cap("C9","100nF",41.5,35,"3V3",rot=90)
# ---- boost XR2981
so=[(str(i+1),-2.7,1.905-1.27*i,1.55,.6) for i in range(4)]+[(str(5+i),2.7,-1.905+1.27*i,1.55,.6) for i in range(4)]+[("EP",0,0,2.4,3.3)]
add("U3","XR2981","SOP-8-EP",40,40,so,{"1":"SW2","2":"SW2","3":"SYS","4":"SYS","5":"SYS","6":"FB","7":"GND","8":"GND","EP":"GND"},body=(4,4.9))
add("L2","2.2uH >=10A shielded 7x7","IND-7x7",32.5,44.75,[("1",0,-2.8,3.0,2.2),("2",0,2.8,3.0,2.2)],{"1":"SW2","2":"SYS"},body=(7,7))
add("D2","SS54 (schottky 5A)","SMA",41,45.5,two(2.0,2.5,1.8),{"1":"SW2","2":"5V"},body=(4.4,2.6))
for r,x in (("C20",46),("C21",49),("C22",52)): Cap(r,"22uF 10V",x,45.5,"5V",rot=270,size="1206")
Cap("C23","22uF 10V",33,37.5,"SYS",size="1206"); Cap("C24","1uF",33,35,"SYS")
R("R11","30.9k 1%",47.75,40.5,"5V","FB",90); R("R12","10k 1%",47.75,37.75,"FB","GND",90)
add("C25","220uF 10V SMD (polymer/elco 6.3mm)","CP-6.3",20,49,[("1",-2.7,0,3.2,1.6),("2",2.7,0,3.2,1.6)],{"1":"5V","2":"GND"},body=(6.6,6.6))
# ---- LDO 3V3
add("U4","TLV75733PDBVR","SOT-23-5",31,53,[("1",-.95,-1.3,.6,1.1),("2",0,-1.3,.6,1.1),("3",.95,-1.3,.6,1.1),("4",.95,1.3,.6,1.1),("5",-.95,1.3,.6,1.1)],
 {"1":"SYS","2":"GND","3":"SYS","5":"3V3"},body=(2.9,1.6))
Cap("C26","10uF",34.5,52,"SYS",rot=90,size="0805"); Cap("C27","22uF",27.5,53,"3V3",rot=90,size="0805")
# ---- Luckfox power switch
sot23("Q1","AO3401A",50,52,"LFX_PG","5V","LFX_5V",lcsc="C15127")
R("R13","100k",45.5,52,"5V","LFX_PG",90); Cap("C28","100nF",47.25,52,"5V","LFX_PG",rot=90)
R("R14","10k",40,52,"LFX_PG","LFX_PD",90)
sot23("Q2","2N7002",42.75,52,"LFX_EN","GND","LFX_PD",lcsc="C8545")
R("R15","100k",40,54.25,"3V3","LFX_EN"); Cap("C29","22uF",49,58.5,"LFX_5V",size="0805")
# ---- audio MAX98357A
m={1:"SPK_DIN",3:"GND",4:"AMP_SD",7:"5V",8:"5V",9:"SPK_P",10:"SPK_N",11:"GND",14:"SPK_LRC",15:"GND",16:"SPK_BCLK"}
mn={str(k):v for k,v in m.items()}; mn["EP"]="GND"
add("U6","MAX98357AETE+T","TQFN-16-3x3-EP",11,48,qfn(16,.5,1.45,.75,.28,1.6),mn,body=(3,3))
Cap("C30","10uF",11,52,"5V",size="0805"); Cap("C31","100nF",14,52,"5V"); R("R16","1M",7.5,52,"5V","AMP_SD")
hdr("J7","Speaker 4-8R",5,44.5,0,2.54,["SP+","SP-"],["SPK_P","SPK_N"])
# ---- neopixel
add("D3","1N4148W","SOD-123",24,43,two(1.65,.9,1.2),{"1":"NPX_V","2":"5V"},body=(2.7,1.6))
add("LED2","WS2812B 5050","LED5050",23,55.0,[("1",-2.45,1.65,1.5,.9),("2",-2.45,-1.65,1.5,.9),("3",2.45,-1.65,1.5,.9),("4",2.45,1.65,1.5,.9)],{"1":"NPX_V","3":"GND","4":"NPX"},body=(5,5))
Cap("C32","100nF",15.5,55.5,"NPX_V")
# ---- vibration
sot23("Q3","AO3400A",19,6,"VIB_G","GND","VIB_D",lcsc="C20917")
R("R17","100R",15.5,7,"VIB","VIB_G"); R("R18","100k",15.5,4.5,"VIB_G","GND")
add("D4","1N4148W","SOD-123",24,8.5,two(1.65,.9,1.2),{"1":"VIB_D","2":"3V3"},body=(2.7,1.6))
hdr("J8","Motor getar",23,4,2.54,0,["M+","M-"],["3V3","VIB_D"])
# ---- microphone module header
hdr("J11","INMP441 modul",9,18.5,2.54,0,["3V3","GND","SD","WS","SCK","L/R"],["3V3","GND","MIC_SD","MIC_WS","MIC_SCK","GND"])
# ---- IMU
im=[]
for i in range(4): im.append((str(1+i),-1.1625,.75-.5*i,.6,.27))
for i in range(3): im.append((str(5+i),-.5+.5*i,-.9125,.27,.6))
for i in range(4): im.append((str(8+i),1.1625,-.75+.5*i,.6,.27))
for i in range(3): im.append((str(12+i),.5-.5*i,.9125,.27,.6))
add("U8","LSM6DS3TR-C","LGA-14-2.5x3",17,87,im,{"1":"GND","2":"GND","3":"GND","5":"3V3","6":"GND","7":"GND","8":"3V3","12":"3V3","13":"SNS_SCL","14":"SNS_SDA"},body=(3,2.5))
Cap("C33","100nF",21,87,"3V3",rot=90); Cap("C34","100nF",13,87,"3V3",rot=90)
for k,(nm,net) in enumerate([("R30","SNS_SDA"),("R31","SNS_SCL"),("R32","T_SDA"),("R33","T_SCL")]): R(nm,"4.7k",25+3*k,88,"3V3",net,90)
R("R34","10k",37,88,"3V3","T_RST",90)
# ---- buttons (side actuated, right edge)
def side_sw(ref,val,y,net):
    add(ref,val,"SW-SIDE-SMD",54.25,y,[("1",-.6,2.25,1.6,1.2),("2",-.6,-2.25,1.6,1.2)],{"1":net,"2":"GND"},body=(3.5,6))
side_sw("SW1","Tombol POWER (side)",51.4,"PWR_BTN"); side_sw("SW2","Tombol VOL+ (side)",79.5,"VOLP"); side_sw("SW3","Tombol VOL- (side)",69.5,"VOLM")
add("D5","BAT54C","SOT-23",47,83,[("1",-1,.95,1.2,.7),("2",-1,-.95,1.2,.7),("3",1,0,1.2,.7)],{"1":"PWR_KEY","2":"QON","3":"PWR_BTN"},lcsc="C37704",body=(1.3,2.9))
R("R35","10k",43,84,"3V3","PWR_KEY",90); R("R36","1k",43,79,"VOLP","VOLP_IO"); R("R37","1k",43,70,"VOLM","VOLM_IO")
R("R38","10k",47,79,"3V3","VOLP"); R("R39","10k",47,70,"3V3","VOLM")
hdr("J12","Tombol luar (opsional)",41,89,2.54,0,["PWR","V+","V-","GND"],["PWR_BTN","VOLP","VOLM","GND"])

# ---- manual power copper (top layer) : (net,x1,y1,x2,y2)
POUR=[
 ("BATS",42.2,28.0,43.0,30.3),("GND",38.55,23.7,39.35,25.2),
 ("SW1",33.5,22.625,38.2,23.375),("SW1",32.0,21.4,35.0,23.375),
 ("SYS",39.625,23.7,40.375,27.5),("SYS",32.0,26.8,40.375,29.2),
 ("BATS",40.625,23.7,41.375,26.0),("BATS",40.625,25.4,45.0,28.3),
 ("BATP",48.9,26.0,52.0,36.0),
 ("SW2",31.0,40.35,37.9,42.25),("SW2",35.8,41.5,38.6,46.4),("SW2",38.4,44.4,40.2,46.4),
 ("GND",46.1,35.15,47.6,36.15),
 ("5V",41.9,44.6,44.0,48.6),("5V",41.9,46.2,52.6,48.6),
 ("SYS",30.0,46.6,38.2,50.0),("SYS",30.0,49.8,30.35,51.7),
 ("PMID",35.6,21.1,38.2,21.3),("PMID",35.6,16.6,36.7,21.38),
 ("VBUS",37.3,16.2,38.6,18.2),("VBUS",38.45,16.2,38.70,20.2),("VBUS",38.5,16.2,40.0,17.1),
 ("VBUS",37.25,8.2,37.85,10.45),("VBUS",42.15,8.2,42.75,10.9),
 ("3V3",29.65,54.3,30.3,59.3),
]
# L3 power planes
PLANE={"VBUS":[(35.8,8.5,45.5,18)],
       "5V":[(0.5,40,27.5,55.5),(40.5,43,55,55.5),(0.5,55.5,55,57.9)],
       "SYS":[(28,26.5,40,55)],
       "3V3":[(7,58.3,55,97.5),(0.5,80,7,97.5)]}
KEEPOUT=(0,60.5,6.6,79.5)   # antena WROOM: tanpa tembaga semua layer

FT={"BTST":[(38.05,22.3,35.9,22.3),(35.9,22.3,35.55,22.1)],"REGN":[(38.05,21.75,36.9,21.75)]}
FTV={"BTST":(35.55,22.1),"REGN":(36.9,21.75)}
