-- =====================================================================
-- Supabase: daftar kreator (lencana kreator di Chat dan Telepon).   CREATOR_NET_V1
-- Jalankan SETELAH setup.sql, di SQL Editor. Aman dijalankan ULANG (idempotent).
--
-- Prinsip:
--   * anon (kunci di firmware) TIDAK bisa membaca/menulis tabel creators. Hanya boleh memanggil get_creators(),
--     yang membalas array username kreator (publik, sama sifatnya dgn public_board()). device_id tidak keluar.
--   * Lencana mengikuti USERNAME. Username unik tanpa membedakan huruf besar/kecil dan hanya bisa diubah oleh
--     pemegang token perangkat (username_token.sql), jadi orang lain tak bisa memakai username kreator.
--   * Menambah/menghapus kreator hanya lewat akun dashboard milikmu.
-- GANTI 'GANTI_EMAIL_KAMU' (1 tempat) dengan email akun Supabase Auth yang dipakai login dashboard (sama dgn setup.sql).
-- =====================================================================
create table if not exists public.creators (
  device_id text primary key references public.devices(device_id) on delete cascade,
  added_at  timestamptz not null default now(),
  note      text
);

alter table public.creators enable row level security;
revoke all on public.creators from anon, authenticated;
grant select, insert, update, delete on public.creators to authenticated;

drop policy if exists creators_owner on public.creators;
create policy creators_owner on public.creators
  for all to authenticated
  using ((auth.jwt() ->> 'email') = 'GANTI_EMAIL_KAMU')
  with check ((auth.jwt() ->> 'email') = 'GANTI_EMAIL_KAMU');

-- dipanggil firmware: array JSON username kreator yang bernama dan tidak disembunyikan, maksimal 8
create or replace function public.get_creators()
returns jsonb
language sql stable security definer set search_path = public as $$
  select coalesce(jsonb_agg(u order by u), '[]'::jsonb)
  from (
    select d.username as u
    from public.creators c
    join public.devices d using (device_id)
    where d.username is not null and not d.hidden
    order by c.added_at
    limit 8
  ) t;
$$;

revoke all on function public.get_creators() from public;
grant execute on function public.get_creators() to anon;

-- ---- Cara menambah kreator (jalankan sekali per orang, ganti NamaKamu dgn username publiknya) ----
--   insert into public.creators (device_id, note)
--   select device_id, 'pembuat' from public.devices where lower(username) = lower('NamaKamu')
--   on conflict do nothing;
-- Cara mencabut:
--   delete from public.creators where device_id in (select device_id from public.devices where lower(username) = lower('NamaKamu'));
