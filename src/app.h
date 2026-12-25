// Plavno — application state: settings, data loading, play queue, My Wave
#pragma once

// ---------------- settings ----------------
struct Settings {
    float volume; int anim_mode; int wave_div, wave_mood, quality;
    bool xf_on; float xf_len; bool smart, gapless, norm;
    bool shuffle; int repeat;
    int wx, wy, ww, wh; bool wmax;
    char device[40];
    bool eq_on, eq_auto; int eq_preset; float eq_pre, eq_gain[EQ_N];
    int glass_mode;
    float eq_custom[EQ_N], eq_custom_pre; bool eq_have_custom;
    int search_src;                 // 0 = Яндекс Музыка, 1 = SoundCloud
    int sc_mode, sc_strategy;       // bypass: 0 = auto, 1 = off; last working desync strategy
    char sc_proxy[256], sc_cid[40]; // user's own proxy (optional); cached public client_id
    wchar_t dl_dir[MAX_PATH];       // where new downloads go ("" = app data folder)
    bool snow;                      // «Новогодний режим»
    int wave_source; // 0 Yandex, 1 mixed, 2 SoundCloud; persisted independently of search
    int skin;                       // «Тема» (gfx.h: g_skins), 0 = «Лаванда»
    bool close_tray, tray_hinted;   // closing the window keeps playing from the notification area
    bool discord; char discord_id[24];
    bool big_ui;                    // scale the interface up in large windows
    bool remote; char remote_key[32]; // phone remote over the home network (off by default)
    bool lyr_trans;                 // show translated lines under foreign lyrics
    bool dj_mode;                   // DJ beatmatching transitions (BPM + beat-grid + bass swap)
    bool widget_on, widget_top; int widget_x, widget_y; // desktop widget over wallpaper
};
static Settings S = { 0.7f, false, 0, 0, 1, true, 6.f, true, true, true, false, 0, (int)CW_USEDEFAULT, (int)CW_USEDEFAULT, 0, 0, false, "", false, true, 0, 0, {}, 0 };
static bool g_settings_dirty;
static bool g_eq_open;
static bool g_activity_open; // compact social drawer; never a primary navigation tab
static EqParams eq_settings() {
    EqParams p = { S.eq_on, S.eq_auto, S.eq_pre, {} };
    for (int i = 0; i < EQ_N; i++) p.gain[i] = S.eq_gain[i];
    return p;
}
static void settings_path(wchar_t* p) { swprintf(p, MAX_PATH, L"%s\\settings.ini", g_dir_app); }
// SoundCloud network settings -> bypass proxy (reprobe: check the route again right away)
static void sc_net_apply(bool reprobe) {
    InterlockedExchange(&g_bp_mode, S.sc_mode);
    AcquireSRWLockExclusive(&g_bp_lock); scopy(g_bp_upstream, sizeof g_bp_upstream, S.sc_proxy); ReleaseSRWLockExclusive(&g_bp_lock);
    if (S.sc_strategy >= 0 && S.sc_strategy < BP_COUNT) InterlockedExchange(&g_bp_strategy, S.sc_strategy);
    if (reprobe) scnet_probe(true);
}
// reduced motion: "Авто" (0) follows Windows (SPI_GETCLIENTAREAANIMATION), 1 = always smooth, 2 = always minimal
#ifndef SPI_GETCLIENTAREAANIMATION
#define SPI_GETCLIENTAREAANIMATION 0x1042
#endif
#ifndef SPI_SETCLIENTAREAANIMATION
#define SPI_SETCLIENTAREAANIMATION 0x1043
#endif
static void motion_apply() {
#ifndef __linux__
    BOOL on = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0)) g_sys_reduced = !on;
#else
    const char* rm = getenv("PLAVNO_REDUCED_MOTION"); g_sys_reduced = rm && atoi(rm) != 0;
