/* lfxguard: penjaga Luckfox. Binary statis, terkunci di RAM, tidak bergantung ke busybox untuk reboot.
 * - cek berkala apakah /bin/sh masih bisa jalan; gagal beruntun -> simpan log, reboot lewat syscall
 * - lindungi splfsd/updater dari OOM killer (anak-anaknya dikembalikan ke normal)
 * - beri makan /dev/watchdog bila kernel menyediakannya */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define TICK      5      /* detik */
#define CEK_TIAP  10
#define CEK_BATAS 15     /* sh dianggap macet setelah ini */
#define GAGAL_MAX 6      /* 6 x gagal beruntun (~1-2 menit) */
#define AWAL      120    /* tidak ada reboot selama 2 menit pertama */
#define REBOOT_MAX 3     /* cegah boot loop */
#define SEHAT     600    /* sehat 10 menit -> hitungan direset */
#define TANDA     (-900)

static const char *LOGF = "/userdata/lfxguard.log", *CNTF = "/userdata/lfxguard.cnt", *SH = "/bin/sh";
static int wd = -1, uji = 0;

static time_t now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }
static int rd(const char *p, char *b, int cap) {
    int fd = open(p, O_RDONLY), n; if (fd < 0) return -1;
    n = read(fd, b, cap - 1); close(fd); if (n < 0) return -1; b[n] = 0; return n;
}
static void wr(const char *p, const char *s, int flags) {
    int fd = open(p, O_WRONLY | O_CREAT | flags, 0644); if (fd < 0) return;
    if (write(fd, s, strlen(s)) < 0) {} fsync(fd); close(fd);
}
static void set_adj(int pid, int v) {
    char p[64], s[16]; snprintf(p, sizeof p, "/proc/%d/oom_score_adj", pid);
    int fd = open(p, O_WRONLY); if (fd < 0) return;
    snprintf(s, sizeof s, "%d", v); if (write(fd, s, strlen(s)) < 0) {} close(fd);
}
static void lindungi(void) {
    DIR *d = opendir("/proc"); struct dirent *e; if (!d) return;
    while ((e = readdir(d))) {
        char p[64], c[256], a[16]; int pid, n, i, inti = 0;
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        pid = atoi(e->d_name); if (pid == getpid()) continue;
        snprintf(p, sizeof p, "/proc/%d/cmdline", pid); n = rd(p, c, sizeof c); if (n <= 0) continue;
        const char *a0 = strrchr(c, '/'); a0 = a0 ? a0 + 1 : c;
        if (!strcmp(a0, "splfsd")) inti = 1;
        for (i = 0; i < n; i++) if (!c[i]) c[i] = ' ';
        if (!strncmp(a0, "sh", 2) && (strstr(c, "updater.sh") || strstr(c, "S99splfsd"))) inti = 1;
        snprintf(p, sizeof p, "/proc/%d/oom_score_adj", pid); if (rd(p, a, sizeof a) <= 0) continue;
        if (inti) { if (atoi(a) != TANDA) set_adj(pid, TANDA); }
        else if (atoi(a) == TANDA) set_adj(pid, 0);      /* warisan dari splfsd/updater */
    }
    closedir(d);
}
static void makan(void) { if (wd >= 0 && write(wd, "1", 1) < 0) {} }
static void catat(const char *sebab) {
    static char k[4096], m[1024], b[256];
    time_t t = time(NULL); struct stat st;
    int f = (!stat(LOGF, &st) && st.st_size > 64 * 1024) ? O_TRUNC : O_APPEND;
    snprintf(b, sizeof b, "\n=== %ld uptime=%ld %s\n", (long)t, (long)now(), sebab); wr(LOGF, b, f);
    if (rd("/proc/meminfo", m, sizeof m) > 0) wr(LOGF, m, O_APPEND);
    int n = syscall(SYS_syslog, 3, k, (int)sizeof k - 1); if (n > 0) { k[n] = 0; wr(LOGF, k, O_APPEND); }
}
static int hitung(void) { char b[16]; return rd(CNTF, b, sizeof b) > 0 ? atoi(b) : 0; }
static void simpan(int v) { char b[16]; snprintf(b, sizeof b, "%d\n", v); wr(CNTF, b, O_TRUNC); }

static void pulihkan(void) {
    int n = hitung(); if (n >= REBOOT_MAX) { static int sekali; if (!sekali++) catat("gagal terus, batas reboot tercapai"); return; }
    simpan(n + 1); catat("shell macet -> reboot");
    if (uji) { puts("REBOOT"); exit(42); }
    pid_t p = fork(); if (p == 0) { sync(); _exit(0); }          /* sync bisa hang (SD rusak): jangan ditunggu lama */
    for (int i = 0; p > 0 && i < 8; i++) { if (waitpid(p, NULL, WNOHANG) == p) break; makan(); sleep(1); }
    reboot(RB_AUTOBOOT);
}

int main(int argc, char **argv) {
    if (argc > 4 && !strcmp(argv[1], "--uji")) { uji = 1; LOGF = argv[2]; CNTF = argv[3]; SH = argv[4]; }
    else if (fork() > 0) return 0;
    else { setsid(); int z = open("/dev/null", O_RDWR); if (z >= 0) { dup2(z, 0); dup2(z, 1); dup2(z, 2); } }
    mlockall(MCL_CURRENT | MCL_FUTURE);
    set_adj(getpid(), -1000);
    if (!uji) wd = open("/dev/watchdog", O_WRONLY | O_CLOEXEC);
    pid_t anak = 0; time_t mulai = 0, terakhir = 0, awal = now(), sehat = now(); int gagal = 0;
    const int tick = uji ? 1 : TICK, tiap = uji ? 1 : CEK_TIAP, batas = uji ? 3 : CEK_BATAS, tunda = uji ? 0 : AWAL;
    for (;;) {
        makan(); lindungi();
        int hasil = 0;                                   /* 1 sehat, -1 gagal */
        if (anak > 0) {
            int s; pid_t r = waitpid(anak, &s, WNOHANG);
            if (r == anak) { hasil = (WIFEXITED(s) && WEXITSTATUS(s) == 0) ? 1 : -1; anak = 0; }
            else if (now() - mulai > batas) { kill(anak, SIGKILL); hasil = -1; anak = -anak; }
        } else if (anak < 0) {                           /* menunggu proses macet benar-benar mati */
            if (waitpid(-anak, NULL, WNOHANG) == -anak) anak = 0; else if (now() - mulai > batas) { hasil = -1; mulai = now(); }
        }
        if (!anak && now() - terakhir >= tiap) {
            terakhir = mulai = now(); anak = fork();
            if (anak == 0) { set_adj(getpid(), 0); execl(SH, "sh", "-c", "/bin/cat /proc/uptime >/dev/null", (char *)NULL); _exit(127); }
            if (anak < 0) { anak = 0; hasil = -1; }
        }
        if (hasil > 0) { gagal = 0; if (now() - sehat >= SEHAT && hitung()) simpan(0); }
        if (hasil < 0) { sehat = now(); if (++gagal >= GAGAL_MAX && now() - awal >= tunda) { pulihkan(); gagal = 0; } }
        sleep(tick);
    }
}
