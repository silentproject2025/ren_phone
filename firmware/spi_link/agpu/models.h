/* MODEL_FMT_V1: pemuat .ply / .off / .glb. Dipakai app.c (butuh R,T,M,nr,nt,zup,Kd,nmat,def_mat,finish,pal_init). */
static void add_v(float x, float y, float z, int *cut_){
  if(nr >= MV){ *cut_ = 1; return; }
  R[nr][0] = x; R[nr][1] = zup ? z : y; R[nr][2] = zup ? y : -z; nr++;
}
static void add_f(int a, int b, int c, int m, int *cut_){
  if(a < 0 || b < 0 || c < 0 || a >= nr || b >= nr || c >= nr) return;
  if(nt >= MT){ *cut_ = 1; return; }
  T[nt][0] = a; T[nt][1] = c; T[nt][2] = b; M[nt] = m; nt++;
}
static int model_done(const char *path, int cut_){
  if(!nt) return -1;
  finish(); pal_init();
  printf("model %s: %d titik, %d segitiga%s\n", path, nv, nt, cut_ ? " (TERPOTONG)" : ""); return 0;
}

/* ---- OFF ---- */
static int off_num(FILE *f, double *out){          /* angka berikutnya, lewati komentar # */
  int c;
  while((c = fgetc(f)) != EOF){
    if(c == '#'){ while((c = fgetc(f)) != EOF && c != '\n'); continue; }
    if(c > ' '){ ungetc(c, f); return fscanf(f, "%lf", out) == 1; }
  }
  return 0;
}
static int load_off(const char *path){
  FILE *f = fopen(path, "r"); if(!f) return -1;
  char magic[16] = ""; double a, b, c, e; int cut_ = 0; nr = nt = 0; def_mat();
  if(fscanf(f, "%15s", magic) != 1 || strcmp(magic, "OFF") || !off_num(f,&a) || !off_num(f,&b) || !off_num(f,&e)){ fclose(f); return -1; }
  const long vn = (long)a, fn = (long)b;
  for(long i = 0; i < vn && off_num(f,&a) && off_num(f,&b) && off_num(f,&c); i++) add_v(a, b, c, &cut_);
  for(long i = 0; i < fn && off_num(f,&a); i++){
    int first = -1, prev = -1;
    for(int k = 0; k < (int)a && off_num(f,&b); k++){
      if(k == 0) first = (int)b; else { if(k > 1) add_f(first, prev, (int)b, 0, &cut_); prev = (int)b; }
    }
    int ch; while((ch = fgetc(f)) != EOF && ch != '\n');          /* warna muka diabaikan */
  }
  fclose(f); return model_done(path, cut_);
}

/* ---- PLY (teks & biner little-endian) ---- */
static int ply_type(const char *s){
  static const char *n[] = {"char","int8","uchar","uint8","short","int16","ushort","uint16","int","int32","uint","uint32","float","float32","double","float64"};
  for(int i = 0; i < 16; i++) if(!strcmp(s, n[i])) return i/2;
  return -1;
}
static int ply_read(FILE *f, int type, int bin, double *out){
  if(!bin) return fscanf(f, "%lf", out) == 1;
  static const int sz[8] = {1,1,2,2,4,4,4,8};
  union { uint8_t b[8]; int8_t i8; int16_t i16; uint16_t u16; int32_t i32; uint32_t u32; float f; double d; } u;
  if(fread(u.b, 1, sz[type], f) != (size_t)sz[type]) return 0;
  switch(type){ case 0: *out = u.i8; break; case 1: *out = u.b[0]; break; case 2: *out = u.i16; break; case 3: *out = u.u16; break;
                case 4: *out = u.i32; break; case 5: *out = u.u32; break; case 6: *out = u.f; break; default: *out = u.d; }
  return 1;
}
static int load_ply(const char *path){
  FILE *f = fopen(path, "rb"); if(!f) return -1;
  struct { long count; int np, kind; struct { int type, ltype, axis; } p[24]; } el[4];
  char line[256], a[32], b[32], c[32], d[64], name[64]; int ne = 0, bin = -1, cut_ = 0, ok = 0; nr = nt = 0; def_mat();
  if(!fgets(line, sizeof line, f) || strncmp(line, "ply", 3)){ fclose(f); return -1; }
  while(fgets(line, sizeof line, f)){
    if(!strncmp(line, "end_header", 10)){ ok = 1; break; }
    const int n = sscanf(line, "%31s %31s %31s %31s %63s", a, b, c, d, name);
    if(n >= 2 && !strcmp(a, "format")) bin = !strcmp(b, "ascii") ? 0 : !strcmp(b, "binary_little_endian") ? 1 : -1;
    else if(n >= 3 && !strcmp(a, "element")){
      if(ne >= 4) break;
      el[ne].count = atol(c); el[ne].np = 0; el[ne].kind = !strcmp(b, "vertex") ? 1 : !strcmp(b, "face") ? 2 : 0; ne++;
    } else if(n >= 3 && !strcmp(a, "property") && ne && el[ne-1].np < 24){
      const int list = !strcmp(b, "list"), i = el[ne-1].np++;
      if(list && n < 5){ bin = -1; break; }
      el[ne-1].p[i].ltype = list ? ply_type(c) : -1;
      el[ne-1].p[i].type = ply_type(list ? d : b);
      el[ne-1].p[i].axis = !list && strlen(c) == 1 && c[0] >= 'x' && c[0] <= 'z' ? c[0] - 'x' : -1;
      if(el[ne-1].p[i].type < 0 || (list && el[ne-1].p[i].ltype < 0)){ bin = -1; break; }
    }
  }
  if(!ok || bin < 0){ fclose(f); return -1; }
  for(int e = 0; e < ne; e++) for(long r = 0; r < el[e].count; r++){
    float xyz[3] = {0,0,0};
    for(int i = 0; i < el[e].np; i++){
      double v, len;
      if(el[e].p[i].ltype < 0){
        if(!ply_read(f, el[e].p[i].type, bin, &v)) goto end;
        if(el[e].p[i].axis >= 0) xyz[el[e].p[i].axis] = v;
      } else {
        if(!ply_read(f, el[e].p[i].ltype, bin, &len)) goto end;
        int first = -1, prev = -1;
        for(long k = 0; k < (long)len; k++){
          if(!ply_read(f, el[e].p[i].type, bin, &v)) goto end;
          if(el[e].kind != 2) continue;
          if(k == 0) first = (int)v; else { if(k > 1) add_f(first, prev, (int)v, 0, &cut_); prev = (int)v; }
        }
      }
    }
    if(el[e].kind == 1) add_v(xyz[0], xyz[1], xyz[2], &cut_);
  }
end:
  fclose(f); return model_done(path, cut_);
}

