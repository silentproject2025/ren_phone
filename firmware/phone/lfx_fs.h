#pragma once
// ============================================================
//  lfx_fs.h -- folder di Luckfox tampil sebagai fs::FS (pengganti SD_MMC di Accretion v3)
//  Butuh dari pemanggil: lfxCli (fs_client_t), lfxLock(), lfxUnlock().
// ============================================================
#include <FS.h>
#include <FSImpl.h>
#include <memory>
#include "splfs_client.h"

// SAFEWRITE_V1: batas tunggu balasan. Rename melakukan fsync di Luckfox, bisa beberapa detik untuk file besar.
static uint32_t lfxWaitMs = 1000;

// Satu RPC di bawah kunci. Data balasan disalin ke out (maks cap) sebelum kunci dilepas.
static int lfxOp(uint8_t op, const char* path, uint32_t off, uint32_t arg, const void* data, uint16_t dlen,
                 uint32_t* roff = nullptr, uint32_t* rarg = nullptr,
                 uint8_t* out = nullptr, size_t cap = 0, uint16_t* outLen = nullptr) {
  fs_msg_t q, r; memset(&q, 0, sizeof q); memset(&r, 0, sizeof r);
  q.op = op; q.off = off; q.arg = arg;
  size_t pl = path ? strlen(path) : 0;
  if (pl > FS_PATHMAX) return FS_EBADPATH;
  q.path = (const uint8_t*)path; q.plen = (uint16_t)pl;
  q.data = (const uint8_t*)data; q.dlen = dlen;
  if (!lfxLockMs(300)) return FS_ELINK;   // DOOM_LFX_TOUCHFIX_V1: jangan menunggu selamanya
  lfxWaitMs = op == FS_RENAME ? 10000 : 1000;
  int s = fs_call(&lfxCli, &q, &r);
  lfxWaitMs = 1000;
  if (s == FS_OK) {
    if (roff) *roff = r.off;
    if (rarg) *rarg = r.arg;
    if (out) { size_t n = r.dlen < cap ? r.dlen : cap; memcpy(out, r.data, n); if (outLen) *outLen = (uint16_t)n; }
  }
  lfxUnlock();
  return s;
}

static inline void* lfxAlloc(size_t n) {
#ifdef ARDUINO
  return ps_malloc(n);
#else
  return malloc(n);
#endif
}

// SAFEWRITE_V1: file penting ditulis ke "<nama>.~w" dulu, baru menggantikan aslinya saat close().
static inline bool lfxAtomic(const char* p) {
  static const char* const L[] = { "/notepad.txt", "/gemini_key.txt", "/ai_memory.txt",
                                   "/inferno_run.dat", "/unsplash_key.txt", "/wake_tpl.bin" };
  for (const char* x : L) if (!strcmp(p, x)) return true;
  return false;
}

class LfxFileImpl : public fs::FileImpl {
  String _path; bool _dir, _writable, _append, _open = true;
  uint32_t _pos = 0, _size;
  uint8_t *_rb = nullptr, *_wb = nullptr, *_ls = nullptr;
  uint32_t _rOff = 0, _wOff = 0, _lsLen = 0, _lsPos = 0;
  uint16_t _rLen = 0, _wLen = 0;
  bool _listed = false, _werr = false;
  String _tmp;   // SAFEWRITE_V1: tidak kosong = sedang menulis ke file sementara
  const char* io() const { return _tmp.length() ? _tmp.c_str() : _path.c_str(); }

