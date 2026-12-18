#pragma once
// WPPAL_HOIST_FIX_V1: HP tidak menghitung palet (k-means ~80 KB statis hanya untuk wpprep).
// Dipisah dari phone.ino karena blok include phone.ino dipindah ke rp_types.h oleh tools/ci/ci_hoist_types.py,
// yang menolak #define di blok itu.
#define WPPAL_PHONE 1
