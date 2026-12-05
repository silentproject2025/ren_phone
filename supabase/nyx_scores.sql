-- =====================================================================
-- Supabase: hasil benchmark Nyx Score ren_phone.   NYXSCORE_CLOUD_V1
-- Jalankan di SQL Editor. Aman dijalankan ULANG (idempotent).
--
-- Keamanan (pola sama dengan setup.sql):
--   * anon (kunci di firmware) TIDAK bisa membaca/menulis tabel langsung.
--     Hanya boleh memanggil submit_nyx_score().
--   * Membaca tabel hanya untuk akun dashboard milikmu (Authentication > Users).
-- GANTI 'GANTI_EMAIL_KAMU' (2 tempat) dengan email akun Supabase Auth yang dipakai login dashboard.
-- =====================================================================
create table if not exists public.nyx_scores (
  id          bigint generated always as identity primary key,
  created_at  timestamptz not null default now(),
  device_id   text not null check (device_id ~ '^[0-9a-f]{16}$'),
  fw_version  text,
  profil      text,
  mhz         int,
  total       int not null check (total between 0 and 100000),
  cpu         int, fpu int, ram int, psram int, gfx int,          -- sub-skor (1000 = referensi)
  cpu_raw     bigint, fpu_raw bigint, ram_raw bigint, psram_raw bigint, gfx_raw bigint  -- nilai mentah
);

create index if not exists nyx_scores_created_idx on public.nyx_scores (created_at desc);
create index if not exists nyx_scores_device_idx  on public.nyx_scores (device_id, created_at desc);

alter table public.nyx_scores enable row level security;
revoke all on public.nyx_scores from anon, authenticated;
grant select on public.nyx_scores to authenticated;

drop policy if exists nyx_scores_owner_read on public.nyx_scores;
create policy nyx_scores_owner_read on public.nyx_scores
  for select to authenticated
  using ((auth.jwt() ->> 'email') = 'GANTI_EMAIL_KAMU');

-- ---- kirim skor (dipanggil firmware lewat /rest/v1/rpc/submit_nyx_score) ----
create or replace function public.submit_nyx_score(
  p_device_id text, p_fw_version text, p_profil text, p_mhz int,
  p_total int,
  p_cpu int, p_fpu int, p_ram int, p_psram int, p_gfx int,
  p_cpu_raw bigint default null, p_fpu_raw bigint default null, p_ram_raw bigint default null,
  p_psram_raw bigint default null, p_gfx_raw bigint default null
) returns void
language plpgsql security definer set search_path = public as $$
begin
  if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' then return; end if;
  if p_total is null or p_total < 0 or p_total > 100000 then return; end if;
  -- batas laju: maks 1 skor per perangkat per 10 detik
  if exists (select 1 from public.nyx_scores
             where device_id = p_device_id and created_at > now() - interval '10 seconds') then
    return;
  end if;
  insert into public.nyx_scores (device_id, fw_version, profil, mhz, total, cpu, fpu, ram, psram, gfx,
                                 cpu_raw, fpu_raw, ram_raw, psram_raw, gfx_raw)
  values (p_device_id, left(p_fw_version, 32), left(p_profil, 32), p_mhz, p_total,
          p_cpu, p_fpu, p_ram, p_psram, p_gfx,
          p_cpu_raw, p_fpu_raw, p_ram_raw, p_psram_raw, p_gfx_raw);
end $$;

revoke all on function public.submit_nyx_score(text,text,text,int,int,int,int,int,int,int,bigint,bigint,bigint,bigint,bigint) from public;
grant execute on function public.submit_nyx_score(text,text,text,int,int,int,int,int,int,int,bigint,bigint,bigint,bigint,bigint) to anon, authenticated;