  bool flushW() {
    if (!_wLen) return true;
    int s = lfxOp(FS_WRITE, io(), _wOff, 0, _wb, _wLen);
    _wLen = 0;
    if (s != FS_OK) _werr = true;
    return s == FS_OK;
  }
  void loadList() {
    if (_listed) return;
    _listed = true; _lsLen = 0; _lsPos = 0;
    uint8_t* page = (uint8_t*)lfxAlloc(FS_CHUNK);
    if (!page) return;
    uint32_t idx = 0;
    while (idx != FS_END) {
      uint32_t next = FS_END; uint16_t n = 0;
      if (lfxOp(FS_LIST, _path.c_str(), idx, 0, nullptr, 0, nullptr, &next, page, FS_CHUNK, &n) != FS_OK || !n) break;
      uint8_t* p = (uint8_t*)lfxAlloc(_lsLen + n);
      if (!p) break;
      if (_lsLen) memcpy(p, _ls, _lsLen);
      memcpy(p + _lsLen, page, n);
      free(_ls); _ls = p; _lsLen += n; idx = next;
    }
    free(page);
  }
  bool nextEntry(String& full, bool& isDir, uint32_t& size) {
    loadList();
    if (_lsPos + 6 > _lsLen) return false;
    const uint8_t* e = _ls + _lsPos;
    uint8_t n = e[5];
    if (_lsPos + 6 + n > _lsLen) return false;
    char name[256]; memcpy(name, e + 6, n); name[n] = 0;
    full = _path;
    if (!full.endsWith("/")) full += "/";
    full += name;
    isDir = e[0] != 0; size = sl_get32(e + 1);
    _lsPos += 6 + n;
    return true;
  }

public:
  LfxFileImpl(const String& path, bool dir, uint32_t size, bool writable, bool append)
    : _path(path), _dir(dir), _writable(writable), _append(append), _size(size) {}
  ~LfxFileImpl() override { close(); }
  void useTmp(const String& t) { _tmp = t; }

  size_t write(const uint8_t* buf, size_t len) override {
    if (!_open || !_writable || _dir) return 0;
    if (!_wb && !(_wb = (uint8_t*)lfxAlloc(FS_CHUNK))) return 0;
    if (_append) _pos = _size;
    size_t done = 0;
    _rLen = 0;
    while (done < len) {
      if (_wLen && (_pos != _wOff + _wLen || _wLen == FS_CHUNK) && !flushW()) return 0;
      if (!_wLen) _wOff = _pos;
      size_t n = len - done, room = FS_CHUNK - _wLen;
      if (n > room) n = room;
      memcpy(_wb + _wLen, buf + done, n);
      _wLen += n; _pos += n; done += n;
      if (_pos > _size) _size = _pos;
    }
    return done;
  }
  size_t read(uint8_t* buf, size_t len) override {
    if (!_open || _dir || !flushW()) return 0;
    if (!_rb && !(_rb = (uint8_t*)lfxAlloc(FS_CHUNK))) return 0;
    size_t done = 0;
    while (done < len && _pos < _size) {
      if (!_rLen || _pos < _rOff || _pos >= _rOff + _rLen) {
        uint16_t n = 0;
        _rOff = _pos; _rLen = 0;
        if (lfxOp(FS_READ, io(), _pos, FS_CHUNK, nullptr, 0, nullptr, nullptr, _rb, FS_CHUNK, &n) != FS_OK || !n) break;
        _rLen = n;
      }
      size_t n = _rOff + _rLen - _pos;
      if (n > len - done) n = len - done;
      memcpy(buf + done, _rb + (_pos - _rOff), n);
      done += n; _pos += n;
    }
    return done;
  }
  void flush() override { if (_open) flushW(); }
  bool seek(uint32_t pos, SeekMode mode) override {
    if (!_open || _dir) return false;
    int64_t t = mode == SeekSet ? (int64_t)pos : (mode == SeekCur ? (int64_t)_pos + (int32_t)pos : (int64_t)_size + (int32_t)pos);
    if (t < 0 || t > (int64_t)_size || !flushW()) return false;
    _pos = (uint32_t)t;
    return true;
  }
  size_t position() const override { return _pos; }
  size_t size() const override { return _size; }
  bool setBufferSize(size_t) override { return true; }
  void close() override {
    if (!_open) return;
    flushW();
    if (_tmp.length()) {   // SAFEWRITE_V1: ada tulisan gagal -> file lama dibiarkan utuh
      if (_werr) lfxOp(FS_REMOVE, _tmp.c_str(), 0, 0, nullptr, 0);
      else lfxOp(FS_RENAME, _tmp.c_str(), 0, 0, _path.c_str(), (uint16_t)_path.length());
    }
    _open = false;
    free(_rb); free(_wb); free(_ls); _rb = _wb = _ls = nullptr;
  }
  time_t getLastWrite() override { return 0; }
  const char* path() const override { return _path.c_str(); }
  const char* name() const override {
    const char* s = strrchr(_path.c_str(), '/');
    return s ? s + 1 : _path.c_str();
  }
  boolean isDirectory() override { return _dir; }
  fs::FileImplPtr openNextFile(const char* mode) override {
    String full; bool d; uint32_t sz;
    if (!_open || !_dir || !nextEntry(full, d, sz)) return fs::FileImplPtr();
    bool w = mode && (mode[0] != 'r' || mode[1] == '+');
    return std::make_shared<LfxFileImpl>(full, d, sz, w && !d, false);
  }
  boolean seekDir(long position) override {
    if (!_dir || position < 0) return false;
    loadList(); _lsPos = (uint32_t)position;
    return true;
  }
  String getNextFileName() override { bool d; return getNextFileName(&d); }
  String getNextFileName(bool* isDir) override {
    String full; bool d = false; uint32_t sz;
    if (!_open || !_dir || !nextEntry(full, d, sz)) return String();
    if (isDir) *isDir = d;
    return full;
  }
  void rewindDirectory() override { _listed = false; _lsPos = 0; free(_ls); _ls = nullptr; _lsLen = 0; }
  operator bool() override { return _open; }
};

