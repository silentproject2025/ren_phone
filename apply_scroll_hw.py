#!/usr/bin/env python3
"""SCROLL_HW_V1: Wikipedia & Browser ikut hardware scroll ST7796 (portrait). Jalankan dari akar repo."""
import pathlib, sys

p = pathlib.Path("firmware/phone/hwscroll_renphone.ino")
s = p.read_text(encoding="utf-8")
if "SCROLL_HW_V1" in s:
    sys.exit("Sudah terpasang.")
old = "case SCR_CHAT: case SCR_EBOOK: case SCR_BACKUP: case SCR_ABOUT:\n      return true;"
new = ("case SCR_CHAT: case SCR_EBOOK: case SCR_BACKUP: case SCR_ABOUT:\n"
       "    case SCR_WIKI: case SCR_BROWSER:   // SCROLL_HW_V1\n"
       "      return true;")
if s.count(old) != 1:
    sys.exit("Batal, pola tidak cocok.")
p.write_text(s.replace(old, new), encoding="utf-8")
print("OK", p)