#endif
    g_anim_min = S.anim_mode == 2 || (S.anim_mode == 0 && g_sys_reduced);
}
static void settings_apply() {
    g_aset.xf_on = S.xf_on; g_aset.xf_len = Clamp(S.xf_len, 1.f, 12.f); g_aset.smart = S.smart;
    g_aset.album_gapless = S.gapless; g_aset.normalize = S.norm; g_aset.quality = Clamp(S.quality, 0, 2);
    g_aset.dj_mode = S.dj_mode;
    motion_apply();
    if (g_big_ui != S.big_ui) { g_big_ui = S.big_ui; g_rezoom = true; }
    g_glass_quiet = S.glass_mode == 1;
    g_desktop_mode = S.glass_mode == 2;
    g_skin = Clamp(S.skin, 0, N_SKINS - 1);
    wcopy(g_download_target, MAX_PATH, S.dl_dir);
    eng_eq_set(eq_settings());
}
static void settings_trim(char* v) { char* r = strchr(v, '\r'); if (r) *r = 0; }
static void settings_load() {
    wchar_t p[MAX_PATH]; settings_path(p);
    S.sc_strategy = BP_TLSREC_SPLIT;
    S.close_tray = true; S.big_ui = true; S.lyr_trans = true; S.dj_mode = true;
    S.widget_x = (int)CW_USEDEFAULT; S.widget_y = (int)CW_USEDEFAULT;
    u8* d; size_t n;
    if (file_read_all(p, &d, &n)) {
        char* line = (char*)d;
        while (line && *line) {
            char* nl = strchr(line, '\n'); if (nl) *nl = 0;
            char* eq = strchr(line, '=');
            if (eq) {
                *eq = 0; const char* k = line; const char* v = eq + 1; float f = (float)atof(v); int i = atoi(v);
                if (!strcmp(k, "volume")) S.volume = Clamp(f, 0.f, 1.f);
                else if (!strcmp(k, "anim_min")) S.anim_mode = i ? 2 : 0; // 2.3 and older: a plain on/off switch
                else if (!strcmp(k, "anim_mode")) S.anim_mode = Clamp(i, 0, 2);
                else if (!strcmp(k, "wave_source")) S.wave_source = Clamp(i, 0, 2);
                else if (!strcmp(k, "wave_div")) S.wave_div = Clamp(i, 0, 3);
                else if (!strcmp(k, "wave_mood")) S.wave_mood = Clamp(i, 0, 4);
                else if (!strcmp(k, "quality")) S.quality = Clamp(i, 0, 2);
                else if (!strcmp(k, "xf_on")) S.xf_on = i != 0;
                else if (!strcmp(k, "xf_len")) S.xf_len = Clamp(f, 1.f, 12.f);
                else if (!strcmp(k, "smart")) S.smart = i != 0;
                else if (!strcmp(k, "gapless")) S.gapless = i != 0;
                else if (!strcmp(k, "norm")) S.norm = i != 0;
                else if (!strcmp(k, "shuffle")) S.shuffle = i != 0;
                else if (!strcmp(k, "repeat")) S.repeat = Clamp(i, 0, 2);
                else if (!strcmp(k, "eq_on")) S.eq_on = i != 0;
                else if (!strcmp(k, "eq_auto")) S.eq_auto = i != 0;
                else if (!strcmp(k, "eq_preset")) S.eq_preset = Clamp(i, 0, 7);
                else if (!strcmp(k, "eq_pre")) S.eq_pre = Clamp(f, -12.f, 6.f);
                else if (!strncmp(k, "eq_band", 7)) { int b = atoi(k + 7); if (b >= 0 && b < EQ_N) S.eq_gain[b] = Clamp(f, -12.f, 12.f); }
                else if (!strcmp(k, "glass_mode")) S.glass_mode = Clamp(i, 0, 2);
                else if (!strcmp(k, "desktop_bg")) {} // obsolete experimental toggle, do not enable automatically
                else if (!strcmp(k, "snow")) S.snow = i != 0;
                else if (!strcmp(k, "big_ui")) S.big_ui = i != 0;
                else if (!strcmp(k, "remote")) S.remote = i != 0;
                else if (!strcmp(k, "remote_key")) scopy(S.remote_key, sizeof S.remote_key, v);
                else if (!strcmp(k, "lyr_trans")) S.lyr_trans = i != 0;
                else if (!strcmp(k, "dj_mode")) S.dj_mode = i != 0;
                else if (!strcmp(k, "widget_on")) S.widget_on = i != 0;
                else if (!strcmp(k, "widget_top")) S.widget_top = i != 0;
                else if (!strcmp(k, "widget_x")) S.widget_x = i;
                else if (!strcmp(k, "widget_y")) S.widget_y = i;
                else if (!strcmp(k, "close_tray")) S.close_tray = i != 0;
                else if (!strcmp(k, "tray_hinted")) S.tray_hinted = i != 0;
                else if (!strcmp(k, "discord")) S.discord = i != 0;
                else if (!strcmp(k, "discord_id")) { scopy(S.discord_id, sizeof S.discord_id, v); settings_trim(S.discord_id); }
                else if (!strcmp(k, "skin")) { S.skin = Clamp(i, 0, N_SKINS - 1); g_skin = S.skin; }
                else if (!strcmp(k, "eq_have_custom")) S.eq_have_custom = i != 0;
                else if (!strcmp(k, "eq_custom_pre")) S.eq_custom_pre = Clamp(f, -12.f, 6.f);
                else if (!strncmp(k, "eq_custom_band", 14)) { int b = atoi(k+14); if (b >= 0 && b < EQ_N) S.eq_custom[b] = Clamp(f, -12.f, 12.f); }
                else if (!strcmp(k, "wx")) S.wx = i; else if (!strcmp(k, "wy")) S.wy = i;
                else if (!strcmp(k, "ww")) S.ww = i; else if (!strcmp(k, "wh")) S.wh = i;
                else if (!strcmp(k, "wmax")) S.wmax = i != 0;
                else if (!strcmp(k, "device")) { scopy(S.device, sizeof S.device, v); char* r = strchr(S.device, '\r'); if (r) *r = 0; }
                else if (!strcmp(k, "search_src")) S.search_src = Clamp(i, 0, 1);
                else if (!strcmp(k, "sc_mode")) S.sc_mode = Clamp(i, 0, 1);
                else if (!strcmp(k, "sc_strategy")) S.sc_strategy = Clamp(i, 0, BP_COUNT - 1);
                else if (!strcmp(k, "sc_proxy")) { scopy(S.sc_proxy, sizeof S.sc_proxy, v); settings_trim(S.sc_proxy); }
                else if (!strcmp(k, "sc_cid")) { scopy(S.sc_cid, sizeof S.sc_cid, v); settings_trim(S.sc_cid); }
                else if (!strcmp(k, "dl_dir")) { char tmp[MAX_PATH * 3]; scopy(tmp, sizeof tmp, v); settings_trim(tmp); wchar_t* w = wdup_utf8(tmp); wcopy(S.dl_dir, MAX_PATH, w); free(w); }
            }
            line = nl ? nl + 1 : 0;
        }
        free(d);
    }
    if (strlen(S.device) < 16) {
        u8 rnd[16]; BCryptGenRandom(0, rnd, 16, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        for (int i = 0; i < 16; i++) sprintf(S.device + i * 2, "%02x", rnd[i]);
        g_settings_dirty = true;
    }
    if (S.eq_preset == 7 && !S.eq_have_custom) {
        memcpy(S.eq_custom, S.eq_gain, sizeof S.eq_gain); S.eq_custom_pre=S.eq_pre; S.eq_have_custom=true; g_settings_dirty=true;
    }
    scopy(g_device_id, sizeof g_device_id, S.device);
    for (const char* c = S.sc_cid; *c; c++) if (!isalnum((u8)*c)) { S.sc_cid[0] = 0; break; }
    if (strlen(S.sc_cid) >= 20) sc_cid_set(S.sc_cid);
    settings_apply();
    sc_net_apply(false);
}
static void settings_save() {
    Str s = {};
    s.addf("volume=%.3f\nanim_mode=%d\nwave_div=%d\nwave_mood=%d\nquality=%d\nxf_on=%d\nxf_len=%.1f\nsmart=%d\ngapless=%d\nnorm=%d\nshuffle=%d\nrepeat=%d\n",
           S.volume, S.anim_mode, S.wave_div, S.wave_mood, S.quality, S.xf_on, S.xf_len, S.smart, S.gapless, S.norm, S.shuffle, S.repeat);
    s.addf("wx=%d\nwy=%d\nww=%d\nwh=%d\nwmax=%d\ndevice=%s\n", S.wx, S.wy, S.ww, S.wh, S.wmax, S.device);
    s.addf("eq_on=%d\neq_auto=%d\neq_preset=%d\neq_pre=%.2f\nglass_mode=%d\n", S.eq_on, S.eq_auto, S.eq_preset, S.eq_pre, S.glass_mode);
    s.addf("snow=%d\n", S.snow);
    s.addf("big_ui=%d\n", S.big_ui);
    s.addf("remote=%d\nremote_key=%s\n", S.remote, S.remote_key);
    s.addf("lyr_trans=%d\ndj_mode=%d\nwidget_on=%d\nwidget_top=%d\nwidget_x=%d\nwidget_y=%d\n", S.lyr_trans, S.dj_mode, S.widget_on, S.widget_top, S.widget_x, S.widget_y);
    s.addf("close_tray=%d\ntray_hinted=%d\ndiscord=%d\ndiscord_id=%s\n", S.close_tray, S.tray_hinted, S.discord, S.discord_id);
    s.addf("wave_source=%d\n", S.wave_source);
    s.addf("skin=%d\n", S.skin);
    for (int i = 0; i < EQ_N; i++) s.addf("eq_band%d=%.2f\n", i, S.eq_gain[i]);
    s.addf("eq_have_custom=%d\neq_custom_pre=%.2f\n", S.eq_have_custom, S.eq_custom_pre);
    for (int i=0;i<EQ_N;i++) s.addf("eq_custom_band%d=%.2f\n", i, S.eq_custom[i]);
    s.addf("search_src=%d\nsc_mode=%d\nsc_strategy=%d\nsc_proxy=%s\nsc_cid=%s\n", S.search_src, S.sc_mode, S.sc_strategy, S.sc_proxy, S.sc_cid);
    { char* d = utf8_dup_w(S.dl_dir); s.addf("dl_dir=%s\n", d); free(d); }
    wchar_t p[MAX_PATH]; settings_path(p);
    file_write_all(p, s.d, s.n); s.free_();
    g_settings_dirty = false;
}
static void settings_changed() { g_settings_dirty = true; settings_apply(); }

// ---------------- toasts ----------------
struct Toast { wchar_t msg[200]; int ic; bool err; double t0, dur; u32 id; };
static Toast g_toast; static u32 g_toast_n;
static void toast(const wchar_t* msg, int ic = I_CHECK, bool err = false, double dur = 2.6) {
    wcopy(g_toast.msg, 200, msg); g_toast.ic = ic; g_toast.err = err; g_toast.t0 = now_sec(); g_toast.dur = dur; g_toast.id = ++g_toast_n;
    request_redraw();
}
static void toast_u8(const char* msg, int ic = I_X, bool err = true) { wchar_t* w = wdup_utf8(msg); toast(w, ic, err, 3.6); free(w); }

static bool downloads_allowed() {
    if(!g_uid[0]) { toast(L"Сначала войдите в аккаунт",I_USER,true); return false; }
    if(!g_has_plus) { toast(L"Для скачивания полных треков нужен Яндекс Плюс",I_DOWNLOAD,true); return false; }
    return true;
}
static bool download_sc_refuse(Track* t) {
    if(!is_sc(t)) return false;
    toast(L"Треки SoundCloud слушаются онлайн — скачивание недоступно",I_DOWNLOAD,true,3.2); return true;
}
static void download_request(Track* t) {
    if(download_sc_refuse(t)) return;
    if(!downloads_allowed()) return;
    if(download_add(t,S.quality,true)) { download_save(); toast(L"Трек добавлен в загрузки",I_DOWNLOAD); }
    else toast(download_ready(t)?L"Трек уже скачан":L"Трек уже в очереди или недоступен",I_DOWNLOAD);
}
static void download_request_many(const Vec<Track*>& tracks) {
    if(tracks.n && is_sc(tracks[0])) { download_sc_refuse(tracks[0]); return; }
    if(!downloads_allowed()) return;
    int n=download_many(tracks,S.quality,true); wchar_t msg[120];
    if(n) swprintf(msg,COUNT(msg),L"В очередь добавлено: %d %s",n,plural_ru(n,L"трек",L"трека",L"треков"));
    else wcopy(msg,COUNT(msg),L"Все доступные треки уже скачаны или в очереди");
    toast(msg,I_DOWNLOAD);
}

// ---------------- app state & navigation ----------------
enum { ST_LOGIN, ST_CHECKING, ST_READY };
static int g_state = ST_LOGIN;
static bool g_session_offline; static double g_likes_sync_at;
enum { P_WAVE, P_SEARCH, P_LIKES, P_PLAYLISTS, P_PLAYLIST, P_ALBUM, P_ARTIST, P_SETTINGS, P_DOWNLOADS, P_ACTIVITY, P_HISTORY };
struct Nav { int page; char a[64]; char b[32]; void* ptr; float scroll; bool autoplay; };
static Nav g_nav[24]; static int g_nnav = 1;
static double g_nav_t; static int g_nav_dir = 1; static u32 g_nav_serial;
static Nav* nav_cur() { return &g_nav[g_nnav - 1]; }
static u64 page_scroll_id() { Nav* n = nav_cur(); return IDi(hmix(fnv64s(n->a), (u64)n->page), g_nnav); }
static void nav_go(int page, const char* a = "", const char* b = "", void* ptr = 0, bool root = false) {
    Nav* c = nav_cur();
    if (c->page == page && !strcmp(c->a, a ? a : "") && !strcmp(c->b, b ? b : "")) return;
    if (root) g_nnav = 1;
    else if (g_nnav < COUNT(g_nav)) g_nnav++;
    else { memmove(g_nav, g_nav + 1, sizeof(Nav) * (COUNT(g_nav) - 1)); }
    Nav* n = nav_cur(); memset(n, 0, sizeof *n);
    n->page = page; scopy(n->a, sizeof n->a, a); scopy(n->b, sizeof n->b, b); n->ptr = ptr;
    Scroll* s = scroll_state(page_scroll_id()); scroll_to(s, page_scroll_id(), 0, true);
    g_nav_t = now_sec(); g_nav_dir = 1; g_nav_serial++; ui.focus = 0;
    request_redraw();
}
static void nav_go_play(int page, const char* a, const char* b, void* ptr) { nav_go(page, a, b, ptr); nav_cur()->autoplay = true; }
static void nav_back() { if (g_nnav > 1) { g_nnav--; g_nav_t = now_sec(); g_nav_dir = -1; g_nav_serial++; ui.focus = 0; request_redraw(); } }

// ---------------- data lists ----------------
enum { LS_IDLE, LS_LOADING, LS_OK, LS_ERR };
struct List {
    char key[96]; int state; char err[160]; u32 gen; double t_ok;
    Vec<Track*> tracks; Vec<Album*> albums; Vec<Playlist*> pls; Vec<Artist*> artists;
    Album* album; Artist* artist; Playlist* pl;
};
static SMap g_lists;
static List* list_get(const char* key) {
    List* l = (List*)g_lists.get(key);
    if (!l) { l = (List*)xcalloc(sizeof(List)); scopy(l->key, sizeof l->key, key); g_lists.put(key, l); }
    return l;
}
enum { LJ_LIKES, LJ_PLAYLISTS, LJ_PLAYLIST, LJ_ALBUM, LJ_ARTIST, LJ_SEARCH, LJ_SC_SEARCH, LJ_SC_USER, LJ_SC_USERLIST, LJ_SC_PLAYLIST };
struct LoadJob : Job {
    char key[96]; int kind; char a[64], b[32]; char q[512]; u32 gen; bool ok; char err[160];
    Vec<Track*> tracks; Vec<Album*> albums; Vec<Playlist*> pls; Vec<Artist*> artists; Album* album; Artist* artist; Playlist* pl;
};
static void load_run(Job* jb) {
    LoadJob* j = (LoadJob*)jb;
    switch (j->kind) {
        case LJ_LIKES: j->ok = ym_likes(&j->tracks, j->err, sizeof j->err);
            if (j->ok) for (int i = 0; i < j->tracks.n && i < 400; i += 200) ym_tracks(&j->tracks, i, 200); // first screens eagerly
            break;
        case LJ_PLAYLISTS: j->ok = ym_playlists(&j->pls, j->err, sizeof j->err); break;
        case LJ_PLAYLIST: j->ok = ym_playlist_tracks(j->a, j->b, &j->tracks, j->err, sizeof j->err); break;
        case LJ_ALBUM: j->ok = ym_album(j->a, &j->album, &j->tracks, j->err, sizeof j->err); break;
        case LJ_ARTIST: j->ok = ym_artist(j->a, &j->artist, &j->tracks, &j->albums, j->err, sizeof j->err); break;
        case LJ_SEARCH: { SearchRes r; memset(&r, 0, sizeof r); j->ok = ym_search(j->q, &r, j->err, sizeof j->err);
            j->tracks = r.tracks; j->albums = r.albums; j->artists = r.artists; j->pls = r.playlists; break; }
        case LJ_SC_SEARCH: { SearchRes r; memset(&r, 0, sizeof r); j->ok = sc_search(j->q, &r, j->err, sizeof j->err);
            j->tracks = r.tracks; j->albums = r.albums; j->artists = r.artists; j->pls = r.playlists; break; }
        case LJ_SC_USER: j->ok = sc_user(j->a + 3, &j->artist, &j->tracks, &j->pls, j->err, sizeof j->err); break;
        case LJ_SC_USERLIST: j->ok = sc_user_list(j->a + 3, atoi(j->b), &j->tracks, j->err, sizeof j->err); break;
        case LJ_SC_PLAYLIST: j->ok = sc_playlist(j->b, &j->pl, &j->tracks, j->err, sizeof j->err); break;
    }
}
static void load_done(Job* jb) {
    LoadJob* j = (LoadJob*)jb;
    List* l = list_get(j->key);
    if (j->gen == l->gen) {
        if (j->ok) {
            l->tracks.free_(); l->albums.free_(); l->pls.free_(); l->artists.free_();
            l->tracks = j->tracks; l->albums = j->albums; l->pls = j->pls; l->artists = j->artists;
            if (j->album) l->album = j->album; if (j->artist) l->artist = j->artist; if (j->pl) l->pl = j->pl;
            l->state = LS_OK; l->t_ok = now_sec();
            if(j->kind==LJ_LIKES) { g_session_offline=false; g_download_network=true; download_sync_likes(l->tracks,S.quality); g_likes_sync_at=now_sec()+300; }
            memset(&j->tracks, 0, sizeof j->tracks); memset(&j->albums, 0, sizeof j->albums); memset(&j->pls, 0, sizeof j->pls); memset(&j->artists, 0, sizeof j->artists);
        } else { l->state = LS_ERR; scopy(l->err, sizeof l->err, j->err[0] ? j->err : "Не удалось загрузить"); }
        if (InterlockedExchange(&g_auth_failed, 0)) { g_state = ST_LOGIN; toast(L"Сессия истекла — войдите снова", I_USER, true); }
        request_redraw();
    }
    j->tracks.free_(); j->albums.free_(); j->pls.free_(); j->artists.free_();
}
static List* list_load(const char* key, int kind, const char* a = "", const char* b = "", const char* q = 0, bool force = false) {
    List* l = list_get(key);
    if (l->state == LS_IDLE || force) {
        l->state = LS_LOADING; l->gen++;
        LoadJob* j = job_new<LoadJob>(load_run, load_done);
        scopy(j->key, sizeof j->key, key); j->kind = kind; scopy(j->a, sizeof j->a, a); scopy(j->b, sizeof j->b, b);
        if (q) scopy(j->q, sizeof j->q, q);
        j->gen = l->gen;
        job_submit(j);
    }
    return l;
}

// lazy track details (likes/playlists contain bare ids)
static Vec<Track*> g_need; static bool g_need_busy;
struct DetJob : Job { Vec<Track*> ts; };
static void need_details(Track* t) { if (t && !t->full && !InterlockedExchange(&t->req, 1)) g_need.push(t); }
static void det_run(Job* jb) {
    DetJob* j = (DetJob*)jb; Vec<Track*> sc = {};
    for (int i = j->ts.n - 1; i >= 0; i--) if (is_sc(j->ts[i])) { sc.push(j->ts[i]); j->ts.remove(i); }
    if (j->ts.n) ym_tracks(&j->ts, 0, j->ts.n);
    if (sc.n) sc_fill(&sc, 0, sc.n);
    for (int i = 0; i < sc.n; i++) if (!sc[i]->full) InterlockedExchange(&sc[i]->req, 0);   // let it retry later
    sc.free_();
}
static void det_done(Job* jb) { DetJob* j = (DetJob*)jb; g_need_busy = false; j->ts.free_(); request_redraw(); }
static void need_pump() {
    if (g_need_busy || !g_need.n) return;
    DetJob* j = job_new<DetJob>(det_run, det_done);
    int n = Min(200, g_need.n);
    // newest requests first (what is on screen right now)
    for (int i = 0; i < n; i++) j->ts.push(g_need[g_need.n - 1 - i]);
    g_need.n -= n;
    g_need_busy = true; job_submit(j);
}

// ---------------- simple fire-and-forget API jobs ----------------
struct ActJob : Job { int kind; Track* t; bool like; bool ok; char s1[160], s2[160]; char type[32]; double played; bool legacy; };
enum { AJ_LIKE, AJ_DISLIKE, AJ_FEEDBACK };
static void act_run(Job* jb) {
    ActJob* j = (ActJob*)jb;
    if (j->kind == AJ_LIKE) j->ok = ym_like(j->t, j->like);
    else if (j->kind == AJ_DISLIKE) j->ok = ym_dislike(j->t);
    else if (j->kind == AJ_FEEDBACK) { ym_wave_feedback(j->s1, j->legacy, j->s2, j->type, j->t, j->played); j->ok = true; }
}
static void act_done(Job* jb) {
    ActJob* j = (ActJob*)jb;
    if(j->kind==AJ_LIKE && j->ok) {
        Download* d=download_find(j->t);
        if(j->like && g_download_auto) { download_add(j->t,S.quality,false,true); download_save(); }
        else if(!j->like && d && !d->manual && (d->state==DL_QUEUED||d->state==DL_ACTIVE)) download_remove(d,false);
    }
    if (j->kind == AJ_LIKE && !j->ok) { set_liked(j->t->id, !j->like); toast(L"Не получилось обновить «Мне нравится»", I_X, true); }
    request_redraw();
}
static void toggle_like(Track* t) {
    if (!t) return;
    if (is_sc(t)) { bool on = sc_fav_toggle(t); toast(on ? L"Добавлено в «Мне нравится» · SoundCloud" : L"Убрано из «Мне нравится»", I_HEART); request_redraw(); return; }
    bool now = !track_liked(t);
    set_liked(t->id, now);
    List* l = list_get("likes");
    if (l->state == LS_OK) { int i = l->tracks.find(t); if (now && i < 0) l->tracks.insert(0, t); else if (!now && i >= 0) l->tracks.remove(i); }
    ActJob* j = job_new<ActJob>(act_run, act_done); j->kind = AJ_LIKE; j->t = t; j->like = now; job_submit(j);
    toast(now ? L"Добавлено в «Мне нравится»" : L"Убрано из «Мне нравится»", I_HEART);
}

static bool room_follow;
static void room_tick();
static void activity_tick();
// ---------------- play queue ----------------
struct Queue {
    Vec<Track*> items, orig; int idx; wchar_t title[128];
    bool wave; char session[160], batch[160]; bool legacy, fetching, starting; u32 wave_gen;
    int errors; double next_due, wave_retry; Track* next_set; bool started_once;
    int wave_source; bool personal_wave, sc_wave_fetching, sc_wave_warned; double sc_wave_retry;
    bool sc_radio, sc_fetching; u32 sc_gen;   // endless queue of SoundCloud related tracks
};
static Queue Q = {};
static Track* q_cur() { return (Q.idx >= 0 && Q.idx < Q.items.n) ? Q.items[Q.idx] : 0; }
static Track* q_peek_next() {
    if (!Q.items.n) return 0;
    if (S.repeat == 2 && !Q.wave) return q_cur();
    if (Q.idx + 1 < Q.items.n) return Q.items[Q.idx + 1];
    if (S.repeat == 1 && !Q.wave) return Q.items[0];
    return 0;
}
static void wave_fetch_more();
static void sc_radio_more();
static void q_update_next() {
    if (room_follow) { eng_set_next(0); Q.next_due=0; return; }
    Track* n = q_peek_next();
    if (n) need_details(n);
    eng_set_next(n); Q.next_set = n; Q.next_due = 0;
    if (Q.wave && ((Q.personal_wave && Q.wave_source==1) || Q.items.n - Q.idx <= 3)) wave_fetch_more();
    if (Q.sc_radio && Q.items.n - Q.idx <= 3) sc_radio_more();
}
static void wave_fb(const char* type, Track* t, double played) {
    if (!Q.wave || !Q.session[0] || !t || is_sc(t)) return;
    ActJob* j = job_new<ActJob>(act_run, act_done); j->kind = AJ_FEEDBACK; j->t = t; j->played = played; j->legacy = Q.legacy;
    scopy(j->s1, sizeof j->s1, Q.session); scopy(j->s2, sizeof j->s2, Q.batch); scopy(j->type, sizeof j->type, type);
    job_submit(j);
}
static void q_play_at(int i, double start_at = 0) {
    if (i < 0 || i >= Q.items.n) return;
    Track* prev = q_cur(); EngState es = eng_state();
    if (Q.wave && prev && es.track == prev && Q.idx != i) wave_fb("skip", prev, es.pos);
    Q.idx = i; Track* t = Q.items[i];
    need_details(t);
    eng_play(t, start_at);
    request_redraw();
}
static void shuffle_vec(Vec<Track*>* v, int from) {
    for (int i = v->n - 1; i > from; i--) { u32 r; BCryptGenRandom(0, (u8*)&r, 4, BCRYPT_USE_SYSTEM_PREFERRED_RNG); int k = from + (int)(r % (u32)(i - from + 1)); Track* t = (*v)[i]; (*v)[i] = (*v)[k]; (*v)[k] = t; }
}
static void q_set(Vec<Track*>* list, int start, const wchar_t* title, bool shuffle) {
    if(room_follow) { toast(L"Откройте Эфир внизу справа и нажмите «Отключиться»",I_USER); return; }
    Q.wave_gen++; Q.starting=Q.fetching=Q.sc_wave_fetching=Q.sc_fetching=false; Q.personal_wave=false; Q.wave_retry=Q.sc_wave_retry=0;
    Q.items.copy_from(*list); Q.orig.copy_from(*list); Q.wave = false; Q.session[0] = 0; Q.errors = 0; Q.sc_radio = false; Q.sc_gen++;
    wcopy(Q.title, 128, title);
    // skip unavailable tracks
    for (int i = Q.items.n - 1; i >= 0; i--) if (Q.items[i]->full && !Q.items[i]->available) { Q.items.remove(i); if (i < start) start--; }
    if (!Q.items.n) { toast(L"Эти треки недоступны", I_X, true); return; }
    start = Clamp(start, 0, Q.items.n - 1);
    if (shuffle || S.shuffle) {
        Track* first = Q.items[start];
        Q.items.remove(start); Q.items.insert(0, first);
        if (shuffle && start == 0) { shuffle_vec(&Q.items, 0); } else shuffle_vec(&Q.items, 1);
        start = 0;
        if (shuffle) S.shuffle = true, settings_changed();
    }
    Q.idx = -1;
    q_play_at(start);
}
static void q_toggle_shuffle() {
    S.shuffle = !S.shuffle; settings_changed();
    if (Q.wave || !Q.items.n) return;
    Track* cur = q_cur();
    if (S.shuffle) { Q.orig.copy_from(Q.items); shuffle_vec(&Q.items, Q.idx + 1); }
    else { Q.items.copy_from(Q.orig); int i = Q.items.find(cur); Q.idx = i >= 0 ? i : 0; }
    q_update_next();
}
static void q_next(bool user) {
    if(room_follow) { if(user) toast(L"Треки переключает ведущий. Выйдите из комнаты для своего управления.", I_USER); return; }
    if (!Q.items.n) return;
    if (Q.idx + 1 < Q.items.n) q_play_at(Q.idx + 1);
    else if (S.repeat >= 1 && !Q.wave) q_play_at(0);
    else if (Q.wave) { wave_fetch_more(); if (user) toast(L"Подбираем следующий трек…", I_WAVE); }
    else if (Q.sc_radio) { sc_radio_more(); if (user) toast(L"Подбираем похожие треки…", I_WAVE); }
}
static void q_prev() {
    if(room_follow) { toast(L"Треки переключает ведущий",I_USER); return; }
    EngState es = eng_state();
    if (es.track && es.pos > 4) { eng_seek(0); return; }
    if (Q.idx > 0) q_play_at(Q.idx - 1); else if (es.track) eng_seek(0);
}
static void q_insert_next(Track* t) {
    if (!Q.items.n) { Vec<Track*> v = {}; v.push(t); q_set(&v, 0, L"Очередь", false); v.free_(); return; }
    Q.items.insert(Q.idx + 1, t); q_update_next(); toast(L"Сыграет следующим", I_LIST);
}
static void q_append(Track* t) {
    if (!Q.items.n) { Vec<Track*> v = {}; v.push(t); q_set(&v, 0, L"Очередь", false); v.free_(); return; }
    Q.items.push(t); if (Q.idx + 1 == Q.items.n - 1) q_update_next(); toast(L"Добавлено в очередь", I_LIST);
}
static void play_pause() {
    if(room_follow) { toast(L"Паузой управляет ведущий. Громкость у каждого своя.",I_USER); return; }
    EngState es = eng_state();
    if (es.track) { eng_pause(!es.paused); request_redraw(); return; }
    if (q_cur()) q_play_at(Q.idx);
}

// ---------------- My Wave: Yandex / mixed / SoundCloud ----------------
#include "personal_wave.h"
static const char* g_div_seed[] = { 0, "settingDiversity:favorite", "settingDiversity:discover", "settingDiversity:popular" };
static const char* g_mood_seed[] = { 0, "settingMoodEnergy:active", "settingMoodEnergy:fun", "settingMoodEnergy:calm", "settingMoodEnergy:sad" };
struct WaveJob : Job { int kind,source; bool personal,recover; char seeds[4][96]; int nseeds; char session[160]; bool legacy; Vec<Track*> recent; WaveBatch wb; bool ok; char err[160]; u32 gen; wchar_t title[128]; };
static void wave_run(Job* jb) {
    WaveJob* j=(WaveJob*)jb;
    if(j->kind==0){const char* sp[4];for(int i=0;i<j->nseeds;i++)sp[i]=j->seeds[i];
        j->ok=ym_wave_new(sp,j->nseeds,&j->wb,j->err,sizeof j->err);
        if(j->ok && !j->wb.legacy)ym_wave_feedback(j->wb.session,false,j->wb.batch,"radioStarted",0,-1);
    }else j->ok=ym_wave_more(j->session,j->legacy,&j->recent,&j->wb);
}
static void wave_done(Job* jb) {
    WaveJob* j=(WaveJob*)jb;
    if(j->gen==Q.wave_gen && !room_follow){
        if(j->kind==0 && !j->recover){
            Q.starting=false;
            if(j->ok && j->wb.tracks.n){
                Q.items.copy_from(j->wb.tracks);Q.orig.clear();Q.wave=true;Q.errors=0;Q.sc_radio=false;Q.sc_gen++;
                Q.personal_wave=j->personal;Q.wave_source=j->source;Q.sc_wave_fetching=false;Q.sc_wave_warned=false;Q.sc_wave_retry=Q.wave_retry=0;
                scopy(Q.session,sizeof Q.session,j->wb.session);scopy(Q.batch,sizeof Q.batch,j->wb.batch);Q.legacy=j->wb.legacy;
                wcopy(Q.title,128,j->title);Q.idx=-1;q_play_at(0);
                if(j->personal && j->source==1)personal_sc_more();
            }else if(j->personal && j->source==1){
                Q.starting=true;Q.sc_wave_fetching=false;Q.wave_retry=now_sec()+15;
                toast(L"Яндекс пока недоступен — попробуем SoundCloud",I_WAVE);personal_sc_more(true,1);
            }else toast_u8(j->err[0]?j->err:"Не удалось запустить волну");
        }else{
            Q.fetching=false;
            if(!j->ok && Q.wave)Q.wave_retry=now_sec()+8;
            if(j->ok && Q.wave){
                if(j->recover){scopy(Q.session,sizeof Q.session,j->wb.session);Q.legacy=j->wb.legacy;}
                if(j->wb.batch[0])scopy(Q.batch,sizeof Q.batch,j->wb.batch);
                int added=0;
                for(int i=0;i<j->wb.tracks.n;i++){
                    Track* t=j->wb.tracks[i];bool dup=false;
                    for(int k=Max(0,Q.idx);k<Q.items.n;k++)if(Q.items[k]==t){dup=true;break;}
                    if(!dup){Q.items.push(t);added++;}
                }
                personal_reweave();
                if(added){Q.wave_retry=0;EngState es=eng_state();if(!es.track)q_play_at(Q.idx+1);else q_update_next();}
                else Q.wave_retry=now_sec()+8;
            }
        }
        request_redraw();
    }
    j->wb.tracks.free_();j->recent.free_();
}
static void wave_start_seeds(const char* const* seeds,int n,const wchar_t* title,int source=0,bool personal=false) {
    if(room_follow){toast(L"Откройте Эфир внизу справа и нажмите «Отключиться»",I_USER);return;}
    Q.wave_gen++;Q.sc_gen++;Q.starting=true;Q.fetching=Q.sc_wave_fetching=Q.sc_fetching=false;Q.wave_retry=Q.sc_wave_retry=0;
    WaveJob* j=job_new<WaveJob>(wave_run,wave_done);j->kind=0;j->gen=Q.wave_gen;j->source=source;j->personal=personal;j->nseeds=Min(n,4);
    for(int i=0;i<j->nseeds;i++)scopy(j->seeds[i],96,seeds[i]);wcopy(j->title,128,title);job_submit(j);request_redraw();
}
static void wave_start() {
    if(room_follow){toast(L"Откройте Эфир внизу справа и нажмите «Отключиться»",I_USER);return;}
    if(S.wave_source==2){
        Q.wave_gen++;Q.sc_gen++;Q.starting=true;Q.fetching=Q.sc_wave_fetching=Q.sc_fetching=false;Q.wave_retry=Q.sc_wave_retry=0;
        personal_sc_more(true,2);return;
    }
    const char* seeds[3];int n=0;seeds[n++]="user:onyourwave";
    if(S.wave_div)seeds[n++]=g_div_seed[S.wave_div];if(S.wave_mood)seeds[n++]=g_mood_seed[S.wave_mood];
    wave_start_seeds(seeds,n,S.wave_source==1?L"Моя волна · Микс":L"Моя волна",S.wave_source,true);
}
static void wave_fetch_more() {
    if(!Q.wave || Q.starting || room_follow)return;
    if(Q.personal_wave && Q.wave_source!=0)personal_sc_more();
    if(Q.wave_source==2 || Q.fetching || now_sec()<Q.wave_retry)return;
    if(Q.personal_wave && Q.wave_source==1 && Q.session[0] && personal_pending(0)>3)return;
    if(!Q.session[0] && !(Q.personal_wave && Q.wave_source==1))return;
    Q.fetching=true;
    WaveJob* j=job_new<WaveJob>(wave_run,wave_done);j->gen=Q.wave_gen;j->source=Q.wave_source;j->personal=Q.personal_wave;
    if(!Q.session[0]){
        j->kind=0;j->recover=true;scopy(j->seeds[j->nseeds++],96,"user:onyourwave");
        if(S.wave_div)scopy(j->seeds[j->nseeds++],96,g_div_seed[S.wave_div]);
        if(S.wave_mood)scopy(j->seeds[j->nseeds++],96,g_mood_seed[S.wave_mood]);
    }else{
        j->kind=1;scopy(j->session,sizeof j->session,Q.session);j->legacy=Q.legacy;
        for(int i=Max(0,Q.idx-4);i<Q.items.n && i<=Q.idx+2;i++)if(!is_sc(Q.items[i]))j->recent.push(Q.items[i]);
    }
    job_submit(j);
}
static bool wave_active(){return Q.wave && Q.personal_wave && Q.wave_source==S.wave_source;}

// ---------------- SoundCloud: similar tracks radio ----------------
struct ScRadioJob : Job { Track* seed; Vec<Track*> out; bool ok, append; u32 gen; };
static void scradio_run(Job* jb) { ScRadioJob* j = (ScRadioJob*)jb; j->ok = sc_related(j->seed, &j->out); }
static void scradio_done(Job* jb) {
    ScRadioJob* j = (ScRadioJob*)jb;
    if (j->append) {
        if (j->gen == Q.sc_gen && Q.sc_radio) {
            Q.sc_fetching = false; int added = 0;
            for (int i = 0; i < j->out.n; i++) { Track* t = j->out[i]; if (Q.items.find(t) < 0) { Q.items.push(t); added++; } }
            if (!j->ok) Q.wave_retry = now_sec() + 6;
            EngState es = eng_state();
            if (added) { if (!es.track) q_play_at(Q.idx + 1); else q_update_next(); }
        }
    } else if (j->gen == Q.sc_gen) {
        Q.starting = false;
        if (j->ok && j->out.n) {
            Vec<Track*> v = {}; if (j->seed->available) v.push(j->seed);
            for (int i = 0; i < j->out.n; i++) v.push(j->out[i]);
            wchar_t ti[160]; swprintf(ti, 160, L"Похожие на «%s»", j->seed->title ? j->seed->title : L"трек");
            bool sh = S.shuffle; S.shuffle = false; q_set(&v, 0, ti, false); S.shuffle = sh;
            Q.sc_radio = true; v.free_();
        } else toast(L"Не удалось подобрать похожие треки", I_X, true);
    }
    j->out.free_(); request_redraw();
}
static void sc_radio_start(Track* t) {
    if(room_follow){toast(L"Откройте Эфир внизу справа и нажмите «Отключиться»",I_USER);return;}
    Q.wave_gen++; Q.sc_wave_fetching=false; Q.sc_fetching=false;
    Q.sc_gen++; Q.starting = true;
    ScRadioJob* j = job_new<ScRadioJob>(scradio_run, scradio_done); j->seed = t; j->gen = Q.sc_gen; job_submit(j);
    toast(L"Подбираем похожие треки", I_WAVE);
}
static void sc_radio_more() {
    if (!Q.sc_radio || Q.sc_fetching || !Q.items.n) return;
    Track* seed = Q.items[Max(0, Min(Q.idx, Q.items.n - 1))]; if (!is_sc(seed)) return;
    Q.sc_fetching = true;
    ScRadioJob* j = job_new<ScRadioJob>(scradio_run, scradio_done); j->seed = seed; j->gen = Q.sc_gen; j->append = true; job_submit(j);
}

// ---------------- engine events ----------------
static wchar_t g_wtitle[300];
static void update_window_title() {
    Track* t = eng_state().track;
    wchar_t buf[300];
    if (t && t->title) swprintf(buf, 300, L"%s — %s · Плавно", t->artists ? t->artists : L"", t->title);
    else wcscpy(buf, L"Плавно");
    if (wcscmp(buf, g_wtitle)) { wcscpy(g_wtitle, buf); SetWindowTextW(g_hwnd, buf); }
}
static Track* g_np_track; static Track* g_np_prev; static double g_np_switch_t, g_np_switch_dur = 0.45; // displayed track (for crossfade visuals)
static void on_engine_event(int ev, Track* t) {
    eng_gc();
    if (ev == EV_STARTED_AUTO || ev == EV_STARTED_MANUAL) {
        if (ev == EV_STARTED_AUTO && Q.wave && g_eng.last_track) wave_fb("trackFinished", g_eng.last_track, g_eng.last_played_sec);
        int i = -1;
        if (Q.idx + 1 < Q.items.n && Q.items[Q.idx + 1] == t && ev == EV_STARTED_AUTO) i = Q.idx + 1;
        else if (q_cur() == t) i = Q.idx;
        else { i = Q.items.find(t); }
        if (i >= 0) Q.idx = i;
        Q.errors = 0; Q.started_once = true;
        wave_fb("trackStarted", t, -1);
        need_details(t);
        if (t != g_np_track) {
            g_np_prev = g_np_track; g_np_track = t; g_np_switch_t = now_sec();
            g_np_switch_dur = (ev == EV_STARTED_AUTO && g_eng.xf_active && g_eng.rate) ? Clamp((double)g_eng.xf_len / g_eng.rate, 0.45, 14.0) : 0.45;
        }
        Q.next_due = now_sec() + 2.0; Q.next_set = 0; // preload the following track a moment later
    } else if (ev == EV_ENDED) {
        if (Q.idx + 1 < Q.items.n || (S.repeat >= 1 && !Q.wave && Q.items.n)) q_next(false);
        else if (Q.wave) wave_fetch_more();
        else if (Q.sc_radio) sc_radio_more();
    } else if (ev == EV_ERROR) {
        Q.errors++;
        int i = Q.items.find(t);
        wchar_t m[200];
        if (t && is_sc(t) && scnet_failed_now()) swprintf(m, 200, L"SoundCloud недоступен — проверьте обход блокировок в настройках");
        else swprintf(m, 200, L"Не удалось воспроизвести «%s»", t && t->title ? t->title : L"трек");
        toast(m, I_X, true, 3);
        if (Q.errors >= 4) { eng_stop(); toast(L"Не удаётся загрузить треки — проверьте соединение", I_X, true, 5); }
        else if (i >= 0) {
            bool was_cur = i == Q.idx;
            Q.items.remove(i);
            if (i < Q.idx) Q.idx--;
            if (was_cur) { if (Q.idx < Q.items.n) q_play_at(Q.idx); else if (Q.wave) wave_fetch_more(); }
            else q_update_next();
        }
    }
    update_window_title();
    request_redraw();
}
static void app_tick() { // periodic work on the UI thread
    room_tick(); activity_tick();
    if (Q.next_due > 0 && now_sec() >= Q.next_due) q_update_next();
    if (Q.wave_retry > 0 && now_sec() >= Q.wave_retry) { Q.wave_retry = 0; if (Q.wave && ((Q.personal_wave && Q.wave_source==1) || Q.items.n - Q.idx <= 3)) wave_fetch_more(); if (Q.sc_radio && Q.items.n - Q.idx <= 3) sc_radio_more(); }
    if(Q.sc_wave_retry>0 && now_sec()>=Q.sc_wave_retry && Q.wave && Q.personal_wave && !Q.starting){Q.sc_wave_retry=0;personal_sc_more();}
    // SoundCloud: remember the working route and the public key between runs
    if (InterlockedExchange(&g_sc_cid_dirty, 0)) { sc_cid_get(S.sc_cid); g_settings_dirty = true; }
    if (g_bp_state == BPS_OK && g_bp_mode == 0 && !g_bp_upstream[0] && S.sc_strategy != (int)g_bp_strategy) { S.sc_strategy = (int)g_bp_strategy; g_settings_dirty = true; }
    if (InterlockedExchange(&g_bp_dirty, 0)) request_redraw();
    need_pump();
    g_download_network=g_state==ST_READY && !g_session_offline;
    download_pump();
    if(g_state==ST_READY && g_download_auto && !g_session_offline && now_sec()>=g_likes_sync_at) {
        g_likes_sync_at=now_sec()+300; List* l=list_get("likes");
        if(l->state!=LS_LOADING) list_load("likes",LJ_LIKES,"","",0,true);
    }
    eng_gc();
}

// ---------------- login flow ----------------
struct LoginState { int step; DeviceCode dc; double t_code, next_poll; bool busy; char err[200]; TextBuf token; bool token_mode; };
static LoginState L_ = {};
struct AuthJob : Job { int kind; DeviceCode dc; int poll; bool ok; char err[200]; char token[512]; };
static void start_session(bool offline=false);
static void auth_run(Job* jb) {
    AuthJob* j = (AuthJob*)jb;
    if (j->kind == 0) { j->ok = ym_device_code(&j->dc); if (!j->ok) scopy(j->err, sizeof j->err, "Не удалось связаться с Яндексом. Проверьте интернет или VPN."); }
    else if (j->kind == 1) { j->poll = ym_device_poll(j->dc.device_code); }
    else if (j->kind == 2) {
        AcquireSRWLockExclusive(&g_tok_lock); scopy(g_token, sizeof g_token, j->token); g_refresh[0] = 0; ReleaseSRWLockExclusive(&g_tok_lock);
        j->ok = ym_account(j->err, sizeof j->err);
        if (j->ok) auth_save();
    } else if (j->kind == 3) { j->ok = ym_account(j->err, sizeof j->err); }
}
static void auth_done(Job* jb) {
    AuthJob* j = (AuthJob*)jb;
    L_.busy = false;
    if (j->kind == 0) {
        if (j->ok) { L_.dc = j->dc; L_.step = 1; L_.t_code = now_sec(); L_.next_poll = now_sec() + L_.dc.interval; L_.err[0] = 0; }
        else scopy(L_.err, sizeof L_.err, j->err);
    } else if (j->kind == 1) {
        if (L_.step != 1) { }
        else if (j->poll == 1) { L_.step = 2; AuthJob* a = job_new<AuthJob>(auth_run, auth_done); a->kind = 3; L_.busy = true; job_submit(a); }
        else if (j->poll == -1) { L_.step = 0; scopy(L_.err, sizeof L_.err, "Код истёк или вход отменён. Попробуйте ещё раз."); }
        else L_.next_poll = now_sec() + L_.dc.interval;
    } else {
        if (j->ok) { L_.step = 0; L_.err[0] = 0; SecureZeroMemory(L_.token.s, sizeof L_.token.s); L_.token.len = L_.token.caret = L_.token.anchor = 0; start_session(); }
        else {
            if ((g_state == ST_CHECKING || g_session_offline) && j->kind == 3 && !strstr(j->err, "заново")) {
                // offline / region problem: keep the session, show the app with an error
                toast_u8(j->err); start_session(true); if(download_count(DL_DONE)) nav_go(P_DOWNLOADS,"","",0,true);
            } else if(g_session_offline && g_state==ST_READY && download_count(DL_DONE)) { toast(L"Можно слушать скачанное. Для сети войдите заново.",I_DOWNLOAD); }
            else { g_state = ST_LOGIN; L_.step = 0; scopy(L_.err, sizeof L_.err, j->err); if (j->kind == 3) auth_clear(); }
        }
    }
    request_redraw();
}
static void login_start_device() { if (L_.busy) return; L_.busy = true; L_.err[0] = 0; AuthJob* j = job_new<AuthJob>(auth_run, auth_done); j->kind = 0; job_submit(j); }
static void login_poll_tick() {
    if (g_state != ST_LOGIN || L_.step != 1 || L_.busy) return;
    if (now_sec() - L_.t_code > L_.dc.expires) { L_.step = 0; scopy(L_.err, sizeof L_.err, "Код истёк. Получите новый."); request_redraw(); return; }
    if (now_sec() >= L_.next_poll) { L_.busy = true; AuthJob* j = job_new<AuthJob>(auth_run, auth_done); j->kind = 1; j->dc = L_.dc; job_submit(j); }
}
static void login_with_token(const wchar_t* tok) {
    char* t = utf8_dup_w(tok);
    char* p = t; while (*p == ' ') p++;
    // accept full redirect URLs too: ...#access_token=XXX&...
    char* at = strstr(p, "access_token="); if (at) p = at + 13;
    char* e = p; while (*e && *e != '&' && *e != ' ' && *e != '\r' && *e != '\n') e++; *e = 0;
    if (strlen(p) < 20) { scopy(L_.err, sizeof L_.err, "Похоже, это не токен"); free(t); return; }
    AuthJob* j = job_new<AuthJob>(auth_run, auth_done); j->kind = 2; scopy(j->token, sizeof j->token, p);
    SecureZeroMemory(t, strlen(t)); free(t);
    L_.busy = true; L_.err[0] = 0; job_submit(j);
}
static void start_session(bool offline) {
    bool ready=g_state==ST_READY; g_state=ST_READY; g_session_offline=offline;
    download_use_account(g_uid); g_download_network=!offline;
    if(!offline) { list_load("likes",LJ_LIKES); list_load("playlists",LJ_PLAYLISTS); }
    g_likes_sync_at=now_sec()+300;
    if(!ready) { g_nnav=1; memset(&g_nav[0],0,sizeof(Nav)); g_nav[0].page=P_WAVE; g_nav_t=now_sec(); }
    request_redraw();
}
static void reconnect_session() {
    if(L_.busy) return; L_.busy=true; AuthJob* j=job_new<AuthJob>(auth_run,auth_done); j->kind=3; job_submit(j);
}

static void logout() {
    download_suspend(); g_session_offline=false;
    eng_stop(); auth_clear();
    Q.items.clear(); Q.idx = -1; Q.wave = false;
    // forget cached lists
    for (int i = 0; i < g_lists.cap; i++) if (g_lists.e[i].h && g_lists.e[i].v) { List* l = (List*)g_lists.e[i].v; l->state = LS_IDLE; l->gen++; l->tracks.clear(); l->pls.clear(); l->albums.clear(); l->artists.clear(); }
    AcquireSRWLockExclusive(&g_db_lock); for (int i = 0; i < g_liked.cap; i++) if (g_liked.e[i].h) g_liked.e[i].v = 0; ReleaseSRWLockExclusive(&g_db_lock);
    g_state = ST_LOGIN; L_.step = 0; L_.err[0] = 0;
    request_redraw();
}
