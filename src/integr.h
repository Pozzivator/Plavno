// Windows integration: notification-area icon, system media controls (volume flyout / lock screen),
// taskbar thumbnail buttons, and the once-per-tick feed for history and Discord.
#pragma once
#include "history.h"
#include "stats.h"
#include "discord.h"
#include "remote.h"

#define WM_APP_TRAY (WM_APP + 60)
#define WM_APP_SMTC (WM_APP + 61)  // wParam: media_cmd code from the system controls
#define WM_APP_SHOW (WM_APP + 62)  // second instance asks to bring the window back

namespace wm = ABI::Windows::Media;
namespace wf = ABI::Windows::Foundation;
namespace wss = ABI::Windows::Storage::Streams;
// declared but not defined by the toolchain's headers (IID and method order as in windows.storage.streams.idl)
struct StreamRefStatics : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CreateFromFile(void* file, wss::IRandomAccessStreamReference** ref) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateFromUri(wf::IUriRuntimeClass* uri, wss::IRandomAccessStreamReference** ref) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateFromStream(void* stream, wss::IRandomAccessStreamReference** ref) = 0;
};
__CRT_UUID_DECL(StreamRefStatics, 0x857309dc, 0x3fbf, 0x4e7d, 0x98,0x6f, 0xef,0x3b,0x1a,0x07,0xa9,0x64)

