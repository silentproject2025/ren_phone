"""server.py -- server app "Tube" untuk Nyx OS (ren_phone). Jalan di Render (Docker, paket Free).

Endpoint (semua kecuali /ping dan / wajib header  X-Token  bila env TOKEN diisi):
  GET /ping                         -> "ytserver-ok"
  GET /s?q=kata&n=10                -> {"items":[{"id","title","ch","dur","views"}]}
  GET /thumb?id=ID&w=84&h=48        -> JPEG baseline
  GET /thumbs?ids=A,B,C&w=&h=       -> per id: 11 byte id + u32 panjang (LE) + JPEG (panjang 0 = gagal)
  GET /av2?id=ID&w=240&h=160&fps=8&q=12&rate=16000&fit=fit|fill&ss=0&sh=240&cid=PERANGKAT
                                    -> aliran paket V/A/H/X/E (lihat core.py)
  GET /au2?id=ID&rate=16000&ss=0&cid=PERANGKAT   -> aliran paket A/H/X/E (musik)
  GET /prefetch2?id=ID&sh=240&a=0   -> 204; menghangatkan cache URL (lagu/video berikutnya)
  GET /status                       -> info versi + sambungan aktif
"""
import functools
import hmac
import io
import os
import re
import threading
import time
import urllib.request
from collections import OrderedDict
from concurrent.futures import ThreadPoolExecutor

import yt_dlp
try:
    from yt_dlp.version import __version__ as YTDLP_VER
except Exception:  # noqa: BLE001
    YTDLP_VER = "?"
from fastapi import Depends, FastAPI, Header, HTTPException
from fastapi.responses import JSONResponse, PlainTextResponse, Response, StreamingResponse
from PIL import Image, ImageOps

import core

TOKEN = os.environ.get("TOKEN", "")
PROXY = os.environ.get("YT_PROXY", "")
COOKIES = os.environ.get("YT_COOKIES", "")          # isi berkas cookies.txt (format Netscape), opsional
COOKIES_PATH = ""
if COOKIES.strip():
    COOKIES_PATH = "/tmp/yt_cookies.txt"
    with open(COOKIES_PATH, "w", encoding="utf-8") as _f:
        _f.write(COOKIES if COOKIES.endswith("\n") else COOKIES + "\n")

ID_RE = re.compile(r"^[A-Za-z0-9_-]{11}$")
CID_RE = re.compile(r"^[A-Za-z0-9]{0,24}$")
ANSI_RE = re.compile(r"\x1b\[[0-9;]*m")
UA = {"User-Agent": "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124 Safari/537.36"}
POOL = ThreadPoolExecutor(max_workers=4)

app = FastAPI(title="ren_phone tube", docs_url=None, redoc_url=None, openapi_url=None)


def auth(x_token: str = Header(default="")):
    if TOKEN and not hmac.compare_digest(x_token, TOKEN):
        raise HTTPException(401, "bad token")


class TTL:
    def __init__(self, cap):
        self.cap, self.d, self.lock = cap, OrderedDict(), threading.Lock()

    def get(self, k):
        with self.lock:
            v = self.d.get(k)
            if v and v[0] > time.time():
                self.d.move_to_end(k)
                return v[1]
            self.d.pop(k, None)
        return None

    def set(self, k, val, ttl):
        with self.lock:
            self.d[k] = (time.time() + ttl, val)
            self.d.move_to_end(k)
            while len(self.d) > self.cap:
                self.d.popitem(last=False)


_search_cache, _res_cache, _thumb_cache = TTL(50), TTL(40), TTL(160)


def clamp(v, lo, hi):
    return max(lo, min(hi, v))


def clean(e):
    return ANSI_RE.sub("", str(e)).strip()[:180]


# ---------------- yt-dlp ----------------
def ydl_opts(**extra):
    o = {"quiet": True, "no_warnings": True, "noplaylist": True, "socket_timeout": 20, "retries": 2,
         "skip_download": True}
    if COOKIES_PATH:
        o["cookiefile"] = COOKIES_PATH
    if PROXY:
        o["proxy"] = PROXY
    o.update(extra)
    return o


def do_search(q, n):
    key = (q.lower(), n)
    hit = _search_cache.get(key)
    if hit is not None:
        return hit
    with yt_dlp.YoutubeDL(ydl_opts(extract_flat=True)) as y:
        info = y.extract_info("ytsearch%d:%s" % (n, q), download=False)
    items = []
    for e in (info or {}).get("entries") or []:
        vid = e.get("id") or ""
        if not ID_RE.match(vid):
            continue
        items.append({"id": vid, "title": e.get("title") or "", "ch": e.get("channel") or e.get("uploader") or "",
                      "dur": int(e.get("duration") or 0), "views": int(e.get("view_count") or 0)})
    _search_cache.set(key, items, 600)
    return items


def resolve(vid, sh, audio_only):
    """URL media langsung (+ header) untuk ffmpeg. Dipilih format TERRINGAN: avc1 <= sh, audio 'worst'."""
    key = (vid, 0 if audio_only else sh)
    hit = _res_cache.get(key)
    if hit:
        return hit
    if audio_only:
        fmt = "ba[abr<=80]/wa/ba/b"
    else:
        fmt = ("bv[height<=%d][vcodec^=avc1]+wa/bv[height<=%d]+wa/b[height<=%d]/w" % (sh, sh, sh))
    try:
        with yt_dlp.YoutubeDL(ydl_opts(format=fmt)) as y:
            info = y.extract_info("https://www.youtube.com/watch?v=" + vid, download=False)
    except Exception as e:  # noqa: BLE001
        raise RuntimeError(clean(e))
    fmts = info.get("requested_formats") or [info]
    inputs = []
    for f in fmts:
        if not f.get("url"):
            continue
        inputs.append({"url": f["url"], "headers": f.get("http_headers") or {},
                       "v": f.get("vcodec") not in (None, "none"), "a": f.get("acodec") not in (None, "none")})
    if not inputs:
        raise RuntimeError("tidak ada format yang bisa diputar")
    res = {"inputs": inputs, "dur": int(info.get("duration") or 0), "title": info.get("title") or ""}
    _res_cache.set(key, res, 3600)
    return res


