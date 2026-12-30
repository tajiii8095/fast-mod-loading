// Fast Mod Loading - plugin for Euro Truck Simulator 2 (64-bit)
//
// A Workshop mod that is an unpacked folder makes the game (1) switch off its fast file index for
// ALL mods and (2) ask Windows about every such folder each time it looks for any file.
// The plugin keeps a list of the files in those folders. When the game asks for a file that a folder
// does not have, the answer "not here" is given from the list instead of from the disk.
// Files that exist are always handled by the original game code. No game or mod file is changed.
#include <windows.h>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>
#include "scssdk_telemetry.h"
#include "signatures.h"

#define VERSION "0.1"

namespace {

// ---------- log ----------
scs_log_t g_log = nullptr;                       // only to be used on the game's thread, in SDK calls
void say(const char *fmt, ...) {
    char b[512]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    if (g_log) g_log(SCS_LOG_TYPE_message, b);
}

// ---------- game structures ----------
struct GameString { const char *text; };         // the text pointer is the first member
constexpr size_t DEVICE_ROOT = 0x10;             // const char*: folder of the device (checked by SIG_JOIN)
using DtorFn = void *(*)(void *, unsigned);
using OpenFn = void *(*)(void *, const GameString *, int);
using StatFn = bool (*)(void *, const GameString *, void *);
using MetaFn = bool (*)(void *, void *, const GameString *);
using ReadFn = void *(*)(void *, void *, int, const GameString *, const void *);
using ListFn = void **(*)(void *, void **, const GameString *);
DtorFn o_dtor; OpenFn o_open; StatFn o_stat; MetaFn o_meta; ReadFn o_read; ListFn o_list;

// ---------- list of files of one folder ----------
struct Folder {
    const void *device = nullptr;
    std::string root;
    bool usable = false;                         // false: everything goes to the original code
    std::unordered_set<uint64_t> names;          // hashes of files and directories
};
constexpr uint64_t H0 = 1469598103934665603ull, HP = 1099511628211ull;

// Hash of a path without case, repeated or outer slashes. false: a path we do not judge ourselves.
bool hash_path(const char *s, uint64_t &out) {
    uint64_t h = H0; bool any = false, slash = false; char last = '/';
    for (; *s; ++s) {
        unsigned char c = static_cast<unsigned char>(*s);
        if (c == '\\') c = '/';
        if (c == '/') { if (last == '.' || last == ' ') return false; slash = true; last = '/'; continue; }
        if (c < 0x20 || c >= 0x7f || strchr("~:*?\"<>|", c)) return false;
        if (slash && any) h = (h ^ '/') * HP;
        slash = false; any = true;
        if (c >= 'A' && c <= 'Z') c += 32;
        h = (h ^ c) * HP; last = static_cast<char>(c);
    }
    if (last == '.' || last == ' ') return false;
    out = h; return true;
}

bool scan(const std::wstring &dir, const std::string &rel, Folder &f, int depth) {
    if (depth > 40) return false;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr,
                                FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    do {
        if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..")) continue;
        std::string name;
        for (const wchar_t *p = d.cFileName; *p; ++p) { if (*p >= 0x7f) { ok = false; break; } name += static_cast<char>(*p); }
        uint64_t k;
        const std::string path = rel.empty() ? name : rel + "/" + name;
        if (!ok || !hash_path(path.c_str(), k)) { ok = false; break; }
        f.names.insert(k);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { ok = false; break; }
            if (!scan(dir + L"\\" + d.cFileName, path, f, depth + 1)) { ok = false; break; }
        }
    } while (FindNextFileW(h, &d));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES) ok = false;
    FindClose(h);
    return ok;
}

// Only folders of mods. The game's own Documents folder also uses this class and must stay live.
bool is_mod_folder(const char *root) {
    std::string s(root);
    for (char &c : s) { if (c == '\\') c = '/'; else if (c >= 'A' && c <= 'Z') c += 32; }
    return s.find("/workshop/content/") != std::string::npos || s.find("/mod/") != std::string::npos;
}

// ---------- known folders ----------
SRWLOCK g_lock = SRWLOCK_INIT;
std::vector<std::shared_ptr<Folder>> g_folders;
std::atomic<uint64_t> g_skipped{0}, g_passed{0};
std::atomic<unsigned> g_ready{0}, g_not_used{0}, g_scan_us{0};

