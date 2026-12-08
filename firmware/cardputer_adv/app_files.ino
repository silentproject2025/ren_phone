#include "common.h"
static void viewText(const String &path) {
  File f = SD.open(path);
  if (!f) { message("Gagal membuka file"); return; }
  do {
    header(path);
    int row = 0, col = 0;
    while (f.available() && row < 11) {
      char c = f.read();
      if (c == '\r') continue;
      if (c != '\n') { LCD.print(c); col++; }
      if (c == '\n' || col >= 39) { LCD.println(); row++; col = 0; }
    }
    char k;
    while (!(k = readKey())) {}
    if (k == K_ESC) break;
  } while (f.available());
  f.close();
}

static void browse(const String &dir) {
  while (true) {
    File d = SD.open(dir);
    if (!d) return;
    std::vector<String> names, paths;
    std::vector<bool> isDir;
    for (File f = d.openNextFile(); f && names.size() < 100; f = d.openNextFile()) {
      names.push_back(String(f.name()) + (f.isDirectory() ? "/" : ""));
      paths.push_back(f.path());
      isDir.push_back(f.isDirectory());
    }
    d.close();
    int i = menu(dir, names);
    if (i < 0) return;
    if (isDir[i]) browse(paths[i]);
    else viewText(paths[i]);
  }
}

void appFiles() {
  if (!sdOk) { message("SD tidak terbaca"); return; }
  browse("/");
}

void appNotes() {
  if (!sdOk) { message("SD tidak terbaca"); return; }
  const char *path = "/catatan.txt";
  int i;
  while ((i = menu("Catatan", { "Tambah baris", "Baca" })) >= 0) {
    if (i == 1) { viewText(path); continue; }
    String line;
    if (!input("Tulis, ok untuk simpan", line)) continue;
    File f = SD.open(path, FILE_APPEND);
    bool ok = f && f.println(line);
    f.close();
    message(ok ? "Tersimpan" : "Gagal menyimpan");
  }
}
