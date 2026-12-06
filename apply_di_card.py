#!/usr/bin/env python3
# apply_di_card.py -- DI_CARD_V1
# Target: firmware/phone/{phone.ino, phone_notif_center.ino, chat_renphone.ino, kamus_renphone.ino}
#
# Ketuk pil Dynamic Island = kartu besar (judul + tombol). Ketuk kartu / "Buka" = buka app-nya.
# Notifikasi Chat: tombol "Balas" -> keyboard + baris input melayang -> "Kirim" langsung dari kartu
# (pesan terkirim lewat jalur Chat yang sama, tanpa membuka app Chat).
# Ketuk di luar kartu: tutup keyboard dulu, ketuk lagi: tutup kartu.
#
# Catatan desain:
#  * Kartu memakai jalur diMenuOpen (ditandai diCardMode) -> semua gerbang render/sentuh yg sudah ada
#    (jalur strip/pita Home, App Switcher, lock, dst) otomatis ikut berlaku. Tidak ada jalur render baru.
#  * diNotify() kini memasang diLink() utk notif yg tampil langsung (dulu hanya masuk histori), supaya
#    pil Chat tahu app tujuannya. Notif yang sempat antre belum membawa link (batasan v1).
#  * Telepon masuk TIDAK diubah: banner panggilan yg sudah ada tetap punya Terima/Tolak.
# Jalankan dari root repo:  python3 apply_di_card.py
import os, sys
D = os.path.join("firmware", "phone")
def load(n):
    p = os.path.join(D, n)
    if not os.path.exists(p): sys.exit("GAGAL: tidak ada %s (jalankan dari root repo)." % p)
    s = open(p, encoding="utf-8", newline="").read()
    nl = "\r\n" if "\r\n" in s else "\n"
    return p, s.replace("\r\n", "\n"), nl
def save(p, s, nl): open(p, "w", encoding="utf-8", newline="").write(s.replace("\n", nl))
def rep(src, old, new, name):
    n = src.count(old)
    if n != 1: sys.exit("GAGAL: pola %s ditemukan %dx (harus 1x)." % (name, n))
    return src.replace(old, new)

pph, ph, nph = load("phone.ino")
if "DI_CARD_V1" in ph: print("sudah terpasang"); sys.exit(0)
pnc, nc, nnc = load("phone_notif_center.ino")
pch, ch, nch = load("chat_renphone.ino")
pkm, km, nkm = load("kamus_renphone.ino")

# ---------------- phone.ino ----------------
ph = rep(ph, "bool diMenuOpen = false;\n",
 "bool diMenuOpen = false;\n"
 "bool diCardMode = false;      // DI_CARD_V1: diMenuOpen sedang dipakai kartu (bukan context menu ketuk-lama)\n"
 "String diCardInput = \"\";      // DI_CARD_V1: teks balasan di kartu\n"
 "void openDiCard(); void closeDiCard(); void diCardFloatTap(int x); bool chatSendText(const String& t);   // DI_CARD_V1\n", "decl")

# baris input melayang: kind 5 = balasan kartu DI (tata letak sama dgn kind 1: kotak + X + Kirim)
ph = rep(ph, "      int bw = (fk==1) ? SCR_W-98 : SCR_W-8;\n", "      int bw = (fk==1||fk==5) ? SCR_W-98 : SCR_W-8;   // DI_CARD_V1\n", "kb-bw")
ph = rep(ph, "if(empty) d = (fk==1) ? String(\"Ketik pertanyaan...\") :",
              "if(empty) d = (fk==5) ? String(\"Ketik balasan...\") : (fk==1) ? String(\"Ketik pertanyaan...\") :", "kb-hint")
lines = ph.split("\n"); hit = [i for i,l in enumerate(lines) if "if(fk==1){" in l and "X (hapus semua) + Kirim" in l]
if len(hit) != 1: sys.exit("GAGAL: baris tombol X/Kirim ditemukan %dx (harus 1x)." % len(hit))
lines[hit[0]] = lines[hit[0]].replace("if(fk==1){", "if(fk==1||fk==5){", 1)
ph = "\n".join(lines)
ph = rep(ph, "        bool has=kbTarget->length()>0, ld=aiLoading;\n", "        bool has=kbTarget->length()>0, ld=(fk==5)?!has:aiLoading;   // DI_CARD_V1\n", "kb-ld")
ph = rep(ph, "  if(kbTarget==&aiPrompt) return 1;\n", "  if(kbTarget==&aiPrompt) return 1;\n  if(kbTarget==&diCardInput) return 5;   // DI_CARD_V1: balasan dari kartu Dynamic Island\n", "kind5")
ph = rep(ph, "void kbFloatTap(int x,int y){\n  (void)y;\n  if(kbFloatKind()!=1) return;\n",
              "void kbFloatTap(int x,int y){\n  (void)y;\n  if(kbFloatKind()==5){ diCardFloatTap(x); return; }   // DI_CARD_V1\n  if(kbFloatKind()!=1) return;\n", "kbFloatTap")