const char *root_of(const void *dev) {
    return *reinterpret_cast<const char *const *>(static_cast<const char *>(dev) + DEVICE_ROOT);
}
std::shared_ptr<Folder> find_locked(const void *dev, const char *root) {
    for (auto &f : g_folders) if (f->device == dev && f->root == root) return f;
    return nullptr;
}
std::shared_ptr<Folder> folder_of(const void *dev) {
    const char *root = root_of(dev);
    if (!root || !*root) return nullptr;
    AcquireSRWLockShared(&g_lock);
    auto f = find_locked(dev, root);
    ReleaseSRWLockShared(&g_lock);
    if (f) return f;
    AcquireSRWLockExclusive(&g_lock);
    f = find_locked(dev, root);
    if (!f) {
        LARGE_INTEGER a, b, q; QueryPerformanceCounter(&a);
        f = std::make_shared<Folder>();
        f->device = dev; f->root = root;
        if (is_mod_folder(root)) {
            const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, root, -1, nullptr, 0);
            if (n > 1) {
                std::wstring w(n, L'\0'); MultiByteToWideChar(CP_UTF8, 0, root, -1, w.data(), n); w.resize(n - 1);
                while (!w.empty() && (w.back() == L'/' || w.back() == L'\\')) w.pop_back();
                f->usable = scan(w, "", *f, 0);
            }
            if (f->usable) ++g_ready; else { ++g_not_used; f->names.clear(); }
        }
        for (size_t i = 0; i < g_folders.size();)              // an old device at the same address
            if (g_folders[i]->device == dev) g_folders.erase(g_folders.begin() + i); else ++i;
        g_folders.push_back(f);
        QueryPerformanceCounter(&b); QueryPerformanceFrequency(&q);
        g_scan_us += static_cast<unsigned>((b.QuadPart - a.QuadPart) * 1000000 / q.QuadPart);
    }
    ReleaseSRWLockExclusive(&g_lock);
    return f;
}
void forget(const void *dev) {
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < g_folders.size();)
        if (g_folders[i]->device == dev) g_folders.erase(g_folders.begin() + i); else ++i;
    ReleaseSRWLockExclusive(&g_lock);
}
// true only when it is certain that the folder has neither a file nor a directory of this name
bool surely_missing(const void *dev, const GameString *path) {
    if (!path || !path->text) return false;
    uint64_t k;
    if (!hash_path(path->text, k) || k == H0) return false;
    const auto f = folder_of(dev);
    if (!f || !f->usable) return false;
    if (f->names.count(k)) { ++g_passed; return false; }
    ++g_skipped; return true;
}

// ---------- replaced functions of the folder device ----------
void *h_dtor(void *dev, unsigned flags) { forget(dev); return o_dtor(dev, flags); }
void *h_open(void *dev, const GameString *path, int mode) {
    if (mode == 0) { if (surely_missing(dev, path)) return nullptr; }
    else if (const auto f = folder_of(dev)) f->usable = false;  // something is written there: stop judging
    return o_open(dev, path, mode);
}
bool h_stat(void *dev, const GameString *path, void *out) { return surely_missing(dev, path) ? false : o_stat(dev, path, out); }
bool h_meta(void *dev, void *out, const GameString *path) { return surely_missing(dev, path) ? false : o_meta(dev, out, path); }
void *h_read(void *dev, void *a, int b, const GameString *path, const void *c) {
    return surely_missing(dev, path) ? nullptr : o_read(dev, a, b, path, c);
}
void **h_list(void *dev, void **out, const GameString *path) {
    if (surely_missing(dev, path)) { *out = nullptr; return out; }
    return o_list(dev, out, path);
}

// ---------- finding the class in the game ----------
struct Range { const uint8_t *begin, *end; bool has(const void *p, size_t n) const {
    const auto *q = static_cast<const uint8_t *>(p); return q >= begin && q < end && static_cast<size_t>(end - q) >= n; } };
bool matches(const Range &text, const void *p, const char *sig) {
    const size_t n = (strlen(sig) + 1) / 3;
    if (!text.has(p, n)) return false;
    const auto *b = static_cast<const uint8_t *>(p);
    auto hex = [](char c) { return c <= '9' ? c - '0' : c - 'A' + 10; };
    for (size_t i = 0; i < n; ++i, sig += 3) if (*sig != '?' && b[i] != (hex(sig[0]) << 4 | hex(sig[1]))) return false;
    return true;
}
void **find_class(HMODULE module) {
    auto *base = reinterpret_cast<uint8_t *>(module);
    auto *nt = reinterpret_cast<IMAGE_NT_HEADERS *>(base + reinterpret_cast<IMAGE_DOS_HEADER *>(base)->e_lfanew);
    Range text{}, data{};
    auto *s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++s) {
        const Range r{base + s->VirtualAddress, base + s->VirtualAddress + s->Misc.VirtualSize};
        if (!memcmp(s->Name, ".text\0", 6)) text = r;
        if (!memcmp(s->Name, ".rdata\0", 7)) data = r;
    }
    if (!text.begin || !data.begin) return nullptr;
    void **found = nullptr;
    for (const uint8_t *p = data.begin; p + 0x90 <= data.end; p += 8) {
        void **v = reinterpret_cast<void **>(const_cast<uint8_t *>(p));
        if (!matches(text, v[3], SIG_STAT) || !matches(text, v[0], SIG_DTOR) || !matches(text, v[1], SIG_OPEN) ||
            !matches(text, v[6], SIG_META) || !matches(text, v[9], SIG_READ) || !matches(text, v[16], SIG_LIST)) continue;
        const auto *call = static_cast<const uint8_t *>(v[3]) + 0x46;          // call to "join root and path"
        int32_t rel; memcpy(&rel, call + 1, 4);
        if (*call != 0xE8 || !matches(text, call + 5 + rel, SIG_JOIN)) return nullptr;
        if (found) return nullptr;                                             // not unique: do nothing
        found = v;
    }
    return found;
}