class LfxFSImpl : public fs::FSImpl {
public:
  fs::FileImplPtr open(const char* path, const char* mode, const bool create) override {
    if (!path || path[0] != '/' || !mode) return fs::FileImplPtr();
    uint32_t isDir = 0, size = 0;
    int s = lfxOp(FS_STAT, path, 0, 0, nullptr, 0, &isDir, &size);
    if (s != FS_OK && s != FS_ENOENT) return fs::FileImplPtr();
    bool exists_ = s == FS_OK, writable = mode[0] != 'r' || mode[1] == '+';
    if (exists_ && isDir) {
      if (writable) return fs::FileImplPtr();
      return std::make_shared<LfxFileImpl>(String(path), true, 0, false, false);
    }
    if (mode[0] == 'r' && !exists_) return fs::FileImplPtr();
    String tmp;   // SAFEWRITE_V1
    if (mode[0] == 'w' && mode[1] != '+' && lfxAtomic(path)) { tmp = path; tmp += ".~w"; }
    if (mode[0] == 'w' || (mode[0] == 'a' && !exists_)) {
      if (create) {                                  // buat folder induk bila diminta
        String p(path);
        for (int i = p.indexOf('/', 1); i > 0; i = p.indexOf('/', i + 1)) mkdir(p.substring(0, i).c_str());
      }
      if (lfxOp(FS_WRITE, tmp.length() ? tmp.c_str() : path, 0, mode[0] == 'w' ? 1 : 0, nullptr, 0) != FS_OK) return fs::FileImplPtr();
      if (mode[0] == 'w') size = 0;
    }
    auto h = std::make_shared<LfxFileImpl>(String(path), false, size, writable, mode[0] == 'a');
    if (tmp.length()) h->useTmp(tmp);
    return h;
  }
  bool exists(const char* p) override { return lfxOp(FS_STAT, p, 0, 0, nullptr, 0) == FS_OK; }
  bool rename(const char* a, const char* b) override {
    size_t n = strlen(b);
    return n <= FS_PATHMAX && lfxOp(FS_RENAME, a, 0, 0, b, (uint16_t)n) == FS_OK;
  }
  bool remove(const char* p) override { return lfxOp(FS_REMOVE, p, 0, 0, nullptr, 0) == FS_OK; }
  bool mkdir(const char* p) override { return lfxOp(FS_MKDIR, p, 0, 0, nullptr, 0) == FS_OK; }
  bool rmdir(const char* p) override { return remove(p); }
};
