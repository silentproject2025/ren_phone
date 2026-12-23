#!/usr/bin/env python3
# apply_mc_tools.py -- Minecraft v3 (Luckfox): alat, tungku, kasur, lapar (MC_TOOLS_V1 / MC_HUNGER_V1)
# Jalankan dari akar repo:  python3 apply_mc_tools.py   (aman dijalankan sekali; menolak kalau sudah terpasang)
# Mengubah: firmware/spi_link/accretion_mc/mc3_core.h, test/mc3_pc.c, README.md, ../../CHANGELOG-accretion-v3.md
import os, sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
MC = os.path.join(ROOT, "firmware/spi_link/accretion_mc")

def rd(p):
    with open(p, encoding="utf-8") as f: return f.read()
def wr(p, s):
    with open(p, "w", encoding="utf-8", newline="\n") as f: f.write(s)
def rep(s, old, new, what):
    n = s.count(old)
    if n != 1: sys.exit("GAGAL (%s): teks lama ditemukan %d kali, harus tepat 1" % (what, n))
    return s.replace(old, new)
def cut(s, a, b, new, what):
    i = s.find(a); j = s.find(b, i + 1) if i >= 0 else -1
    if i < 0 or j < 0 or s.count(a) != 1: sys.exit("GAGAL (%s): penanda tidak ditemukan / tidak unik" % what)
    return s[:i] + new + s[j:]

core_path = os.path.join(MC, "mc3_core.h")
s = rd(core_path)
if "MC_TOOLS_V1" in s: sys.exit("mc3_core.h sudah memuat MC_TOOLS_V1: tidak ada yang diubah")

# ---------------------------------------------------------------- id blok + item
s = rep(s, "       B_FLOW6, B_FLOW5, B_FLOW4, B_FLOW3, B_FLOW2, B_FLOW1, B_COUNT };",
r'''       B_FLOW6, B_FLOW5, B_FLOW4, B_FLOW3, B_FLOW2, B_FLOW1, B_FURNACE, B_BED, B_COUNT };
// MC_TOOLS_V1: ITEM = benda yang bukan blok (tidak bisa dipasang). Id-nya menyambung setelah blok, jadi inv[] dan hot[]
// memakai satu ruang id (blok + item). Tingkat alat: 0 kayu, 1 batu, 2 besi, 3 berlian.
enum { I_INGOT = B_COUNT, I_PORK, I_COOKED, I_PICK0, I_PICK1, I_PICK2, I_PICK3, I_AXE0, I_AXE1, I_AXE2, I_AXE3,
       I_SWORD0, I_SWORD1, I_SWORD2, I_SWORD3, MC_NID };''', "enum blok")
s = rep(s, "#define MC_NITEM 19", "#define MC_NITEM 36", "MC_NITEM")
s = rep(s, "B_DIAMOND, B_GRASS, B_WATER };",
r'''B_DIAMOND, B_GRASS, B_WATER,
                                            B_FURNACE, B_BED, I_INGOT, I_PORK, I_COOKED, I_PICK0, I_PICK1, I_PICK2, I_PICK3,
                                            I_AXE0, I_AXE1, I_AXE2, I_AXE3, I_SWORD0, I_SWORD1, I_SWORD2, I_SWORD3 };''', "mc_items")
s = rep(s, "mc_name[B_COUNT] = {", "mc_name[MC_NID] = {", "mc_name dim")
s = rep(s, '"BERLIAN", "AIR", "AIR", "AIR", "AIR", "AIR", "AIR" };',
r'''"BERLIAN", "AIR", "AIR", "AIR", "AIR", "AIR", "AIR",
  "TUNGKU", "KASUR", "BATANG BESI", "DAGING MENTAH", "DAGING MATANG",
  "BELIUNG KAYU", "BELIUNG BATU", "BELIUNG BESI", "BELIUNG BERLIAN", "KAPAK KAYU", "KAPAK BATU", "KAPAK BESI", "KAPAK BERLIAN",
  "PEDANG KAYU", "PEDANG BATU", "PEDANG BESI", "PEDANG BERLIAN" };''', "mc_name isi")

# ---------------------------------------------------------------- struct game
s = rep(s, "uint16_t inv[B_COUNT]; uint8_t hot[MC_HOT];", "uint16_t inv[MC_NID]; uint8_t hot[MC_HOT];", "inv dim")
s = rep(s, "\n} mc_game_t;",
r'''
  float food, hunger_t, starve_t, eat_t;       // MC_HUNGER_V1: kenyang 0..20 (di luar mc_player_t supaya berkas lama tetap terbaca; disimpan di ekor berkas)
  int mine_x, mine_y, mine_z; float mine_t, mine_need;   // MC_TOOLS_V1: kemajuan menggali blok yang dibidik (tidak disimpan)
} mc_game_t;''', "struct game")
s = rep(s, "g->newconf = 0; g->req = MC_REQ_NONE;\n}",
        "g->newconf = 0; g->req = MC_REQ_NONE;\n  g->eat_t = 0; g->mine_t = 0; g->mine_need = 0; g->mine_x = g->mine_y = g->mine_z = -1;\n}", "reset_state")
s = rep(s, "memset(g->inv, 0, sizeof g->inv); memcpy(g->hot, mc_hot_default, sizeof g->hot);",
        "memset(g->inv, 0, sizeof g->inv); memcpy(g->hot, mc_hot_default, sizeof g->hot);\n  g->food = 20.0f; g->hunger_t = 0; g->starve_t = 0;", "game_new")

# ---------------------------------------------------------------- helper alat / drop / tungku / makan / tidur
HELP = r'''    default: return mc_isw(b) ? 0 : b;
  }
}

// ---------- MC_TOOLS_V1 / MC_HUNGER_V1: alat, kecepatan gali, drop, tungku, makan, tidur ----------
static inline int mc_tool_kind(int id) { return (id >= I_PICK0 && id <= I_SWORD3) ? (id - I_PICK0) / 4 + 1 : 0; }   // 1 beliung, 2 kapak, 3 pedang
static inline int mc_tool_tier(int id) { return (id - I_PICK0) & 3; }                                              // 0 kayu, 1 batu, 2 besi, 3 berlian
static inline int mc_is_food(int id) { return id == I_PORK || id == I_COOKED; }
// golongan blok: 1 = batu / bijih (beliung), 2 = kayu (kapak), 0 = alat tidak membantu
static int mc_blk_class(int b) {
  switch (b) {
    case B_STONE: case B_COBBLE: case B_SANDSTONE: case B_BRICK: case B_FURNACE: case B_COAL: case B_IRON: case B_GOLD: case B_DIAMOND: return 1;
    case B_LOG: case B_PLANKS: case B_BED: case B_CACTUS: return 2;
    default: return 0;
  }
}
// tingkat beliung minimum supaya blok menjatuhkan sesuatu; -1 = tidak perlu alat
static int mc_need_tier(int b) {
  switch (b) {
    case B_STONE: case B_COBBLE: case B_SANDSTONE: case B_BRICK: case B_FURNACE: case B_COAL: return 0;
    case B_IRON: return 1;
    case B_GOLD: case B_DIAMOND: return 2;
    default: return -1;
  }
}
static float mc_hardness(int b) {      // detik dengan tangan kosong
  switch (b) {
    case B_LEAVES: return 0.15f; case B_TORCH: case B_GLASS: return 0.2f; case B_SNOW: return 0.25f;
    case B_DIRT: case B_SAND: return 0.35f; case B_GRASS: case B_CACTUS: return 0.4f;
    case B_BED: return 0.9f; case B_PLANKS: return 1.1f; case B_LOG: return 1.6f; case B_SANDSTONE: return 1.6f;
    case B_STONE: case B_COBBLE: return 2.2f; case B_BRICK: case B_FURNACE: case B_COAL: return 2.6f;
    case B_IRON: return 3.4f; case B_GOLD: return 3.6f; case B_DIAMOND: return 4.0f;
    default: return 0.3f;
  }
}
static float mc_break_time(int b, int held) {
  static const float spd[4] = { 2.0f, 3.5f, 5.0f, 7.0f };
  float sp = 1.0f; const int k = mc_tool_kind(held), c = mc_blk_class(b);
  if (k && k == c) sp = spd[mc_tool_tier(held)];
  const float t = mc_hardness(b) / sp;
  return t < 0.12f ? 0.12f : t;
}
// apa yang dijatuhkan blok b kalau dipegang alat `held` (0 = tidak ada)
static int mc_drop_for(int b, int held) {
  const int need = mc_need_tier(b);
  if (need >= 0 && !(mc_tool_kind(held) == 1 && mc_tool_tier(held) >= need)) return 0;
  return mc_drop(b);
}
static float mc_attack_dmg(int held) {
  static const float sw[4] = { 5.0f, 6.0f, 7.0f, 8.0f }, ax[4] = { 4.5f, 5.0f, 5.5f, 6.0f }, pk[4] = { 4.0f, 4.5f, 5.0f, 5.5f };
  const int k = mc_tool_kind(held);
  return k == 3 ? sw[mc_tool_tier(held)] : (k == 2 ? ax[mc_tool_tier(held)] : (k == 1 ? pk[mc_tool_tier(held)] : 3.5f));
}
static void mc_mob_died(mc_game_t* g, mc_mob_t* mo) {
  if (mo->type == MOB_PIG && g->mode == 0) {
    const int n = 1 + (int)(mc_rnd(g) & 1u); char t[40];
    g->inv[I_PORK] = (uint16_t)(g->inv[I_PORK] + n > 999 ? 999 : g->inv[I_PORK] + n);
    snprintf(t, sizeof t, "%s X%d", mc_name[I_PORK], n); mc_msg(g, t);
  }
  mc_mob_kill(mo);
}
static int mc_near_furnace(const mc_game_t* g) {       // tungku dalam 3 blok (datar) / 2 blok (tinggi) dari badan pemain
  const int px = (int)floorf(g->p.x), py = (int)floorf(g->p.y + 0.9f), pz = (int)floorf(g->p.z);
  for (int dy = -2; dy <= 2; dy++) for (int dz = -3; dz <= 3; dz++) for (int dx = -3; dx <= 3; dx++)
    if (mc_getb(&g->w, px + dx, py + dy, pz + dz) == B_FURNACE) return 1;
  return 0;
}
static void mc_eat(mc_game_t* g, int item) {
  if (g->eat_t > 0) return;
  if (g->mode == 1) { mc_msg(g, "KREATIF: TIDAK PERLU MAKAN"); g->eat_t = 1.5f; return; }
  if (g->food >= 20.0f) { mc_msg(g, "SUDAH KENYANG"); g->eat_t = 1.0f; return; }
  if (g->inv[item] == 0) { mc_msg(g, "HABIS"); g->eat_t = 0.6f; return; }
  g->inv[item]--; g->food += item == I_COOKED ? 8.0f : 3.0f; if (g->food > 20.0f) g->food = 20.0f;
  g->eat_t = 0.7f; mc_msg(g, item == I_COOKED ? "ENAK!" : "HMM... MENTAH");
}
static void mc_sleep(mc_game_t* g, const int* bed) {
  float d, ss; mc_light_params(g->p.tod, &d, &ss);
  if (d > 0.3f) { mc_msg(g, "HANYA BISA TIDUR MALAM HARI"); return; }
  g->p.tod = 0.02f;
  g->spx = bed[0] + 0.5f; g->spy = (float)(bed[1] + 1); g->spz = bed[2] + 0.5f;
  for (int i = 0; i < MC_MAXMOB; i++) if (g->mob[i].type == MOB_ZOMBIE) mc_mob_kill(&g->mob[i]);
  mc_msg(g, "SELAMAT PAGI! TITIK LAHIR DISIMPAN");
}'''
s = rep(s, "    default: return mc_isw(b) ? 0 : b;\n  }\n}", HELP, "helper")

