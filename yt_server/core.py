"""core.py -- inti streaming server Tube (HANYA pustaka standar, supaya bisa dites tanpa FastAPI/yt-dlp).

ffmpeg membaca sumber video -> MJPEG (stdout) + PCM s16le mono (pipe tambahan) -> dibungkus jadi paket:

    9 byte header, little-endian:  tipe(1)  pts_ms(4)  panjang(4)   lalu `panjang` byte data
      'V'  satu frame JPEG baseline         pts = waktu tayang (ms, relatif ke ss)
      'A'  blok audio PCM s16le mono        panjang kelipatan 512 byte, pts = waktu blok pertama
      'H'  detak (tanpa data)               dikirim saat server sedang menyiapkan / menunggu
      'X'  pesan galat (teks UTF-8)         lalu 'E'
      'E'  selesai
"""
import asyncio
import functools
import os
import queue
import struct
import subprocess
import threading

MAX_STREAMS = int(os.environ.get("MAX_STREAMS", "2"))
FFMPEG_THREADS = os.environ.get("FFMPEG_THREADS", "1")
QMAX = 48            # antrean paket; penuh -> ffmpeg ikut menunggu (tekanan balik dari ESP32 lewat TCP)
AUDIO_BLOCK = 2048   # byte per paket 'A' (kelipatan 512)

_slots = threading.BoundedSemaphore(MAX_STREAMS)
_active = {}         # cid -> Event; sambungan baru dari perangkat yang sama menggantikan yang lama
_active_lock = threading.Lock()


def hdr(t, pts=0, n=0):
    return struct.pack("<BII", ord(t), pts & 0xFFFFFFFF, n)


def _err(msg):
    m = msg.encode("utf-8", "replace")[:200]
    return hdr("X", 0, len(m)) + m + hdr("E")


def build_cmd(inputs, audio_only, w, h, fps, q, rate, fit, ss, afd):
    """inputs: [{url, headers, v, a}]. Video-saja + audio-saja (2 input) maupun gabungan (1 input) didukung.
    afd = nomor fd untuk keluaran audio (1 = stdout bila audio_only)."""
    vi = next((i for i, x in enumerate(inputs) if x["v"]), None)
    ai = next((i for i, x in enumerate(inputs) if x["a"]), None)
    if audio_only and ai is None:
        raise ValueError("sumber tidak punya audio")
    if not audio_only and vi is None:
        raise ValueError("sumber tidak punya video")
    cmd = ["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-threads", FFMPEG_THREADS,
           "-probesize", "1000000", "-analyzeduration", "1000000"]
    for inp in inputs:
        if inp["url"].startswith("http"):
            cmd += ["-reconnect", "1", "-reconnect_streamed", "1", "-reconnect_delay_max", "4"]
            hh = "".join("%s: %s\r\n" % (k, v) for k, v in (inp.get("headers") or {}).items())
            if hh:
                cmd += ["-headers", hh]
        if ss > 0:
            cmd += ["-ss", "%.2f" % ss]
        cmd += ["-i", inp["url"]]
    if not audio_only:
        if fit:
            vf = "fps=%d,scale=%d:%d:force_original_aspect_ratio=decrease,pad=%d:%d:(ow-iw)/2:(oh-ih)/2:black" % (fps, w, h, w, h)
        else:
            vf = "fps=%d,scale=%d:%d:force_original_aspect_ratio=increase,crop=%d:%d" % (fps, w, h, w, h)
        cmd += ["-map", "%d:v:0" % vi, "-an", "-vf", vf, "-c:v", "mjpeg", "-pix_fmt", "yuvj420p",
                "-q:v", str(q), "-f", "mjpeg", "pipe:1"]
    if ai is not None:
        cmd += ["-map", "%d:a:0" % ai, "-vn", "-ac", "1", "-ar", str(rate), "-c:a", "pcm_s16le",
                "-f", "s16le", "pipe:%d" % afd]
    return cmd


def _put(q, item, stop):
    while not stop.is_set():
        try:
            q.put(item, timeout=0.5)
            return True
        except queue.Full:
            pass
    return False


def _video_reader(f, q, fps, stop):
    buf = bytearray()
    n = 0
    try:
        while not stop.is_set():
            chunk = f.read(65536)
            if not chunk:
                break
            buf += chunk
            while True:
                s = buf.find(b"\xff\xd8")
                if s < 0:
                    buf.clear()
                    break
                e = buf.find(b"\xff\xd9", s + 2)
                if e < 0:
                    if s > 0:
                        del buf[:s]
                    break
                frame = bytes(buf[s:e + 2])
                del buf[:e + 2]
                if not _put(q, ("V", int(n * 1000 / fps), frame), stop):
                    return
                n += 1
    except (OSError, ValueError):
        pass
    finally:
        _put(q, ("done", 0, b""), stop)


