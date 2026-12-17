# Newer patch scripts

One-shot patch scripts (Gallery, glass UI, clock styles, Luckfox, DOOM, video, sound, docs) that used to sit in the repository root. They are already applied to the sources.

**Run them from the repository root**, not from this folder:

```bash
python3 tools/patches/newer/apply_<name>.py --check   # if the script supports it
python3 tools/patches/newer/apply_<name>.py
```

Some scripts depend on an earlier one (see the header of each file).
