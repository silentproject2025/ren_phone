#!/usr/bin/env python3
# apply_frame_prof.py -- FRAME_PROF_V1: profiler frame ala LVGL (lv_sysmon) untuk push().
# Mencetak ke Serial tiap 5 dtk selama ada gerakan: fps nyata, selang antar frame (rata2/maks/simpangan),
# waktu push() (rata2/maks), dan jumlah frame "patah" (>33 / >50 / >100 ms). Tanpa mengubah cara menggambar.
# Matikan dengan -DRP_FRAME_PROF=0. Overhead: beberapa penjumlahan per frame.
# Pakai: python3 apply_frame_prof.py [path/ke/repo]
import sys, os
root = sys.argv[1] if len(sys.argv) > 1 else "."
def patch(rel, pairs, tag):
    p = os.path.join(root, "firmware", "phone", rel)
    s = open(p, encoding="utf-8").read()
    if tag in s:
        print(rel, ": sudah terpasang"); return
    for old, new in pairs:
        if s.count(old) != 1:
            print("GAGAL:", rel, "-> target tidak unik/tidak ada:", old.strip()[:70]); sys.exit(1)
        s = s.replace(old, new)
    open(p, "w", encoding="utf-8").write(s)
    print("OK:", rel)

PROF = r'''// FRAME_PROF_V1: profiler frame. Satu "frame" = satu push() yang benar-benar mengirim piksel (push < 300 us dianggap dilewati).
// Selang antar frame dihitung hanya selama gerakan berkelanjutan (jeda > 200 ms = gerakan baru, tidak dihitung).
#ifndef RP_FRAME_PROF
#define RP_FRAME_PROF 1
#endif
#if RP_FRAME_PROF
static void rpFrameProf(uint32_t startUs, uint32_t pushUs){
  static uint32_t lastStartUs=0, winStartMs=0;
  static uint32_t n=0, skipped=0, j33=0, j50=0, j100=0;
  static uint64_t sumGap=0, sumPush=0; static float sumGapSq=0.0f;
  static uint32_t maxGap=0, maxPush=0;
  if(pushUs<300){ skipped++; return; }
  const uint32_t gap = startUs-lastStartUs; const bool had = lastStartUs!=0 && gap<200000UL;
  lastStartUs=startUs;
  if(had){
    n++; sumGap+=gap; sumGapSq+=(float)gap*(float)gap; if(gap>maxGap) maxGap=gap;
    if(gap>33000UL) j33++; if(gap>50000UL) j50++; if(gap>100000UL) j100++;
  }
  sumPush+=pushUs; if(pushUs>maxPush) maxPush=pushUs;
  const uint32_t nowMs=millis();
  if(winStartMs==0) winStartMs=nowMs;
  if(nowMs-winStartMs<5000UL) return;
  if(n>=10){
    const float meanUs=(float)sumGap/(float)n;
    float var=sumGapSq/(float)n-meanUs*meanUs; if(var<0) var=0;
    Serial.printf("[frame] 5dtk layar=%d: %.1f fps | selang rata2 %.1f ms maks %.1f ms sd %.1f ms | push rata2 %.1f ms maks %.1f ms | patah >33ms:%lu >50ms:%lu >100ms:%lu | dilewati=%lu\n",
      (int)curScreen(), 1e6f/meanUs, meanUs/1000.0f, maxGap/1000.0f, sqrtf(var)/1000.0f,
      (float)sumPush/(float)(n+1)/1000.0f, maxPush/1000.0f,
      (unsigned long)j33,(unsigned long)j50,(unsigned long)j100,(unsigned long)skipped);
  }
  n=skipped=j33=j50=j100=0; sumGap=sumPush=0; sumGapSq=0.0f; maxGap=maxPush=0; winStartMs=nowMs;
}
#else
static inline void rpFrameProf(uint32_t,uint32_t){}
#endif

'''

patch("phone.ino", [
 ("static unsigned long nyxPushLastUs = 0;\n", "static unsigned long nyxPushLastUs = 0;\n" + PROF),
 ("  rcFrameMark(); }\n", "  rpFrameProf((uint32_t)t0,(uint32_t)nyxPushLastUs);   // FRAME_PROF_V1\n  rcFrameMark(); }\n"),
], "FRAME_PROF_V1")