# ketuk pil -> kartu (dulu: langsung navPush)
ph = rep(ph, "void diHandleTap(){\n  if(diHasLink && curScreen()!=diLinkedScreen){ navPush(diLinkedScreen); return; }\n",
              "void diHandleTap(){\n  if(diHasLink && curScreen()!=diLinkedScreen){ openDiCard(); return; }   // DI_CARD_V1 (dulu: langsung navPush)\n", "tap")
# notif yg tampil langsung membawa link
ph = rep(ph, "  if(diTargetState==DI_IDLE){\n    diShowNow(icon, title, color, expandMs, keepAliveCompact, badge);\n  } else {\n",
              "  if(diTargetState==DI_IDLE){\n    diShowNow(icon, title, color, expandMs, keepAliveCompact, badge);\n    if(hasLink) diLink(linkScreen);   // DI_CARD_V1\n  } else {\n", "diNotify-link")

# ---------------- phone_notif_center.ino ----------------
CARD = r'''// =================================================================
// DI_CARD_V1 -- ketuk pil DI = kartu besar. Ketuk kartu / "Buka" = buka app. Pesan Chat: "Balas" = ketik langsung.
// Memakai jalur diMenuOpen (ditandai diCardMode) -> gerbang render/sentuh yg sudah ada ikut berlaku.
// =================================================================
#define DI_CARD_H 58
static void diCardRect(int& x,int& y,int& w,int& h){
  w = SCR_W-16; if(w>300) w=300;
  h = DI_CARD_H;
  x = (SCR_W-w)/2;
  y = (((int)diCurH>0) ? diCurY+(int)diCurH : STATUS_H) + 6;
  if(kbVisible && kbTarget==&diCardInput){ int lim=kbY()-4-h; if(y>lim) y=lim; if(y<2) y=2; }   // sisakan tempat utk keyboard
}
static bool diCardIsChat(){ return diLinkedScreen==SCR_CHAT && diIcon=='c'; }
// idx 0 = Balas (hanya Chat), idx 1 = Buka
static void diCardBtnRect(int idx,int& bx,int& by,int& bw,int& bh){
  int x,y,w,h; diCardRect(x,y,w,h);
  bh=20; by=y+h-bh-8;
  if(diCardIsChat()){ bw=(w-24-8)/2; bx=x+12+idx*(bw+8); }
  else              { bw=w-24;       bx=x+12; }
}
void openDiCard(){
  if(diMenuOpen) return;
  diCardInput=""; diCardMode=true; diMenuOpen=true;
  diExpandedUntil = millis()+3600000UL;                      // pil tetap mekar selama kartu terbuka
  if(diTargetState!=DI_EXPANDED){ diBeginAnim(); diTargetState=DI_EXPANDED; }
  vibTap();
  needRedrawNow();
}
void closeDiCard(){
  if(kbTarget==&diCardInput){ kbVisible=false; kbTarget=nullptr; }
  diCardMode=false; diMenuOpen=false; diCardInput="";
  if(diTargetState==DI_EXPANDED && diExpandedUntil>millis()+2000UL) diExpandedUntil=millis()+1200UL;
  needRedraw=true;
}
static void diCardOpenApp(){ Screen sc=diLinkedScreen; closeDiCard(); vibTap(); navPush(sc); }
static void diCardSend(){
  String t=diCardInput; t.trim();
  if(!t.length()) return;
  if(chatSendText(t)){ diCardInput=""; closeDiCard(); showToast("Terkirim",1200); }   // gagal: chatDoSend sudah menampilkan alasannya
}
void diCardFloatTap(int x){                                   // dipanggil kbFloatTap() utk baris input melayang (kind 5)
  if(x>=SCR_W-90 && x<=SCR_W-60){ diCardInput=""; return; }   // X: kosongkan
  if(x>=SCR_W-56) diCardSend();                               // Kirim
}
void drawDiCard(LGFX_Sprite& s){
  int x,y,w,h; diCardRect(x,y,w,h);
  drawGlassPanel(s, x,y,w,h,14, T().surface, 235);
  nyxAaCircle(s, x+20,y+17,8, diColor);
  s.setTextSize(1);
  char buf[64]; strncpy(buf,diTitle.c_str(),sizeof(buf)-1); buf[sizeof(buf)-1]=0;
  int maxTw=w-60; int n=(int)strlen(buf);
  while(n>3 && s.textWidth(buf)>maxTw){ buf[--n]=0; while(n>3 && (((uint8_t)buf[n-1])&0xC0)==0x80) buf[--n]=0; }
  s.setTextColor(T().text); s.setCursor(x+36,y+13); s.print(buf);
  const bool chat=diCardIsChat();
  for(int i=chat?0:1;i<2;i++){
    int bx,by,bw,bh; diCardBtnRect(i,bx,by,bw,bh);
    const bool primary=(i==0);
    nyxAaRR(s, bx,by,bw,bh,bh/2, primary?(uint16_t)T().accent:(uint16_t)T().surface2);
    const char* lb = primary ? "Balas" : "Buka";
    s.setTextColor(primary?(uint16_t)T().bg:(uint16_t)T().text);
    s.setCursor(bx+bw/2-s.textWidth(lb)/2, by+bh/2-4); s.print(lb);
  }
  if(kbVisible && kbTarget==&diCardInput){ drawKb(s); drawToast(s); }   // keyboard + baris input melayang ikut digambar di sini
}
void diCardTouch(int x,int y){
  const bool typing = kbVisible && kbTarget==&diCardInput;
  if(typing && y>=kbY()-2){ kbTouch(x,y); needRedraw=true; return; }
  int cx,cy,cw,ch; diCardRect(cx,cy,cw,ch);
  const bool inside = x>=cx && x<=cx+cw && y>=cy && y<=cy+ch;
  if(!inside){
    if(typing){ kbVisible=false; kbTarget=nullptr; needRedraw=true; }   // ketuk pertama di luar: tutup keyboard
    else closeDiCard();                                                 // ketuk berikutnya: tutup kartu
    return;
  }
  if(diCardIsChat()){
    int bx,by,bw,bh; diCardBtnRect(0,bx,by,bw,bh);
    if(x>=bx && x<=bx+bw && y>=by-4 && y<=by+bh+4){
      if(!typing){ kbTarget=&diCardInput; kbVisible=true; kbMode=KB_LOWER; vibTap(); }
      needRedraw=true; return;
    }
  }
  diCardOpenApp();                                                      // ketuk judul / "Buka" = buka app
}

'''
nc = rep(nc, "void closeDiMenu(){ diMenuOpen=false; needRedraw=true; }\n",
             "void closeDiMenu(){ if(diCardMode){ closeDiCard(); return; } diMenuOpen=false; needRedraw=true; }   // DI_CARD_V1\n", "closeDiMenu")
