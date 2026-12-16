#!/usr/bin/env python3
"""Render tile peta offline (RGB565 big-endian 256x256) dari data OpenStreetMap (ODbL).
  python make_tiles.py                 # Payakumbuh, zoom 13-16, hasil di ./maps
Salin folder maps ke kartu SD: accretion/maps"""
import argparse, http.client, json, math, os, sys, time, urllib.request, urllib.parse
from PIL import Image, ImageDraw, ImageFont

ROAD = {"motorway":("#e8743b",5),"trunk":("#f08a4b",5),"primary":("#f5a623",4),"secondary":("#f7d154",3),
        "tertiary":("#ffffff",3),"residential":("#ffffff",2),"unclassified":("#ffffff",2),
        "service":("#ffffff",1),"living_street":("#ffffff",2),"track":("#b9a98c",1),"path":("#c8b8a0",1),"footway":("#c8b8a0",1)}

SERVERS = ["https://overpass-api.de/api/interpreter",
           "https://overpass.private.coffee/api/interpreter",
           "https://maps.mail.ru/osm/tools/overpass/api/interpreter"]

def fetch(bb):
    q = ('[out:json][timeout:180];(way["highway"]({b});way["waterway"]({b});way["natural"="water"]({b});'
         'way["landuse"~"forest|grass|farmland|meadow"]({b});node["place"]({b}););out geom;').format(b=",".join(map(str, bb)))
    body = urllib.parse.urlencode({"data": q}).encode()
    for attempt in range(3):
        for url in SERVERS:
            print("ambil data dari", url.split("/")[2], "...", flush=True)
            try:
                req = urllib.request.Request(url, data=body, headers={"User-Agent": "accretion-offline-map/1"})
                with urllib.request.urlopen(req, timeout=240) as r: data = json.load(r)
                if data.get("elements") and "remark" not in data: return data
                print("  jawaban kosong/tidak lengkap")
            except (OSError, ValueError, http.client.HTTPException) as e: print("  gagal:", e)
        time.sleep(30 * (attempt + 1))
    sys.exit("semua server sibuk, coba lagi nanti")

def world(lat, lon, z):
    n = 256 * 2**z
    return ((lon + 180) / 360 * n, (1 - math.asinh(math.tan(math.radians(lat))) / math.pi) / 2 * n)

def render(data, bb, z, out):
    s, w, n, e = bb
    x0, y0 = world(n, w, z); x1, y1 = world(s, e, z)
    tx0, ty0, tx1, ty1 = int(x0//256), int(y0//256), int(x1//256), int(y1//256)
    ox, oy = tx0*256, ty0*256
    im = Image.new("RGB", ((tx1-tx0+1)*256, (ty1-ty0+1)*256), "#e9e5dc"); d = ImageDraw.Draw(im)
    def pts(el):
        return [(px-ox, py-oy) for px, py in (world(p["lat"], p["lon"], z) for p in el.get("geometry", []))]
    els = data["elements"]; scale = 2**(z-15)
    for el in els:
        t = el.get("tags", {}); p = pts(el)
        if len(p) > 2 and (t.get("natural") == "water" or "landuse" in t):
            d.polygon(p, fill="#9cc7e8" if t.get("natural") == "water" else "#cfe3bd")
    for el in els:
        if "waterway" in el.get("tags", {}) and len(pts(el)) > 1: d.line(pts(el), fill="#8bbbe2", width=max(1, round(3*scale)), joint="curve")
    for hw, (col, wd) in reversed(list(ROAD.items())):
        for el in els:
            if el.get("tags", {}).get("highway", "").replace("_link", "") == hw and len(pts(el)) > 1:
                width = max(1, round(wd*scale*1.6))
                if col == "#ffffff": d.line(pts(el), fill="#c4bfb4", width=width+2, joint="curve")
                d.line(pts(el), fill=col, width=width, joint="curve")
    font = ImageFont.load_default(); used = []
    def label(x, y, name):
        box = d.textbbox((x, y), name, font=font, anchor="la")
        if any(not (box[2] < b[0]-30 or box[0] > b[2]+30 or box[3] < b[1]-20 or box[1] > b[3]+20) for b in used): return
        used.append(box); d.rectangle(box, fill="#f7f5f0"); d.text((x, y), name, fill="#222222", font=font)
    for el in els:
        name = el.get("tags", {}).get("name", "").encode("ascii", "ignore").decode()
        if not name: continue
        if el["type"] == "node":
            px, py = world(el["lat"], el["lon"], z); label(px-ox, py-oy, name)
        elif z >= 15 and "highway" in el.get("tags", {}) and el.get("geometry"):
            p = pts(el); label(*p[len(p)//2], name)
    count = 0
    for tx in range(tx0, tx1+1):
        os.makedirs(f"{out}/{z}/{tx}", exist_ok=True)
        for ty in range(ty0, ty1+1):
            raw = im.crop(((tx-tx0)*256, (ty-ty0)*256, (tx-tx0+1)*256, (ty-ty0+1)*256)).tobytes()
            b = bytearray(131072)
            for i in range(65536):
                r, g, bl = raw[i*3], raw[i*3+1], raw[i*3+2]
                v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (bl >> 3)
                b[i*2], b[i*2+1] = v >> 8, v & 255
            open(f"{out}/{z}/{tx}/{ty}.565", "wb").write(b); count += 1
    print(f"zoom {z}: {count} tile")

if __name__ == "__main__":
    a = argparse.ArgumentParser()
    a.add_argument("--bbox", default="-0.28,100.58,-0.17,100.69", help="selatan,barat,utara,timur")
    a.add_argument("--center", default="-0.2250,100.6310")
    a.add_argument("--zoom", default="13,14,15,16"); a.add_argument("--out", default="maps"); a.add_argument("--json")
    o = a.parse_args(); bb = [float(v) for v in o.bbox.split(",")]
    data = json.load(open(o.json)) if o.json else fetch(bb)
    if not data.get("elements"): sys.exit("data OSM kosong, coba lagi nanti")
    os.makedirs(o.out, exist_ok=True)
    for z in map(int, o.zoom.split(",")): render(data, bb, z, o.out)
    open(f"{o.out}/center.txt", "w").write(o.center.replace(",", " ") + "\n")
