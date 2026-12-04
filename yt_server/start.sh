#!/bin/sh
# YouTube sering berubah -> perbarui yt-dlp tiap server start (matikan dgn env AUTO_UPDATE=0).
if [ "${AUTO_UPDATE:-1}" = "1" ]; then
  pip install --no-cache-dir -U "yt-dlp[default]" >/dev/null 2>&1 || echo "[start] update yt-dlp gagal, pakai versi build"
fi
exec uvicorn server:app --host 0.0.0.0 --port "${PORT:-10000}" --workers 1 --no-access-log
