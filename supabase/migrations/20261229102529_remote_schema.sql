SET local check_function_bodies = off;

CREATE TABLE "public"."broker_config" (
  "service"    text                     NOT NULL,
  "host"       text                     NOT NULL,
  "username"   text                     NOT NULL,
  "password"   text                     NOT NULL,
  "enabled"    boolean                  NOT NULL DEFAULT true,
  "updated_at" timestamp with time zone NOT NULL DEFAULT now(),
  CONSTRAINT "broker_config_pkey" PRIMARY KEY (service),
  CONSTRAINT "broker_config_service_check" CHECK ((service = ANY (ARRAY['chat'::text, 'chess'::text])))
);

ALTER TABLE "public"."broker_config"
  ENABLE ROW LEVEL SECURITY;

REVOKE ALL ON TABLE "public"."broker_config" FROM "anon", "authenticated";

CREATE TABLE "public"."creators" (
  "device_id" text                     NOT NULL,
  "added_at"  timestamp with time zone NOT NULL DEFAULT now(),
  "note"      text,
  CONSTRAINT "creators_pkey" PRIMARY KEY (device_id)
);

ALTER TABLE "public"."creators"
  ENABLE ROW LEVEL SECURITY;

REVOKE ALL ON TABLE "public"."creators" FROM "anon", "authenticated";

CREATE TABLE "public"."device_avatars" (
  "device_id"  text                     NOT NULL,
  "auth_hash"  text                     NOT NULL,
  "data"       text                     NOT NULL,
  "rev"        text                     NOT NULL,
  "updated_at" timestamp with time zone NOT NULL DEFAULT now(),
  CONSTRAINT "device_avatars_auth_hash_check" CHECK ((auth_hash ~ '^[0-9a-f]{64}$'::text)),
  CONSTRAINT "device_avatars_pkey" PRIMARY KEY (device_id),
  CONSTRAINT "device_avatars_rev_check" CHECK ((rev ~ '^[0-9a-f]{8}$'::text))
);

ALTER TABLE "public"."device_avatars"
  ENABLE ROW LEVEL SECURITY;

REVOKE ALL ON TABLE "public"."device_avatars" FROM "anon", "authenticated";

CREATE TABLE "public"."device_backups" (
  "device_id"  text                     NOT NULL,
  "data"       text                     NOT NULL,
  "size_bytes" integer                  NOT NULL,
  "updated_at" timestamp with time zone NOT NULL DEFAULT now(),
  "auth_hash"  text                     NOT NULL,
  CONSTRAINT "device_backups_hash_fmt" CHECK ((auth_hash ~ '^[0-9a-f]{64}$'::text)),
  CONSTRAINT "device_backups_pkey" PRIMARY KEY (device_id)
);

ALTER TABLE "public"."device_backups"
  ENABLE ROW LEVEL SECURITY;

REVOKE ALL ON TABLE "public"."device_backups" FROM "anon", "authenticated";

CREATE TABLE "public"."device_vault" (
  "device_id"  text                     NOT NULL,
  "slot"       text                     NOT NULL,
  "data"       text                     NOT NULL,
  "size_bytes" integer                  NOT NULL,
  "auth_hash"  text                     NOT NULL,
  "updated_at" timestamp with time zone NOT NULL DEFAULT now(),
  CONSTRAINT "device_vault_hash_fmt" CHECK ((auth_hash ~ '^[0-9a-f]{64}$'::text)),
  CONSTRAINT "device_vault_pkey" PRIMARY KEY (device_id, slot),
  CONSTRAINT "device_vault_slot_fmt" CHECK ((slot = ANY (ARRAY['capsule'::text, 'streak'::text])))
);

ALTER TABLE "public"."device_vault"
  ENABLE ROW LEVEL SECURITY;

REVOKE ALL ON TABLE "public"."device_vault" FROM "anon", "authenticated";