void **g_class = nullptr;
void put(int slot, void *fn) { InterlockedExchangePointer(&g_class[slot], fn); }
bool writable(bool on) {
    static DWORD old = 0; DWORD t;
    return on ? VirtualProtect(g_class, 17 * 8, PAGE_READWRITE, &old) : VirtualProtect(g_class, 17 * 8, old, &t);
}
bool install(HMODULE module) {
    g_class = find_class(module);
    if (!g_class || !writable(true)) { g_class = nullptr; return false; }
    o_dtor = reinterpret_cast<DtorFn>(g_class[0]);  o_open = reinterpret_cast<OpenFn>(g_class[1]);
    o_stat = reinterpret_cast<StatFn>(g_class[3]);  o_meta = reinterpret_cast<MetaFn>(g_class[6]);
    o_read = reinterpret_cast<ReadFn>(g_class[9]);  o_list = reinterpret_cast<ListFn>(g_class[16]);
    put(0, reinterpret_cast<void *>(h_dtor)); put(1, reinterpret_cast<void *>(h_open));
    put(3, reinterpret_cast<void *>(h_stat)); put(6, reinterpret_cast<void *>(h_meta));
    put(9, reinterpret_cast<void *>(h_read)); put(16, reinterpret_cast<void *>(h_list));
    writable(false);
    return true;
}
void uninstall() {
    if (!g_class || !writable(true)) return;
    put(0, reinterpret_cast<void *>(o_dtor)); put(1, reinterpret_cast<void *>(o_open));
    put(3, reinterpret_cast<void *>(o_stat)); put(6, reinterpret_cast<void *>(o_meta));
    put(9, reinterpret_cast<void *>(o_read)); put(16, reinterpret_cast<void *>(o_list));
    writable(false);
    g_class = nullptr;
    Sleep(50);                                                                 // let running calls finish
}

SCSAPI_VOID on_started(const scs_event_t, const void *const, const scs_context_t) {
    static uint64_t last = 0;
    const uint64_t n = g_skipped;
    if (n - last < 1000) return;
    last = n;
    say("[fastload] unpacked mods %u (not used %u), disk questions saved %llu, passed on %llu, folders read in %u ms",
        g_ready.load(), g_not_used.load(), static_cast<unsigned long long>(n),
        static_cast<unsigned long long>(g_passed.load()), g_scan_us.load() / 1000);
}

} // namespace

SCSAPI_RESULT scs_telemetry_init(const scs_u32_t version, const scs_telemetry_init_params_t *const params) {
    if (version != SCS_TELEMETRY_VERSION_1_01 && version != SCS_TELEMETRY_VERSION_1_00) return SCS_RESULT_unsupported;
    const auto *p = static_cast<const scs_telemetry_init_params_v101_t *>(params);
    g_log = p->common.log;
    if (GetModuleHandleA("core_ets2mp.dll") || GetModuleHandleA("core_atsmp.dll")) {
        say("[fastload] TruckersMP found, the plugin stays off");
        return SCS_RESULT_ok;
    }
    if (!g_class) {
        if (install(GetModuleHandleA(nullptr)))
            say("[fastload] Fast Mod Loading " VERSION " is on");
        else
            say("[fastload] Fast Mod Loading " VERSION " does not know this game version and stays off");
    }
    p->register_for_event(SCS_TELEMETRY_EVENT_started, on_started, nullptr);
    return SCS_RESULT_ok;
}
SCSAPI_VOID scs_telemetry_shutdown(void) { g_log = nullptr; }

#ifdef FASTLOAD_TEST
extern "C" __declspec(dllexport) void **test_install(HMODULE m) { return install(m) ? g_class : nullptr; }
extern "C" __declspec(dllexport) uint64_t test_skipped() { return g_skipped; }
extern "C" __declspec(dllexport) uint64_t test_ready() { return g_ready; }
#endif

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_DETACH && !reserved) uninstall();
    return TRUE;
}