# ---------------------------------------------------------------- respawn
s = rep(s, "  memset(g->mob, 0, sizeof g->mob); g->spawn_t = 8.0f;",
r'''  g->food = 20.0f; g->hunger_t = 0; g->starve_t = 0;
  for (int k = 0; k < 6 && mc_box_hit(&g->w, p->x, p->y, p->z); k++) p->y += 1.0f;     // titik lahir (kasur) tertimbun: naik ke atasnya
  p->peak = p->y;
  memset(g->mob, 0, sizeof g->mob); g->spawn_t = 8.0f;''', "respawn")

# ---------------------------------------------------------------- update: lapar + pemulihan
s = rep(s, "  if (p->hp < 20.0f && g->mode == 0) { p->regen += dt; if (p->regen >= 3.5f) { p->regen = 0; p->hp += 1.0f; if (p->hp > 20.0f) p->hp = 20.0f; } }\n  if (g->mode == 1) p->hp = 20.0f;",
r'''  if (g->mode == 1) { p->hp = 20.0f; g->food = 20.0f; g->hunger_t = 0; g->starve_t = 0; }
  else if (!p->dead) {                                              // MC_HUNGER_V1
    g->hunger_t += dt * ((in->sprint && (in->fwd != 0 || in->side != 0)) ? 1.8f : 1.0f);
    if (g->hunger_t >= 30.0f) { g->hunger_t -= 30.0f; if (g->food > 0.0f) g->food -= 1.0f; }
    if (g->food >= 7.0f && p->hp < 20.0f) {
      p->regen += dt;
      if (p->regen >= (g->food >= 18.0f ? 1.8f : 3.5f)) { p->regen = 0; p->hp += 1.0f; if (p->hp > 20.0f) p->hp = 20.0f; g->hunger_t += 4.0f; }
    } else p->regen = 0;
    if (g->food <= 0.0f) { g->starve_t += dt; if (g->starve_t >= 4.0f) { g->starve_t = 0; if (p->hp > 1.0f) mc_hurt_player(g, 1.0f); } }
    else g->starve_t = 0;
  }''', "regen")

# ---------------------------------------------------------------- update: tangan
HAND = r'''  // tangan: serang mob / gali blok / taruh blok / makan / tidur (MC_TOOLS_V1, MC_HUNGER_V1)
  if (p->cool > 0) p->cool -= dt;
  if (g->eat_t > 0) g->eat_t -= dt;
  if (p->dead) return;
  const int held = g->hot[p->sel % MC_HOT];
  if (!in->brk) { g->mine_t = 0; g->mine_need = 0; g->mine_x = -1; }
  if (in->brk || in->place) {
    const float sp = sinf(p->pitch), cp = cosf(p->pitch);
    const float dd[3] = { sy * cp, sp, cy * cp }, oo[3] = { p->x, p->y + MC_EYE, p->z };
    int hh[3] = { 0, 0, 0 }, pr[3] = { 0, 0, 0 }; float tb = 1e9f;
    const int has = mc_pick(w, p, hh, pr, &tb);
    if (in->brk) {
      float tm = 0; const int mi = mc_mob_ray(g, oo, dd, 3.8f, &tm);
      if (mi >= 0 && (!has || tm < tb)) {
        g->mine_t = 0; g->mine_need = 0; g->mine_x = -1;
        if (p->cool <= 0) {
          mc_mob_t* mo = &g->mob[mi];
          mo->hp -= mc_attack_dmg(held); mo->hurt = 0.4f; mo->vx += dd[0] * 6.0f; mo->vz += dd[2] * 6.0f; mo->vy = 4.5f; mo->ground = 0; mo->wt = 3.0f; mo->wyaw = atan2f(dd[0], dd[2]);
          if (mo->hp <= 0) mc_mob_died(g, mo);
          p->cool = 0.42f;
        }
      } else if (has && p->cool <= 0) {
        const int bb = w->b[MC_IDX(hh[0], hh[1], hh[2])];
        if (bb != B_BEDROCK) {
          if (g->mine_x != hh[0] || g->mine_y != hh[1] || g->mine_z != hh[2]) { g->mine_x = hh[0]; g->mine_y = hh[1]; g->mine_z = hh[2]; g->mine_t = 0; }
          g->mine_need = g->mode == 1 ? 0.0f : mc_break_time(bb, held);
          g->mine_t += dt;
          if (g->mine_t >= g->mine_need) {
            mc_set(w, hh[0], hh[1], hh[2], B_AIR); p->cool = g->mode == 1 ? 0.22f : 0.1f;
            g->mine_t = 0; g->mine_need = 0; g->mine_x = -1;
            if (g->mode == 0) {
              const int dr = mc_drop_for(bb, held), nt = mc_need_tier(bb);
              if (dr) { if (g->inv[dr] < 999) g->inv[dr]++; }
              else if (mc_drop(bb) && nt >= 0) mc_msg(g, nt == 0 ? "PERLU BELIUNG" : (nt == 1 ? "PERLU BELIUNG BATU" : "PERLU BELIUNG BESI"));
            }
          }
        }
      }
    } else if (p->cool <= 0) {
      const int tgt = has ? w->b[MC_IDX(hh[0], hh[1], hh[2])] : B_AIR;
      if (tgt == B_BED) { mc_sleep(g, hh); p->cool = 0.6f; }
      else if (held >= B_COUNT) { if (mc_is_food(held)) mc_eat(g, held); }
      else if (has && pr[1] >= 0 && pr[1] < MC_H) {
        const int item = held, cur = w->b[MC_IDX(pr[0], pr[1], pr[2])];
        if (g->mode == 0 && g->inv[item] == 0) { mc_msg(g, "HABIS"); p->cool = 0.35f; }
        else if (cur == B_AIR || mc_isw(cur)) {
          mc_set(w, pr[0], pr[1], pr[2], item);
          if (mc_blk_solid(item) && mc_box_hit(w, p->x, p->y, p->z)) {
            // blok jatuh tepat di bawah / di dalam kaki: pemain naik ke atasnya (menara). Ini jalan keluar dari lubang.
            const float ny = (float)pr[1] + 1.0f;
            if (pr[1] == (int)floorf(p->y) && ny - p->y <= 1.001f && !mc_box_hit(w, p->x, ny, p->z)) {
              p->camoff -= ny - p->y; p->y = ny; p->vy = 0; p->ground = 1; p->peak = p->y; p->cool = 0.22f;
              if (g->mode == 0) g->inv[item]--;
            } else mc_set(w, pr[0], pr[1], pr[2], cur);                  // di badan / kepala sendiri: batal
          } else { p->cool = 0.22f; if (g->mode == 0) g->inv[item]--; }
        }
      }
    }
  }
'''
s = cut(s, "  // tangan: serang mob / hancurkan blok / taruh blok\n", "\n  // dunia: air mengalir, mob, spawn", HAND, "tangan")

