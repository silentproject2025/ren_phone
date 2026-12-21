-- MC_SYNC_V1: progres Minecraft. Jalankan sekali di Supabase > SQL Editor (sesudah setup.sql). Aman diulang.
create table if not exists public.mc_saves (
  device_id  text not null references public.devices(device_id) on delete cascade,
  slot       int  not null check (slot between 0 and 20),
  auth_hash  text not null,
  raw_size   int  not null,
  data       text not null,        -- dunia terkompresi RLE, base64
  prev_data  text,                 -- versi sebelumnya (cadangan kalau tertimpa)
  prev_size  int,
  updated_at timestamptz not null default now(),
  primary key (device_id, slot)
);
alter table public.mc_saves drop constraint if exists mc_saves_slot_check;
alter table public.mc_saves add constraint mc_saves_slot_check check (slot between 0 and 20);
alter table public.mc_saves enable row level security;
revoke all on public.mc_saves from anon, authenticated;

create or replace function public.put_mc_save(p_device_id text, p_token text, p_slot int, p_raw int, p_data text)
returns text language plpgsql security definer set search_path = public as $$
declare h text; cur public.mc_saves;
begin
  if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' or p_token is null or p_token !~ '^[0-9a-f]{64}$'
     or p_slot is null or p_slot not between 0 and 20 or p_raw is null or p_raw not between 1 and 1000000
     or p_data is null or p_data !~ '^[A-Za-z0-9+/]+={0,2}$' then return 'invalid'; end if;
  if length(p_data) > 600000 then return 'too_big'; end if;
  if not exists (select 1 from devices where device_id = p_device_id) then return 'unknown_device'; end if;
  h := encode(sha256(convert_to(p_token, 'UTF8')), 'hex');
  select * into cur from mc_saves where device_id = p_device_id and slot = p_slot for update;
  if found then
    if cur.auth_hash <> h then return 'denied'; end if;
    if cur.data = p_data then return 'ok'; end if;
    if cur.updated_at > now() - interval '20 seconds' then return 'too_soon'; end if;
    update mc_saves set prev_data = data, prev_size = raw_size, data = p_data, raw_size = p_raw, updated_at = now()
     where device_id = p_device_id and slot = p_slot;
  else
    if (select coalesce(sum(length(data)), 0) from mc_saves) > 150000000 then return 'full'; end if;
    insert into mc_saves (device_id, slot, auth_hash, raw_size, data) values (p_device_id, p_slot, h, p_raw, p_data);
  end if;
  return 'ok';
end $$;

create or replace function public.get_mc_save(p_device_id text, p_token text, p_slot int)
returns jsonb language sql security definer set search_path = public as $$
  select coalesce(
    (select jsonb_build_object('status','ok','raw',raw_size,'data',data) from mc_saves
      where device_id = p_device_id and slot = p_slot
        and auth_hash = encode(sha256(convert_to(p_token,'UTF8')),'hex')),
    jsonb_build_object('status','none'));
$$;

revoke all on function public.put_mc_save(text,text,int,int,text) from public;
revoke all on function public.get_mc_save(text,text,int) from public;
grant execute on function public.put_mc_save(text,text,int,int,text) to anon;
grant execute on function public.get_mc_save(text,text,int) to anon;
notify pgrst, 'reload schema';
