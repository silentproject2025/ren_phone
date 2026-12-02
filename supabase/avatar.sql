-- =====================================================================
-- ren_phone · foto profil di database (pulih setelah flash dihapus + tampil di Chat/Telepon orang lain)
-- Jalankan SETELAH setup.sql (butuh tabel devices). Aman dijalankan ulang.
--
-- Cara kerja:
--   * Foto = 72x72 RGB565 (10.372 byte dgn header "NA\1H") dalam base64. TIDAK dienkripsi, karena memang
--     untuk dilihat orang lain. Jangan unggah foto yang tidak ingin dilihat publik.
--   * Kepemilikan = token turunan rahasia chip (sama dgn Backup). Server hanya menyimpan SHA-256-nya;
--     pemegang pertama (first-claim) = pemilik. Kode perangkat saja tidak cukup untuk mengubah/menghapus.
--   * PULIH : get_my_avatar(kode perangkat, token) -> HP yang baru di-erase mengunduh fotonya sendiri.
--   * PUBLIK: get_avatar(username) hanya mengembalikan foto perangkat yang MEMILIKI username dan tidak
--             disembunyikan (devices.hidden). Hapus username = foto tidak lagi bisa dilihat orang lain
--             (tetap tersimpan utk pulih). device_id tidak pernah keluar.
--   * anon tidak bisa membaca/menulis tabel langsung, hanya lewat fungsi di bawah.
-- =====================================================================

create table if not exists public.device_avatars (
  device_id   text primary key references public.devices(device_id) on delete cascade,
  auth_hash   text not null check (auth_hash ~ '^[0-9a-f]{64}$'),
  data        text not null,                       -- base64 dari "NA\1H" + 72*72*2 byte
  rev         text not null check (rev ~ '^[0-9a-f]{8}$'),   -- CRC32 isi (hex), utk cek "sudah terbaru?"
  updated_at  timestamptz not null default now()
);

alter table public.device_avatars enable row level security;
revoke all on public.device_avatars from anon, authenticated;
-- sengaja TANPA policy: tidak ada akses langsung sama sekali

-- ===== SIMPAN =====  Hasil: ok | unknown_device | invalid | denied | too_soon | full
create or replace function public.put_avatar(p_device_id text, p_token text, p_data text, p_rev text)
returns text
language plpgsql security definer set search_path = public as $$
declare
  h   text;
  cur public.device_avatars;
begin
  if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' then return 'unknown_device'; end if;
  if p_token is null or p_token !~ '^[0-9a-f]{64}$' then return 'invalid'; end if;
  if p_rev is null or p_rev !~ '^[0-9a-f]{8}$' then return 'invalid'; end if;
  -- 10.372 byte -> base64 13.832 karakter; header "NA\1" -> "TkEB"
  if p_data is null or length(p_data) <> 13832 then return 'invalid'; end if;
  if left(p_data, 4) <> 'TkEB' then return 'invalid'; end if;
  if p_data !~ '^[A-Za-z0-9+/]+={0,2}$' then return 'invalid'; end if;
  if not exists (select 1 from public.devices where device_id = p_device_id) then return 'unknown_device'; end if;

  h := encode(sha256(convert_to(p_token, 'UTF8')), 'hex');

  select * into cur from public.device_avatars where device_id = p_device_id for update;
  if found then
    if cur.auth_hash <> h then return 'denied'; end if;
    if cur.updated_at > now() - interval '10 seconds' then return 'too_soon'; end if;
    update public.device_avatars set data = p_data, rev = p_rev, updated_at = now() where device_id = p_device_id;
    return 'ok';
  end if;

  if (select count(*) from public.device_avatars) > 15000 then return 'full'; end if;   -- ~200 MB; sesuaikan paketmu
  begin
    insert into public.device_avatars (device_id, auth_hash, data, rev) values (p_device_id, h, p_data, p_rev);
  exception when unique_violation then
    return 'denied';
  end;
  return 'ok';
end $$;
revoke all on function public.put_avatar(text, text, text, text) from public;
grant execute on function public.put_avatar(text, text, text, text) to anon;

-- ===== AMBIL MILIK SENDIRI (pulih) =====  status: ok | none | invalid. Token salah = 'none'.
create or replace function public.get_my_avatar(p_device_id text, p_token text)
returns jsonb
language plpgsql security definer set search_path = public as $$
declare
  a public.device_avatars;
begin
  if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' or p_token is null or p_token !~ '^[0-9a-f]{64}$' then
    return jsonb_build_object('status', 'invalid');
  end if;
  select * into a from public.device_avatars
   where device_id = p_device_id and auth_hash = encode(sha256(convert_to(p_token, 'UTF8')), 'hex');
  if not found then return jsonb_build_object('status', 'none'); end if;
  return jsonb_build_object('status', 'ok', 'rev', a.rev, 'data', a.data);
end $$;
revoke all on function public.get_my_avatar(text, text) from public;
grant execute on function public.get_my_avatar(text, text) to anon;

-- ===== HAPUS =====  ok | none | invalid
create or replace function public.delete_avatar(p_device_id text, p_token text)
returns text
language plpgsql security definer set search_path = public as $$
declare
  n int;
begin
  if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' or p_token is null or p_token !~ '^[0-9a-f]{64}$' then
    return 'invalid';
  end if;
  delete from public.device_avatars
   where device_id = p_device_id and auth_hash = encode(sha256(convert_to(p_token, 'UTF8')), 'hex');
  get diagnostics n = row_count;
  return case when n > 0 then 'ok' else 'none' end;
end $$;
revoke all on function public.delete_avatar(text, text) from public;
grant execute on function public.delete_avatar(text, text) to anon;

-- ===== LIHAT FOTO ORANG LAIN (Chat / Telepon) =====
-- p_have = rev yang sudah ada di cache HP (boleh null). Balasan: none | same (+rev) | ok (+rev, data)
create or replace function public.get_avatar(p_username text, p_have text default null)
returns jsonb
language plpgsql stable security definer set search_path = public as $$
declare
  a public.device_avatars;
begin
  if p_username is null or p_username !~ '^[A-Za-z0-9_.-]{3,16}$' then
    return jsonb_build_object('status', 'none');
  end if;
  select av.* into a
    from public.devices d join public.device_avatars av on av.device_id = d.device_id
   where lower(d.username) = lower(p_username) and not d.hidden;
  if not found then return jsonb_build_object('status', 'none'); end if;
  if p_have is not null and p_have = a.rev then return jsonb_build_object('status', 'same', 'rev', a.rev); end if;
  return jsonb_build_object('status', 'ok', 'rev', a.rev, 'data', a.data);
end $$;
revoke all on function public.get_avatar(text, text) from public;
grant execute on function public.get_avatar(text, text) to anon;

notify pgrst, 'reload schema';
