-- =====================================================================
-- Supabase: papan skor Nyx Score PUBLIK (tanpa login).   NYXSCORE_PUBLIC_V1
-- Jalankan di SQL Editor SETELAH nyx_scores.sql. Aman dijalankan ULANG.
--
-- Tabel nyx_scores tetap terkunci (hanya akun dashboard-mu yang bisa baca langsung).
-- Publik hanya memanggil fungsi ini lewat /rest/v1/rpc/public_nyx_board,
-- pola yang sama dengan public_board(). device_id TIDAK PERNAH ikut keluar.
-- =====================================================================
create or replace function public.public_nyx_board()
returns jsonb
language sql stable security definer set search_path = public as $$
  with best as (            -- skor terbaik per perangkat
    select distinct on (device_id)
           device_id, total, cpu, fpu, ram, psram, gfx, mhz, profil, fw_version, created_at
    from public.nyx_scores
    order by device_id, total desc, created_at desc
  )
  select jsonb_build_object(
    'runs',    (select count(*) from public.nyx_scores),
    'devices', (select count(*) from best),
    'at',      now(),
    'top',     coalesce((
      select jsonb_agg(r) from (
        select total, cpu, fpu, ram, psram, gfx, mhz, profil, fw_version as fw, created_at
        from best order by total desc limit 100) r), '[]'::jsonb),
    'recent',  coalesce((
      select jsonb_agg(r) from (
        select total, mhz, profil, fw_version as fw, created_at
        from public.nyx_scores order by created_at desc limit 50) r), '[]'::jsonb)
  );
$$;

revoke all on function public.public_nyx_board() from public;
grant execute on function public.public_nyx_board() to anon, authenticated;