CREATE TABLE "public"."devices" (
  "device_id"       text                     NOT NULL,
  "first_seen"      timestamp with time zone NOT NULL DEFAULT now(),
  "last_seen"       timestamp with time zone NOT NULL DEFAULT now(),
  "fw_version"      text,
  "fw_build"        integer,
  "fw_branch"       text,
  "hw"              text,
  "ping_count"      integer                  NOT NULL DEFAULT 1,
  "username"        text,
  "name_changed_at" timestamp with time zone,
  "hidden"          boolean                  NOT NULL DEFAULT false,
  "auth_hash"       text,
  CONSTRAINT "devices_device_id_check" CHECK ((device_id ~ '^[0-9a-f]{16}$'::text)),
  CONSTRAINT "devices_hash_fmt" CHECK (((auth_hash IS NULL) OR (auth_hash ~ '^[0-9a-f]{64}$'::text))),
  CONSTRAINT "devices_pkey" PRIMARY KEY (device_id),
  CONSTRAINT "devices_username_fmt" CHECK (((username IS NULL) OR (username ~ '^[A-Za-z0-9_.-]{3,16}$'::text)))
);

ALTER TABLE "public"."devices"
  ENABLE ROW LEVEL SECURITY;

REVOKE ALL ON TABLE "public"."devices" FROM "anon";

CREATE TABLE "public"."mc_saves" (
  "device_id"  text                     NOT NULL,
  "slot"       integer                  NOT NULL,
  "auth_hash"  text                     NOT NULL,
  "raw_size"   integer                  NOT NULL,
  "data"       text                     NOT NULL,
  "prev_data"  text,
  "prev_size"  integer,
  "updated_at" timestamp with time zone NOT NULL DEFAULT now(),
  CONSTRAINT "mc_saves_pkey" PRIMARY KEY (device_id, slot),
  CONSTRAINT "mc_saves_slot_check" CHECK (((slot >= 0) AND (slot <= 20)))
);

ALTER TABLE "public"."mc_saves"
  ENABLE ROW LEVEL SECURITY;

REVOKE ALL ON TABLE "public"."mc_saves" FROM "anon", "authenticated";

CREATE TABLE "public"."nyx_scores" (
  "id"         bigint                   GENERATED ALWAYS AS IDENTITY NOT NULL,
  "created_at" timestamp with time zone NOT NULL DEFAULT now(),
  "device_id"  text                     NOT NULL,
  "fw_version" text,
  "profil"     text,
  "mhz"        integer,
  "total"      integer                  NOT NULL,
  "cpu"        integer,
  "fpu"        integer,
  "ram"        integer,
  "psram"      integer,
  "gfx"        integer,
  "cpu_raw"    bigint,
  "fpu_raw"    bigint,
  "ram_raw"    bigint,
  "psram_raw"  bigint,
  "gfx_raw"    bigint,
  CONSTRAINT "nyx_scores_device_id_check" CHECK ((device_id ~ '^[0-9a-f]{16}$'::text)),
  CONSTRAINT "nyx_scores_pkey" PRIMARY KEY (id),
  CONSTRAINT "nyx_scores_total_check" CHECK (((total >= 0) AND (total <= 100000)))
);

ALTER TABLE "public"."nyx_scores"
  ENABLE ROW LEVEL SECURITY;

REVOKE ALL ON TABLE "public"."nyx_scores" FROM "anon";

CREATE OR REPLACE FUNCTION public.delete_avatar (
  p_device_id text,
  p_token     text
)
  RETURNS text
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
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
                                                                                                              end $function$;

CREATE OR REPLACE FUNCTION public.delete_backup (
  p_device_id text,
  p_token     text
)
  RETURNS text
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
                                                                                                                        declare
                                                                                                                          n int;
                                                                                                                          begin
                                                                                                                            if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' or p_token is null or p_token !~ '^[0-9a-f]{64}$' then
                                                                                                                                return 'invalid';
                                                                                                                                  end if;
                                                                                                                                    delete from public.device_backups
                                                                                                                                       where device_id = p_device_id
                                                                                                                                            and auth_hash = encode(sha256(convert_to(p_token, 'UTF8')), 'hex');
                                                                                                                                              get diagnostics n = row_count;
                                                                                                                                                return case when n > 0 then 'ok' else 'none' end;
                                                                                                                                                end $function$;

CREATE OR REPLACE FUNCTION public.delete_vault (
  p_device_id text,
  p_token     text,
  p_slot      text
)
  RETURNS text
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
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
                                                                                                                                                            end $function$;

CREATE OR REPLACE FUNCTION public.get_avatar (
  p_username text,
  p_have     text DEFAULT NULL::text
)
  RETURNS jsonb
  LANGUAGE plpgsql
  STABLE
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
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
                                                                                                                                       end $function$;