# ---------------------------------------------------------------- resep
REC = r'''#define MC_NREC 22
typedef struct { uint8_t out, on, a, an, b, bn, st; } mc_recipe_t;      // st = 1: butuh tungku dalam 3 blok
static const mc_recipe_t mc_rec[MC_NREC] = {
  { B_PLANKS, 4, B_LOG, 1, 0, 0, 0 },
  { B_TORCH, 4, B_COAL, 1, B_PLANKS, 1, 0 },
  { B_GLASS, 2, B_SAND, 2, B_COAL, 1, 0 },
  { B_BRICK, 2, B_COBBLE, 2, B_DIRT, 2, 0 },
  { B_STONE, 2, B_COBBLE, 2, B_COAL, 1, 0 },
  { B_SANDSTONE, 2, B_SAND, 4, 0, 0, 0 },
  { B_FURNACE, 1, B_COBBLE, 8, 0, 0, 0 },
  { B_BED, 1, B_LEAVES, 6, B_PLANKS, 3, 0 },
  { I_INGOT, 1, B_IRON, 1, B_COAL, 1, 1 },
  { I_COOKED, 2, I_PORK, 2, B_COAL, 1, 1 },
  { I_PICK0, 1, B_PLANKS, 5, 0, 0, 0 }, { I_PICK1, 1, B_COBBLE, 3, B_PLANKS, 2, 0 }, { I_PICK2, 1, I_INGOT, 3, B_PLANKS, 2, 0 }, { I_PICK3, 1, B_DIAMOND, 3, B_PLANKS, 2, 0 },
  { I_AXE0, 1, B_PLANKS, 5, 0, 0, 0 }, { I_AXE1, 1, B_COBBLE, 3, B_PLANKS, 2, 0 }, { I_AXE2, 1, I_INGOT, 3, B_PLANKS, 2, 0 }, { I_AXE3, 1, B_DIAMOND, 3, B_PLANKS, 2, 0 },
  { I_SWORD0, 1, B_PLANKS, 3, 0, 0, 0 }, { I_SWORD1, 1, B_COBBLE, 2, B_PLANKS, 1, 0 }, { I_SWORD2, 1, I_INGOT, 2, B_PLANKS, 1, 0 }, { I_SWORD3, 1, B_DIAMOND, 2, B_PLANKS, 1, 0 },
};
'''
s = cut(s, "#define MC_NREC 6\n", "#define MC_NSET 6", REC, "resep")
s = rep(s, "static int mc_can_craft(const mc_game_t* g, int i) {\n  const mc_recipe_t* r = &mc_rec[i];\n  return g->inv[r->a] >= r->an && (!r->bn || g->inv[r->b] >= r->bn);\n}",
r'''static int mc_have_mats(const mc_game_t* g, int i) {
  const mc_recipe_t* r = &mc_rec[i];
  return g->inv[r->a] >= r->an && (!r->bn || g->inv[r->b] >= r->bn);
}
static int mc_can_craft(const mc_game_t* g, int i) { return mc_have_mats(g, i) && (!mc_rec[i].st || mc_near_furnace(g)); }''', "can_craft")
s = rep(s, '        if (!mc_can_craft(g, g->mcur)) { mc_msg(g, "BAHAN KURANG"); return; }',
r'''        if (!mc_have_mats(g, g->mcur)) { mc_msg(g, "BAHAN KURANG"); return; }
        if (!mc_can_craft(g, g->mcur)) { mc_msg(g, "BUTUH TUNGKU DI DEKAT"); return; }''', "craft msg")

# ---------------------------------------------------------------- grafis: tekstur blok baru, sprite item
s = rep(s, "uint8_t tex[B_COUNT][3][256];", "uint8_t tex[MC_NID][3][256];", "tex dim")
s = rep(s, "    case B_WATER: return n < 128 ? 19 : 20;\n  }",
r'''    case B_FURNACE: {
      if (f == 2) return n < 128 ? 4 : 5;
      if (f == 0) { if (x >= 3 && x <= 12 && y >= 3 && y <= 12) return (x == 3 || x == 12 || y == 3 || y == 12) ? 14 : 15; return n < 128 ? 4 : 5; }
      if (x >= 3 && x <= 12 && y >= 6 && y <= 13) {             // mulut tungku
        if (x == 3 || x == 12 || y == 6) return 14;
        if (y >= 11) return (x >= 5 && x <= 10) ? (y == 11 ? MC_TEX_FLAME2 : MC_TEX_FLAME) : 15;
        return 15;
      }
      const int cx = x + (y / 4) * 3;
      if (cx % 4 == 3 || y % 4 == 3) return 5;
      return (mc_hash(cx / 4, y / 4, 63) & 1u) ? 4 : 5; }
    case B_BED: {
      if (f == 2) return n < 128 ? 10 : 11;
      if (f == 0) {
        if (x < 2 || x > 13 || y < 1 || y > 14) return 17;
        if (y < 6) return (y == 1 || x == 2 || x == 13) ? 22 : 21;                // bantal
        return n < 40 ? 17 : 16; }                                               // selimut
      if (y < 6) return n < 128 ? 16 : 17;
      return (y % 4 == 3) ? 11 : 10; }
    case B_WATER: return n < 128 ? 19 : 20;
  }''', "texel")
SPR = r'''static const char* const mc_spr_pick[16] = {
  "................", "................", "................", "....hhhhh.......", "..hhHHHHHhh.....", "...HH...HHHhs...", "..........HHh...", ".........ssHh...",
  "........Ss.HHh..", ".......ss...Hh..", "......Ss....Hh..", ".....ss.....Hh..", "....Ss.....HHh..", "...ss......Hh...", "..Ss........h...", "................" };
static const char* const mc_spr_axe[16] = {
  "................", "................", "........HHhh....", ".......HHHhhh...", "......HHHHhhh...", "......HHHHh.h...", ".......HH.Ss....", ".........ss.....",
  "........Ss......", ".......ss.......", "......Ss........", ".....ss.........", "....Ss..........", "...ss...........", "..Ss............", "................" };
static const char* const mc_spr_sword[16] = {
  "................", "..............Hh", ".............Hh.", "............Hh..", "...........Hh...", "..........Hh....", ".........Hh.....", "........Hh......",
  "...S...Hh.......", "....S.Hh........", ".....S..........", "....S.S.........", "...S...S........", ".sS.............", ".Ss.............", "................" };
static const char* const mc_spr_ingot[16] = {
  "................", "................", "................", "................", "................", "................", "....HHHHHHHHH...", "...HHHHHHHHHHh..",
  "..HHHHHHHHHHhh..", "..hhhhhhhhhhh...", "................", "................", "................", "................", "................", "................" };
static const char* const mc_spr_pork[16] = {
  "................", "................", "...ppppp........", "..pPPPPPp.......", ".pPPPPPPPp......", ".pPPPPPPPp......", ".pPPPPPPPp......", ".pPPPPPPPp......",
  "..pPPPPWw.......", "...pppppWw......", ".........Ww.....", "..........Ww....", "...........Ww...", "............WWw.", "...........WWWw.", "................" };
static const char* const mc_spr_cooked[16] = {
  "................", "................", "...ccccc........", "..cCCCCCc.......", ".cCCCCCCCc......", ".cCCCCCCCc......", ".cCCCCCCCc......", ".cCCCCCCCc......",
  "..cCCCCWw.......", "...cccccWw......", ".........Ww.....", "..........Ww....", "...........Ww...", "............WWw.", "...........WWWw.", "................" };
// huruf sprite -> bahan palet: S/s gagang, H/h kepala (menurut tingkat), P/p daging mentah, C/c daging matang, W/w tulang
static uint8_t mc_item_texel(int id, int x, int y) {
  static const uint8_t headH[4] = { 10, 4, 18, 26 }, headh[4] = { 11, 5, 5, 20 };
  const char* const* spr; int tier = 0;
  if (id == I_INGOT) { spr = mc_spr_ingot; tier = 2; }
  else if (id == I_PORK) spr = mc_spr_pork;
  else if (id == I_COOKED) spr = mc_spr_cooked;
  else { const int k = mc_tool_kind(id); if (!k) return MC_TEX_CLEAR; spr = k == 1 ? mc_spr_pick : (k == 2 ? mc_spr_axe : mc_spr_sword); tier = mc_tool_tier(id); }
  switch (spr[y][x]) {
    case 'H': return headH[tier]; case 'h': return headh[tier]; case 'S': return 8; case 's': return 9;
    case 'P': return 24; case 'p': return 16; case 'C': return 11; case 'c': return 9; case 'W': return 21; case 'w': return 22;
    default: return MC_TEX_CLEAR;
  }
}

static void mc_pal_build('''
s = rep(s, "static void mc_pal_build(", SPR, "sprite")
s = rep(s, "    g->tex[b][f][y * 16 + x] = mc_texel(b, f, x, y);\n",
r'''    g->tex[b][f][y * 16 + x] = mc_texel(b, f, x, y);
  for (int b = B_COUNT; b < MC_NID; b++) for (int f = 0; f < 3; f++) for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++)
    g->tex[b][f][y * 16 + x] = mc_item_texel(b, x, y);
''', "gfx init")

