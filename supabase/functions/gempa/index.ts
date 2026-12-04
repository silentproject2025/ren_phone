// supabase/functions/gempa/index.ts  -- GEMPA_PROXY_V1
// Perantara BMKG untuk app Earthquakes. Perangkat (ESP32 + mbedTLS) ditolak handshake TLS-nya oleh
// data.bmkg.go.id (alert fatal, -0x7780), tapi lancar ke Supabase. Fungsi ini mengambil JSON BMKG
// dan meneruskannya APA ADANYA, jadi parser di gempa_core.h tidak berubah.
//
//   GET /functions/v1/gempa?t=0   -> autogempa.json     (terbaru)
//   GET /functions/v1/gempa?t=1   -> gempaterkini.json  (M 5.0+)
//   GET /functions/v1/gempa?t=2   -> gempadirasakan.json (dirasakan)
//
// Hanya 3 alamat tetap di atas yang bisa diminta (bukan proxy bebas). Data BMKG bersifat terbuka.
// Deploy:  supabase functions deploy gempa --no-verify-jwt
// (--no-verify-jwt wajib: kunci "sb_publishable_..." bukan JWT, jadi pemeriksaan JWT bawaan menolaknya.)
// OPSIONAL: supabase secrets set GEMPA_APIKEY=<publishable key> -> fungsi menolak permintaan tanpa header apikey itu.

const BASE = "https://data.bmkg.go.id/DataMKG/TEWS/";
const FILES = ["autogempa.json", "gempaterkini.json", "gempadirasakan.json"];

Deno.serve(async (req: Request) => {
  const cors = { "Access-Control-Allow-Origin": "*", "Access-Control-Allow-Headers": "apikey, authorization, content-type" };
  if (req.method === "OPTIONS") return new Response(null, { status: 204, headers: cors });
  if (req.method !== "GET") return new Response("method not allowed", { status: 405, headers: cors });

  const need = Deno.env.get("GEMPA_APIKEY");
  if (need && req.headers.get("apikey") !== need) {
    return new Response(JSON.stringify({ error: "unauthorized" }), { status: 401, headers: { ...cors, "Content-Type": "application/json" } });
  }

  const t = Number(new URL(req.url).searchParams.get("t") ?? "1");
  if (!Number.isInteger(t) || t < 0 || t >= FILES.length) {
    return new Response(JSON.stringify({ error: "bad t" }), { status: 400, headers: { ...cors, "Content-Type": "application/json" } });
  }

  try {
    const r = await fetch(BASE + FILES[t], {
      headers: { "User-Agent": "Mozilla/5.0 (compatible; RenPhone-GempaProxy)", "Accept": "application/json" },
      signal: AbortSignal.timeout(8000),
    });
    if (!r.ok) {
      return new Response(JSON.stringify({ error: "upstream", status: r.status }), { status: 502, headers: { ...cors, "Content-Type": "application/json" } });
    }
    const body = await r.text();
    return new Response(body, {
      status: 200,
      headers: { ...cors, "Content-Type": "application/json; charset=utf-8", "Cache-Control": "public, max-age=30" },
    });
  } catch (e) {
    return new Response(JSON.stringify({ error: "fetch_failed", detail: String(e) }), { status: 502, headers: { ...cors, "Content-Type": "application/json" } });
  }
});
