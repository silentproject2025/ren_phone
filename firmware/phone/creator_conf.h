// creator_conf.h -- lencana kreator di About Phone (CREATOR_BADGE_V1)
// RP_CREATOR_TAG kosong (bawaan) = fitur mati total: tidak ada lencana, tidak ada trafik jaringan.
// Isi dengan tag board-mu (16 hex). Cara dapat: flash firmware ini, buka Serial Monitor (115200), cari baris
// "[creator] tag perangkat ini: ..." -- atau jalankan  python3 tools/creator_tag.py <id perangkat>.
// Tag = 8 byte pertama SHA-256("ren_phone_creator" + id perangkat). Id perangkat TIDAK bisa dihitung balik dari tag,
// jadi aman ditaruh di repo publik / build flag (-DRP_CREATOR_TAG=\"...\").
// Ini hanya hiasan lokal di layar boardmu; BUKAN bukti identitas bagi pengguna lain (itu butuh verifikasi server).
#pragma once
#ifndef RP_CREATOR_TAG
#define RP_CREATOR_TAG ""
#endif
// simbol ikon (huruf app, lihat tools/gen_iconpacks.py) -> ikon lencana mengikuti icon pack yg sedang aktif.
// '*' = bintang, 'T' = piala; keduanya ada di semua pack.
#ifndef RP_CREATOR_SYM
#define RP_CREATOR_SYM '*'
#endif
