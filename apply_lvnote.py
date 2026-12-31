#!/usr/bin/env python3
# LVNOTE_V1: Notepad digambar LVGL. Jalankan SESUDAH apply_lvcalc.py, dari akar repo.
import pathlib, sys
D = pathlib.Path("firmware/phone")
files = {}
def sub(f, old, new):
    if f not in files: files[f] = (D / f).read_bytes().decode()
    s = files[f]
    if "\r\n" in s: old, new = old.replace("\n", "\r\n"), new.replace("\n", "\r\n")
    if s.count(old) != 1: sys.exit(f"Gagal di {f}: {old!r} ketemu {s.count(old)}x. Tidak ada yang diubah.")
    files[f] = s.replace(old, new)

H = "lvtools.h"
if "onNoteText" in (D / H).read_text(): sys.exit("LVNOTE_V1 sudah terpasang.")
sub(H, "static void build() {\n", r'''static lv_obj_t *noteTa, *noteDlg;
static int noteAct = 0;   // 1 Simpan, 2 Buang, 3 Hapus: dijalankan di luar lv_timer_handler
static void onNoteText(lv_event_t*) { noteText = lv_textarea_get_text(noteTa); }
static void onNoteBtn(lv_event_t* e) { noteAct = (int)(intptr_t)lv_event_get_user_data(e); }
static void noteButton(lv_obj_t* par, const char* txt, lv_align_t al, int x, int y, int act) {
  lv_obj_t* b = lv_button_create(par);
  lv_obj_set_size(b, 100, 32);
  lv_obj_align(b, al, x, y);
  lv_obj_add_event_cb(b, act ? onNoteBtn : onBack, LV_EVENT_CLICKED, (void*)(intptr_t)act);
  lv_obj_t* l = lv_label_create(b);
  lv_label_set_text(l, txt);
  lv_obj_center(l);
}
static void buildNote() {
  noteDlg = nullptr; noteAct = 0;
  noteButton(scr, LV_SYMBOL_LEFT " Kembali", LV_ALIGN_TOP_LEFT, 4, 4, 0);
  noteButton(scr, "Hapus", LV_ALIGN_TOP_RIGHT, -4, 4, 3);
  const int kbH = SCR_H / 2;
  noteTa = lv_textarea_create(scr);
  lv_obj_set_size(noteTa, SCR_W - 8, SCR_H - kbH - 44);
  lv_obj_set_pos(noteTa, 4, 40);
  lv_textarea_set_text(noteTa, noteText.c_str());
  lv_obj_add_state(noteTa, LV_STATE_FOCUSED);
  lv_obj_add_event_cb(noteTa, onNoteText, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_t* kb = lv_keyboard_create(scr);
  lv_obj_set_size(kb, SCR_W, kbH);
  lv_keyboard_set_textarea(kb, noteTa);
}
static void noteRefresh() {
  if (strcmp(lv_textarea_get_text(noteTa), noteText.c_str())) lv_textarea_set_text(noteTa, noteText.c_str());
  if (notepadConfirmActive && !noteDlg) {
    noteDlg = lv_obj_create(scr);
    lv_obj_set_size(noteDlg, SCR_W, SCR_H);
    lv_obj_set_pos(noteDlg, 0, 0);
    lv_obj_t* l = lv_label_create(noteDlg);
    lv_label_set_text(l, "Simpan perubahan catatan ini?");
    lv_obj_align(l, LV_ALIGN_CENTER, 0, -30);
    noteButton(noteDlg, "Simpan", LV_ALIGN_CENTER, -60, 20, 1);
    noteButton(noteDlg, "Buang", LV_ALIGN_CENTER, 60, 20, 2);
  }
}
static void noteRun() {
  const int a = noteAct; noteAct = 0;
  if (!a) return;
  vibTap();
  if (a == 3) { noteText = ""; saveNote(); notepadSavedText = ""; showToast("Dihapus"); return; }
  if (a == 1) { saveNote(); notepadSavedText = noteText; }
  else noteText = notepadSavedText;
  const int to = notepadConfirmAction;
  notepadConfirmActive = false; notepadConfirmAction = 0;
  if (noteDlg) { lv_obj_delete(noteDlg); noteDlg = nullptr; }
  if (to == 2) navGoHome(); else navBack();
}
static void build() {
''')
sub(H, "if (builtFor == SCR_CALC) { buildCalc(); backButton(); return; }\n",
       "if (builtFor == SCR_CALC) { buildCalc(); backButton(); return; }\n  if (builtFor == SCR_NOTEPAD) { buildNote(); return; }\n")
sub(H, "  lastUi = millis();\n", "  lastUi = millis();\n  if (builtFor == SCR_NOTEPAD) { noteRefresh(); return; }\n")
sub(H, "  lvt::lastFrame = millis();\n", "  lvt::lastFrame = millis();\n  if (lvt::scr && lvt::builtFor == SCR_NOTEPAD) lvt::noteRun();\n")
sub("phone.ino", "curScreen()==SCR_CALC) && !locked", "curScreen()==SCR_CALC || curScreen()==SCR_NOTEPAD) && !locked")
sub("phone.ino", "void drawNotepad(LGFX_Sprite& s){\n", "void drawNotepad(LGFX_Sprite& s){\n  if(lvtCompose(s, SCR_NOTEPAD)) return;   // LVNOTE_V1\n")
sub("phone.ino", "void notepadTouch(int x,int y,bool held,bool isNew){\n", "void notepadTouch(int x,int y,bool held,bool isNew){\n  if(lvtUse()) return;   // LVNOTE_V1\n")
for f, s in files.items(): (D / f).write_bytes(s.encode())
print("LVNOTE_V1 terpasang:", ", ".join(files))