# ---------------------------------------------------------------- HUD: lapar + kemajuan gali
s = rep(s, "if (p->air < 9.95f) {",
r'''if (g->mode == 0) {                                               // lapar: 10 paha (MC_HUNGER_V1), habis dari kanan
    static const char* const drum[6] = { ".XXX...", "XXXXX..", "XXXXX..", ".XXXb..", "...bb..", "....bb." };
    for (int i = 0; i < 10; i++) {
      const int j = 9 - i, hx = x0 + MC_HOT * 20 - 80 + i * 8, hy = y0 - 9, full = g->food >= (j + 1) * 2, half = !full && g->food >= j * 2 + 1;
      for (int r = 0; r < 6; r++) for (int c = 0; c < 7; c++) {
        const char ch = drum[r][c]; if (ch == '.') continue;
        mc_px(out, hx + c, hy + r, ch == 'b' ? (full || half ? MC_UI_WHITE : MC_UI_GRAY) : (full || (half && c < 3) ? MC_UI_ORANGE : MC_UI_SLOT));
      }
    }
  }
  if (g->mine_need > 0.3f && g->mine_t > 0.0f) {                      // kemajuan gali
    const int bw = 24, bx = MC_OUT_W / 2 - bw / 2, by = MC_OUT_H / 2 + 12, fw = (int)(bw * mc_clampf(g->mine_t / g->mine_need, 0.0f, 1.0f));
    mc_rect(out, bx - 1, by - 1, bx + bw + 1, by + 4, MC_UI_BLACK); mc_rect(out, bx, by, bx + fw, by + 3, MC_UI_YELLOW);
  }
  if (p->air < 9.95f) {''', "hud")

# ---------------------------------------------------------------- menu
MENU = r'''  if (g->mtab == 0) {
    for (int i = 0; i < MC_NITEM; i++) {
      const int cx = 14 + (i % 9) * 32, cy = 27 + (i / 9) * 24, item = mc_items[i];
      mc_rect(out, cx, cy, cx + 30, cy + 23, MC_UI_SLOT);
      mc_icon(out, gf, item, cx + 7, cy + 1, g->mode == 0 && g->inv[item] == 0);
      if (g->mode == 0) { snprintf(t, sizeof t, "%d", g->inv[item]); mc_text(out, cx + 15 - mc_text_w(t, 1) / 2, cy + 17, t, g->inv[item] ? MC_UI_WHITE : MC_UI_GRAY, 1, 0); }
      else mc_text(out, cx + 11, cy + 17, "~", MC_UI_GRAY, 1, 0);
      if (i == g->mcur) {
        for (int k = 0; k < 30; k++) { mc_px(out, cx + k, cy, MC_UI_SEL); mc_px(out, cx + k, cy + 22, MC_UI_SEL); }
        for (int k = 0; k < 23; k++) { mc_px(out, cx, cy + k, MC_UI_SEL); mc_px(out, cx + 29, cy + k, MC_UI_SEL); }
      }
    }
    snprintf(t, sizeof t, "%s", mc_name[mc_items[g->mcur]]);
    mc_text(out, 14, 125, t, MC_UI_SEL, 1, 0);
    snprintf(t, sizeof t, "SLOT %d: %s", g->p.sel % MC_HOT + 1, mc_name[g->hot[g->p.sel % MC_HOT]]);
    mc_text(out, 14, 134, t, MC_UI_LGRAY, 1, 0);
    mc_text(out, 14, 144, "JOYSTICK: PILIH   KETUK: PASANG DI SLOT", MC_UI_GRAY, 1, 0);
    mc_text(out, 14, 151, "KETUK SLOT DI BAWAH = GANTI SLOT TUJUAN", MC_UI_GRAY, 1, 0);
    mc_text(out, 14, 158, "LOM: TAB BERIKUT   TAHAN LAYAR: TUTUP", MC_UI_GRAY, 1, 0);
  } else if (g->mtab == 1) {
    const int top = g->mcur >= 6 ? g->mcur - 5 : 0;                   // daftar resep bergulir, 6 baris
    for (int n = 0; n < 6 && top + n < MC_NREC; n++) {
      const int i = top + n;
      const mc_recipe_t* rc = &mc_rec[i]; const int cy = 28 + n * 21, can = g->mode == 0 && mc_can_craft(g, i);
      if (i == g->mcur) mc_rect(out, 12, cy - 2, 308, cy + 18, MC_UI_SLOT);
      mc_icon(out, gf, rc->out, 16, cy, !can);
      snprintf(t, sizeof t, "%s X%d", mc_name[rc->out], rc->on);
      mc_text(out, 38, cy + 5, t, can ? MC_UI_WHITE : MC_UI_GRAY, 1, 0);
      if (rc->bn) snprintf(t, sizeof t, "%s X%d + %s X%d%s", mc_name[rc->a], rc->an, mc_name[rc->b], rc->bn, rc->st ? " + TUNGKU" : "");
      else snprintf(t, sizeof t, "%s X%d%s", mc_name[rc->a], rc->an, rc->st ? " + TUNGKU" : "");
      mc_text(out, 130, cy + 5, t, can ? MC_UI_GREEN : MC_UI_GRAY, 1, 0);
      if (i == g->mcur) for (int k = 12; k < 308; k++) { mc_px(out, k, cy - 2, MC_UI_SEL); mc_px(out, k, cy + 17, MC_UI_SEL); }
    }
    snprintf(t, sizeof t, "%d/%d", g->mcur + 1, MC_NREC); mc_text(out, 308 - mc_text_w(t, 1) - 2, 158, t, MC_UI_GRAY, 1, 0);
    mc_text(out, 14, 158, g->mode ? "MODE KREATIF: SEMUA BLOK SUDAH ADA" : (mc_rec[g->mcur].st && !mc_near_furnace(g) ? "BUTUH TUNGKU DI DEKAT (3 BLOK)" : "KETUK: BUAT   JOYSTICK ATAS/BAWAH: PILIH"), MC_UI_GRAY, 1, 0);
'''
s = cut(s, "  if (g->mtab == 0) {\n    for (int i = 0; i < MC_NITEM; i++) {", "  } else {\n    for (int i = 0; i < MC_NSET; i++) {", MENU, "menu")

# ---------------------------------------------------------------- simpan / muat
SAVE = r'''#define MC_MAGIC3 0x3357434Du   /* "MCW3" */
// Format berkas: hdr[7] = 27 -> berkas lama (inv[27], tanpa ekor); hdr[7] = MC_FMT2 -> inv[MC_NID] + ekor 16 byte {lapar, 0, 0, 0}.
#define MC_OLD_NBLK 27
#define MC_FMT2 (0x80000000u | ((uint32_t)MC_NID << 8) | (uint32_t)B_COUNT)
static int mc_save(const char* path, const mc_game_t* g) {
  char tmp[300]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
  FILE* f = fopen(tmp, "wb"); if (!f) return -1;
  const uint32_t hdr[8] = { MC_MAGIC3, MC_W, MC_D, MC_H, g->w.seed, (uint32_t)sizeof(mc_player_t), (uint32_t)g->mode, MC_FMT2 };
  const float sp[3] = { g->spx, g->spy, g->spz }, tail[4] = { g->food, 0, 0, 0 };
  int ok = fwrite(hdr, sizeof hdr, 1, f) == 1 && fwrite(&g->p, sizeof g->p, 1, f) == 1 && fwrite(g->inv, sizeof g->inv, 1, f) == 1 &&
           fwrite(g->hot, sizeof g->hot, 1, f) == 1 && fwrite(sp, sizeof sp, 1, f) == 1 && fwrite(g->w.b, sizeof g->w.b, 1, f) == 1 &&
           fwrite(tail, sizeof tail, 1, f) == 1;
  ok = (fclose(f) == 0) && ok;
  if (!ok) { remove(tmp); return -1; }
  return rename(tmp, path) == 0 ? 0 : -1;
}
// 0 = dimuat, -1 = tidak ada / rusak (g tidak disentuh)
static int mc_load(const char* path, mc_game_t* g) {
  FILE* f = fopen(path, "rb"); if (!f) return -1;
  uint32_t hdr[8];
  int ok = fread(hdr, sizeof hdr, 1, f) == 1 && hdr[0] == MC_MAGIC3 && hdr[1] == MC_W && hdr[2] == MC_D && hdr[3] == MC_H &&
           hdr[5] == sizeof(mc_player_t) && hdr[6] <= 1 && (hdr[7] == MC_OLD_NBLK || hdr[7] == MC_FMT2);
  const int cur = ok && hdr[7] == MC_FMT2, ninv = cur ? MC_NID : MC_OLD_NBLK;
  if (ok) {
    const long expect = (long)(sizeof hdr + sizeof(mc_player_t) + (size_t)ninv * sizeof(uint16_t) + sizeof g->hot + 3 * sizeof(float) + sizeof g->w.b + (cur ? 4 * sizeof(float) : 0));
    fseek(f, 0, SEEK_END); ok = ftell(f) == expect; fseek(f, (long)sizeof hdr, SEEK_SET);
  }
  if (!ok) { fclose(f); return -1; }
  mc_player_t pp; float sp[3], tail[4] = { 20.0f, 0, 0, 0 }; uint16_t inv[MC_NID]; uint8_t hot[MC_HOT];
  memset(inv, 0, sizeof inv);
  ok = fread(&pp, sizeof pp, 1, f) == 1 && fread(inv, sizeof(uint16_t), (size_t)ninv, f) == (size_t)ninv && fread(hot, sizeof hot, 1, f) == 1 &&
       fread(sp, sizeof sp, 1, f) == 1 && fread(g->w.b, sizeof g->w.b, 1, f) == 1 && (!cur || fread(tail, sizeof tail, 1, f) == 1);
  fclose(f);
  if (!ok) return -1;
  if (!(pp.tod >= 0.0f && pp.tod < 1.0f)) pp.tod = 0.2f;          // tahan terhadap file rusak
  if (!(pp.hp > 0.0f && pp.hp <= 20.0f)) pp.hp = 20.0f;
  if (!(tail[0] >= 0.0f && tail[0] <= 20.0f)) tail[0] = 20.0f;
  pp.dead = 0; pp.hurt = 0; pp.dead_t = 0;
  for (int i = 0; i < MC_HOT; i++) if (hot[i] == 0 || hot[i] >= MC_NID) hot[i] = mc_hot_default[i];
  for (int i = 0; i < MC_NID; i++) if (inv[i] > 999) inv[i] = 999;
  memcpy(g->inv, inv, sizeof inv); memcpy(g->hot, hot, sizeof hot);
  g->w.seed = hdr[4]; g->p = pp; g->mode = (int)hdr[6]; g->spx = sp[0]; g->spy = sp[1]; g->spz = sp[2];
  g->food = tail[0]; g->hunger_t = 0; g->starve_t = 0;
  mc_rebuild_aux(&g->w);
  mc_game_reset_state(g);
  if (pp.sel < 0 || pp.sel >= MC_HOT) g->p.sel = 0;
  return 0;
}

'''
s = cut(s, '#define MC_MAGIC3 0x3357434Du', "// satu frame lengkap: dunia + mob + HUD + menu", SAVE, "simpan")
wr(core_path, s)
print("OK  mc3_core.h")

