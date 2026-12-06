# Patch scripts

Small, **idempotent** Python scripts that wire a feature into `firmware/phone/phone.ino` (or a sibling file). All of them are already applied to the sources in this repository; they stay here because CI or the tests still use them to prove that the anchors in `phone.ino` match (`--check`), and as a record of how each feature was hooked in.

**Run them from the repository root** (they open `firmware/phone/...` relative to the current directory):

```bash
python3 tools/patches/apply_nyxapp_patch.py --check   # only check that every anchor still matches
python3 tools/patches/apply_nyxapp_patch.py           # apply (keeps a .bak_* backup; safe to re-run)
```

| Script | Marker | Used by |
|---|---|---|
| `apply_nyxapp_patch.py` | `NYXAPP_V1` | `nyxapp-tests.yml` (anchor check) |
| `apply_sysmem_patch.py` | `SYSMEM_V1` | `tests/sysmem/run.sh`, `sysmem-tests.yml` |
| `apply_hint_bri_patch.py` | `HP_HINT_V1`, `BRI_NVS_V1` | History. The Home swipe hint it installed has been removed from `pager_renphone.ino`; the `HP_HINT_V1` comment is kept on purpose so this script does not re-install it |
| `apply_home_cover_boot_patch.py` | `HP_COVER_BOOT_V1` | History |
| `apply_leave_rewrite_patch.py` | `HWS_LEAVE_REWRITE_V1` | History |
| `apply_no_vertical_flip_patch.py` | `HP_NO_VFLIP_V1` | History |
| `apply_hws_flatbg.py` | `HWS_FLATBG_V1` | History (flat backdrop on screens that use generic hardware scroll) |
| `apply_pager_di_fast.py` | `HP_DI_FAST_V1`, `HW_RC_VIEWER_V1` | History (Dynamic Island no longer blocks the hardware-scroll warm-up; only a Remote Control viewer blocks it) |
| `apply_wx_anim_hw.py` | `WX_ANIM_HW_V1` | History (weather icon animation off while hardware scroll is on) |

| `apply_wifisense_patch.py` | `WSENSE_V1` | History (registers the WiFi Sensing app in `phone.ino`) |
| `apply_wsense_v2.py` | `WSENSE_V2` | History (WiFi Sensing packet filter, adaptive baseline, saved calibration; also patches its host test) |
| `apply_wsense_csi_flag.py` | `WSENSE_FORCE` | History (adds `-DWSENSE_FORCE=1` to `build-firmware.yml`) |
| `apply_wsense_csi_input.py` | `WSENSE_CSI_INPUT` | History (adds the `wifi_csi` input to `build-arduino-libs.yml`) |
| `apply_spk_ffat_patch.py` | `SPK_FFAT_V1` | History (Music from FFat, `[SPK-RAM]` meter, calls through the speaker without TWS) |
| `apply_store_ui_patch.py` | `NYXSTORE_UI_V2` | History (Nyx Store redesign) |
| `apply_webfm_idle.py` | `WEBFM_IDLE_V1` | History (Web File Manager only answers while File Explorer is open and for 10 minutes after) |
| `apply_ram_report_patch.py` | `RAM_REPORT_V1` | History (adds the static-RAM report step to `build-firmware.yml`; needs `tools/ram_report.py`) |
| `apply_psram_bss_patch.py` | `PSRAM_BSS_V1` | History (marks seven large BSS arrays `EXT_RAM_BSS_ATTR` and enables `CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY` in `build-arduino-libs.yml`) |
| `apply_psram_bss2_patch.py` | `PSRAM_BSS_V2` | History (marks `dlg` and four DOOM arrays `EXT_RAM_BSS_ATTR`) |
| `apply_psram_bss4_patch.py` | `PSRAM_BSS_V4` | Marks 107 more zero-init static arrays/objects `EXT_RAM_BSS_ATTR` (tier 1 default, tier 2 with `--warm`); see `docs/psram-bss4.md` |
| `apply_bt_ffat_patch.py` | `BT_FFAT_V1` | History (Music app plays FFat tracks through the Bluetooth output too) |
| `apply_call_rxlevel_patch.py` | `CALL_RXLEVEL_V1` | History (second in-call level bar for the other person, faster meter redraw) |
| `apply_webfm_upload_ux.py` | `WEBFM_UPLOAD_UX_V1` | History (drag-and-drop upload queue) |
| `apply_call_ui_patch.py` | `CALL_UI_V2` | History (Phone app redesign: dialer, call screen, banner, settings) |

Older scripts (written for the former flat layout) are archived in [`../legacy-patches/`](../legacy-patches/).

<!-- MOVED_FROM_ROOT_V1 -->
## Moved from the repository root

These scripts used to sit in the repository root. They still run from the **root**, only the path changed (`python3 tools/patches/<script>.py`). Check each one with `--check` first where supported; most are already applied to the sources and are kept as history.

| Script | Notes |
|---|---|
| `apply_aether_no_adc_patch.py` | History |
| `apply_aether_uart2_patch.py` | History |
| `apply_cc_batt_hwmon_ux.py` | History |
| `apply_cc_ux3.py` | History |
| `apply_devopt_in_settings_patch.py` | History |
| `apply_fit_ux.py` | History |
| `apply_kb_caps_patch.py` | History |
| `apply_link_diag_patch.py` | History |
| `apply_lock_ux.py` | History |
| `apply_nav_round_patch.py` | History |
| `apply_wsense_man_patch.py` | History |
| `apply_wsense_tidy_patch.py` | History |
| `apply_wsense_viz_patch.py` | History |
| `remove_relay.py` | History |

`.patch` files (`git apply` format) are in `tools/patches/diffs/`; apply them from the root with `git apply tools/patches/diffs/<name>.patch`.

## Subfolders (newer patches)

The scripts below used to sit in the repository root. They are grouped by area. They are all already applied to the sources; a re-run prints "sudah terpasang" and changes nothing. They open `firmware/...` and `.github/...` relative to the current directory, so run them **from the repository root**:

```bash
python3 tools/patches/boot/apply_boot_v2_patch.py
```

| Folder | Contents |
|---|---|
| `boot/` | Boot sequence and the *accretion* boot logo (`apply_boot_logo*.py` call `apply_boot_logo.py` and `apply_boot_flagship.py` next to them, so keep the folder together) |
| `lock-and-control-center/` | PIN pad, pattern lock, lock menu, lockout, faster unlock, Control Center tile deferral and NVS write deferral |
| `dynamic-island-and-pager/` | Dynamic Island card and strip redraw (including the debug and ready variants), swipe deferral, landscape page swipe feel |
| `music/` | Liquid glass cover, sleeve and record, spectrum, playlist, glass player |
| `icons/` | Nyx icons, icon style, icon pack lists (Phosphor, Ionicons, Material Design Icons, Remix, Eva, Iconoir) and the zoom block that follows the icon style |
| `ai-voice/` | AI Chat actions on FFat, web search in AI Chat and *Suara AI*, voice and model picker |
| `build-and-libs/` | Library profiles (`hemat-ram`, `high-performance`), the performance theme, small PSRAM moves |
| `debug/` | Temporary timing patches (`apply_debug_timing.py` and its `_off` pair) |
| `ui-and-misc/` | Glass look, toast and weather fixes, App Switcher, Chat name follow, creator badge, File Manager on FFat, docs polish, Home defaults (Theme and Backup visible), accent color from the wallpaper |
| `diffs/` | Plain `.patch` files (`git apply` them from the repository root) |