CREATE OR REPLACE FUNCTION public.get_backup (
  p_device_id text,
  p_token     text,
  p_meta_only boolean DEFAULT false
)
  RETURNS jsonb
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
                                                                                        declare
                                                                                          b public.device_backups;
                                                                                          begin
                                                                                            if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' or p_token is null or p_token !~ '^[0-9a-f]{64}$' then
                                                                                                return jsonb_build_object('status', 'invalid');
                                                                                                  end if;
                                                                                                    select * into b from public.device_backups
                                                                                                       where device_id = p_device_id
                                                                                                            and auth_hash = encode(sha256(convert_to(p_token, 'UTF8')), 'hex');
                                                                                                              if not found then return jsonb_build_object('status', 'none'); end if;
                                                                                                                if p_meta_only then
                                                                                                                    return jsonb_build_object('status', 'ok', 'size', b.size_bytes, 'updated_at', b.updated_at);
                                                                                                                      end if;
                                                                                                                        return jsonb_build_object('status', 'ok', 'size', b.size_bytes, 'updated_at', b.updated_at, 'data', b.data);
                                                                                                                        end $function$;

CREATE OR REPLACE FUNCTION public.get_broker_config (
  p_service   text,
  p_device_id text
)
  RETURNS json
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
                declare r public.broker_config;
                begin
                  if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' then
                      raise exception 'bad device id';
                        end if;
                          select * into r from public.broker_config where service = p_service and enabled;
                            if not found then
                                return null;
                                  end if;
                                    return json_build_object('host', r.host, 'user', r.username, 'pass', r.password);
                                    end $function$;

CREATE OR REPLACE FUNCTION public.get_creators()
  RETURNS jsonb
  LANGUAGE sql
  STABLE
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
          select coalesce(jsonb_agg(u order by u), '[]'::jsonb)
            from (
                select d.username as u
                    from public.creators c
                        join public.devices d using (device_id)
                            where d.username is not null and not d.hidden
                                order by c.added_at
                                    limit 8
                                      ) t;
                                      $function$;

CREATE OR REPLACE FUNCTION public.get_mc_save (
  p_device_id text,
  p_token     text,
  p_slot      integer
)
  RETURNS jsonb
  LANGUAGE sql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
                                                                             select coalesce(
                                                                                 (select jsonb_build_object('status','ok','raw',raw_size,'data',data) from mc_saves
                                                                                       where device_id = p_device_id and slot = p_slot
                                                                                               and auth_hash = encode(sha256(convert_to(p_token,'UTF8')),'hex')),
                                                                                                   jsonb_build_object('status','none'));
                                                                                                   $function$;

CREATE OR REPLACE FUNCTION public.get_my_avatar (
  p_device_id text,
  p_token     text
)
  RETURNS jsonb
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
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
                                                                                           end $function$;

CREATE OR REPLACE FUNCTION public.get_vault (
  p_device_id text,
  p_token     text,
  p_slot      text
)
  RETURNS jsonb
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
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
                                                                                                                               end $function$;

CREATE OR REPLACE FUNCTION public.public_board()
  RETURNS jsonb
  LANGUAGE sql
  STABLE
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
                                                                                                                                                                                                                           select jsonb_build_object(
                                                                                                                                                                                                                               'total',  (select count(*) from public.devices),
                                                                                                                                                                                                                                   'named',  (select count(*) from public.devices where username is not null and not hidden),
                                                                                                                                                                                                                                       'at',     now(),
                                                                                                                                                                                                                                           'rows',   coalesce((
                                                                                                                                                                                                                                                 select jsonb_agg(r) from (
                                                                                                                                                                                                                                                         select username, hw, fw_version as fw, first_seen, last_seen
                                                                                                                                                                                                                                                                 from public.devices
                                                                                                                                                                                                                                                                         where username is not null and not hidden
                                                                                                                                                                                                                                                                                 order by last_seen desc
                                                                                                                                                                                                                                                                                         limit 500
                                                                                                                                                                                                                                                                                               ) r), '[]'::jsonb)
                                                                                                                                                                                                                                                                                                 );
                                                                                                                                                                                                                                                                                                 $function$;

CREATE OR REPLACE FUNCTION public.public_nyx_board()
  RETURNS jsonb
  LANGUAGE sql
  STABLE
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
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
                                                                                               $function$;

