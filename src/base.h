// Plavno — base utilities
#pragma once
#ifdef __linux__
#include "../plat/win.h"
#include <glib.h>          // declared before the app's own g_log (a FILE*), which is renamed
#define g_log plavno_log
#else
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#undef WINVER
#define WINVER 0x0A00
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <dcomp.h>
#include <shobjidl.h>
#include <roapi.h>
#include <winstring.h>
#include <windows.media.h>
#include <windows.storage.streams.h>
#include <systemmediatransportcontrolsinterop.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <psapi.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <wchar.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int32_t i32; typedef int64_t i64;

#define COUNT(a) ((int)(sizeof(a)/sizeof((a)[0])))
template<class T> static inline T Min(T a, T b) { return a < b ? a : b; }
template<class T> static inline T Max(T a, T b) { return a > b ? a : b; }
template<class T> static inline T Clamp(T x, T a, T b) { return x < a ? a : (x > b ? b : x); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float sat(float x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }
static inline float smooth01(float x) { x = sat(x); return x * x * (3 - 2 * x); }
#define SAFE_RELEASE(p) do { if (p) { (p)->Release(); (p) = 0; } } while (0)
#define PI_F 3.14159265358979f

static double g_qpf_inv;
static inline double now_sec() { LARGE_INTEGER c; QueryPerformanceCounter(&c); return (double)c.QuadPart * g_qpf_inv; }
static void time_init() { LARGE_INTEGER f; QueryPerformanceFrequency(&f); g_qpf_inv = 1.0 / (double)f.QuadPart; }

static FILE* g_log;
static SRWLOCK g_log_lock = SRWLOCK_INIT;
#ifdef __linux__
// Windows printf semantics (long = 32 bit, %ls/%S = UTF-16 text) through the port layer's formatter
static void logf_(const char* fmt, ...) {
    if (!g_log) return;
    wchar_t* w = pl_w(fmt); size_t n = pl_wcslen(w), o = 0;
    wchar_t* f2 = (wchar_t*)malloc((n * 2 + 2) * sizeof(wchar_t));
    for (size_t i = 0; i < n;) {
        wchar_t c = w[i++]; f2[o++] = c;
        if (c != '%') continue;
        if (i < n && w[i] == '%') { f2[o++] = w[i++]; continue; }
        while (i < n && w[i] < 128 && strchr("-+ #0123456789.*", (char)w[i])) f2[o++] = w[i++];
        if (i >= n) break;
        wchar_t cv = w[i];
        if (cv == 's' || cv == 'c') f2[o++] = 'h';                                   // narrow text
        else if (cv == 'S' || cv == 'C') { f2[o++] = 'l'; f2[o++] = cv == 'S' ? 's' : 'c'; i++; } // UTF-16 text
    }
    f2[o] = 0;
    wchar_t buf[2048]; va_list a; va_start(a, fmt); pl_vswprintf(buf, 2048, f2, a); va_end(a);
    char* u = pl_u8(buf);
    AcquireSRWLockExclusive(&g_log_lock);
    fputs(u, g_log); fputc('\n', g_log); fflush(g_log);
    ReleaseSRWLockExclusive(&g_log_lock);
    free(u); free(f2); free(w);
}
#else
static void logf_(const char* fmt, ...) {
    if (!g_log) return;
    AcquireSRWLockExclusive(&g_log_lock);
    va_list a; va_start(a, fmt); vfprintf(g_log, fmt, a); va_end(a);
    fputc('\n', g_log); fflush(g_log);
    ReleaseSRWLockExclusive(&g_log_lock);
}
#endif
#define LOG(...) logf_(__VA_ARGS__)

static void* xmalloc(size_t n) { void* p = malloc(n ? n : 1); if (!p) ExitProcess(3); return p; }
static void* xcalloc(size_t n) { void* p = calloc(1, n ? n : 1); if (!p) ExitProcess(3); return p; }
static void* xrealloc(void* p, size_t n) { p = realloc(p, n ? n : 1); if (!p) ExitProcess(3); return p; }

template<class T> struct Vec {
    T* d; int n, cap;
    void push(const T& v) { if (n == cap) { cap = cap ? cap * 2 : 16; d = (T*)xrealloc(d, (size_t)cap * sizeof(T)); } d[n++] = v; }
    T& operator[](int i) { return d[i]; }
    const T& operator[](int i) const { return d[i]; }
    void clear() { n = 0; }
    void free_() { free(d); d = 0; n = cap = 0; }
    void reserve(int c) { if (c > cap) { cap = c; d = (T*)xrealloc(d, (size_t)cap * sizeof(T)); } }
    void remove(int i) { if (i < 0 || i >= n) return; memmove(d + i, d + i + 1, (size_t)(n - i - 1) * sizeof(T)); n--; }
    void insert(int i, const T& v) { if (i >= n) { push(v); return; } T tmp = v; push(d[n - 1]); memmove(d + i + 1, d + i, (size_t)(n - i - 2) * sizeof(T)); d[i] = tmp; }
    int find(const T& v) const { for (int i = 0; i < n; i++) if (d[i] == v) return i; return -1; }
    void copy_from(const Vec<T>& o) { clear(); reserve(o.n); if (o.n) memcpy(d, o.d, (size_t)o.n * sizeof(T)); n = o.n; }
};

// ---- strings ----
static char* xstrdup(const char* s) { if (!s) return 0; size_t n = strlen(s); char* r = (char*)xmalloc(n + 1); memcpy(r, s, n + 1); return r; }
static char* xstrndup(const char* s, size_t n) { char* r = (char*)xmalloc(n + 1); memcpy(r, s, n); r[n] = 0; return r; }
static wchar_t* xwcsdup(const wchar_t* s) { if (!s) return 0; size_t n = wcslen(s); wchar_t* r = (wchar_t*)xmalloc((n + 1) * 2); memcpy(r, s, (n + 1) * 2); return r; }
static wchar_t* wdup_utf8(const char* s, int n = -1) {
    if (!s) return 0;
    if (n < 0) n = (int)strlen(s);
    int m = n ? MultiByteToWideChar(CP_UTF8, 0, s, n, 0, 0) : 0;
    wchar_t* w = (wchar_t*)xmalloc(((size_t)m + 1) * 2);
    if (m) MultiByteToWideChar(CP_UTF8, 0, s, n, w, m);
    w[m] = 0; return w;
}
static char* utf8_dup_w(const wchar_t* w, int n = -1) {
    if (!w) return 0;
    if (n < 0) n = (int)wcslen(w);
    int m = n ? WideCharToMultiByte(CP_UTF8, 0, w, n, 0, 0, 0, 0) : 0;
    char* s = (char*)xmalloc((size_t)m + 1);
    if (m) WideCharToMultiByte(CP_UTF8, 0, w, n, s, m, 0, 0);
    s[m] = 0; return s;
}
static void wcopy(wchar_t* dst, int cap, const wchar_t* src) { if (cap <= 0) return; int i = 0; if (src) for (; src[i] && i < cap - 1; i++) dst[i] = src[i]; dst[i] = 0; }
static void scopy(char* dst, int cap, const char* src) { if (cap <= 0) return; int i = 0; if (src) for (; src[i] && i < cap - 1; i++) dst[i] = src[i]; dst[i] = 0; }

struct Str {
    char* d; int n, cap;
    void reserve(int c) { if (c + 1 > cap) { cap = Max(c + 1, cap ? cap * 2 : 128); d = (char*)xrealloc(d, cap); } }
    void add(const char* s, int len = -1) { if (!s) return; if (len < 0) len = (int)strlen(s); reserve(n + len); memcpy(d + n, s, len); n += len; d[n] = 0; }
    void addc(char c) { reserve(n + 1); d[n++] = c; d[n] = 0; }
    void addf(const char* fmt, ...) {
        va_list a; va_start(a, fmt); int k = vsnprintf(0, 0, fmt, a); va_end(a);
        reserve(n + k); va_start(a, fmt); vsnprintf(d + n, k + 1, fmt, a); va_end(a); n += k;
    }
    const char* c() { if (!d) { reserve(0); d[0] = 0; } return d; }
    void clear() { n = 0; if (d) d[0] = 0; }
    void free_() { free(d); d = 0; n = cap = 0; }
};
static void url_enc(Str* o, const char* s) {
    static const char* hx = "0123456789ABCDEF";
    for (; s && *s; s++) {
        u8 c = (u8)*s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') o->addc((char)c);
        else { o->addc('%'); o->addc(hx[c >> 4]); o->addc(hx[c & 15]); }
    }
}
static void json_esc(Str* o, const char* s) {
    o->addc('"');
    for (; s && *s; s++) {
        u8 c = (u8)*s;
        if (c == '"' || c == '\\') { o->addc('\\'); o->addc((char)c); }
        else if (c < 0x20) o->addf("\\u%04x", c);
        else o->addc((char)c);
    }
    o->addc('"');
}

static u64 fnv64(const void* p, size_t n, u64 h = 1469598103934665603ULL) { const u8* b = (const u8*)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ULL; } return h; }
static u64 fnv64s(const char* s, u64 h = 1469598103934665603ULL) { return fnv64(s, s ? strlen(s) : 0, h); }
static u64 fnv64w(const wchar_t* s, u64 h = 1469598103934665603ULL) { return fnv64(s, s ? wcslen(s) * 2 : 0, h); }
static inline u64 hmix(u64 a, u64 b) { a ^= b + 0x9e3779b97f4a7c15ULL + (a << 6) + (a >> 2); return a * 0xff51afd7ed558ccdULL; }