/* ---- GLB (glTF biner). Tanpa tekstur, animasi, dan kompresi Draco. ---- */
typedef const char *J;                                   /* penunjuk ke nilai JSON */
static J j_ws(J p){ while(*p && (*p <= ' ' || *p == ',' || *p == ':')) p++; return p; }
static J j_skip(J p){
  p = j_ws(p); int depth = 0;
  do {
    if(*p == '"'){ for(p++; *p && *p != '"'; p++) if(*p == '\\' && p[1]) p++; if(*p) p++; }
    else if(*p == '{' || *p == '['){ depth++; p++; }
    else if(*p == '}' || *p == ']'){ depth--; p++; }
    else if(depth) p++;
    else while(*p && *p != ',' && *p != '}' && *p != ']') p++;
  } while(*p && depth > 0);
  return p;
}
static J j_get(J o, const char *key){
  if(!o || *(o = j_ws(o)) != '{') return NULL;
  const size_t n = strlen(key);
  for(o = j_ws(o+1); *o == '"'; o = j_ws(j_skip(o))){
    const int hit = !strncmp(o+1, key, n) && o[n+1] == '"';
    o = j_ws(j_skip(o));
    if(hit) return o;
  }
  return NULL;
}
static J j_at(J a, int i){
  if(!a || i < 0 || *(a = j_ws(a)) != '[') return NULL;
  for(a = j_ws(a+1); *a && *a != ']'; a = j_ws(j_skip(a))) if(!i--) return a;
  return NULL;
}
static double j_num(J v, double def){ return v ? atof(v) : def; }