CREATE OR REPLACE FUNCTION public.put_avatar (
  p_device_id text,
  p_token     text,
  p_data      text,
  p_rev       text
)
  RETURNS text
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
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
                                                                        end $function$;

CREATE OR REPLACE FUNCTION public.put_backup (
  p_device_id text,
  p_token     text,
  p_data      text
)
  RETURNS text
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
        declare
          h   text;
            cur public.device_backups;
            begin
              if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' then return 'unknown_device'; end if;
                if p_token is null or p_token !~ '^[0-9a-f]{64}$' then return 'invalid'; end if;
                  if p_data is null or length(p_data) < 16 then return 'invalid'; end if;
                    if length(p_data) > 140000 then return 'too_big'; end if;            -- ~ 96 KB file asli + overhead enkripsi
                      if p_data !~ '^[A-Za-z0-9+/]+={0,2}$' then return 'invalid'; end if;
                        -- hanya file TERENKRIPSI: base64 dari magic "NYXE1\0" = TllYRTEA. File biasa ("NYXB1") ditolak.
                          if left(p_data, 8) <> 'TllYRTEA' then return 'invalid'; end if;
                            if not exists (select 1 from public.devices where device_id = p_device_id) then return 'unknown_device'; end if;

                              h := encode(sha256(convert_to(p_token, 'UTF8')), 'hex');

                                select * into cur from public.device_backups where device_id = p_device_id for update;
                                  if found then
                                      if cur.auth_hash <> h then return 'denied'; end if;
                                          if cur.updated_at > now() - interval '30 seconds' then return 'too_soon'; end if;
                                              update public.device_backups
                                                     set data = p_data, size_bytes = (length(p_data) * 3) / 4, updated_at = now()
                                                          where device_id = p_device_id;
                                                              return 'ok';
                                                                end if;

                                                                  -- klaim pertama. Batas total supaya database tidak bisa dipenuhi orang iseng (ubah sesuai paket kamu).
                                                                    if (select coalesce(sum(size_bytes), 0) from public.device_backups) > 250000000 then return 'full'; end if;
                                                                      begin
                                                                          insert into public.device_backups (device_id, auth_hash, data, size_bytes)
                                                                              values (p_device_id, h, p_data, (length(p_data) * 3) / 4);
                                                                                exception when unique_violation then
                                                                                    return 'denied';                                                   -- keduluan klaim lain pada saat yang sama
                                                                                      end;
                                                                                        return 'ok';
                                                                                        end $function$;

CREATE OR REPLACE FUNCTION public.put_mc_save (
  p_device_id text,
  p_token     text,
  p_slot      integer,
  p_raw       integer,
  p_data      text
)
  RETURNS text
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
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
                                                         end $function$;

CREATE OR REPLACE FUNCTION public.put_vault (
  p_device_id text,
  p_token     text,
  p_slot      text,
  p_data      text
)
  RETURNS text
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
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
                                  if left(p_data, 8) <> 'TllYRTEA' then return 'invalid'; end if;
                                    if not exists (select 1 from public.devices where device_id = p_device_id) then return 'unknown_device'; end if;

                                      h := encode(sha256(convert_to(p_token, 'UTF8')), 'hex');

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
                                                                                                  end $function$;

CREATE OR REPLACE FUNCTION public.register_device (
  p_device_id text,
  p_version   text,
  p_build     integer,
  p_branch    text,
  p_hw        text
)
  RETURNS void
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
                                                                           begin
                                                                             if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' then
                                                                                 raise exception 'bad device id';
                                                                                   end if;
                                                                                     insert into public.devices (device_id, fw_version, fw_build, fw_branch, hw)
                                                                                       values (p_device_id, left(p_version, 32), p_build, left(p_branch, 32), left(p_hw, 16))
                                                                                         on conflict (device_id) do update set
                                                                                             last_seen  = now(),
                                                                                                 ping_count = public.devices.ping_count + 1,
                                                                                                     fw_version = excluded.fw_version,
                                                                                                         fw_build   = excluded.fw_build,
                                                                                                             fw_branch  = excluded.fw_branch,
                                                                                                                 hw         = excluded.hw;
                                                                                                                 end $function$;

CREATE OR REPLACE FUNCTION public.rls_auto_enable()
  RETURNS event_trigger
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'pg_catalog'
  AS $function$