# ================================================================ tes PC
tp = os.path.join(MC, "test/mc3_pc.c")
t = rd(tp)
t = rep(t, '    mc_input_t b = in; b.brk = 1; run(&b, 0.3f);\n    CHECK(G.w.b[MC_IDX(bx, by, bz)] == B_AIR && G.inv[B_COBBLE] == 1, "hancurkan batu -> dapat 1 batu bulat");',
        '    G.hot[0] = I_PICK1; G.p.sel = 0; mc_input_t b = in; b.brk = 1; run(&b, 0.7f);\n    CHECK(G.w.b[MC_IDX(bx, by, bz)] == B_AIR && G.inv[B_COBBLE] == 1, "hancurkan batu dengan beliung batu -> dapat 1 batu bulat");', "tes batu")
NEWT = r'''  // ---- alat, gali, drop (MC_TOOLS_V1) ----
  mc_gfx_init(&GF);
  CHECK(mc_tool_kind(I_PICK0) == 1 && mc_tool_kind(I_AXE3) == 2 && mc_tool_kind(I_SWORD2) == 3 && mc_tool_kind(B_STONE) == 0 && mc_tool_kind(I_INGOT) == 0 && mc_tool_tier(I_SWORD2) == 2 && mc_tool_tier(I_PICK3) == 3 && mc_tool_tier(I_AXE1) == 1, "id alat: jenis dan tingkat");
  CHECK(MC_NID == B_COUNT + 15 && I_SWORD3 == MC_NID - 1 && B_COUNT == 29, "ruang id: %d blok + 15 item = %d", B_COUNT, MC_NID);
  { int ok = 1; for (int tr = 0; tr < 3; tr++) if (!(mc_break_time(B_STONE, I_PICK0 + tr) > mc_break_time(B_STONE, I_PICK0 + tr + 1))) ok = 0;
    CHECK(ok && mc_break_time(B_STONE, 0) > mc_break_time(B_STONE, I_PICK0), "beliung makin tinggi tingkatnya makin cepat memecah batu (%.2f > %.2f > .. > %.2f s)", mc_break_time(B_STONE, 0), mc_break_time(B_STONE, I_PICK0), mc_break_time(B_STONE, I_PICK3));
    CHECK(mc_break_time(B_LOG, I_AXE1) < mc_break_time(B_LOG, I_PICK3) && mc_break_time(B_LOG, I_PICK3) == mc_break_time(B_LOG, 0) && mc_break_time(B_STONE, I_AXE3) == mc_break_time(B_STONE, 0), "kapak untuk kayu, beliung untuk batu; alat yang salah tidak membantu");
    CHECK(mc_break_time(B_DIAMOND, I_PICK3) >= 0.12f && mc_break_time(B_LEAVES, 0) >= 0.12f, "waktu gali tidak pernah di bawah 0,12 detik"); }
  CHECK(mc_drop_for(B_STONE, 0) == 0 && mc_drop_for(B_STONE, I_PICK0) == B_COBBLE && mc_drop_for(B_STONE, I_AXE3) == 0 && mc_drop_for(B_STONE, I_SWORD3) == 0, "batu: tanpa beliung tidak menjatuhkan apa-apa, beliung kayu cukup");
  CHECK(mc_drop_for(B_COAL, I_PICK0) == B_COAL && mc_drop_for(B_IRON, I_PICK0) == 0 && mc_drop_for(B_IRON, I_PICK1) == B_IRON && mc_drop_for(B_GOLD, I_PICK1) == 0 && mc_drop_for(B_GOLD, I_PICK2) == B_GOLD && mc_drop_for(B_DIAMOND, I_PICK1) == 0 && mc_drop_for(B_DIAMOND, I_PICK2) == B_DIAMOND, "bijih: besi butuh beliung batu, emas dan berlian butuh beliung besi");
  CHECK(mc_drop_for(B_DIRT, 0) == B_DIRT && mc_drop_for(B_GRASS, 0) == B_DIRT && mc_drop_for(B_LOG, 0) == B_LOG && mc_drop_for(B_BED, 0) == B_BED && mc_drop_for(B_GLASS, 0) == 0 && mc_drop_for(B_FURNACE, 0) == 0 && mc_drop_for(B_FURNACE, I_PICK0) == B_FURNACE, "tanah, kayu, kasur tanpa alat; kaca tidak menjatuhkan; tungku butuh beliung");
  { int ok = 1; for (int tr = 0; tr < 4; tr++) if (!(mc_attack_dmg(I_SWORD0 + tr) > mc_attack_dmg(I_AXE0 + tr) && mc_attack_dmg(I_AXE0 + tr) > mc_attack_dmg(I_PICK0 + tr) && mc_attack_dmg(I_PICK0 + tr) > 3.5f)) ok = 0;
    CHECK(ok && mc_attack_dmg(0) == 3.5f && mc_attack_dmg(B_DIRT) == 3.5f && mc_attack_dmg(I_SWORD1) > mc_attack_dmg(I_SWORD0) && mc_attack_dmg(I_SWORD3) >= 8.0f, "per tingkat: pedang > kapak > beliung > tangan (3,5); pedang berlian 8"); }
  { int ok = 1, uniq = 1; for (int i = 0; i < MC_NITEM; i++) { const int id = mc_items[i]; if (id == 0 || id >= MC_NID || !mc_name[id][0] || strlen(mc_name[id]) > 16) ok = 0; for (int j = 0; j < i; j++) if (mc_items[j] == id) uniq = 0; }
    CHECK(ok && uniq, "daftar inventaris: %d id valid, unik, nama <= 16 huruf", MC_NITEM); }
  { int seen[MC_NID] = { 0 }, ok = 1; for (int i = 0; i < MC_NREC; i++) { const mc_recipe_t* r = &mc_rec[i]; if (r->out == 0 || r->out >= MC_NID || r->a == 0 || r->a >= MC_NID || r->b >= MC_NID || r->on == 0 || r->an == 0 || (r->bn && !r->b)) ok = 0; seen[r->out] = 1; }
    int need[16] = { B_FURNACE, B_BED, I_INGOT, I_COOKED, I_PICK0, I_PICK1, I_PICK2, I_PICK3, I_AXE0, I_AXE1, I_AXE2, I_AXE3, I_SWORD0, I_SWORD1, I_SWORD2, I_SWORD3 }; int all = 1; for (int i = 0; i < 16; i++) if (!seen[need[i]]) all = 0;
    CHECK(ok && all, "%d resep valid; tungku, kasur, batang, daging matang dan 12 alat semuanya bisa dibuat", MC_NREC); }
  { int ok = 1; for (int id = B_COUNT; id < MC_NID; id++) { int n = 0; for (int i = 0; i < 256; i++) n += GF.tex[id][1][i] != MC_TEX_CLEAR; if (n < 25) ok = 0; }
    for (int id = B_FURNACE; id <= B_BED; id++) for (int f = 0; f < 3; f++) { int n = 0; for (int i = 0; i < 256; i++) n += GF.tex[id][f][i] == MC_TEX_CLEAR; if (n) ok = 0; }
    CHECK(ok, "semua ikon item punya piksel; tungku dan kasur tidak tembus pandang"); }
  // gali di dunia: waktu nyata, tanpa alat tidak dapat apa-apa
  { int broke[4]; int cobble[4]; const int held[4] = { 0, I_PICK0, I_PICK3, I_AXE3 }; const float secs[4] = { 1.0f, 1.3f, 1.0f, 1.0f };
    for (int c = 0; c < 4; c++) {
      mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.pitch = 0; G.p.yaw = 0;
      const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y) + 1, bz = (int)floorf(G.p.z) + 2;
      for (int d = 2; d <= 6; d++) mc_set(&G.w, bx, by, (int)floorf(G.p.z) + d, B_STONE);
      G.hot[0] = (uint8_t)held[c]; G.p.sel = 0; mc_input_t b = in; b.brk = 1; run(&b, secs[c]);
      broke[c] = G.w.b[MC_IDX(bx, by, bz)] == B_AIR; cobble[c] = G.inv[B_COBBLE];
    }
    CHECK(!broke[0] && !broke[3], "1 detik: tangan kosong dan kapak belum memecah batu (2,2 s)");
    CHECK(broke[1] && cobble[1] == 1, "1,3 detik: beliung kayu memecah 1 batu (1,1 s), dapat %d batu bulat", cobble[1]);
    CHECK(broke[2] && cobble[2] >= 2, "1 detik: beliung berlian lebih cepat, dapat %d batu bulat berturut-turut", cobble[2]); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.pitch = 0; G.p.yaw = 0; const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y) + 1, bz = (int)floorf(G.p.z) + 2;
    mc_set(&G.w, bx, by, bz, B_STONE); G.hot[0] = B_DIRT; G.p.sel = 0; mc_input_t b = in; b.brk = 1; run(&b, 2.5f);
    CHECK(G.w.b[MC_IDX(bx, by, bz)] == B_AIR && G.inv[B_COBBLE] == 0 && strstr(G.msg, "BELIUNG"), "batu dipecah dengan tangan: pecah tapi tidak dapat apa-apa, pesan \"%s\"", G.msg); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.pitch = 0; G.p.yaw = 0; const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y) + 1, bz = (int)floorf(G.p.z) + 2;
    mc_set(&G.w, bx, by, bz, B_IRON); G.hot[0] = I_PICK0; G.p.sel = 0; mc_input_t b = in; b.brk = 1; run(&b, 3.0f);
    CHECK(G.w.b[MC_IDX(bx, by, bz)] == B_AIR && G.inv[B_IRON] == 0 && strstr(G.msg, "BATU"), "bijih besi dengan beliung kayu: tidak dapat apa-apa, pesan \"%s\"", G.msg); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.pitch = 0; G.p.yaw = 0; const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y) + 1, bz = (int)floorf(G.p.z) + 2;
    mc_set(&G.w, bx, by, bz, B_STONE); G.hot[0] = I_PICK3; G.p.sel = 0; mc_input_t b = in; b.brk = 1; run(&b, 0.2f); b.brk = 0; run(&b, 0.05f);
    CHECK(G.w.b[MC_IDX(bx, by, bz)] == B_STONE && G.mine_t == 0, "melepas tombol menghentikan dan mengulang kemajuan gali"); }
  mc_game_new(&G, 1, 1); run(&in, 1.0f); G.spawn_t = 1e9f;
  { G.p.pitch = 0; G.p.yaw = 0; const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y) + 1, bz = (int)floorf(G.p.z) + 2; mc_set(&G.w, bx, by, bz, B_DIAMOND); G.hot[0] = B_DIRT; G.p.sel = 0; mc_input_t b = in; b.brk = 1; run(&b, 0.1f);
    CHECK(G.w.b[MC_IDX(bx, by, bz)] == B_AIR && G.inv[B_DIAMOND] == 0, "kreatif: semua blok langsung pecah, tanpa alat"); }

  // ---- tungku + crafting alat ----
  mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f;
  { int ri = -1, rc = -1; for (int i = 0; i < MC_NREC; i++) { if (mc_rec[i].out == I_INGOT) ri = i; if (mc_rec[i].out == I_COOKED) rc = i; }
    G.inv[B_IRON] = 1; G.inv[B_COAL] = 2; G.menu = 1; G.mtab = 1; G.mcur = ri; mc_menu_event(&G, MC_EV_OK);
    CHECK(G.inv[I_INGOT] == 0 && strstr(G.msg, "TUNGKU") && G.inv[B_IRON] == 1, "batang besi tanpa tungku di dekat ditolak (\"%s\")", G.msg);
    const int fx = (int)floorf(G.p.x) + 8, fy = (int)floorf(G.p.y), fz = (int)floorf(G.p.z);
    mc_set(&G.w, fx, fy, fz, B_FURNACE); mc_menu_event(&G, MC_EV_OK); CHECK(G.inv[I_INGOT] == 0, "tungku 8 blok jauhnya tidak dihitung");
    mc_set(&G.w, fx, fy, fz, B_AIR); mc_set(&G.w, (int)floorf(G.p.x) + 2, fy, fz, B_FURNACE); mc_menu_event(&G, MC_EV_OK);
    CHECK(G.inv[I_INGOT] == 1 && G.inv[B_IRON] == 0 && G.inv[B_COAL] == 1, "tungku 2 blok jauhnya: bijih besi + batu bara -> 1 batang besi");
    G.inv[I_PORK] = 2; G.mcur = rc; mc_menu_event(&G, MC_EV_OK); CHECK(G.inv[I_COOKED] == 2 && G.inv[I_PORK] == 0 && G.inv[B_COAL] == 0, "2 daging mentah + 1 batu bara -> 2 daging matang");
    G.inv[B_PLANKS] = 60; G.inv[B_COBBLE] = 20; G.inv[I_INGOT] = 20; G.inv[B_DIAMOND] = 12; int made = 0;
    for (int i = 10; i < MC_NREC; i++) { G.mcur = i; const int before = G.inv[mc_rec[i].out]; mc_menu_event(&G, MC_EV_OK); made += G.inv[mc_rec[i].out] == before + 1; }
    CHECK(made == 12, "alat: %d dari 12 resep alat berhasil dibuat dengan bahan secukupnya", made);
    G.menu = 0; }
  { mc_game_new(&G, 1, 0); G.inv[B_COBBLE] = 7; G.menu = 1; G.mtab = 1; for (int i = 0; i < MC_NREC; i++) { G.mcur = i; frame(1); }
    CHECK(G.mcur == MC_NREC - 1, "daftar resep bergulir sampai resep terakhir (%d/%d) tanpa error", G.mcur + 1, MC_NREC); G.menu = 0; }
  { mc_game_new(&G, 1, 0); G.inv[B_COBBLE] = 8; G.menu = 1; G.mtab = 1; G.mcur = 6; mc_menu_event(&G, MC_EV_OK); CHECK(G.inv[B_FURNACE] == 1 && G.inv[B_COBBLE] == 0, "tungku = 8 batu bulat"); G.menu = 0; }

  // ---- kasur: tidur malam hari ----
  mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f;
  { G.p.yaw = 0; G.p.pitch = 0; const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y) + 1, bz = (int)floorf(G.p.z) + 2;
    mc_set(&G.w, bx, by, bz, B_BED); G.p.tod = 0.25f; G.hot[0] = B_DIRT; G.inv[B_DIRT] = 5; G.p.sel = 0; mc_input_t pl = in; pl.place = 1; run(&pl, 0.2f);
    CHECK(fabsf(G.p.tod - 0.25f) < 0.05f && G.inv[B_DIRT] == 5 && strstr(G.msg, "MALAM"), "kasur: siang tidak bisa tidur dan tidak ada blok ditaruh (\"%s\")", G.msg);
    run(&in, 0.8f); G.p.tod = 0.75f; mc_spawn_mob(&G, MOB_ZOMBIE, G.p.x + 6.0f, G.p.y, G.p.z); run(&pl, 0.2f);
    CHECK(G.p.tod < 0.2f && G.p.tod >= 0.0f && mobs(MOB_ZOMBIE) == 0, "kasur: malam hari -> pagi (tod %.2f), zombie hilang", G.p.tod);
    CHECK(fabsf(G.spx - (bx + 0.5f)) < 0.01f && G.spy == (float)(by + 1) && fabsf(G.spz - (bz + 0.5f)) < 0.01f, "kasur menyimpan titik lahir di atasnya");
    mc_hurt_player(&G, 100.0f); run(&in, 3.4f);
    CHECK(!G.p.dead && fabsf(G.p.x - (bx + 0.5f)) < 0.6f && fabsf(G.p.z - (bz + 0.5f)) < 0.6f && !mc_box_hit(&G.w, G.p.x, G.p.y, G.p.z), "mati -> lahir kembali di kasur, bukan di dalam blok");
    mc_set(&G.w, bx, by + 1, bz, B_STONE); mc_set(&G.w, bx, by + 2, bz, B_STONE); mc_hurt_player(&G, 100.0f); run(&in, 3.4f);
    CHECK(!G.p.dead && !mc_box_hit(&G.w, G.p.x, G.p.y, G.p.z), "kasur tertimbun batu: pemain diangkat keluar, tidak terjebak"); }

  // ---- lapar, makan, daging (MC_HUNGER_V1) ----
  mc_game_new(&G, 1, 0); run(&in, 1.0f); CHECK(G.food == 20.0f, "mulai kenyang penuh");
  { for (int i = 0; i < 33; i++) { run(&in, 2.0f); G.spawn_t = 1e9f; G.p.tod = 0.25f; } CHECK(G.food <= 18.5f && G.food >= 17.5f, "66 detik: kenyang turun ke %.1f (1 poin tiap 30 detik)", G.food);
    mc_game_new(&G, 1, 0); run(&in, 1.0f); mc_input_t sw = in; sw.fwd = 1; sw.sprint = 1; G.spawn_t = 1e9f; for (int i = 0; i < 30; i++) { G.p.yaw += 0.3f; run(&sw, 2.0f); G.spawn_t = 1e9f; G.p.tod = 0.25f; }
    CHECK(G.food <= 16.0f, "berlari lebih cepat lapar (kenyang %.1f setelah 60 detik)", G.food); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.food = 5.0f; G.p.hp = 10.0f; for (int i = 0; i < 5; i++) { run(&in, 2.0f); G.spawn_t = 1e9f; G.p.tod = 0.25f; }
    CHECK(G.p.hp == 10.0f, "kenyang <= 6: nyawa tidak pulih sendiri (hp %.0f)", G.p.hp);
    G.food = 20.0f; G.hunger_t = 0; G.p.hp = 10.0f; for (int i = 0; i < 5; i++) { run(&in, 2.0f); G.spawn_t = 1e9f; G.p.tod = 0.25f; }
    CHECK(G.p.hp >= 15.0f, "kenyang penuh: nyawa pulih lebih cepat (hp %.0f setelah 10 detik)", G.p.hp); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.food = 0.0f; G.hunger_t = 0; G.p.hp = 20.0f; for (int i = 0; i < 80; i++) { run(&in, 2.0f); G.spawn_t = 1e9f; G.p.tod = 0.25f; }
    CHECK(!G.p.dead && G.p.hp == 1.0f && G.food == 0.0f, "kelaparan menurunkan nyawa sampai 1 hati-setengah (hp %.0f) tapi tidak membunuh", G.p.hp); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.food = 10.0f; G.inv[I_COOKED] = 2; G.inv[I_PORK] = 1; G.hot[0] = I_COOKED; G.p.sel = 0; mc_input_t pl = in; pl.place = 1; run(&pl, 0.1f);
    CHECK(G.inv[I_COOKED] == 1 && G.food >= 17.9f && G.food <= 18.1f, "makan daging matang: +8 kenyang (%.1f), sisa %d", G.food, G.inv[I_COOKED]);
    run(&pl, 1.0f); CHECK(G.food == 20.0f && G.inv[I_COOKED] == 0, "makan lagi: kenyang dibatasi 20, stok habis");
    run(&in, 1.0f); G.food = 10.0f; G.hot[0] = I_PORK; run(&pl, 0.1f); CHECK(G.food >= 12.9f && G.food <= 13.1f && G.inv[I_PORK] == 0, "daging mentah +3 (%.1f)", G.food);
    G.food = 20.0f; G.inv[I_COOKED] = 3; G.hot[0] = I_COOKED; run(&pl, 1.0f); CHECK(G.inv[I_COOKED] == 3 && strstr(G.msg, "KENYANG"), "sudah kenyang: tidak makan, stok utuh");
    G.hot[0] = I_PICK1; G.inv[I_PICK1] = 1; const int nb = count_blk(B_STONE); run(&pl, 0.5f); CHECK(count_blk(B_STONE) == nb && G.inv[I_PICK1] == 1, "alat tidak bisa 'dipasang' sebagai blok"); }
  { mc_game_new(&G, 1, 1); run(&in, 1.0f); G.food = 3.0f; run(&in, 2.0f); CHECK(G.food == 20.0f, "kreatif: kenyang selalu penuh"); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.food = 2.0f; G.p.hp = 0.0f; mc_hurt_player(&G, 1.0f); run(&in, 3.4f); CHECK(G.food == 20.0f && G.p.hp == 20.0f, "lahir kembali: kenyang penuh lagi"); }
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.yaw = 0; G.p.pitch = -0.5f; G.hot[0] = I_SWORD1; G.p.sel = 0;
    mc_spawn_mob(&G, MOB_PIG, G.p.x, G.p.y, G.p.z + 2.0f); G.mob[0].yaw = 0; mc_input_t b = in; b.brk = 1; int killed = 0, hits = 0; float hp_prev = G.mob[0].hp;
    for (int i = 0; i < 400 && !killed; i++) { G.mob[0].x = G.p.x; G.mob[0].z = G.p.z + 2.0f; G.mob[0].y = G.p.y; mc_update(&G, &b, 0.02f); if (G.mob[0].type && G.mob[0].hp < hp_prev) { hits++; hp_prev = G.mob[0].hp; } killed = mobs(MOB_PIG) == 0; }
    CHECK(killed && hits == 1 && G.inv[I_PORK] >= 1 && G.inv[I_PORK] <= 2, "pedang batu: 2 pukulan membunuh babi (8 nyawa), jatuh %d daging mentah", G.inv[I_PORK]); }
  { mc_game_new(&G, 1, 1); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.yaw = 0; G.p.pitch = -0.5f; mc_spawn_mob(&G, MOB_PIG, G.p.x, G.p.y, G.p.z + 2.0f); G.mob[0].yaw = 0; mc_input_t b = in; b.brk = 1; int killed = 0;
    for (int i = 0; i < 400 && !killed; i++) { G.mob[0].x = G.p.x; G.mob[0].z = G.p.z + 2.0f; G.mob[0].y = G.p.y; mc_update(&G, &b, 0.02f); killed = mobs(MOB_PIG) == 0; }
    CHECK(killed && G.inv[I_PORK] == 0, "kreatif: babi mati tanpa menjatuhkan daging"); }

  // ---- gambar: HUD lapar, kemajuan gali, blok baru ----
  { mc_game_new(&G, 1, 0); run(&in, 1.0f); G.spawn_t = 1e9f; G.p.yaw = 0; G.p.pitch = 0; G.p.tod = 0.25f; G.food = 13.0f; G.p.hp = 15.0f;
    const int bx = (int)floorf(G.p.x), by = (int)floorf(G.p.y), bz = (int)floorf(G.p.z) + 3;
    mc_set(&G.w, bx - 1, by, bz, B_FURNACE); mc_set(&G.w, bx, by, bz, B_BED); mc_set(&G.w, bx + 1, by, bz, B_FURNACE); mc_set(&G.w, bx, by + 1, bz, B_STONE);
    G.hot[0] = I_PICK3; G.hot[1] = I_SWORD2; G.hot[2] = I_AXE1; G.hot[3] = I_COOKED; G.hot[4] = I_PORK; G.hot[5] = I_INGOT; G.hot[6] = B_FURNACE; G.hot[7] = B_BED; G.hot[8] = I_PICK0;
    G.inv[I_COOKED] = 4; G.inv[I_PORK] = 2; G.inv[I_INGOT] = 5; G.inv[B_FURNACE] = 1; G.p.sel = 0; G.mine_need = 1.0f; G.mine_t = 0.5f;
    frame(1); ppm("out/m3_hud_baru.ppm"); int bad = 0, orange = 0; for (int i = 0; i < MC_OUT_W * MC_OUT_H; i++) { if (fb[i] >= MC_MOB0 + 15 && fb[i] < MC_UI_GREEN) bad++; orange += fb[i] == MC_UI_ORANGE; }
    CHECK(bad == 0 && orange > 20, "HUD baru tergambar (paha lapar %d piksel oranye), tak ada indeks palet liar", orange);
    G.menu = 1; G.mtab = 0; G.mcur = 20; frame(1); ppm("out/m3_menu_inv.ppm"); G.mtab = 1; G.mcur = 8; frame(1); ppm("out/m3_menu_craft.ppm"); G.mcur = 21; frame(1); ppm("out/m3_menu_craft2.ppm"); G.menu = 0;
    G.mine_need = 0; G.mine_t = 0; G.p.pitch = -0.15f; frame(1); ppm("out/m3_blok_baru.ppm"); }

'''
t = rep(t, "  // ---- simpan / muat ----\n", NEWT + "  // ---- simpan / muat ----\n", "sisip tes")
NEWSAVE = r'''
  { // MC_TOOLS_V1: item, kenyang, dan berkas lama (inv[27], tanpa ekor)
    static mc_game_t H; mc_game_new(&G, 9, 0); run(&in, 1.0f); G.inv[I_PICK2] = 1; G.inv[I_COOKED] = 7; G.inv[B_FURNACE] = 2; G.hot[3] = I_SWORD3; G.food = 13.0f; G.inv[B_GOLD] = 12;
    CHECK(mc_save("out/m3b.sav", &G) == 0, "simpan (format baru)");
    memset(&H, 0, sizeof H); CHECK(mc_load("out/m3b.sav", &H) == 0 && H.inv[I_PICK2] == 1 && H.inv[I_COOKED] == 7 && H.inv[B_FURNACE] == 2 && H.hot[3] == I_SWORD3 && H.food == 13.0f && H.inv[B_GOLD] == 12 && memcmp(H.w.b, G.w.b, sizeof G.w.b) == 0, "muat: item, tungku, alat di hotbar, kenyang 13 kembali");
    // berkas lama: tulis tata letak sebelum MC_TOOLS_V1 secara manual
    FILE* f = fopen("out/m3old.sav", "wb"); const uint32_t hdr[8] = { MC_MAGIC3, MC_W, MC_D, MC_H, G.w.seed, (uint32_t)sizeof(mc_player_t), 0u, 27u };
    uint16_t oi[27] = { 0 }; oi[B_GOLD] = 12; oi[B_DIAMOND] = 4; uint8_t oh[MC_HOT]; memcpy(oh, mc_hot_default, sizeof oh); const float sp[3] = { G.spx, G.spy, G.spz };
    fwrite(hdr, sizeof hdr, 1, f); fwrite(&G.p, sizeof G.p, 1, f); fwrite(oi, sizeof oi, 1, f); fwrite(oh, sizeof oh, 1, f); fwrite(sp, sizeof sp, 1, f); fwrite(G.w.b, sizeof G.w.b, 1, f); fclose(f);
    memset(&H, 0, sizeof H); H.inv[I_PICK2] = 5;
    CHECK(mc_load("out/m3old.sav", &H) == 0 && H.inv[B_GOLD] == 12 && H.inv[B_DIAMOND] == 4 && H.inv[I_PICK2] == 0 && H.inv[I_COOKED] == 0 && H.food == 20.0f && H.hot[0] == mc_hot_default[0] && memcmp(H.w.b, G.w.b, sizeof G.w.b) == 0, "dunia lama (tanpa alat/lapar) tetap terbaca: inventaris dipindah, kenyang penuh");
    f = fopen("out/m3old.sav", "ab"); fputc(0, f); fclose(f); H.inv[B_GOLD] = 77; CHECK(mc_load("out/m3old.sav", &H) == -1 && H.inv[B_GOLD] == 77, "berkas lama dengan ukuran salah ditolak tanpa menyentuh data");
    f = fopen("out/m3b.sav", "r+b"); fseek(f, (long)(sizeof hdr + sizeof(mc_player_t) + sizeof G.inv + MC_HOT + 3 * sizeof(float) + sizeof G.w.b), SEEK_SET); const float bad = 99.0f; fwrite(&bad, sizeof bad, 1, f); fclose(f);
    memset(&H, 0, sizeof H); CHECK(mc_load("out/m3b.sav", &H) == 0 && H.food == 20.0f, "nilai kenyang rusak di berkas -> diganti 20");
    f = fopen("out/m3b.sav", "r+b"); fseek(f, (long)(sizeof hdr + sizeof(mc_player_t) + sizeof G.inv), SEEK_SET); uint8_t ho[MC_HOT]; memset(ho, 250, sizeof ho); fwrite(ho, sizeof ho, 1, f); fclose(f);
    memset(&H, 0, sizeof H); CHECK(mc_load("out/m3b.sav", &H) == 0 && H.hot[0] == mc_hot_default[0] && H.hot[8] == mc_hot_default[8], "id hotbar di luar jangkauan diganti default"); }
'''
t = rep(t, "\n  // ---- render ----\n", NEWSAVE + "\n  // ---- render ----\n", "sisip tes simpan")
wr(tp, t)
print("OK  test/mc3_pc.c")

