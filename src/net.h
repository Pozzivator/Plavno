// Plavno — WinHTTP client and background job pools
#pragma once
static HINTERNET g_hs;
// SoundCloud traffic goes through its own session (browser UA, local bypass proxy — see scnet.h)
static HINTERNET g_hs_sc;
static thread_local HINTERNET t_hs_override; // probes: force a specific session on this thread
static thread_local bool t_no_keepalive;      // probes: never reuse or pool the connection
static thread_local bool t_no_redirect;       // short links: report a redirect instead of following it…
static thread_local char t_location[1024];    // …together with its target (the Location header)
static void (*g_sc_failure_fn)(const wchar_t*,DWORD,int);
static HINTERNET (*g_sc_session_fn)(const wchar_t* host); // per-host SoundCloud sessions (scnet.h)
static bool net_is_sc_host(const wchar_t* h) {
    static const wchar_t* dom[] = { L"soundcloud.com", L"sndcdn.com", L"soundcloud.cloud" };
    size_t n = wcslen(h);
    for (int i = 0; i < 3; i++) {
        size_t k = wcslen(dom[i]);
        if (n == k && !_wcsicmp(h, dom[i])) return true;
        if (n > k && h[n - k - 1] == '.' && !_wcsicmp(h + n - k, dom[i])) return true;
    }
    return false;
}
static void net_init() {
    g_hs = WinHttpOpen(L"Yandex-Music-API", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!g_hs) g_hs = WinHttpOpen(L"Yandex-Music-API", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    DWORD v = 0x1; // WINHTTP_PROTOCOL_FLAG_HTTP2
    WinHttpSetOption(g_hs, 133 /*WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL*/, &v, sizeof v);
    v = 0x3; // WINHTTP_DECOMPRESSION_FLAG_ALL
    WinHttpSetOption(g_hs, 118 /*WINHTTP_OPTION_DECOMPRESSION*/, &v, sizeof v);
    v = 0x00000800 | 0x00002000; // TLS1.2 | TLS1.3
    WinHttpSetOption(g_hs, WINHTTP_OPTION_SECURE_PROTOCOLS, &v, sizeof v);
    WinHttpSetTimeouts(g_hs, 10000, 10000, 20000, 30000);
}
struct HttpRes { int status; char* body; size_t len; DWORD err; i64 total; };
static void http_free(HttpRes* r) { free(r->body); r->body = 0; r->len = 0; }
// sink returns false to abort
typedef bool (*HttpSink)(void* ctx, const u8* data, size_t n, i64 total, int status);
static bool http_do(const char* method, const char* url, const char* headers, const void* body, size_t blen, HttpRes* r,
                    HttpSink sink = 0, void* ctx = 0, volatile LONG* cancel = 0, i64 range_from = 0, int timeout_ms = 0) {
    memset(r, 0, sizeof(*r)); r->total = -1;
    wchar_t* wurl = wdup_utf8(url);
    URL_COMPONENTS uc; memset(&uc, 0, sizeof uc); uc.dwStructSize = sizeof uc;
    wchar_t host[256], path[4096]; uc.lpszHostName = host; uc.dwHostNameLength = 256; uc.lpszUrlPath = path; uc.dwUrlPathLength = 4096;
    wchar_t extra[4096]; uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 4096;
    if (!WinHttpCrackUrl(wurl, 0, 0, &uc)) { r->err = GetLastError(); free(wurl); return false; }
    free(wurl);
    wchar_t full[8192]; swprintf(full, 8192, L"%s%s", path, extra);
    HINTERNET ses = t_hs_override ? t_hs_override : (g_sc_session_fn && net_is_sc_host(host)) ? g_sc_session_fn(host) : g_hs;
    if (!ses) ses = g_hs;
    HINTERNET hc = WinHttpConnect(ses, host, uc.nPort, 0);
    if (!hc) { r->err = GetLastError(); return false; }
    wchar_t* wm = wdup_utf8(method);
    HINTERNET hr = WinHttpOpenRequest(hc, wm, full, 0, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    free(wm);
    if (!hr) { r->err = GetLastError(); WinHttpCloseHandle(hc); return false; }
    if(timeout_ms>0) WinHttpSetTimeouts(hr,timeout_ms,timeout_ms,timeout_ms,timeout_ms);
    if (t_no_keepalive || t_no_redirect) { DWORD f = (t_no_keepalive ? WINHTTP_DISABLE_KEEP_ALIVE : 0) | (t_no_redirect ? WINHTTP_DISABLE_REDIRECTS : 0); WinHttpSetOption(hr, WINHTTP_OPTION_DISABLE_FEATURE, &f, sizeof f); }
    Str hs = {}; if (headers) hs.add(headers);
    if (range_from > 0) hs.addf("Range: bytes=%lld-\r\n", (long long)range_from);
    wchar_t* wh = hs.n ? wdup_utf8(hs.d) : 0; hs.free_();
    bool ok = WinHttpSendRequest(hr, wh ? wh : WINHTTP_NO_ADDITIONAL_HEADERS, wh ? (DWORD)-1L : 0, (LPVOID)body, (DWORD)blen, (DWORD)blen, 0)
              && WinHttpReceiveResponse(hr, 0);
    free(wh);
    if (!ok) { r->err = GetLastError(); if(!t_hs_override&&g_sc_failure_fn&&net_is_sc_host(host)&&!(cancel&&*cancel))g_sc_failure_fn(host,r->err,0); WinHttpCloseHandle(hr); WinHttpCloseHandle(hc); return false; }
    DWORD st = 0, sl = sizeof st;
    WinHttpQueryHeaders(hr, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, 0, &st, &sl, 0);
    r->status = (int)st;
    if(st>=400&&!t_hs_override&&g_sc_failure_fn&&net_is_sc_host(host))g_sc_failure_fn(host,0,(int)st);
    if (t_no_redirect) {
        t_location[0] = 0;
        wchar_t lw[1024]; DWORD lwl = sizeof lw;
        if (st >= 300 && st < 400 && WinHttpQueryHeaders(hr, WINHTTP_QUERY_LOCATION, 0, lw, &lwl, 0)) { char* u = utf8_dup_w(lw); scopy(t_location, sizeof t_location, u); free(u); }
    }
    wchar_t cl[64]; DWORD cll = sizeof cl;
    if (WinHttpQueryHeaders(hr, WINHTTP_QUERY_CONTENT_LENGTH, 0, cl, &cll, 0)) r->total = _wtoi64(cl);
    size_t cap = 0; u8 buf[65536];
    for (;;) {
        if (cancel && *cancel) { ok = false; break; }
        DWORD got = 0;
        if (!WinHttpReadData(hr, buf, sizeof buf, &got)) { r->err = GetLastError(); ok = false; break; }
        if (!got) break;
        if (sink) { if (!sink(ctx, buf, got, r->total, r->status)) { ok = false; break; } }
        else {
            if (r->len + got + 1 > cap) { cap = Max(cap * 2, r->len + got + 1 + 16384); r->body = (char*)xrealloc(r->body, cap); }
            memcpy(r->body + r->len, buf, got); r->len += got;
        }
    }
    if (!sink) { if (!r->body) r->body = (char*)xmalloc(1); r->body[r->len] = 0; }
    if(!ok&&r->err&&!t_hs_override&&g_sc_failure_fn&&net_is_sc_host(host)&&!(cancel&&*cancel))g_sc_failure_fn(host,r->err,r->status);
    WinHttpCloseHandle(hr); WinHttpCloseHandle(hc);
    return ok;
}

// ---------------- jobs ----------------
#define WM_APP_JOB (WM_APP + 1)
#define WM_APP_ENGINE (WM_APP + 2)
static HWND g_hwnd;
struct Job;
typedef void (*JobFn)(Job*);
struct Job { JobFn run, done; Job* next; u32 gen; };
struct Pool { SRWLOCK lock; Job* head; Job* tail; HANDLE sem; bool lifo; int nthreads; };
static Pool g_pool_api, g_pool_img;
static DWORD WINAPI pool_thread(void* p) {
    Pool* pl = (Pool*)p;
    CoInitializeEx(0, COINIT_MULTITHREADED);
    for (;;) {
        WaitForSingleObject(pl->sem, INFINITE);
        AcquireSRWLockExclusive(&pl->lock);
        Job* j = pl->head;
        if (j) { pl->head = j->next; if (!pl->head) pl->tail = 0; }
        ReleaseSRWLockExclusive(&pl->lock);
        if (!j) continue;
        if (j->run) j->run(j);
        if (!PostMessageW(g_hwnd, WM_APP_JOB, 0, (LPARAM)j)) { /* window gone */ }
    }
    return 0;
}
static void pool_init(Pool* pl, int n, bool lifo) {
    InitializeSRWLock(&pl->lock); pl->sem = CreateSemaphoreW(0, 0, 1 << 20, 0); pl->lifo = lifo; pl->nthreads = n;
    for (int i = 0; i < n; i++) { HANDLE t = CreateThread(0, 256 * 1024, pool_thread, pl, STACK_SIZE_PARAM_IS_A_RESERVATION, 0); if (t) { SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(t); } }
}
static void job_submit(Job* j, Pool* pl = &g_pool_api) {
    j->next = 0;
    AcquireSRWLockExclusive(&pl->lock);
    if (pl->lifo) { j->next = pl->head; pl->head = j; if (!pl->tail) pl->tail = j; }
    else { if (pl->tail) pl->tail->next = j; else pl->head = j; pl->tail = j; }
    ReleaseSRWLockExclusive(&pl->lock);
    ReleaseSemaphore(pl->sem, 1, 0);
}
template<class T> static T* job_new(JobFn run, JobFn done) { T* j = (T*)xcalloc(sizeof(T)); j->run = run; j->done = done; return j; }
