import pickle,math
from PIL import Image,ImageDraw,ImageFont
exec(open("common.py").read())
tr,v,_=pickle.load(open("routed.pkl","rb")); silk,outline=pickle.load(open("silk.pkl","rb"))
S=16
def side(sd):
    im=Image.new("RGB",(int(W*S)+1,int(H*S)+1),(40,40,40)); d=ImageDraw.Draw(im)
    X=lambda x:(x if sd==0 else W-x)*S
    Y=lambda y:(H-y)*S
    def R_(r,c): d.rectangle([min(X(r[0]),X(r[2])),Y(r[3]),max(X(r[0]),X(r[2])),Y(r[1])],fill=c)
    d.polygon([(X(x),Y(y)) for x,y in outline],fill=(18,22,26))
    cu=(52,70,82)
    if sd==0:
        for n,*r in POUR: R_(r,cu)
    for n,l,x1,y1,x2,y2,w in tr:
        if l==sd: d.line([X(x1),Y(y1),X(x2),Y(y2)],fill=cu,width=max(1,int(w*S)))
    for n,x,y,dd,dr in v: d.ellipse([X(x)-.3*S,Y(y)-.3*S,X(x)+.3*S,Y(y)+.3*S],fill=cu)
    for p in allpads:
        if sd==0 or p["drill"]:
            if p["drill"] and abs(p["w"]-p["h"])<.01: d.ellipse([X(p["x"])-p["w"]/2*S,Y(p["y"])-p["h"]/2*S,X(p["x"])+p["w"]/2*S,Y(p["y"])+p["h"]/2*S],fill=(212,175,90))
            else: R_(rect(p),(212,175,90))
            if p["drill"]:
                dr=p["drill"] if not isinstance(p["drill"],tuple) else p["drill"][0]
                d.ellipse([X(p["x"])-dr/2*S,Y(p["y"])-dr/2*S,X(p["x"])+dr/2*S,Y(p["y"])+dr/2*S],fill=(0,0,0))
    for q in silk[sd]: d.line([(X(x),Y(y)) for x,y in q],fill=(240,240,240),width=2)
    for c in C:
        if c["side"]==("T" if sd==0 else "B") and c["body"]:
            bw,bh=c["body"]; a,b=X(c["x"]-bw/2),X(c["x"]+bw/2)
            d.rectangle([min(a,b),Y(c["y"]+bh/2),max(a,b),Y(c["y"]-bh/2)],outline=(120,200,160) if sd==0 else (240,160,60),width=2)
    return im
a,b=side(0),side(1)
can=Image.new("RGB",(a.width*2+60,a.height+70),(245,245,245))
can.paste(a,(20,50));can.paste(b,(a.width+40,50))
d=ImageDraw.Draw(can);f=ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",28)
d.text((20,10),"DEPAN (menghadap layar)",font=f,fill=(0,0,0));d.text((a.width+40,10),"BELAKANG (Luckfox + CAM)",font=f,fill=(0,0,0))
can.save("out/preview.png")