# ---------------- thumbnail ----------------
def get_thumb(vid, w, h):
    key = (vid, w, h)
    hit = _thumb_cache.get(key)
    if hit is not None:
        return hit
    data = b""
    for name in ("mqdefault", "hqdefault", "default"):
        try:
            req = urllib.request.Request("https://i.ytimg.com/vi/%s/%s.jpg" % (vid, name), headers=UA)
            with urllib.request.urlopen(req, timeout=8) as r:
                data = r.read(400000)
            if data:
                break
        except Exception:  # noqa: BLE001
            continue
    if not data:
        return b""
    try:
        im = ImageOps.fit(Image.open(io.BytesIO(data)).convert("RGB"), (w, h))
        out = io.BytesIO()
        im.save(out, "JPEG", quality=75, progressive=False, optimize=False)
        jpg = out.getvalue()
    except Exception:  # noqa: BLE001
        return b""
    _thumb_cache.set(key, jpg, 6 * 3600)
    return jpg


# ---------------- rute ----------------
@app.get("/")
def root():
    return PlainTextResponse("ren_phone tube server")


@app.get("/ping")
def ping():
    return PlainTextResponse("ytserver-ok")


@app.get("/status")
def status(_=Depends(auth)):
    return {"yt_dlp": YTDLP_VER, "active": core.active_count(), "max": core.MAX_STREAMS,
            "cookies": bool(COOKIES_PATH), "proxy": bool(PROXY)}


@app.get("/s")
def search(q: str, n: int = 10, _=Depends(auth)):
    q = q.strip()[:80]
    if not q:
        return {"items": []}
    try:
        return {"items": do_search(q, clamp(n, 1, 20))}
    except Exception as e:  # noqa: BLE001
        return JSONResponse({"error": clean(e)}, status_code=502)


@app.get("/thumb")
def thumb(id: str, w: int = 84, h: int = 48, _=Depends(auth)):
    if not ID_RE.match(id):
        raise HTTPException(400, "bad id")
    jpg = get_thumb(id, clamp(w, 16, 480), clamp(h, 16, 480))
    if not jpg:
        raise HTTPException(404, "no thumb")
    return Response(jpg, media_type="image/jpeg", headers={"Cache-Control": "max-age=21600"})


@app.get("/thumbs")
def thumbs(ids: str, w: int = 84, h: int = 48, _=Depends(auth)):
    lst = [i for i in ids.split(",") if ID_RE.match(i)][:12]
    w, h = clamp(w, 16, 480), clamp(h, 16, 480)
    out = bytearray()
    for vid, jpg in zip(lst, POOL.map(lambda i: get_thumb(i, w, h), lst)):
        out += vid.encode() + len(jpg).to_bytes(4, "little") + jpg
    return Response(bytes(out), media_type="application/octet-stream")


STREAM_HEADERS = {"Cache-Control": "no-store", "X-Accel-Buffering": "no"}


@app.get("/av2")
async def av2(id: str, w: int = 240, h: int = 160, fps: int = 8, q: int = 12, rate: int = 16000,
              fit: str = "fit", ss: float = 0.0, sh: int = 240, cid: str = "", _=Depends(auth)):
    if not ID_RE.match(id) or not CID_RE.match(cid):
        raise HTTPException(400, "bad id/cid")
    sh = clamp(sh, 144, 720)
    gen = core.stream_gen(functools.partial(resolve, id, sh, False), audio_only=False,
                          w=clamp(w, 96, 480) // 2 * 2, h=clamp(h, 64, 320) // 2 * 2, fps=clamp(fps, 1, 15),
                          q=clamp(q, 2, 31), rate=rate if rate in (8000, 11025, 16000, 22050, 24000) else 16000,
                          fit=(fit != "fill"), ss=clamp(ss, 0, 86400), cid=cid)
    return StreamingResponse(gen, media_type="application/octet-stream", headers=STREAM_HEADERS)


@app.get("/au2")
async def au2(id: str, rate: int = 16000, ss: float = 0.0, cid: str = "", _=Depends(auth)):
    if not ID_RE.match(id) or not CID_RE.match(cid):
        raise HTTPException(400, "bad id/cid")
    gen = core.stream_gen(functools.partial(resolve, id, 0, True), audio_only=True,
                          rate=rate if rate in (8000, 11025, 16000, 22050, 24000) else 16000,
                          ss=clamp(ss, 0, 86400), cid=cid)
    return StreamingResponse(gen, media_type="application/octet-stream", headers=STREAM_HEADERS)


@app.get("/prefetch2")
def prefetch(id: str, sh: int = 240, a: int = 0, _=Depends(auth)):
    if ID_RE.match(id):
        POOL.submit(lambda: _safe(resolve, id, clamp(sh, 144, 720), bool(a)))
    return Response(status_code=204)


def _safe(fn, *a):
    try:
        fn(*a)
    except Exception:  # noqa: BLE001
        pass