def _audio_reader(f, q, rate, stop):
    buf = bytearray()
    total = 0
    try:
        while not stop.is_set():
            chunk = f.read(4096)
            if not chunk:
                break
            buf += chunk
            while len(buf) >= AUDIO_BLOCK:
                blk = bytes(buf[:AUDIO_BLOCK])
                del buf[:AUDIO_BLOCK]
                if not _put(q, ("A", int(total * 1000 / (2 * rate)), blk), stop):
                    return
                total += AUDIO_BLOCK
        rest = len(buf) - (len(buf) % 512)
        if rest > 0 and not stop.is_set():
            _put(q, ("A", int(total * 1000 / (2 * rate)), bytes(buf[:rest])), stop)
    except (OSError, ValueError):
        pass
    finally:
        _put(q, ("done", 0, b""), stop)


def _drain_err(f, tail):
    try:
        while True:
            c = f.read(1024)
            if not c:
                break
            tail[0] = (tail[0] + c)[-600:]
    except (OSError, ValueError):
        pass


async def stream_gen(resolve_fn, *, audio_only, w=240, h=160, fps=8, q=12, rate=16000, fit=True, ss=0.0, cid=""):
    """Generator async -> potongan bytes berisi paket. Dibatalkan otomatis (finally) saat klien memutus sambungan."""
    loop = asyncio.get_running_loop()
    stop = threading.Event()
    key = cid or None
    if key:
        with _active_lock:
            old = _active.get(key)
            if old:
                old.set()
            _active[key] = stop
    proc = None
    got_slot = False
    af = None
    try:
        yield hdr("H")
        task = loop.run_in_executor(None, resolve_fn)
        while True:
            done, _ = await asyncio.wait({task}, timeout=1.0)
            if done:
                break
            yield hdr("H")
        try:
            res = task.result()
        except Exception as e:  # noqa: BLE001
            yield _err("resolve: %s" % e)
            return
        for _ in range(20):                       # tunggu slot (sambungan lama dari perangkat ini sedang dibersihkan)
            if _slots.acquire(blocking=False):
                got_slot = True
                break
            await asyncio.sleep(0.25)
        if not got_slot:
            yield _err("server sibuk")
            return
        rfd = wfd = None
        if not audio_only:
            rfd, wfd = os.pipe()
        try:
            cmd = build_cmd(res["inputs"], audio_only, w, h, fps, q, rate, fit, ss, 1 if audio_only else wfd)
        except ValueError as e:
            yield _err(str(e))
            return
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, bufsize=0,
                                pass_fds=(wfd,) if wfd is not None else ())
        if wfd is not None:
            os.close(wfd)                          # supaya pembaca audio dapat EOF saat ffmpeg selesai
            af = os.fdopen(rfd, "rb", buffering=0)
        qq = queue.Queue(maxsize=QMAX)
        tail = [b""]
        threading.Thread(target=_drain_err, args=(proc.stderr, tail), daemon=True).start()
        if audio_only:
            threading.Thread(target=_audio_reader, args=(proc.stdout, qq, rate, stop), daemon=True).start()
            nread = 1
        else:
            threading.Thread(target=_video_reader, args=(proc.stdout, qq, fps, stop), daemon=True).start()
            threading.Thread(target=_audio_reader, args=(af, qq, rate, stop), daemon=True).start()
            nread = 2
        finished = sent = 0
        while not stop.is_set():
            try:
                kind, pts, data = await loop.run_in_executor(None, functools.partial(qq.get, True, 1.0))
            except queue.Empty:
                yield hdr("H")
                continue
            if kind == "done":
                finished += 1
                if finished >= nread:
                    break
                continue
            sent += 1
            yield hdr(kind, pts, len(data)) + data
        if not stop.is_set():
            if sent == 0:
                try:
                    proc.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    pass
                yield _err("ffmpeg: " + tail[0].decode("utf-8", "replace").strip().replace("\n", " "))
            else:
                yield hdr("E")
    finally:
        stop.set()
        if proc is not None:
            if proc.poll() is None:
                proc.kill()
            try:
                proc.wait(timeout=2)
            except subprocess.TimeoutExpired:
                pass
            for f in (proc.stdout, proc.stderr):
                try:
                    f.close()
                except OSError:
                    pass
        if af is not None:
            try:
                af.close()
            except OSError:
                pass
        if got_slot:
            _slots.release()
        if key:
            with _active_lock:
                if _active.get(key) is stop:
                    del _active[key]


def active_count():
    return MAX_STREAMS - _slots._value  # noqa: SLF001