DECLARE
  cmd record;
  tbl name;
BEGIN
  FOR cmd IN
    SELECT *
    FROM pg_event_trigger_ddl_commands()
    WHERE command_tag IN ('CREATE TABLE', 'CREATE TABLE AS', 'SELECT INTO')
      AND object_type IN ('table','partitioned table')
  LOOP
     IF cmd.schema_name IS NOT NULL AND cmd.schema_name IN ('public') AND cmd.schema_name NOT IN ('pg_catalog','information_schema') AND cmd.schema_name NOT LIKE 'pg_toast%' AND cmd.schema_name NOT LIKE 'pg_temp%' THEN
      BEGIN
        SELECT c.relname INTO tbl FROM pg_catalog.pg_class c WHERE c.oid = cmd.objid;
        EXECUTE format('alter table if exists %I.%I enable row level security', cmd.schema_name, tbl);
        RAISE LOG 'rls_auto_enable: enabled RLS on %', cmd.object_identity;
      EXCEPTION
        WHEN OTHERS THEN
          RAISE LOG 'rls_auto_enable: failed to enable RLS on %', cmd.object_identity;
      END;
     ELSE
        RAISE LOG 'rls_auto_enable: skip % (either system schema or not in enforced list: %.)', cmd.object_identity, cmd.schema_name;
     END IF;
  END LOOP;
END;
$function$;

CREATE OR REPLACE FUNCTION public.set_username (
  p_device_id text,
  p_username  text
)
  RETURNS text
  LANGUAGE sql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
                                                                                          select public.set_username(p_device_id, p_username, null::text);
                                                                                          $function$;

CREATE OR REPLACE FUNCTION public.set_username (
  p_device_id text,
  p_username  text,
  p_token     text
)
  RETURNS text
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
  declare
    n   text := nullif(btrim(coalesce(p_username, '')), '');
      cur text;
        h   text;
        begin
          if p_device_id is null or p_device_id !~ '^[0-9a-f]{16}$' then return 'unknown_device'; end if;
            if p_token is not null and p_token !~ '^[0-9a-f]{64}$' then return 'invalid'; end if;
              select auth_hash into cur from public.devices where device_id = p_device_id;
                if not found then return 'unknown_device'; end if;

                  if p_token is not null then h := encode(sha256(convert_to(p_token, 'UTF8')), 'hex'); end if;
                    if cur is not null then
                        if h is null or h <> cur then return 'denied'; end if;          -- sudah terkunci: wajib token yang cocok
                          elsif h is not null then
                              update public.devices set auth_hash = h where device_id = p_device_id and auth_hash is null;   -- kunci pada pemakaian pertama
                                end if;

                                  if n is null then
                                      update public.devices set username = null, name_changed_at = now() where device_id = p_device_id;
                                          return 'cleared';
                                            end if;
                                              if n !~ '^[A-Za-z0-9_.-]{3,16}$' then return 'invalid'; end if;
                                                if lower(n) in ('admin','administrator','moderator','system','support','official','staff',
                                                                  'nyx','nyxos','accretion','renphone','ren_phone','root','null','undefined') then
                                                                      return 'reserved';
                                                                        end if;
                                                                          begin
                                                                              update public.devices set username = n, name_changed_at = now() where device_id = p_device_id;
                                                                                exception when unique_violation then
                                                                                    return 'taken';
                                                                                      end;
                                                                                        return 'ok';
                                                                                        end $function$;

CREATE OR REPLACE FUNCTION public.submit_nyx_score (
  p_device_id  text,
  p_fw_version text,
  p_profil     text,
  p_mhz        integer,
  p_total      integer,
  p_cpu        integer,
  p_fpu        integer,
  p_ram        integer,
  p_psram      integer,
  p_gfx        integer,
  p_cpu_raw    bigint  DEFAULT NULL::bigint,
  p_fpu_raw    bigint  DEFAULT NULL::bigint,
  p_ram_raw    bigint  DEFAULT NULL::bigint,
  p_psram_raw  bigint  DEFAULT NULL::bigint,
  p_gfx_raw    bigint  DEFAULT NULL::bigint
)
  RETURNS void
  LANGUAGE plpgsql
  SECURITY DEFINER
  SET search_path TO 'public'
  AS $function$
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
                                                                                                                    end $function$;

