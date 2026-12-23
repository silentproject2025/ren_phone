# Generator PCB

Butuh Python 3 dengan numpy, scipy, matplotlib, Pillow. Jalankan dari folder ini:

```
python3 ov.py       # tabrakan komponen (keluaran normal hanya "pour")
python3 route2.py   # routing -> routed.pkl (harus "left []")
python3 export.py   # Gerber, BOM, CPL, netlist -> out/
python3 drc.py      # harus violations 0 dan open nets {}
python3 chk.py      # via di pad / lubang
python3 hc.py       # jalur arus besar (3V3 "PUTUS" di U1.2 wajar: lewat jalur tipis ke plane)
python3 render.py   # out/preview.png
python3 extra.py    # KiCad, PDF 1:1, KONEKSI.md -> out/extra/
```

Ubah posisi atau komponen di `design.py`.
