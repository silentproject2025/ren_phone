-- =====================================================================
-- ren_phone · "vault": penyimpanan data app (Kapsul Waktu, Hari Bangkit) di database, tanpa akun/sandi
-- Jalankan SETELAH setup.sql dan backup.sql. Aman dijalankan ulang.
--
-- Pola keamanannya SAMA dengan backup.sql:
--   * "User" = kode perangkat (device_id). Setiap permintaan wajib membawa TOKEN turunan rahasia chip;
--     server hanya menyimpan SHA-256 token (pemegang pertama = pemilik).
--   * Isi dienkripsi DI PERANGKAT (NYXE1: AES-256-CTR + HMAC), kuncinya tidak pernah dikirim. Server dan admin
--     database hanya melihat data acak, dan server menolak apa pun yang bukan format terenkripsi.
--   * anon tidak bisa membaca/menulis tabel langsung, hanya lewat 3 fungsi di bawah.
--   * Satu baris per (perangkat, slot). Slot yang dipakai firmware: 'capsule' (Kapsul Waktu), 'streak' (Hari Bangkit).
--   * Bila perangkat sudah punya backup (device_backups), token vault wajib sama dengan token backup itu.
-- =====================================================================

-- ===== 1. TABEL =====
create table if not exists public.device_vault (
  device_id   text not null references public.devices(device_id) on delete cascade,
  slot        text not null,
  data        text not null,                    -- file terenkripsi (NYXE1) dalam base64
  size_bytes  int  not null,
  auth_hash   text not null,
  updated_at  timestamptz not null default now(),
  primary key (device_id, slot)
);
alter table public.device_vault drop constraint if exists device_vault_slot_fmt;
alter table public.device_vault add constraint device_vault_slot_fmt check (slot in ('capsule', 'streak'));
alter table public.device_vault drop constraint if exists device_vault_hash_fmt;
alter table public.device_vault add constraint device_vault_hash_fmt check (auth_hash ~ '^[0-9a-f]{64}$');

alter table public.device_vault enable row level security;
revoke all on public.device_vault from anon, authenticated;
-- sengaja TANPA policy: tidak ada akses langsung sama sekali (hanya fungsi security definer di bawah)

-- ===== 2. SIMPAN =====
-- Hasil: ok | unknown_device | invalid | too_big | too_soon | denied | full
create or replace function public.put_vault(p_device_id text, p_token text, p_slot text, p_data text)
returns text
language plpgsql security definer set search_path = public as $$
declare
  h   text;
  cur public.device_vault;
  bk  text;
begin
  if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' then return 'unknown_device'; end if;
  if p_token is null or p_token !~ '^[0-9a-f]{64}$' then return 'invalid'; end if;
  if p_slot is null or p_slot not in ('capsule', 'streak') then return 'invalid'; end if;
  if p_data is null or length(p_data) < 16 then return 'invalid'; end if;
  if length(p_data) > 60000 then return 'too_big'; end if;
  if p_data !~ '^[A-Za-z0-9+/]+={0,2}$' then return 'invalid'; end if;
  if left(p_data, 8) <> 'TllYRTEA' then return 'invalid'; end if;      -- hanya NYXE1 (terenkripsi)
  if not exists (select 1 from public.devices where device_id = p_device_id) then return 'unknown_device'; end if;

  h := encode(sha256(convert_to(p_token, 'UTF8')), 'hex');

  -- bila perangkat sudah punya backup, pemiliknya harus sama
  select auth_hash into bk from public.device_backups where device_id = p_device_id;
  if bk is not null and bk <> h then return 'denied'; end if;

  select * into cur from public.device_vault where device_id = p_device_id and slot = p_slot for update;
  if found then
    if cur.auth_hash <> h then return 'denied'; end if;
    if cur.updated_at > now() - interval '5 seconds' then return 'too_soon'; end if;
    update public.device_vault
       set data = p_data, size_bytes = (length(p_data) * 3) / 4, updated_at = now()
     where device_id = p_device_id and slot = p_slot;
    return 'ok';
  end if;

  if (select coalesce(sum(size_bytes), 0) from public.device_vault) > 100000000 then return 'full'; end if;
  begin
    insert into public.device_vault (device_id, slot, auth_hash, data, size_bytes)
    values (p_device_id, p_slot, h, p_data, (length(p_data) * 3) / 4);
  exception when unique_violation then
    return 'denied';
  end;
  return 'ok';
end $$;

revoke all on function public.put_vault(text, text, text, text) from public;
grant execute on function public.put_vault(text, text, text, text) to anon;

-- ===== 3. AMBIL =====
-- Status: ok | none | invalid. Token salah dan "tidak ada data" sama-sama 'none'.
create or replace function public.get_vault(p_device_id text, p_token text, p_slot text)
returns jsonb
language plpgsql security definer set search_path = public as $$
declare
  v public.device_vault;
begin
  if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' or p_token is null or p_token !~ '^[0-9a-f]{64}$'
     or p_slot is null or p_slot not in ('capsule', 'streak') then
    return jsonb_build_object('status', 'invalid');
  end if;
  select * into v from public.device_vault
   where device_id = p_device_id and slot = p_slot
     and auth_hash = encode(sha256(convert_to(p_token, 'UTF8')), 'hex');
  if not found then return jsonb_build_object('status', 'none'); end if;
  return jsonb_build_object('status', 'ok', 'size', v.size_bytes, 'updated_at', v.updated_at, 'data', v.data);
end $$;

revoke all on function public.get_vault(text, text, text) from public;
grant execute on function public.get_vault(text, text, text) to anon;

-- ===== 4. HAPUS =====
-- Hasil: ok | none | invalid
create or replace function public.delete_vault(p_device_id text, p_token text, p_slot text)
returns text
language plpgsql security definer set search_path = public as $$
declare
  n int;
begin
  if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' or p_token is null or p_token !~ '^[0-9a-f]{64}$'
     or p_slot is null or p_slot not in ('capsule', 'streak') then
    return 'invalid';
  end if;
  delete from public.device_vault
   where device_id = p_device_id and slot = p_slot
     and auth_hash = encode(sha256(convert_to(p_token, 'UTF8')), 'hex');
  get diagnostics n = row_count;
  return case when n > 0 then 'ok' else 'none' end;
end $$;

revoke all on function public.delete_vault(text, text, text) from public;
grant execute on function public.delete_vault(text, text, text) to anon;

notify pgrst, 'reload schema';