ALTER TABLE "public"."creators"
  ADD CONSTRAINT "creators_device_id_fkey" FOREIGN KEY (device_id) REFERENCES public.devices(device_id) ON DELETE CASCADE;

ALTER TABLE "public"."device_avatars"
  ADD CONSTRAINT "device_avatars_device_id_fkey" FOREIGN KEY (device_id) REFERENCES public.devices(device_id) ON DELETE CASCADE;

ALTER TABLE "public"."device_backups"
  ADD CONSTRAINT "device_backups_device_id_fkey" FOREIGN KEY (device_id) REFERENCES public.devices(device_id) ON DELETE CASCADE;

ALTER TABLE "public"."device_vault"
  ADD CONSTRAINT "device_vault_device_id_fkey" FOREIGN KEY (device_id) REFERENCES public.devices(device_id) ON DELETE CASCADE;

ALTER TABLE "public"."mc_saves"
  ADD CONSTRAINT "mc_saves_device_id_fkey" FOREIGN KEY (device_id) REFERENCES public.devices(device_id) ON DELETE CASCADE;

CREATE UNIQUE INDEX devices_username_ci ON public.devices USING btree (lower(username));

CREATE INDEX nyx_scores_created_idx ON public.nyx_scores USING btree (created_at DESC);

CREATE INDEX nyx_scores_device_idx ON public.nyx_scores USING btree (device_id, created_at DESC);

CREATE POLICY "devices_owner_moderate" ON "public"."devices"
  FOR UPDATE
  TO "authenticated"
  USING (((auth.jwt() ->> 'email'::text) = 'GANTI_EMAIL_KAMU'::text))
  WITH CHECK (((auth.jwt() ->> 'email'::text) = 'GANTI_EMAIL_KAMU'::text));

CREATE POLICY "devices_owner_read" ON "public"."devices"
  FOR SELECT
  TO "authenticated"
  USING (((auth.jwt() ->> 'email'::text) = 'GANTI_EMAIL_KAMU'::text));

CREATE POLICY "nyx_scores_owner_read" ON "public"."nyx_scores"
  FOR SELECT
  TO "authenticated"
  USING (((auth.jwt() ->> 'email'::text) = 'support.accretion@gmail.com'::text));

CREATE EVENT TRIGGER "ensure_rls"
  ON ddl_command_end
  WHEN TAG IN ('CREATE TABLE', 'CREATE TABLE AS', 'SELECT INTO')
  EXECUTE FUNCTION "public"."rls_auto_enable"();