// ---------------- notification area ----------------
static bool g_tray_on, g_quitting, g_hidden;
static UINT g_msg_taskbar, g_msg_button;
static void tray_fill(NOTIFYICONDATAW* n) {
    memset(n, 0, sizeof *n); n->cbSize = sizeof *n; n->hWnd = g_hwnd; n->uID = 1;
}
static void tray_set(bool on, const wchar_t* tip, bool force = false) {
    static wchar_t last[128];
    NOTIFYICONDATAW n; tray_fill(&n);
    if (!on) { if (g_tray_on) Shell_NotifyIconW(NIM_DELETE, &n); g_tray_on = false; return; }
    if (g_tray_on && !force && !wcsncmp(last, tip, 127)) return;
    n.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP; n.uCallbackMessage = WM_APP_TRAY;
    n.hIcon = (HICON)LoadImageW(GetModuleHandleW(0), MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    wcopy(n.szTip, 128, tip); wcopy(last, 128, tip);
    if (g_tray_on && !force) { g_tray_on = Shell_NotifyIconW(NIM_MODIFY, &n) != 0; return; }
    g_tray_on = Shell_NotifyIconW(NIM_ADD, &n) != 0;
}
static void tray_hint() {
    NOTIFYICONDATAW n; tray_fill(&n); n.uFlags = NIF_INFO; n.dwInfoFlags = NIIF_NONE;
    wcopy(n.szInfoTitle, 64, L"Плавно работает в трее");
    wcopy(n.szInfo, 256, L"Музыка не остановится. Выйти — правый щелчок по значку.");
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

// ---------------- system media transport controls ----------------
typedef __FITypedEventHandler_2_Windows__CMedia__CSystemMediaTransportControls_Windows__CMedia__CSystemMediaTransportControlsButtonPressedEventArgs SmtcHandlerI;
struct SmtcHandler : SmtcHandlerI {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        // IAgileObject: the event arrives on a system thread
        static const GUID agile = { 0x94ea2b94, 0xe9cc, 0x49e0, { 0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90 } };
        if (IsEqualGUID(iid, IID_IUnknown) || IsEqualGUID(iid, agile) || IsEqualGUID(iid, __uuidof(SmtcHandlerI))) { *out = this; return S_OK; }
        *out = 0; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; } // static lifetime
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE Invoke(wm::ISystemMediaTransportControls*, wm::ISystemMediaTransportControlsButtonPressedEventArgs* a) override {
        wm::SystemMediaTransportControlsButton b;
        if (!a || FAILED(a->get_Button(&b))) return S_OK;
        int c = b == wm::SystemMediaTransportControlsButton_Play ? 5 : b == wm::SystemMediaTransportControlsButton_Pause ? 6 :
                b == wm::SystemMediaTransportControlsButton_Next ? 2 : b == wm::SystemMediaTransportControlsButton_Previous ? 3 :
                b == wm::SystemMediaTransportControlsButton_Stop ? 4 : 0;
        if (c) PostMessageW(g_hwnd, WM_APP_SMTC, c, 0);
        return S_OK;
    }
};
static SmtcHandler g_smtc_handler;
static wm::ISystemMediaTransportControls* g_smtc;
static HRESULT (WINAPI* pRoGetActivationFactory)(HSTRING, REFIID, void**);
static HRESULT (WINAPI* pCreateString)(const wchar_t*, UINT32, HSTRING*);
static HRESULT (WINAPI* pDeleteString)(HSTRING);
struct HStr {
    HSTRING h;
    HStr(const wchar_t* s) : h(0) { if (s) pCreateString(s, (UINT32)wcslen(s), &h); }
    ~HStr() { if (h) pDeleteString(h); }
};
template <class T> static T* winrt_factory(const wchar_t* cls) {
    HStr name(cls); T* f = 0; pRoGetActivationFactory(name.h, __uuidof(T), (void**)&f); return f;
}
static void smtc_init() {
    HMODULE m = LoadLibraryW(L"combase.dll"); if (!m) return;
    pRoGetActivationFactory = (decltype(pRoGetActivationFactory))GetProcAddress(m, "RoGetActivationFactory");
    pCreateString = (decltype(pCreateString))GetProcAddress(m, "WindowsCreateString");
    pDeleteString = (decltype(pDeleteString))GetProcAddress(m, "WindowsDeleteString");
    if (!pRoGetActivationFactory || !pCreateString || !pDeleteString) return;
    ISystemMediaTransportControlsInterop* in = winrt_factory<ISystemMediaTransportControlsInterop>(L"Windows.Media.SystemMediaTransportControls");
    if (!in) { LOG("smtc: unavailable"); return; }
    in->GetForWindow(g_hwnd, __uuidof(wm::ISystemMediaTransportControls), (void**)&g_smtc);
    in->Release();
    if (!g_smtc) return;
    g_smtc->put_IsPlayEnabled(true); g_smtc->put_IsPauseEnabled(true); g_smtc->put_IsNextEnabled(true);
    g_smtc->put_IsPreviousEnabled(true); g_smtc->put_IsStopEnabled(true);
    EventRegistrationToken tok; g_smtc->add_ButtonPressed(&g_smtc_handler, &tok);
    g_smtc->put_IsEnabled(false);
}
static bool cover_http(const Track* t, char* out, int cap) {
    out[0] = 0; if (!t || !t->cover) return false;
    if (strstr(t->cover, "://") && !strstr(t->cover, "%%")) scopy(out, cap, t->cover); else cover_url(t->cover, 400, out, cap);
    return !strncmp(out, "http", 4);
}
static void smtc_track(const Track* t) {
    if (!g_smtc) return;
    g_smtc->put_IsEnabled(t != 0);
    wm::ISystemMediaTransportControlsDisplayUpdater* u = 0;
    if (FAILED(g_smtc->get_DisplayUpdater(&u)) || !u) return;
    u->ClearAll();
    if (t) {
        u->put_Type(wm::MediaPlaybackType_Music);
        wm::IMusicDisplayProperties* mp = 0;
        if (SUCCEEDED(u->get_MusicProperties(&mp)) && mp) {
            HStr title(t->title ? t->title : L""), art(t->artists ? t->artists : L"");
            mp->put_Title(title.h); mp->put_Artist(art.h); mp->Release();
        }
        char url[1024];
        if (cover_http(t, url, sizeof url)) {
            wf::IUriRuntimeClassFactory* uf = winrt_factory<wf::IUriRuntimeClassFactory>(L"Windows.Foundation.Uri");
            StreamRefStatics* sf = winrt_factory<StreamRefStatics>(L"Windows.Storage.Streams.RandomAccessStreamReference");
            if (uf && sf) {
                wchar_t* w = wdup_utf8(url); HStr hs(w); free(w);
                wf::IUriRuntimeClass* uri = 0; wss::IRandomAccessStreamReference* ref = 0;
                if (SUCCEEDED(uf->CreateUri(hs.h, &uri)) && uri && SUCCEEDED(sf->CreateFromUri(uri, &ref)) && ref) u->put_Thumbnail(ref);
                if (ref) ((IUnknown*)ref)->Release(); if (uri) uri->Release();
            }
            if (uf) uf->Release(); if (sf) sf->Release();
        }
    }
    u->Update(); u->Release();
}
static void smtc_status(bool has, bool paused) {
    if (g_smtc) g_smtc->put_PlaybackStatus(!has ? wm::MediaPlaybackStatus_Closed : paused ? wm::MediaPlaybackStatus_Paused : wm::MediaPlaybackStatus_Playing);
}

// ---------------- taskbar thumbnail buttons ----------------
static ITaskbarList3* g_tbl;
static HICON g_tb_ic[4]; // prev, play, pause, next
static HICON media_icon(int kind) {
    int n = Max(16, GetSystemMetrics(SM_CXSMICON));
    BITMAPV5HEADER h = {}; h.bV5Size = sizeof h; h.bV5Width = n; h.bV5Height = -n; h.bV5Planes = 1; h.bV5BitCount = 32; h.bV5Compression = BI_BITFIELDS;
    h.bV5RedMask = 0x00FF0000; h.bV5GreenMask = 0x0000FF00; h.bV5BlueMask = 0x000000FF; h.bV5AlphaMask = 0xFF000000;
    u32* px = 0; HDC dc = GetDC(0); HBITMAP color = CreateDIBSection(dc, (BITMAPINFO*)&h, DIB_RGB_COLORS, (void**)&px, 0, 0); ReleaseDC(0, dc);
    if (!color || !px) return 0;
    DWORD light = 0, size = sizeof light; // dark glyphs on a light taskbar
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"SystemUsesLightTheme", RRF_RT_REG_DWORD, 0, &light, &size);
    u32 ink = light ? 0x00202020u : 0x00FFFFFFu;
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        int hit = 0;
        for (int sy = 0; sy < 4; sy++) for (int sx = 0; sx < 4; sx++) {
            float u = (x + (sx + .5f) / 4) / n, v = (y + (sy + .5f) / 4) / n, dv = fabsf(v - .5f);
            bool in = false;
            if (kind == 1) in = u >= .28f && u <= .80f && dv <= .32f * (.80f - u) / .52f;
            else if (kind == 2) in = dv <= .30f && ((u >= .26f && u <= .42f) || (u >= .58f && u <= .74f));
            else { float q = kind == 0 ? 1 - u : u; in = (q >= .18f && q <= .66f && dv <= .28f * (.66f - q) / .48f) || (q >= .68f && q <= .80f && dv <= .28f); }
            if (in) hit++;
        }
        u32 a = (u32)(hit * 255 / 16); px[y * n + x] = (a << 24) | ink;
    }
    HBITMAP mask = CreateBitmap(n, n, 1, 1, 0);
    ICONINFO ii = { TRUE, 0, 0, mask, color };
    HICON ic = CreateIconIndirect(&ii);
    DeleteObject(mask); DeleteObject(color);
    return ic;
}
static void thumb_fill(THUMBBUTTON* b, bool playing) {
    static const wchar_t* tips[] = { L"Назад", L"Играть / пауза", L"Дальше" };
    for (int i = 0; i < 3; i++) {
        memset(&b[i], 0, sizeof b[i]);
        b[i].dwMask = (THUMBBUTTONMASK)(THB_ICON | THB_TOOLTIP | THB_FLAGS); b[i].iId = i + 1; b[i].dwFlags = THBF_ENABLED;
        b[i].hIcon = g_tb_ic[i == 0 ? 0 : i == 2 ? 3 : playing ? 2 : 1];
        wcopy(b[i].szTip, 260, tips[i]);
    }
}
static void thumb_add(bool playing) { // on "TaskbarButtonCreated": also after the window returns from the tray
    for (int i = 0; i < 4; i++) if (!g_tb_ic[i]) g_tb_ic[i] = media_icon(i);
    if (!g_tbl) {
        if (FAILED(CoCreateInstance(CLSID_TaskbarList, 0, CLSCTX_INPROC_SERVER, IID_ITaskbarList3, (void**)&g_tbl))) { g_tbl = 0; return; }
        g_tbl->HrInit();
    }
    THUMBBUTTON b[3]; thumb_fill(b, playing); g_tbl->ThumbBarAddButtons(g_hwnd, 3, b);
}
static void thumb_update(bool playing) { if (g_tbl) { THUMBBUTTON b[3]; thumb_fill(b, playing); g_tbl->ThumbBarUpdateButtons(g_hwnd, 3, b); } }