typedef struct { J js; const uint8_t *bin; size_t nbin; int cut_, mat0; } Glb;
static const uint8_t *glb_acc(const Glb *g, int id, long *count, int *ctype, size_t *stride, const char *want){
  J a = j_at(j_get(g->js, "accessors"), id), type = j_get(a, "type");
  if(!a || !type || strncmp(type+1, want, strlen(want))) return NULL;
  J bv = j_at(j_get(g->js, "bufferViews"), (int)j_num(j_get(a, "bufferView"), -1));
  if(!bv) return NULL;
  *ctype = (int)j_num(j_get(a, "componentType"), 0);
  const size_t unit = (*ctype == 5121 ? 1 : *ctype == 5123 ? 2 : 4) * (want[0] == 'V' ? 3 : 1);
  const double off = j_num(j_get(bv, "byteOffset"), 0) + j_num(j_get(a, "byteOffset"), 0), n = j_num(j_get(a, "count"), 0);
  *stride = (size_t)j_num(j_get(bv, "byteStride"), unit);
  if(off < 0 || n < 1 || n > 3e6 || *stride < unit || *stride > 1024 || off + (n-1) * *stride + unit > g->nbin) return NULL;
  *count = (long)n; return g->bin + (size_t)off;
}
static void glb_mesh(Glb *g, int id, const float m[16]){
  J prims = j_get(j_at(j_get(g->js, "meshes"), id), "primitives"), p;
  for(int i = 0; (p = j_at(prims, i)); i++){
    if((int)j_num(j_get(p, "mode"), 4) != 4) continue;
    long vn, in = 0; int vt, it = 0; size_t vs, is = 0;
    const uint8_t *v = glb_acc(g, (int)j_num(j_get(j_get(p, "attributes"), "POSITION"), -1), &vn, &vt, &vs, "VEC3");
    if(!v || vt != 5126) continue;
    const int ia = (int)j_num(j_get(p, "indices"), -1);
    const uint8_t *ix = ia >= 0 ? glb_acc(g, ia, &in, &it, &is, "SCALAR") : NULL;
    if(ia >= 0 && !ix) continue;
    const int mi = (int)j_num(j_get(p, "material"), -1), mat = mi >= 0 && g->mat0 + mi < nmat ? g->mat0 + mi : 0;
    const int base = nr;
    for(long k = 0; k < vn; k++){
      float q[3]; memcpy(q, v + k*vs, 12);
      add_v(m[0]*q[0] + m[4]*q[1] + m[8]*q[2] + m[12], m[1]*q[0] + m[5]*q[1] + m[9]*q[2] + m[13], m[2]*q[0] + m[6]*q[1] + m[10]*q[2] + m[14], &g->cut_);
    }
    const long total = ix ? in : vn;
    for(long k = 0; k + 2 < total; k += 3){
      int t[3];
      for(int j = 0; j < 3; j++){
        uint32_t u = (uint32_t)(k+j);
        if(ix){ const uint8_t *s = ix + (k+j)*is; u = it == 5121 ? s[0] : it == 5123 ? (uint32_t)(s[0] | s[1] << 8) : (uint32_t)(s[0] | s[1] << 8 | s[2] << 16 | (uint32_t)s[3] << 24); }
        t[j] = u < (uint32_t)vn ? base + (int)u : -1;
      }
      add_f(t[0], t[1], t[2], mat, &g->cut_);
    }
  }
}
static void glb_node(Glb *g, int id, const float parent[16], int depth){
  J n = j_at(j_get(g->js, "nodes"), id); if(!n || depth > 32) return;
  float l[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}, w[16];
  J mx = j_get(n, "matrix");
  if(mx) for(int i = 0; i < 16; i++) l[i] = j_num(j_at(mx, i), l[i]);
  else {
    J t = j_get(n, "translation"), r = j_get(n, "rotation"), s = j_get(n, "scale");
    const float x = j_num(j_at(r,0),0), y = j_num(j_at(r,1),0), z = j_num(j_at(r,2),0), q = j_num(j_at(r,3),1);
    const float rot[9] = { 1-2*(y*y+z*z), 2*(x*y+z*q), 2*(x*z-y*q),  2*(x*y-z*q), 1-2*(x*x+z*z), 2*(y*z+x*q),  2*(x*z+y*q), 2*(y*z-x*q), 1-2*(x*x+y*y) };
    for(int c = 0; c < 3; c++){ for(int k = 0; k < 3; k++) l[c*4+k] = rot[c*3+k] * j_num(j_at(s,c),1); l[12+c] = j_num(j_at(t,c),0); }
  }
  for(int c = 0; c < 4; c++) for(int k = 0; k < 4; k++){
    w[c*4+k] = 0; for(int i = 0; i < 4; i++) w[c*4+k] += parent[i*4+k] * l[c*4+i];
  }
  const int mesh = (int)j_num(j_get(n, "mesh"), -1); if(mesh >= 0) glb_mesh(g, mesh, w);
  J ch = j_get(n, "children"), v;
  for(int i = 0; (v = j_at(ch, i)) && nt < MT; i++) glb_node(g, atoi(v), w, depth+1);
}
static int load_glb(const char *path){
  FILE *f = fopen(path, "rb"); if(!f) return -1;
  fseek(f, 0, SEEK_END); const long size = ftell(f); rewind(f);
  uint8_t *d = size >= 28 && size <= 12*1024*1024 ? malloc(size) : NULL;
  const int got = d && fread(d, 1, size, f) == (size_t)size; fclose(f);
  uint32_t jl = 0, bl = 0; char *js = NULL; int ret = -1;
  if(got && !memcmp(d, "glTF", 4)) memcpy(&jl, d+12, 4);
  if(jl && (uint64_t)jl + 28 <= (uint64_t)size){
    memcpy(&bl, d+20+jl, 4);
    if((uint64_t)jl + 28 + bl <= (uint64_t)size && (js = malloc(jl+1))){
      memcpy(js, d+20, jl); js[jl] = 0; nr = nt = 0; def_mat();
      Glb g = { js, d+28+jl, bl, 0, nmat };
      J mats = j_get(js, "materials"), m;
      for(int i = 0; (m = j_at(mats, i)) && nmat < NMAT; i++){
        J col = j_get(j_get(m, "pbrMetallicRoughness"), "baseColorFactor");
        for(int k = 0; k < 3; k++){ const float c = j_num(j_at(col, k), 0.8); Kd[nmat][k] = powf(c < 0 ? 0 : c > 1 ? 1 : c, 1/2.2f); }
        mname[nmat][0] = 0; nmat++;
      }
      const float id[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
      J sc = j_at(j_get(js, "scenes"), (int)j_num(j_get(js, "scene"), 0)), roots = j_get(sc, "nodes"), v;
      for(int i = 0; (v = j_at(roots, i)); i++) glb_node(&g, atoi(v), id, 0);
      ret = model_done(path, g.cut_);
    }
  }
  free(js); free(d); return ret;
}