# ================================================================ dokumen
rp = os.path.join(MC, "README.md")
r = rd(rp)
if "MC_TOOLS_V1" not in r:
    r += r'''

## MC_TOOLS_V1 / MC_HUNGER_V1: alat, tungku, kasur, lapar (hanya Luckfox, `mc3_core.h`)
Mode Survival sekarang punya kemajuan. Mode Kreatif tidak berubah: semua blok langsung pecah, tidak ada lapar.

| Hal | Aturan |
|---|---|
| Item | Id item menyambung setelah id blok (`I_INGOT` ... `I_SWORD3`, `MC_NID` = 44). `inv[]` dan `hot[]` memakai satu ruang id. Item tidak bisa dipasang sebagai blok. |
| Alat | Beliung (batu, bijih), kapak (kayu, kaktus, kasur), pedang (serangan), masing-masing kayu / batu / besi / berlian. Tanpa daya tahan (tidak habis dipakai). |
| Gali | Menahan tombol *hancurkan* mengisi bilah kecil di bawah crosshair. Tangan kosong: tanah 0,35 s, batu 2,2 s, berlian 4 s. Alat yang tepat membagi waktu dengan 2 / 3,5 / 5 / 7 (minimum 0,12 s). Alat yang salah tidak membantu. |
| Drop | Batu, batu bulat, batu pasir, bata, tungku, batu bara: butuh beliung apa saja. Bijih besi: beliung batu. Bijih emas dan berlian: beliung besi. Tanpa alat yang cukup blok tetap pecah tapi tidak menjatuhkan apa-apa (pesan di layar). |
| Serangan | Tangan 3,5; beliung 4-5,5; kapak 4,5-6; pedang 5 / 6 / 7 / 8. Babi (8 nyawa) menjatuhkan 1-2 daging mentah. |
| Tungku | 8 batu bulat. Resep bertanda *+ TUNGKU* (batang besi = bijih besi + batu bara, daging matang) hanya bisa dibuat kalau ada tungku dalam 3 blok. |
| Kasur | 6 daun + 3 papan. Ketuk kasur (tombol *taruh*) malam hari: waktu lompat ke pagi, zombie hilang, titik lahir pindah ke atas kasur. Siang hari: pesan saja. Kasur adalah satu blok penuh (renderer hanya mengenal kubus). |
| Lapar | 20 poin (10 paha di HUD). Turun 1 tiap 30 detik, 1,8x lebih cepat saat lari; tiap penyembuhan menambah 4 detik. Di atas 6: nyawa pulih (3,5 s per 1; di atas 17: 1,8 s). 0: kehilangan 1 nyawa tiap 4 detik tapi berhenti di 1. Daging mentah +3, matang +8. Makan = tombol *taruh* dengan daging di slot aktif. |
| Berkas | Format baru: `hdr[7] = MC_FMT2`, `inv[MC_NID]`, ekor 16 byte (kenyang). Berkas lama (`hdr[7] = 27`) tetap dimuat. |

Resep: 22 baris, daftar bergulir 6 baris. Tes: `bash test/run.sh` (ikon: `out/m3_hud_baru.ppm`, `out/m3_menu_*.ppm`, `out/m3_blok_baru.ppm`).
'''
    wr(rp, r)
