// vaud.h -- VID_AUDIO_V1: audio video. ffmpeg membuat <video>.aud (MP3 CBR 128k = 16 byte/ms),
// potongannya dikirim ke HP lewat paket 'A' di link yang sama dengan frame. Jam audio dari HP jadi patokan.
#pragma once
#include <sys/wait.h>
#include <sys/stat.h>
#include <signal.h>
#define VA_BPMS   16          // byte per milidetik (128 kbps CBR)
#define VA_CHUNK  2048
#define VA_AHEAD  1500        // ms audio yang boleh mendahului posisi putar di HP
static char va_path[1200], va_tmp[1220];
static pid_t va_pid = -1;
static volatile int va_ready, va_fail, va_eof;
static volatile int va_pause = 1;
static volatile unsigned va_gen = 1;
static volatile long va_off;              // byte berikutnya yang dikirim
static long va_base;                      // byte awal segmen ini
static pthread_mutex_t va_mu = PTHREAD_MUTEX_INITIALIZER;

static void va_start(const char* ff, const char* file) {
  struct stat sv, sa;
  snprintf(va_path, sizeof va_path, "%s.aud", file);
  snprintf(va_tmp, sizeof va_tmp, "%s.tmp", va_path);
  if (stat(file, &sv) == 0 && stat(va_path, &sa) == 0 && sa.st_size > 0 && sa.st_mtime >= sv.st_mtime) { va_ready = 1; return; }
  remove(va_tmp);
  va_pid = fork();
  if (va_pid == 0) {
    if (nice(3) == -1) { }
    execlp(ff, ff, "-v", "error", "-nostdin", "-y", "-i", file, "-vn", "-sn", "-ac", "2", "-ar", "44100",
           "-c:a", "libmp3lame", "-b:a", "128k", "-write_xing", "0", "-id3v2_version", "0", "-f", "mp3", va_tmp, (char*)NULL);
    _exit(127);
  }
  if (va_pid < 0) va_fail = 1;
}
static void va_poll(void) {               // dipanggil dari loop utama
  int st;
  if (va_pid <= 0 || waitpid(va_pid, &st, WNOHANG) != va_pid) return;
  va_pid = -1;
  pthread_mutex_lock(&va_mu);
  if (WIFEXITED(st) && WEXITSTATUS(st) == 0 && rename(va_tmp, va_path) == 0) va_ready = 1;
  else { remove(va_tmp); va_fail = 1; printf("audio tidak tersedia (video tanpa suara)\n"); }
  pthread_mutex_unlock(&va_mu);
}
static void va_stop(void) {
  if (va_pid > 0) { kill(va_pid, SIGKILL); waitpid(va_pid, NULL, 0); va_pid = -1; remove(va_tmp); }
}
static void va_seek(double pos) {         // segmen baru: HP mengosongkan buffer saat melihat gen baru
  pthread_mutex_lock(&va_mu);
  va_base = va_off = (long)(pos * 1000) * VA_BPMS; va_eof = 0;
  va_gen = va_gen % 255 + 1;
  pthread_mutex_unlock(&va_mu);
}
// Isi payload paket 'A': [0] bit0 jeda, bit1 habis; [1] 0; lalu data MP3. clock_ms = jam dari HP untuk gen ini.
static int va_fill(uint8_t* p, long clock_ms, unsigned* gen) {
  int n = 0;
  pthread_mutex_lock(&va_mu);
  *gen = va_gen;
  if (!va_pause && !va_fail && !va_eof && (va_off - va_base) / VA_BPMS < clock_ms + VA_AHEAD) {
    FILE* f = fopen(va_ready ? va_path : va_tmp, "rb");
    if (f) {
      if (fseek(f, va_off, SEEK_SET) == 0) n = (int)fread(p + 2, 1, VA_CHUNK, f);
      fclose(f);
      if (!va_ready && n < VA_CHUNK) n = 0;          // masih dibuat: tunggu satu potongan penuh
      if (va_ready && n < VA_CHUNK) va_eof = 1;
      va_off += n;
    }
  }
  p[0] = (uint8_t)((va_pause ? 1 : 0) | (va_eof ? 2 : 0)); p[1] = 0;
  pthread_mutex_unlock(&va_mu);
  return n + 2;
}
static long va_sent_ms(void) { return (va_off - va_base) / VA_BPMS; }