REVOKE ALL ON FUNCTION "public"."delete_avatar"(text, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."delete_avatar"(text, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."delete_avatar"(text, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."delete_avatar"(text, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."delete_avatar"(text, text) TO "service_role";

REVOKE ALL ON FUNCTION "public"."delete_backup"(text, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."delete_backup"(text, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."delete_backup"(text, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."delete_backup"(text, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."delete_backup"(text, text) TO "service_role";

REVOKE ALL ON FUNCTION "public"."delete_vault"(text, text, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."delete_vault"(text, text, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."delete_vault"(text, text, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."delete_vault"(text, text, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."delete_vault"(text, text, text) TO "service_role";

REVOKE ALL ON FUNCTION "public"."get_avatar"(text, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."get_avatar"(text, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."get_avatar"(text, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_avatar"(text, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_avatar"(text, text) TO "service_role";

REVOKE ALL ON FUNCTION "public"."get_backup"(text, text, boolean) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."get_backup"(text, text, boolean) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."get_backup"(text, text, boolean) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_backup"(text, text, boolean) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_backup"(text, text, boolean) TO "service_role";

REVOKE ALL ON FUNCTION "public"."get_broker_config"(text, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."get_broker_config"(text, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."get_broker_config"(text, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_broker_config"(text, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_broker_config"(text, text) TO "service_role";

REVOKE ALL ON FUNCTION "public"."get_creators"() FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."get_creators"() TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."get_creators"() FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_creators"() TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_creators"() TO "service_role";

REVOKE ALL ON FUNCTION "public"."get_mc_save"(text, text, integer) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."get_mc_save"(text, text, integer) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."get_mc_save"(text, text, integer) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_mc_save"(text, text, integer) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_mc_save"(text, text, integer) TO "service_role";

REVOKE ALL ON FUNCTION "public"."get_my_avatar"(text, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."get_my_avatar"(text, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."get_my_avatar"(text, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_my_avatar"(text, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_my_avatar"(text, text) TO "service_role";

REVOKE ALL ON FUNCTION "public"."get_vault"(text, text, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."get_vault"(text, text, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."get_vault"(text, text, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_vault"(text, text, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."get_vault"(text, text, text) TO "service_role";

REVOKE ALL ON FUNCTION "public"."public_board"() FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."public_board"() TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."public_board"() FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."public_board"() TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."public_board"() TO "service_role";

REVOKE ALL ON FUNCTION "public"."public_nyx_board"() FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."public_nyx_board"() TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."public_nyx_board"() FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."public_nyx_board"() TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."public_nyx_board"() TO "service_role";

REVOKE ALL ON FUNCTION "public"."put_avatar"(text, text, text, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."put_avatar"(text, text, text, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."put_avatar"(text, text, text, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."put_avatar"(text, text, text, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."put_avatar"(text, text, text, text) TO "service_role";

REVOKE ALL ON FUNCTION "public"."put_backup"(text, text, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."put_backup"(text, text, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."put_backup"(text, text, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."put_backup"(text, text, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."put_backup"(text, text, text) TO "service_role";

REVOKE ALL ON FUNCTION "public"."put_mc_save"(text, text, integer, integer, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."put_mc_save"(text, text, integer, integer, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."put_mc_save"(text, text, integer, integer, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."put_mc_save"(text, text, integer, integer, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."put_mc_save"(text, text, integer, integer, text) TO "service_role";

REVOKE ALL ON FUNCTION "public"."put_vault"(text, text, text, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."put_vault"(text, text, text, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."put_vault"(text, text, text, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."put_vault"(text, text, text, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."put_vault"(text, text, text, text) TO "service_role";

REVOKE ALL ON FUNCTION "public"."register_device"(text, text, integer, text, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."register_device"(text, text, integer, text, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."register_device"(text, text, integer, text, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."register_device"(text, text, integer, text, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."register_device"(text, text, integer, text, text) TO "service_role";

GRANT EXECUTE ON FUNCTION "public"."rls_auto_enable"() TO PUBLIC, "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."rls_auto_enable"() FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."rls_auto_enable"() TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."rls_auto_enable"() TO "service_role";

REVOKE ALL ON FUNCTION "public"."set_username"(text, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."set_username"(text, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."set_username"(text, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."set_username"(text, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."set_username"(text, text) TO "service_role";

REVOKE ALL ON FUNCTION "public"."set_username"(text, text, text) FROM PUBLIC;

GRANT EXECUTE ON FUNCTION "public"."set_username"(text, text, text) TO "anon", "authenticated";

REVOKE ALL ON FUNCTION "public"."set_username"(text, text, text) FROM "postgres";

GRANT EXECUTE ON FUNCTION "public"."set_username"(text, text, text) TO "postgres";

GRANT EXECUTE ON FUNCTION "public"."set_username"(text, text, text) TO "service_role";

REVOKE ALL
  ON FUNCTION "public"."submit_nyx_score"(text, text, text, integer, integer, integer, integer, integer, integer, integer, bigint, bigint, bigint, bigint, bigint)
  FROM PUBLIC;

GRANT EXECUTE
  ON FUNCTION "public"."submit_nyx_score"(text, text, text, integer, integer, integer, integer, integer, integer, integer, bigint, bigint, bigint, bigint, bigint)
  TO "anon", "authenticated";

REVOKE ALL
  ON FUNCTION "public"."submit_nyx_score"(text, text, text, integer, integer, integer, integer, integer, integer, integer, bigint, bigint, bigint, bigint, bigint)
  FROM "postgres";

GRANT EXECUTE
  ON FUNCTION "public"."submit_nyx_score"(text, text, text, integer, integer, integer, integer, integer, integer, integer, bigint, bigint, bigint, bigint, bigint)
  TO "postgres";

GRANT EXECUTE
  ON FUNCTION "public"."submit_nyx_score"(text, text, text, integer, integer, integer, integer, integer, integer, integer, bigint, bigint, bigint, bigint, bigint)
  TO "service_role";

REVOKE ALL ON SEQUENCE "public"."nyx_scores_id_seq" FROM "anon";

GRANT SELECT, UPDATE, USAGE ON SEQUENCE "public"."nyx_scores_id_seq" TO "anon";

REVOKE ALL ON SEQUENCE "public"."nyx_scores_id_seq" FROM "authenticated";

GRANT SELECT, UPDATE, USAGE ON SEQUENCE "public"."nyx_scores_id_seq" TO "authenticated";

REVOKE ALL ON SEQUENCE "public"."nyx_scores_id_seq" FROM "postgres";

GRANT SELECT, UPDATE, USAGE ON SEQUENCE "public"."nyx_scores_id_seq" TO "postgres";

REVOKE ALL ON SEQUENCE "public"."nyx_scores_id_seq" FROM "service_role";

GRANT SELECT, UPDATE, USAGE ON SEQUENCE "public"."nyx_scores_id_seq" TO "service_role";

REVOKE ALL ON TABLE "public"."broker_config" FROM "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."broker_config" TO "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."broker_config" TO "service_role";

REVOKE ALL ON TABLE "public"."creators" FROM "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."creators" TO "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."creators" TO "service_role";

REVOKE ALL ON TABLE "public"."device_avatars" FROM "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."device_avatars" TO "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."device_avatars" TO "service_role";

REVOKE ALL ON TABLE "public"."device_backups" FROM "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."device_backups" TO "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."device_backups" TO "service_role";

REVOKE ALL ON TABLE "public"."device_vault" FROM "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."device_vault" TO "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."device_vault" TO "service_role";

REVOKE ALL ON TABLE "public"."devices" FROM "authenticated";

REVOKE ALL ("device_id") ON TABLE "public"."devices" FROM "authenticated";

GRANT SELECT ("device_id") ON TABLE "public"."devices" TO "authenticated";

REVOKE ALL ("first_seen") ON TABLE "public"."devices" FROM "authenticated";

GRANT SELECT ("first_seen") ON TABLE "public"."devices" TO "authenticated";

REVOKE ALL ("fw_branch") ON TABLE "public"."devices" FROM "authenticated";

GRANT SELECT ("fw_branch") ON TABLE "public"."devices" TO "authenticated";

REVOKE ALL ("fw_build") ON TABLE "public"."devices" FROM "authenticated";

GRANT SELECT ("fw_build") ON TABLE "public"."devices" TO "authenticated";

REVOKE ALL ("fw_version") ON TABLE "public"."devices" FROM "authenticated";

GRANT SELECT ("fw_version") ON TABLE "public"."devices" TO "authenticated";

REVOKE ALL ("hidden") ON TABLE "public"."devices" FROM "authenticated";

GRANT SELECT ("hidden"), UPDATE ("hidden") ON TABLE "public"."devices" TO "authenticated";

REVOKE ALL ("hw") ON TABLE "public"."devices" FROM "authenticated";

GRANT SELECT ("hw") ON TABLE "public"."devices" TO "authenticated";

REVOKE ALL ("last_seen") ON TABLE "public"."devices" FROM "authenticated";

GRANT SELECT ("last_seen") ON TABLE "public"."devices" TO "authenticated";

REVOKE ALL ("name_changed_at") ON TABLE "public"."devices" FROM "authenticated";

GRANT SELECT ("name_changed_at") ON TABLE "public"."devices" TO "authenticated";

REVOKE ALL ("ping_count") ON TABLE "public"."devices" FROM "authenticated";

GRANT SELECT ("ping_count") ON TABLE "public"."devices" TO "authenticated";

REVOKE ALL ("username") ON TABLE "public"."devices" FROM "authenticated";

GRANT SELECT ("username"), UPDATE ("username") ON TABLE "public"."devices" TO "authenticated";

REVOKE ALL ON TABLE "public"."devices" FROM "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."devices" TO "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."devices" TO "service_role";

REVOKE ALL ON TABLE "public"."mc_saves" FROM "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."mc_saves" TO "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."mc_saves" TO "service_role";

REVOKE ALL ON TABLE "public"."nyx_scores" FROM "authenticated";

GRANT SELECT ON TABLE "public"."nyx_scores" TO "authenticated";

REVOKE ALL ON TABLE "public"."nyx_scores" FROM "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."nyx_scores" TO "postgres";

GRANT DELETE, INSERT, MAINTAIN, REFERENCES, SELECT, TRIGGER, TRUNCATE, UPDATE ON TABLE "public"."nyx_scores" TO "service_role";