// string -> pointer map
struct SMap {
    struct E { u64 h; char* k; void* v; };
    E* e; int cap, n;
    void* get(const char* k) {
        if (!cap || !k) return 0; u64 h = fnv64s(k) | 1;
        for (int i = (int)(h & (cap - 1));; i = (i + 1) & (cap - 1)) { if (!e[i].h) return 0; if (e[i].h == h && !strcmp(e[i].k, k)) return e[i].v; }
    }
    void put(const char* k, void* v) {
        if ((n + 1) * 2 > cap) {
            int oc = cap; E* oe = e; cap = cap ? cap * 2 : 256; e = (E*)xcalloc(sizeof(E) * cap); n = 0;
            for (int i = 0; i < oc; i++) if (oe[i].h) ins(oe[i].h, oe[i].k, oe[i].v);
            free(oe);
        }
        u64 h = fnv64s(k) | 1;
        for (int i = (int)(h & (cap - 1));; i = (i + 1) & (cap - 1)) {
            if (!e[i].h) { e[i].h = h; e[i].k = xstrdup(k); e[i].v = v; n++; return; }
            if (e[i].h == h && !strcmp(e[i].k, k)) { e[i].v = v; return; }
        }
    }
    void ins(u64 h, char* k, void* v) { for (int i = (int)(h & (cap - 1));; i = (i + 1) & (cap - 1)) if (!e[i].h) { e[i].h = h; e[i].k = k; e[i].v = v; n++; return; } }
};