nc = rep(nc, "void drawDiMenu(LGFX_Sprite& s){\n  drawGlassPanel(", CARD + "void drawDiMenu(LGFX_Sprite& s){\n  if(diCardMode){ drawDiCard(s); return; }   // DI_CARD_V1\n  drawGlassPanel(", "drawDiMenu")
nc = rep(nc, "void diMenuTouch(int x,int y){\n  if(x<diMenuX",
             "void diMenuTouch(int x,int y){\n  if(diCardMode){ diCardTouch(x,y); return; }   // DI_CARD_V1\n  if(x<diMenuX", "diMenuTouch")

# ---------------- chat_renphone.ino ----------------
ch = rep(ch, "// ketuk bubble \"Gagal\" -> kirim ulang\nstatic void chatResend() {",
 "// DI_CARD_V1: kirim pesan dari kartu Dynamic Island tanpa membuka Chat. true = pesan masuk antrean kirim.\n"
 "bool chatSendText(const String& txt) {\n"
 "  String keep = chatInput; bool kr = chatReplyOn;\n"
 "  chatInput = txt; chatReplyOn = false;\n"
 "  chatDoSend();\n"
 "  bool ok = (chatInput.length() == 0);\n"
 "  chatInput = keep; chatReplyOn = kr;\n"
 "  return ok;\n"
 "}\n\n"
 "// ketuk bubble \"Gagal\" -> kirim ulang\nstatic void chatResend() {", "chatSendText")

# ---------------- kamus_renphone.ino ----------------
km = rep(km, "bool kbProseField() { return kbTarget && (kbTarget == &noteText || kbTarget == &chatInput); }",
             "bool kbProseField() { return kbTarget && (kbTarget == &noteText || kbTarget == &chatInput || kbTarget == &diCardInput); }   // DI_CARD_V1", "prose")

save(pph, ph, nph); save(pnc, nc, nnc); save(pch, ch, nch); save(pkm, km, nkm)
print("OK: DI_CARD_V1 terpasang (4 file)")
