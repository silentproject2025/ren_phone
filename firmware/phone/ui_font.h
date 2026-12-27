#pragma once
// UI_FONT_V1: teks ukuran 1 memakai DejaVu9 (halus); ukuran >=2 tetap font lama supaya tata letak tidak bergeser.
const lgfx::IFont* emjF(const lgfx::IFont* base);
struct UiSmooth {
  LGFX_Sprite& s;
  UiSmooth(LGFX_Sprite& sp) : s(sp) { size(1); }
  ~UiSmooth() { done(); }
  void size(int n) { s.setFont(n == 1 ? emjF(&lgfx::fonts::DejaVu9) : emjF(&lgfx::fonts::Font0)); s.setTextSize(n); }
  void done() { s.setFont(emjF(&lgfx::fonts::Font0)); }
};