// ---------------- init / tick ----------------
static void integr_init() {
    g_msg_taskbar = RegisterWindowMessageW(L"TaskbarCreated");
    g_msg_button = RegisterWindowMessageW(L"TaskbarButtonCreated");
    history_load();
    plays_load();
    smtc_init();
}
static void cut_utf8(char* s, int max) { // Discord limits strings by bytes: never split a character
    int n = (int)strlen(s); if (n <= max) return;
    while (max > 0 && ((u8)s[max] & 0xC0) == 0x80) max--;
    s[max] = 0;
}
static void dc_text(Str* s, const char* key, const wchar_t* w) {
    char* u = utf8_dup_w(w && w[0] ? w : L"—"); cut_utf8(u, 127);
    char two[140]; if (strlen(u) < 2) snprintf(two, sizeof two, "%s ", u); else scopy(two, sizeof two, u);
    s->addf(",\"%s\":", key); json_esc(s, two); free(u);
}
static void discord_tick(const EngState& es, bool playing) {
    static const Track* last; static long long last_start; static char* act;
    bool id_ok = S.discord && strlen(S.discord_id) >= 15;
    if (!id_ok || !playing || !es.track->title) { discord_set(id_ok ? S.discord_id : "", 0); last = 0; return; }
    long long start = unix_ms() - (long long)(es.pos * 1000);
    if (es.track != last || llabs(start - last_start) > 4000 || !act) { // new track or a seek
        last = es.track; last_start = start;
        Str s = {}; s.add("{\"type\":2"); dc_text(&s, "details", es.track->title); dc_text(&s, "state", es.track->artists);
        double dur = es.dur > 0 ? es.dur : es.track->dur_ms / 1000.0;
        s.addf(",\"timestamps\":{\"start\":%lld", start); if (dur > 0) s.addf(",\"end\":%lld", start + (long long)(dur * 1000)); s.add("}");
        char url[1024];
        if (cover_http(es.track, url, sizeof url) && strlen(url) <= 256) { s.add(",\"assets\":{\"large_image\":"); json_esc(&s, url); s.add("}"); }
        s.add("}");
        free(act); act = xstrdup(s.c()); s.free_();
    }
    discord_set(S.discord_id, act);
}
static const Track* g_heard_track; static double g_heard_sec;
static void integr_quit() { plays_add(g_heard_track, g_heard_sec); g_heard_sec = 0; }
static void remote_tick(const EngState& es, bool playing) {
    remote_apply();
    if (!g_remote.running) return;
    Str s = {}; s.addf("{\"playing\":%s,\"volume\":%d,\"pos\":%.1f,\"dur\":%.1f", playing ? "true" : "false", (int)(S.volume * 100 + 0.5f), es.pos, es.dur);
    if (es.track && es.track->title) {
        char* t = utf8_dup_w(es.track->title); char* ar = utf8_dup_w(es.track->artists ? es.track->artists : L""); cut_utf8(t, 300); cut_utf8(ar, 300);
        s.add(",\"title\":"); json_esc(&s, t); s.add(",\"artists\":"); json_esc(&s, ar); free(t); free(ar);
        char url[1024]; if (cover_http(es.track, url, sizeof url)) { s.add(",\"cover\":"); json_esc(&s, url); }
        s.addf(",\"liked\":%s", track_liked(es.track) ? "true" : "false");
    }
    s.add("}");
    AcquireSRWLockExclusive(&g_remote.lock); if (s.n < (int)sizeof g_remote.state) memcpy(g_remote.state, s.c(), s.n + 1); ReleaseSRWLockExclusive(&g_remote.lock);
    s.free_();
}
static void integr_tick() {
    static const Track* shown; static int status = -1; static const Track* counted; static double heard, prev_t; static bool logged;
    EngState es = eng_state();
    bool has = es.track != 0, playing = has && !es.paused && !es.loading;
    double now = now_sec(), dt = prev_t > 0 ? Clamp(now - prev_t, 0.0, 6.0) : 0; prev_t = now;
    // history: a track counts after 20 s of listening (or half of a short one), skips do not
    if (es.track != counted) { plays_add(counted, heard); counted = es.track; heard = 0; logged = false; }
    else if (playing && !es.buffering) heard += dt;
    if (es.dur > 30 && heard >= es.dur) { plays_add(counted, es.dur); heard -= es.dur; } // the same track on repeat
    g_heard_track = counted; g_heard_sec = heard;
    double need = es.dur > 1 ? Min(20.0, es.dur * 0.5) : 20.0;
    if (has && !logged && heard >= need && es.track->title) { history_add(es.track); logged = true; request_redraw(); }
    // system controls
    const Track* want = has && es.track->title ? es.track : 0;
    if (want != shown) { shown = want; smtc_track(want); status = -1; }
    int st = !has ? 0 : es.paused ? 1 : 2;
    if (st != status) { status = st; smtc_status(has, es.paused); thumb_update(st == 2); }
    wchar_t tip[128];
    if (want) swprintf(tip, 128, L"%.60s — %.50s", want->artists ? want->artists : L"", want->title);
    else wcopy(tip, 128, L"Плавно");
    tray_set(S.close_tray || g_hidden, tip);
    discord_tick(es, playing);
    remote_tick(es, es.track && !es.paused && !es.loading);
}

// ---------------- hide / show ----------------
static void window_show() {
    g_hidden = false;
    ShowWindow(g_hwnd, IsIconic(g_hwnd) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(g_hwnd);
}
