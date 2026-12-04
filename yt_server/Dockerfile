FROM python:3.12-slim

# ffmpeg = transcode ke MJPEG + PCM.  deno = runtime JavaScript yang WAJIB dipakai yt-dlp untuk YouTube
# (aktif otomatis bila ada di PATH).
RUN apt-get update && apt-get install -y --no-install-recommends ffmpeg ca-certificates \
    && rm -rf /var/lib/apt/lists/*
COPY --from=denoland/deno:bin /deno /usr/local/bin/deno

WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt
COPY core.py server.py start.sh ./
RUN chmod +x start.sh

ENV PORT=10000
CMD ["./start.sh"]
