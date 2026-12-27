#include "pak_mount.h"
#include "combo_log.h"
#include "bake_core.h"

#include <Windows.h>
#include <Psapi.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace pak_mount {
  namespace {
    // UE 4.25 layouts (from UEModManager): a bound raw delegate is {vtable, object, method}; the object here is the
    // pak file manager, {vtable, lower level, TArray<{order, FPakFile*}>}; an FPakFile has its file name at +8.
    struct FStr { const wchar_t* data; int32_t num, max; };
    struct PakEntry { uint32_t order; const uint8_t* file; };
    struct PakManager { void* vtable; void* lower; PakEntry* data; int32_t num, max; };
    struct Delegate { void* vtable; PakManager* pak; void* fn; };

    std::filesystem::path g_dir;
    Delegate* g_mount = nullptr;
    Delegate* g_unmount = nullptr;
    bool g_found = false;

    uintptr_t g_lo = 0, g_hi = 0;  // (the game's image)
    std::vector<std::pair<uintptr_t, uintptr_t>> g_code;

    bool readable(const void* p, size_t n) {
      if (!p) return false;
      const uint8_t* at = static_cast<const uint8_t*>(p);
      const uint8_t* const end = at + n;
      do {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(at, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return false;
        if ((mbi.Protect & 0xFF) == PAGE_NOACCESS || (mbi.Protect & PAGE_GUARD)) return false;
        at = static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
      } while (at < end);
      return true;
    }
    bool inCode(const void* p) {
      const auto a = reinterpret_cast<uintptr_t>(p);
      for (const auto& [lo, hi] : g_code) if (a >= lo && a < hi) return true;
      return false;
    }
    bool inImage(const void* p) { const auto a = reinterpret_cast<uintptr_t>(p); return a >= g_lo && a < g_hi; }

    void image() {
      HMODULE m = GetModuleHandleA("GGST-Win64-Shipping.exe");
      if (!m) m = GetModuleHandleA(nullptr);
      MODULEINFO info{};
      GetModuleInformation(GetCurrentProcess(), m, &info, sizeof(info));
      g_lo = reinterpret_cast<uintptr_t>(info.lpBaseOfDll);
      g_hi = g_lo + info.SizeOfImage;
      const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(g_lo + reinterpret_cast<const IMAGE_DOS_HEADER*>(g_lo)->e_lfanew);
      const auto* sec = IMAGE_FIRST_SECTION(nt);
      for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++)
        if (sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)
          g_code.emplace_back(g_lo + sec->VirtualAddress, g_lo + sec->VirtualAddress + sec->Misc.VirtualSize);
    }

    // 40 56 48 83 EC 30 48 89 5C 24 ?? 48 8D 05 ?? ?? ?? ?? 48 89 7C 24 (every match in the code sections)
    std::vector<const uint8_t*> matches() {
      static const int sig[] = {0x40, 0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x89, 0x5C, 0x24, -1, 0x48, 0x8D, 0x05,
                                -1, -1, -1, -1, 0x48, 0x89, 0x7C, 0x24};
      constexpr size_t n = sizeof(sig) / sizeof(sig[0]);
      std::vector<const uint8_t*> out;
      for (const auto& [lo, hi] : g_code) {
        if (hi - lo < n || !readable(reinterpret_cast<void*>(lo), hi - lo)) continue;
        for (auto p = reinterpret_cast<const uint8_t*>(lo); p + n <= reinterpret_cast<const uint8_t*>(hi); p++) {
          if (p[0] != 0x40 || p[1] != 0x56) continue;
          size_t k = 2;
          while (k < n && (sig[k] < 0 || p[k] == sig[k])) k++;
          if (k == n) out.push_back(p);
        }
      }
      return out;
    }

    std::string narrow(const wchar_t* w, int n) {
      std::string s;
      for (int i = 0; i < n && w[i]; i++) s += (w[i] < 128) ? static_cast<char>(w[i]) : '?';
      return s;
    }
    std::string hex(const void* p) { char b[32]; snprintf(b, sizeof b, "%p", p); return b; }
    std::string rel(const void* p) {
      char b[32];
      snprintf(b, sizeof b, "exe+0x%llX", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(p) - g_lo));
      return inImage(p) ? std::string(b) : hex(p);
    }

    // The mounted paks, or empty if the manager doesn't look like one
    std::vector<std::pair<uint32_t, std::string>> paks(const PakManager* m) {
      std::vector<std::pair<uint32_t, std::string>> out;
      if (!readable(m, sizeof(PakManager)) || m->num <= 0 || m->num > 4096 || m->max < m->num) return out;
      if (!readable(m->data, sizeof(PakEntry) * m->num)) return out;
      for (int i = 0; i < m->num; i++) {
        const PakEntry& e = m->data[i];
        if (!readable(e.file, 8 + sizeof(FStr))) return {};
        FStr name;
        std::memcpy(&name, e.file + 8, sizeof name);
        if (name.num <= 0 || name.num > 1024 || !readable(name.data, sizeof(wchar_t) * name.num)) return {};
        out.emplace_back(e.order, narrow(name.data, name.num));
      }
      return out;
    }
  }

  namespace {
  }

  namespace {
    // The pak manager's file functions, by slot. From a dump of its virtual functions: slots
    // 11/12/13 are get/set lower level and the name; then, in UE 4.25's order, 14 exists (true when a pak has it),
    // 15 size, 16 delete, 17 read-only (true when a pak has it), ... 24 open for reading (25 forwards to it).
    constexpr int kExists = 14, kSize = 15, kOpenRead = 24;
    constexpr int kAnchors[3] = {11, 12, 13};
    bool anchorsHold(const PakManager* m) {  // (the three one-liners where they were: mov rax,[rcx+8]; mov [rcx+8],rdx; lea rax,[rip+x])
      const auto* vt = static_cast<void* const*>(m->vtable);
      if (!readable(vt, 8 * 33)) return false;
      const auto* a = static_cast<const uint8_t*>(vt[kAnchors[0]]);
      const auto* b = static_cast<const uint8_t*>(vt[kAnchors[1]]);
      const auto* c = static_cast<const uint8_t*>(vt[kAnchors[2]]);
      if (!readable(a, 5) || !readable(b, 5) || !readable(c, 8)) return false;
      static const uint8_t ga[] = {0x48, 0x8B, 0x41, 0x08, 0xC3}, gb[] = {0x48, 0x89, 0x51, 0x08, 0xC3};
      return std::memcmp(a, ga, 5) == 0 && std::memcmp(b, gb, 5) == 0 && c[0] == 0x48 && c[1] == 0x8D && c[2] == 0x05 && c[7] == 0xC3;
    }
    template <typename Fn> Fn slot(const PakManager* m, int i) { return reinterpret_cast<Fn>(static_cast<void* const*>(m->vtable)[i]); }

    // The file handle's virtual functions (from a dump, in UE 4.25's order): 0 destroy, 1 tell,
    // 2 seek, 3 seek from end (uses 2), 4 read, 5-7 write/flush/truncate (refuse), 8 size
    constexpr int kHDestroy = 0, kHRead = 4, kHSize = 8;
    bool g_reader = false;  // (the file functions checked out on a known file)
  }

  namespace {
    // A directory visitor for slot 32 (IterateDirectory(dir, visitor&): the overload that takes a function builds
    // {vtable, callable} on the stack and calls slot 32 with it). Whether Visit is its 1st or 2nd virtual function,
    // both slots here are the same recording function; the destructor is never called (it's passed by reference).
    constexpr int kIterate = 32;
    struct Visitor { void** vt; std::vector<std::wstring>* out; bool dirs = false; };  // (its own list: no shared state; dirs: folders, not files)
    void visitNothing(void*, unsigned) {}  // (slot 0, the destructor's place: never called, harmless if it were)
    bool visitOne(Visitor* self, const wchar_t* name, bool is_dir) {
      if (self && self->out && name && is_dir == self->dirs) self->out->emplace_back(name);
      return true;
    }
    void* g_visitor_vt[2] = {reinterpret_cast<void*>(&visitNothing), reinterpret_cast<void*>(&visitOne)};
  }

  bool listDirs(const std::wstring& dir, std::vector<std::wstring>& out) {
    out.clear();
    if (!g_reader) return false;
    PakManager* m = g_mount->pak;
    using Iterate = bool (*)(PakManager*, const wchar_t*, Visitor&);
    Visitor v{g_visitor_vt, &out, true};
    return slot<Iterate>(m, kIterate)(m, dir.c_str(), v);
  }
  bool listDir(const std::wstring& dir, std::vector<std::wstring>& files) {
    files.clear();
    if (!g_reader) return false;
    PakManager* m = g_mount->pak;
    using Iterate = bool (*)(PakManager*, const wchar_t*, Visitor&);
    Visitor v{g_visitor_vt, &files, false};
    return slot<Iterate>(m, kIterate)(m, dir.c_str(), v);
  }

  bool readFile(const std::wstring& path, std::vector<uint8_t>& out) {
    out.clear();
    if (!g_reader) return false;
    PakManager* m = g_mount->pak;
    using Open = void* (*)(PakManager*, const wchar_t*, bool);
    void* h = slot<Open>(m, kOpenRead)(m, path.c_str(), false);
    if (!readable(h, 8)) return false;
    const auto* vt = *static_cast<void* const* const*>(h);
    using HSize = int64_t (*)(void*);
    using HRead = bool (*)(void*, uint8_t*, int64_t);
    using HDestroy = void (*)(void*, unsigned);
    const int64_t n = reinterpret_cast<HSize>(vt[kHSize])(h);
    bool ok = n >= 0 && n < (int64_t{1} << 31);
    if (ok) {
      out.resize(static_cast<size_t>(n));
      ok = n == 0 || reinterpret_cast<HRead>(vt[kHRead])(h, out.data(), n);
    }
    reinterpret_cast<HDestroy>(vt[kHDestroy])(h, 1);  // (the scalar deleting destructor: closes and frees it)
    if (!ok) out.clear();
    return ok;
  }

  namespace {
    using OpenFn = void* (*)(PakManager*, const wchar_t*, bool);
    void* guardedOpen(OpenFn fn, PakManager* m, const wchar_t* path) {
      __try { return fn(m, path, false); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    }
    int64_t guardedSize(void* h) {
      __try { return reinterpret_cast<int64_t (*)(void*)>((*static_cast<void* const* const*>(h))[kHSize])(h); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
    }
    bool guardedRead(void* h, uint8_t* to, int64_t n) {
      __try { return reinterpret_cast<bool (*)(void*, uint8_t*, int64_t)>((*static_cast<void* const* const*>(h))[kHRead])(h, to, n); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    void guardedClose(void* h) {
      __try { reinterpret_cast<void (*)(void*, unsigned)>((*static_cast<void* const* const*>(h))[kHDestroy])(h, 1); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    constexpr size_t kManagerCopy = 0x200;
    int g_lock_at = -2;
    bool g_own_failed = false;
    int findLock(const PakManager* m) {
      const auto* b = reinterpret_cast<const uint8_t*>(m);
      for (size_t at = 0x28; at + 0x28 <= kManagerCopy; at += 8) {
        int64_t debug;
        int32_t lock_count, recursion;
        uint64_t owner;
        std::memcpy(&debug, b + at, 8);
        std::memcpy(&lock_count, b + at + 8, 4);
        std::memcpy(&recursion, b + at + 12, 4);
        std::memcpy(&owner, b + at + 16, 8);
        uint64_t spin;
        std::memcpy(&spin, b + at + 32, 8);
        const uint64_t spin_low = spin & 0xFFFFFF;
        if (debug == -1 && lock_count == -1 && recursion == 0 && owner == 0 && spin_low >= 3900 && spin_low <= 4100 && (spin >> 32) == 0) return static_cast<int>(at);
      }
      for (size_t at = 0x28; at + 0x28 <= kManagerCopy; at += 8) {
        int64_t debug;
        int32_t lock_count, recursion;
        uint64_t owner, spin;
        std::memcpy(&debug, b + at, 8);
        std::memcpy(&lock_count, b + at + 8, 4);
        std::memcpy(&recursion, b + at + 12, 4);
        std::memcpy(&owner, b + at + 16, 8);
        std::memcpy(&spin, b + at + 32, 8);
        const uint64_t spins = spin & 0xFFFFFF;
        if ((debug == -1 || debug > 0x10000) && lock_count < 0 && lock_count > -256 && recursion >= 0 && recursion < 64 && owner < 0x1000000 && spins >= 3900 && spins <= 4100 && (spin >> 32) == 0) return static_cast<int>(at);
      }
      return -1;
    }
    bool modPak(const PakEntry& e) {
      FStr name;
      std::memcpy(&name, e.file + 8, sizeof name);
      std::string n = narrow(name.data, name.num);
      for (char& c : n) c = c == '\\' ? '/' : static_cast<char>(tolower(static_cast<unsigned char>(c)));
      return n.find("/~mods/") != std::string::npos || n.find("strivelabs") != std::string::npos;
    }
  }

  static std::string entryName(const PakEntry& e) {
    FStr fs;
    std::memcpy(&fs, e.file + 8, sizeof fs);
    auto s = narrow(fs.data, fs.num);
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
  }

  static bool readSelected(const std::wstring& path, std::vector<uint8_t>& out, const std::string* only) {
    out.clear();
    if (!g_reader) return false;
    PakManager* m = g_mount->pak;
    if (paks(m).empty() || !readable(m, kManagerCopy)) return false;
    std::vector<PakEntry> own;
    for (int i = 0; i < m->num; i++)
      if (only ? entryName(m->data[i]) == *only : !modPak(m->data[i])) own.push_back(m->data[i]);
    if (own.empty() || (only && own.size() != 1)) return false;
    if (static_cast<int>(own.size()) == m->num) return readFile(path, out);
    if (g_lock_at < 0) g_lock_at = findLock(m);
    if (g_lock_at < 0) return false;
    alignas(16) uint8_t copy[kManagerCopy];
    std::memcpy(copy, m, kManagerCopy);
    auto* fake = reinterpret_cast<PakManager*>(copy);
    fake->data = own.data();
    fake->num = fake->max = static_cast<int32_t>(own.size());
    const int32_t free_count = -1, none = 0;
    const uint64_t nobody = 0;
    std::memcpy(copy + g_lock_at + 8, &free_count, 4);
    std::memcpy(copy + g_lock_at + 12, &none, 4);
    std::memcpy(copy + g_lock_at + 16, &nobody, 8);
    if (g_own_failed) return false;
    void* h = guardedOpen(slot<OpenFn>(fake, kOpenRead), fake, path.c_str());
    if (!readable(h, 8)) {
      if (h) {
        g_own_failed = true;
        COMBO_LOG("pak read: opening a file from the game's own paks failed, so reading the game's own copy of a file is off until the game restarts");
      }
      return false;
    }
    const int64_t n = guardedSize(h);
    bool ok = n >= 0 && n < (int64_t{1} << 31);
    if (ok) {
      out.resize(static_cast<size_t>(n));
      ok = n == 0 || guardedRead(h, out.data(), n);
    }
    guardedClose(h);
    if (!ok) {
      out.clear();
      g_own_failed = true;
      COMBO_LOG("pak read: reading a file from the game's own paks failed, so reading the game's own copy of a file is off until the game restarts");
    }
    return ok;
  }

  bool readGameFile(const std::wstring& path, std::vector<uint8_t>& out) {
    return readSelected(path, out, nullptr);
  }

  namespace {
    bool guardedExists(PakManager* m, const wchar_t* path, bool& out) {
      __try { out = slot<bool (*)(PakManager*, const wchar_t*)>(m, kExists)(m, path); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
  }

  int pakCount() {
    if (!g_reader) return 0;
    const PakManager* m = g_mount->pak;
    return readable(m, sizeof(PakManager)) ? m->num : 0;
  }

  static bool winner(const std::wstring& path, std::string& name, bool& mod, const std::vector<std::string>* excluded) {
    name.clear();
    mod = false;
    if (!g_reader || g_own_failed) return false;
    PakManager* m = g_mount->pak;
    if (paks(m).empty() || !readable(m, kManagerCopy)) return false;
    if (g_lock_at < 0) g_lock_at = findLock(m);
    if (g_lock_at < 0) return false;
    std::vector<PakEntry> all(m->data, m->data + m->num);
    std::stable_sort(all.begin(), all.end(), [](const PakEntry& a, const PakEntry& b) { return a.order > b.order; });
    alignas(16) uint8_t copy[kManagerCopy];
    auto ask = [&](PakEntry* list, int n, bool& has) {
      std::memcpy(copy, m, kManagerCopy);
      auto* fake = reinterpret_cast<PakManager*>(copy);
      fake->data = list;
      fake->num = fake->max = n;
      const int32_t free_count = -1, none = 0;
      const uint64_t nobody = 0;
      std::memcpy(copy + g_lock_at + 8, &free_count, 4);
      std::memcpy(copy + g_lock_at + 12, &none, 4);
      std::memcpy(copy + g_lock_at + 16, &nobody, 8);
      return guardedExists(fake, path.c_str(), has);
    };
    bool loose = false;
    if (!ask(all.data(), 0, loose)) return false;
    if (loose) { name = "a loose file on disk"; mod = true; return true; }
    for (PakEntry& e : all) {
      if (excluded && std::find(excluded->begin(), excluded->end(), entryName(e)) != excluded->end()) continue;
      bool has = false;
      if (!ask(&e, 1, has)) return false;
      if (!has) continue;
      name = entryName(e);
      mod = modPak(e);
      return true;
    }
    return false;
  }

  bool winningPak(const std::wstring& path, std::string& name, bool& mod) {
    return winner(path, name, mod, nullptr);
  }

  bool readBelowBake(const std::wstring& base, const std::vector<std::string>& excluded,
                     std::string& source, std::vector<uint8_t>& header, std::vector<uint8_t>& data) {
    header.clear();
    data.clear();
    source.clear();
    // Never combine a new header with another archive's old export data.
    // A '?' means the mounted-file diagnostic name was lossy.
    for (const auto& name : excluded)
      if (name.empty() || name.find('?') != std::string::npos || name == "a loose file on disk") return false;
    std::string a, e;
    bool mod = false;
    if (excluded.empty() || !winner(base + L".uasset", a, mod, &excluded) ||
        !winner(base + L".uexp", e, mod, &excluded) || a.empty() || a != e ||
        a.find('?') != std::string::npos || a == "a loose file on disk") return false;
    std::vector<uint8_t> x, y;
    if (!readSelected(base + L".uasset", x, &a) || !readSelected(base + L".uexp", y, &a)) return false;
    source = a;
    header.swap(x);
    data.swap(y);
    return true;
  }

  namespace {
    // (a check: exists and size on a known file and a made-up one, then reading the known file whole: its size, and
    // a package's tag at its start)
    void readProbe(PakManager* m) {
      if (!anchorsHold(m)) { COMBO_LOG("pak read: the file functions aren't where they were: not used"); return; }
      const wchar_t* known = L"../../../RED/Content/Chara/SOL/Costume01/Material/Color02/SOL_base.uasset";
      const wchar_t* none = L"../../../RED/Content/Chara/SOL/Costume01/Material/Color02/StriveLabs_no_such_file.uasset";
      using Exists = bool (*)(PakManager*, const wchar_t*);
      using Size = int64_t (*)(PakManager*, const wchar_t*);
      const bool e1 = slot<Exists>(m, kExists)(m, known), e0 = slot<Exists>(m, kExists)(m, none);
      const int64_t s1 = slot<Size>(m, kSize)(m, known), s0 = slot<Size>(m, kSize)(m, none);
      // (any size: a skin mod can replace this file, as Unverum's packs do; 848 is the game's own)
      if (!(e1 && !e0 && s1 > 0 && s0 == -1)) {
        COMBO_LOG("pak read: exists " + std::to_string(e1) + "/" + std::to_string(e0) + ", size " + std::to_string(s1) + "/" +
                  std::to_string(s0) + " (expected 1/0 and a size/-1): not used");
        return;
      }
      g_reader = true;
      std::vector<uint8_t> probe;  // and the reader itself: the whole file, starting with a package's tag
      if (!readFile(known, probe) || static_cast<int64_t>(probe.size()) != s1 || probe.size() < 4 ||
          !(probe[0] == 0xC1 && probe[1] == 0x83 && probe[2] == 0x2A && probe[3] == 0x9E)) {
        COMBO_LOG("pak read: reading " + std::to_string(s1) + " bytes gave " + std::to_string(probe.size()) + " without a package tag: not used");
        g_reader = false;
        return;
      }
      if (s1 != 848) COMBO_LOG("pak read: the check file is " + std::to_string(s1) + " bytes (a mod's; the game's is 848): reads fine");
    }
  }

  bool found() { return g_found; }

  namespace {
    void logList() {
      if (!g_found) return;
      for (const auto& [order, name] : paks(g_mount->pak)) COMBO_LOG("pak mount:   mounted (order " + std::to_string(order) + "): " + name);
    }
  }

  namespace {
    std::string fileName(std::string s) {  // (lower case, after the last slash: how the engine's list is compared)
      for (char& c : s) c = c == '\\' ? '/' : static_cast<char>(tolower(static_cast<unsigned char>(c)));
      const auto at = s.find_last_of('/');
      return at == std::string::npos ? s : s.substr(at + 1);
    }
    std::string fileName(const std::wstring& w) {
      std::string s;
      for (wchar_t c : w) s += c < 128 ? static_cast<char>(c) : '?';
      return fileName(s);
    }
    bool usable(const Delegate* d) { return g_found && readable(d, sizeof(Delegate)) && inCode(d->fn); }
  }

  bool mounted(const std::wstring& path) {
    if (!g_found) return false;
    const std::string want = fileName(path);
    for (const auto& [o, name] : paks(g_mount->pak))
      if (fileName(name) == want) return true;
    return false;
  }

  bool mount(const std::wstring& path, int32_t order) {
    if (!usable(g_mount) || mounted(path)) return false;
    // (the delegate takes a const FString&: our own buffer, null included in the count; the engine copies it)
    std::wstring buf = path;
    const FStr s{buf.c_str(), static_cast<int32_t>(buf.size() + 1), static_cast<int32_t>(buf.size() + 1)};
    using Fn = bool (*)(PakManager*, const FStr&, int32_t, void*);
    if (!reinterpret_cast<Fn>(g_mount->fn)(g_mount->pak, s, order, nullptr)) return false;
    if (mounted(path)) return true;  // (success only if it's in the list now)
    COMBO_LOG("pak mount: the mount said yes but the pak isn't in the list");
    return false;
  }

  void probe(const std::filesystem::path& dir) {
    g_dir = dir;
    try {
      const ULONGLONG t0 = GetTickCount64();
      image();
      const auto hits = matches();
      COMBO_LOG("pak mount: " + std::to_string(hits.size()) + " match(es) for the pak manager destructor (scan " +
                std::to_string(GetTickCount64() - t0) + " ms)");
      if (hits.size() != 1) { COMBO_LOG("pak mount: not exactly one match: not used"); return; }  // (a patched exe: re-verify by hand)
      for (const uint8_t* d : hits) {
        COMBO_LOG("pak mount:  match at " + rel(d));
        // distinct mov rcx,[rip+x] targets in the next 3000 bytes, counted from 1 as UEModManager does
        int num = 1;
        const void* last = nullptr;
        Delegate* mount = nullptr;
        Delegate* unmount = nullptr;
        for (const uint8_t* i = d; i < d + 3000 && readable(i, 7); i++) {
          if (i[0] != 0x48 || i[1] != 0x8B || i[2] != 0x0D) continue;
          int32_t rip;
          std::memcpy(&rip, i + 3, 4);
          const void* slot = i + 7 + rip;
          if (slot == last) continue;
          last = slot;
          Delegate* inst = readable(slot, 8) ? *static_cast<Delegate* const*>(slot) : nullptr;
          COMBO_LOG("pak mount:   delegate " + std::to_string(num) + " slot " + rel(slot) + " -> " + hex(inst) +
                    (readable(inst, sizeof(Delegate)) ? " (object " + hex(inst->pak) + ", method " + rel(inst->fn) + ")" : ""));
          if (num == 2) mount = inst;
          if (num == 3) { unmount = inst; break; }
          num++;
        }
        if (!readable(mount, sizeof(Delegate)) || !readable(unmount, sizeof(Delegate))) { COMBO_LOG("pak mount:   delegates not readable"); continue; }
        if (mount->pak != unmount->pak) { COMBO_LOG("pak mount:   the two delegates are bound to different objects"); continue; }
        if (!inCode(mount->fn) || !inCode(unmount->fn) || mount->fn == unmount->fn) { COMBO_LOG("pak mount:   methods aren't distinct game code"); continue; }
        const auto list = paks(mount->pak);
        bool base = false;
        for (const auto& [order, name] : list) {
          COMBO_LOG("pak mount:   mounted (order " + std::to_string(order) + "): " + name);
          if (name.size() >= 29 && name.compare(name.size() - 29, 29, "pakchunk0-WindowsNoEditor.pak") == 0) base = true;
        }
        if (!base) { COMBO_LOG("pak mount:   the game's own pak isn't in the list: not the pak manager"); continue; }
        g_mount = mount;
        g_unmount = unmount;
        g_found = true;
        readProbe(mount->pak);
        COMBO_LOG("pak mount: found (" + std::to_string(list.size()) + " paks mounted)");
        return;
      }
      COMBO_LOG("pak mount: not found");
    } catch (...) {
      COMBO_LOG("pak mount: probe failed");
    }
  }
}
