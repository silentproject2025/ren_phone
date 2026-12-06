# Profile photo in the database, Chat and calls `BETA`

The profile photo (*Settings → Profile*) can be stored in the Supabase database, restored after the phone was erased, and shown to other people in **Chat** and in **calls**. Source: `firmware/phone/avatar_renphone.ino` (network and UI glue), `firmware/phone/avatar_core.h` (pure logic, tested on a PC), SQL: `supabase/avatar.sql`.

`BETA`: the logic in `avatar_core.h` is covered by `tests/avatar/test_avatar.cpp`, but the firmware glue has not yet been run on a device.

- [Setup](#setup)
- [How it works](#how-it-works)
- [Privacy](#privacy)
- [Limitations](#limitations)

## Setup

Once, by the project owner: in the Supabase SQL Editor run `supabase/setup.sql`, then `supabase/avatar.sql` (it needs the `devices` table). Nothing else to configure; it uses the same `RP_REG_URL` / `RP_REG_KEY` as device registration and Backup. Leaving `RP_REG_URL` empty switches the whole feature off.

## How it works

- **Upload.** The photo (72x72 RGB565, 10,372 bytes, base64 on the wire) is sent with `put_avatar`. It is uploaded when you pick a new photo, or when you already have a photo **and** a public username and the server copy differs (CRC32 compare). Ownership is the same chip-derived token that Backup uses (first claim wins); the device code alone cannot change or delete anything.
- **Restore after erase.** When the phone has no photo (flash erased, fresh install) and WiFi is up, it calls `get_my_avatar` with the device code and token and installs the photo, once per boot. This only works if the chip secret survives the erase (eFuse unique ID); with the NVS fallback secret the token changes and the server refuses, exactly like Backup.
- **Delete.** *Hapus foto* also calls `delete_avatar` (queued until WiFi is available) and the photo is not restored again.
- **Chat.** Other people's messages show their photo (18 px) next to the last bubble of a run; the sender name is looked up as a username. The default Chat name is now your username (then the owner name), so your photo matches. A name that is not a registered username, or has no photo, shows a coloured initial.
- **Calls.** Phones send `X-Ren-User: <username>` in INVITE, 180 and 200. The other NyxOS phone reads it and shows your photo in the call screen and in the incoming-call banner. Other SIP clients ignore the unknown header; a caller without it keeps the letter avatar.
- **Cache.** 12 photos in PSRAM (about 124 KB, allocated the first time Chat or a call needs one) and up to 48 files in `/avc/` on LittleFS. Re-checked every 10 minutes (the server answers `same` with a tiny reply when nothing changed); "no photo" is re-checked every 30 minutes. One network task at a time, and none while a call is active.

## Privacy

- The photo is **not encrypted**, because other people must be able to see it. Do not upload a photo you do not want to be public.
- A photo is visible to others **only while the device has a username** and is not hidden in the dashboard. Clearing the username hides it (the copy stays for restore). The device code is never returned.
- Chat has no authentication: anyone can type any name, so a photo next to a name only means "someone using that name". Treat it like the name itself.

## Limitations

- Calls to ordinary SIP accounts (not NyxOS) have no photo.
- The call history list still uses letter avatars.
- The photo shown to others is your photo only, not your frame colour.