// ---- small helpers ----
static void fmt_time(wchar_t* out, int cap, double sec) {
    if (sec < 0 || sec != sec) sec = 0;
    int s = (int)(sec + 0.0001); int h = s / 3600, m = (s / 60) % 60; s %= 60;
    if (h) swprintf(out, cap, L"%d:%02d:%02d", h, m, s); else swprintf(out, cap, L"%d:%02d", m, s);
}
static const wchar_t* plural_ru(int n, const wchar_t* one, const wchar_t* few, const wchar_t* many) {
    int a = n % 100; if (a >= 11 && a <= 14) return many; a = n % 10;
    if (a == 1) return one; if (a >= 2 && a <= 4) return few; return many;
}
static void iso_now(char* out, int cap) {
    SYSTEMTIME st; GetSystemTime(&st);
    snprintf(out, cap, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
}
static i64 unix_now() { FILETIME ft; GetSystemTimeAsFileTime(&ft); u64 t = ((u64)ft.dwHighDateTime << 32) | ft.dwLowDateTime; return (i64)((t - 116444736000000000ULL) / 10000000ULL); }

// paths
static wchar_t g_dir_app[MAX_PATH];   // %APPDATA%\Plavno
static wchar_t g_dir_cache[MAX_PATH]; // %LOCALAPPDATA%\Plavno\img
static void paths_init() {
    wchar_t* p = 0;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, 0, &p))) { swprintf(g_dir_app, MAX_PATH, L"%s\\Plavno", p); CoTaskMemFree(p); }
    else wcscpy(g_dir_app, L".\\Plavno");
    CreateDirectoryW(g_dir_app, 0);
    p = 0;
    wchar_t tmp[MAX_PATH];
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, 0, &p))) { swprintf(tmp, MAX_PATH, L"%s\\Plavno", p); CoTaskMemFree(p); }
    else wcscpy(tmp, L".\\PlavnoCache");
    CreateDirectoryW(tmp, 0);
    swprintf(g_dir_cache, MAX_PATH, L"%s\\img", tmp);
    CreateDirectoryW(g_dir_cache, 0);
}
static bool file_read_all(const wchar_t* path, u8** data, size_t* len) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, 0, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, 0);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz; GetFileSizeEx(f, &sz);
    if (sz.QuadPart <= 0 || sz.QuadPart > (1LL << 30)) { CloseHandle(f); return false; }
    u8* b = (u8*)xmalloc((size_t)sz.QuadPart + 1); DWORD rd = 0;
    BOOL ok = ReadFile(f, b, (DWORD)sz.QuadPart, &rd, 0); CloseHandle(f);
    if (!ok || rd != (DWORD)sz.QuadPart) { free(b); return false; }
    b[rd] = 0; *data = b; *len = rd; return true;
}
static bool file_write_all(const wchar_t* path, const void* data, size_t len) {
    wchar_t tmp[MAX_PATH + 8]; swprintf(tmp, MAX_PATH + 8, L"%s.tmp", path);
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0; BOOL ok = WriteFile(f, data, (DWORD)len, &wr, 0); CloseHandle(f);
    if (!ok || wr != len) { DeleteFileW(tmp); return false; }
    return MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING) != 0;
}
