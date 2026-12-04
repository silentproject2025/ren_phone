# yt_server -- server app "Tube" (ren_phone / Nyx OS)

Server kecil (FastAPI + yt-dlp + ffmpeg) yang mencari video YouTube lalu mengirimnya ke ESP32-S3 sebagai
aliran JPEG kecil + audio PCM. Dirancang untuk **Render paket Free** (512 MB RAM, 0,1 CPU).

## Deploy di Render
1. Taruh folder ini di repo (`ren_phone/yt_server/`), commit, push ke GitHub.
2. Render > **New > Web Service** > pilih repo.
   - **Root Directory**: `yt_server`
   - **Runtime / Language**: `Docker`
   - **Instance Type**: `Free`
   - **Environment Variables**: `TOKEN` = kata sandi bebas (panjang, acak). ESP32 mengirimnya di header `X-Token`.
   - **Health Check Path**: `/ping`
3. Tunggu build selesai (beberapa menit). Alamat: `https://NAMA-KAMU.onrender.com`

## Tes dari Termux / PC
```
S=https://NAMA-KAMU.onrender.com ; T=TOKENMU
curl $S/ping                                   # ytserver-ok
curl -H "X-Token: $T" $S/status
curl -H "X-Token: $T" "$S/s?q=lofi&n=5"
curl -H "X-Token: $T" "$S/av2?id=dQw4w9WgXcQ&w=240&h=160&fps=8" -o /dev/null -m 20 -w "%{size_download} byte\n"
```
Server yang tidur butuh sekitar 1 menit untuk bangun pada permintaan pertama.

## Variabel opsional
| Env | Fungsi |
|---|---|
| `TOKEN` | kata sandi (header `X-Token`). Kosong = terbuka untuk siapa saja -- jangan dikosongkan di internet. |
| `YT_COOKIES` | isi berkas `cookies.txt` (format Netscape) bila YouTube menolak dengan "confirm you're not a bot". Pakai akun cadangan, bukan akun utama. |
| `YT_PROXY` | proxy (mis. `http://user:pass@host:port`) bila IP Render diblokir. |
| `MAX_STREAMS` | jumlah aliran bersamaan (bawaan 2). Free: 1-2. |
| `FFMPEG_THREADS` | bawaan 1. |
| `AUTO_UPDATE` | `1` (bawaan) = update yt-dlp tiap server start; `0` = matikan. |

## Protokol aliran (`/av2`, `/au2`) -- untuk app firmware
Respons 200 tanpa Content-Length (**chunked**, jadi klien ESP32 harus membuang bingkai chunk sendiri
atau memakai WebSocket nanti). Isinya paket berurutan, header 9 byte little-endian:

| byte | isi |
|---|---|
| 0 | tipe: `V` frame JPEG baseline, `A` audio PCM s16le **mono** pada `rate` Hz (panjang kelipatan 512), `H` detak (tanpa data), `X` pesan galat (teks), `E` selesai |
| 1-4 | pts dalam ms (relatif terhadap `ss`) |
| 5-8 | panjang data |

Parameter `/av2`: `id`, `w` `h` (ukuran frame), `fps` (1-15), `q` (kualitas JPEG ffmpeg 2-31, kecil = bagus),
`rate` (8000/11025/16000/22050/24000), `fit` (`fit` = hitam di tepi, `fill` = potong), `ss` (mulai dari detik ke-),
`sh` (tinggi sumber yang diunduh, 144-720; makin kecil makin ringan untuk CPU Free), `cid` (id perangkat; sambungan
baru dari `cid` yang sama otomatis menghentikan yang lama).

Server tidak pernah membaca lebih cepat dari yang diambil klien: bila ESP32 berhenti membaca, ffmpeg ikut menunggu
(tekanan balik lewat TCP), jadi bandwidth dan CPU tidak terbuang.

## Batasan yang perlu diketahui
- YouTube sering memblokir IP datacenter untuk yt-dlp. Bila `/s` atau `/av2` membalas galat "Sign in to confirm...",
  pakai `YT_COOKIES` atau `YT_PROXY`. Tidak ada jaminan di Render.
- 0,1 CPU kecil: mulai dari `sh=144..240`, `fps=6..8`. Naikkan perlahan sambil lihat apakah patah-patah.
- yt-dlp membutuhkan runtime JavaScript (Deno) untuk YouTube; sudah dipasang di Dockerfile.
- Paket Free punya batas jam, bandwidth bulanan, dan bisa direstart kapan saja.