cp = os.path.join(ROOT, "CHANGELOG-accretion-v3.md")
c = rd(cp)
ENTRY = r'''- New: **Minecraft v3 progression: tools, furnace, bed, hunger** (MC_TOOLS_V1, MC_HUNGER_V1, `mc3_core.h`). Pickaxe, axe and sword in wood / stone / iron / diamond (12 items, no durability). Digging now takes time, shown as a small bar under the crosshair: bare hands 0.35 s on dirt, 2.2 s on stone; the right tool divides it by 2 / 3.5 / 5 / 7. Stone-type blocks only drop with any pickaxe, iron ore needs a stone pickaxe, gold and diamond need an iron one (otherwise the block breaks and drops nothing, with a message). Swords hit harder (5 / 6 / 7 / 8 vs 3.5 by hand). New blocks: furnace (8 cobblestone; recipes marked *+ TUNGKU* need one within 3 blocks: iron ingot = iron ore + coal, cooked pork) and bed (6 leaves + 3 planks; at night, tap it to skip to morning and set your spawn point on it). Hunger: 20 points, 10 drumsticks next to the hearts, 1 point per 30 s (faster when sprinting), health regenerates only above 6, starvation takes health down to half a heart but never kills. Pigs drop 1-2 raw pork, +3 raw / +8 cooked when eaten (tap *place* with it selected). The inventory grid shows 36 entries and the crafting list (22 recipes) scrolls. Item ids continue after the block ids (`MC_NID` = 44); `hot[]` and `inv[]` use that space. Save format: `hdr[7] = MC_FMT2`, `inv[MC_NID]` plus a 16-byte tail with the hunger value; old worlds (`hdr[7] = 27`) still load. Creative mode is unchanged. 60+ new PC checks in `test/mc3_pc.c`. NOT yet run on a real board; check `render=` and the frame time in the `mc` log, since the HUD and menu draw a little more. Doors, stairs, slabs and fences are not included: the renderer only knows full cubes. Script: `apply_mc_tools.py`
'''
if "MC_TOOLS_V1" not in c:
    c = rep(c, "## Unreleased\n", "## Unreleased\n" + ENTRY, "changelog")
    wr(cp, c)
print("OK  README + CHANGELOG")
