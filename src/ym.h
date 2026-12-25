// Plavno — Yandex Music API client (unofficial API, same endpoints as the official apps)
#pragma once
#define YM_CLIENT "YandexMusicAndroid/24023621"
#define YM_DESKTOP_CLIENT "YandexMusicDesktopAppWindows/5.95.0"
#define YM_DESKTOP_KEY "kzqU4XhfCaY6B6JTHODeq5"
#define YM_SALT "XGRlBW9FXlekgbPrRHuSiA"
#define YM_CLIENT_ID "23cabbbdc6cd418abb4b39c32c41195d"
#define YM_CLIENT_SECRET "53bc75238f0c4d08a118e51fe9203300"

enum { CODEC_NONE = 0, CODEC_MP3 = 1, CODEC_FLAC = 2, CODEC_AAC = 3 };
enum { SRC_YM = 0, SRC_SC = 1 };
struct ScInfo;
struct Track {
    char id[48]; char album_id[24]; char artist_id[24];
    wchar_t* title; wchar_t* version; wchar_t* artists; wchar_t* album;
    char* cover; int dur_ms;
    bool available, expl, full;
    bool has_r128; float r128_i, r128_tp;
    bool has_fade; float fin0, fin1, fout0, fout1;
    int vol_idx, trk_idx;
    volatile LONG req; // details requested (UI)
    u8 src; bool sc_fav; ScInfo* sc; // SRC_SC: SoundCloud track ("sc:<id>"), details in sc.h; sc_fav = local favourite
    int nart; char art_ids[6][24]; wchar_t* art_names[6]; // every credited artist (the player offers a choice)
    bool restored; // filled from local history: the next server answer replaces the saved fields
};
static inline bool is_sc(const Track* t) { return t && t->src == SRC_SC; }
struct Album { char id[24]; wchar_t* title; wchar_t* artists; char artist_id[24]; char* cover; int year; int count; wchar_t* type; };
struct Artist { char id[24]; wchar_t* name; char* cover; wchar_t* genre; char* url; };
struct Playlist { char uid[24]; char kind[24]; wchar_t* title; int count; char* cover; wchar_t* owner; char* url; bool album; };

static SMap g_tracks, g_albums, g_artists, g_liked;
static SRWLOCK g_db_lock = SRWLOCK_INIT; // guards the maps (UI thread + workers)

static char g_api[256] = "https://api.music.yandex.net";
static char g_oauth[256] = "https://oauth.yandex.ru";
static char g_token[512], g_refresh[512], g_uid[32], g_device_id[40];
static wchar_t g_user_name[128], g_user_login[128];
static bool g_has_plus;
static SRWLOCK g_tok_lock = SRWLOCK_INIT;
static volatile LONG g_auth_failed;

static void track_key(const Track* t, char* out, int cap) { if (t->album_id[0]) snprintf(out, cap, "%s:%s", t->id, t->album_id); else scopy(out, cap, t->id); }
static bool track_liked(const Track* t) { if (t->src == SRC_SC) return t->sc_fav; AcquireSRWLockShared(&g_db_lock); bool r = g_liked.get(t->id) != 0; ReleaseSRWLockShared(&g_db_lock); return r; }
static void set_liked(const char* id, bool v) { AcquireSRWLockExclusive(&g_db_lock); g_liked.put(id, v ? (void*)1 : 0); ReleaseSRWLockExclusive(&g_db_lock); }

static wchar_t* join_names(J* arr) {
    Str s = {};
    JFOR(a, arr) { const char* n = jstr(jget(a, "name")); if (!n[0]) continue; if (s.n) s.add(", "); s.add(n); }
    wchar_t* w = wdup_utf8(s.n ? s.d : ""); s.free_(); return w;
}
static char* dup_cover(const char* u) { return (u && u[0]) ? xstrdup(u) : 0; }

static Track* track_parse(J* t) {
    if (!t || t->type != J_OBJ) return 0;
    char id[48]; if (!jid(jget(t, "id"), id, sizeof id)) return 0;
    AcquireSRWLockExclusive(&g_db_lock);
    Track* tr = (Track*)g_tracks.get(id);
    bool fresh = !tr;
    if (!tr) { tr = (Track*)xcalloc(sizeof(Track)); scopy(tr->id, sizeof tr->id, id); g_tracks.put(id, tr); }
    ReleaseSRWLockExclusive(&g_db_lock);
    J* title = jget(t, "title");
    if (title && (fresh || !tr->title || tr->restored)) {
        tr->restored = false;
        tr->title = wdup_utf8(jstr(title));
        const char* ver = jstr(jget(t, "version"));
        tr->version = ver[0] ? wdup_utf8(ver) : 0;
        tr->artists = join_names(jget(t, "artists"));
        J* ar0 = jat(jget(t, "artists"), 0); jid(jget(ar0, "id"), tr->artist_id, sizeof tr->artist_id);
        { int k = 0; JFOR(a, jget(t, "artists")) { if (k >= 6) break; char aid[24]; if (!jid(jget(a, "id"), aid, sizeof aid) || !aid[0]) continue; scopy(tr->art_ids[k], 24, aid); tr->art_names[k] = wdup_utf8(jstr(jget(a, "name"))); k++; } tr->nart = k; }
        J* al = jat(jget(t, "albums"), 0);
        if (al) {
            jid(jget(al, "id"), tr->album_id, sizeof tr->album_id);
            tr->album = wdup_utf8(jstr(jget(al, "title")));
            J* tp = jget(al, "trackPosition");
            tr->vol_idx = (int)jnum(jget(tp, "volume"), 0); tr->trk_idx = (int)jnum(jget(tp, "index"), 0);
        }
        const char* cv = jstr(jget(t, "coverUri"));
        if (!cv[0] && al) cv = jstr(jget(al, "coverUri"));
        if (!cv[0]) cv = jstr(jget(t, "ogImage"));
        tr->cover = dup_cover(cv);
        tr->dur_ms = (int)jnum(jget(t, "durationMs"), 0);
        tr->available = jbool(jget(t, "available"), true);
        tr->expl = !strcmp(jstr(jget(t, "contentWarning")), "explicit") || jbool(jget(t, "explicit"), false);
        tr->full = true;
    }
    J* r = jget(t, "r128");
    if (r && jget(r, "i")) { tr->has_r128 = true; tr->r128_i = (float)jnum(jget(r, "i"), -14); tr->r128_tp = (float)jnum(jget(r, "tp"), 0); }
    J* f = jget(t, "mixFade"); if (!f || f->type != J_OBJ) f = jget(t, "fade");
    if (f && f->type == J_OBJ && jget(f, "outStart")) {
        tr->has_fade = true;
        tr->fin0 = (float)jnum(jget(f, "inStart"), 0); tr->fin1 = (float)jnum(jget(f, "inStop"), 0);
        tr->fout0 = (float)jnum(jget(f, "outStart"), 0); tr->fout1 = (float)jnum(jget(f, "outStop"), 0);
    }
    return tr;
}
static Track* track_stub(const char* id, const char* album) {
    AcquireSRWLockExclusive(&g_db_lock);
    Track* tr = (Track*)g_tracks.get(id);
    if (!tr) { tr = (Track*)xcalloc(sizeof(Track)); scopy(tr->id, sizeof tr->id, id); tr->available = true; g_tracks.put(id, tr); }
    if (album && album[0] && !tr->album_id[0]) scopy(tr->album_id, sizeof tr->album_id, album);
    ReleaseSRWLockExclusive(&g_db_lock);
    return tr;
}
static Album* album_parse(J* a) {
    if (!a || a->type != J_OBJ) return 0;
    char id[24]; if (!jid(jget(a, "id"), id, sizeof id)) return 0;
    AcquireSRWLockExclusive(&g_db_lock);
    Album* al = (Album*)g_albums.get(id);
    bool fresh = !al;
    if (!al) { al = (Album*)xcalloc(sizeof(Album)); scopy(al->id, sizeof al->id, id); g_albums.put(id, al); }
    ReleaseSRWLockExclusive(&g_db_lock);
    if (fresh || !al->title) {
        al->title = wdup_utf8(jstr(jget(a, "title")));
        al->artists = join_names(jget(a, "artists"));
        jid(jget(jat(jget(a, "artists"), 0), "id"), al->artist_id, sizeof al->artist_id);
        const char* cv = jstr(jget(a, "coverUri")); if (!cv[0]) cv = jstr(jget(a, "ogImage"));
        al->cover = dup_cover(cv);
        al->year = (int)jnum(jget(a, "year"), 0);
        const char* ty = jstr(jget(a, "type"));
        al->type = wdup_utf8(!strcmp(ty, "single") ? "Сингл" : !strcmp(ty, "compilation") ? "Сборник" : !strcmp(ty, "podcast") ? "Подкаст" : "Альбом");
    }
    int c = (int)jnum(jget(a, "trackCount"), 0); if (c) al->count = c;
    return al;
}
static Artist* artist_parse(J* a) {
    if (!a || a->type != J_OBJ) return 0;
    char id[24]; if (!jid(jget(a, "id"), id, sizeof id)) return 0;
    AcquireSRWLockExclusive(&g_db_lock);
    Artist* ar = (Artist*)g_artists.get(id);
    bool fresh = !ar;
    if (!ar) { ar = (Artist*)xcalloc(sizeof(Artist)); scopy(ar->id, sizeof ar->id, id); g_artists.put(id, ar); }
    ReleaseSRWLockExclusive(&g_db_lock);
    if (fresh || !ar->name) {
        ar->name = wdup_utf8(jstr(jget(a, "name")));
        const char* cv = jstr(jget(jget(a, "cover"), "uri")); if (!cv[0]) cv = jstr(jget(a, "ogImage"));
        ar->cover = dup_cover(cv);
        J* g = jat(jget(a, "genres"), 0); ar->genre = g ? wdup_utf8(jstr(g)) : 0;
    }
    return ar;
}
static Playlist* playlist_parse(J* p) {
    if (!p || p->type != J_OBJ) return 0;
    Playlist* pl = (Playlist*)xcalloc(sizeof(Playlist));
    jid(jget(p, "kind"), pl->kind, sizeof pl->kind);
    if (!jid(jget(jget(p, "owner"), "uid"), pl->uid, sizeof pl->uid)) jid(jget(p, "uid"), pl->uid, sizeof pl->uid);
    pl->title = wdup_utf8(jstr(jget(p, "title")));
    pl->count = (int)jnum(jget(p, "trackCount"), 0);
    J* cv = jget(p, "cover");
    const char* u = jstr(jget(cv, "uri"));
    if (!u[0]) u = jstr(jat(jget(cv, "itemsUri"), 0));
    if (!u[0]) u = jstr(jget(p, "ogImage"));
    pl->cover = dup_cover(u);
    const char* on = jstr(jget(jget(p, "owner"), "name")); if (!on[0]) on = jstr(jget(jget(p, "owner"), "login"));
    pl->owner = wdup_utf8(on);
    return pl;
}

// ---------------- requests ----------------
struct ApiRes { int status; HttpRes http; JDoc doc; J* result; J* error; bool ok; bool net_err; };
static void api_free(ApiRes* a) { http_free(&a->http); a->doc.free_(); }
static void auth_save();
static bool ym_refresh_token();
static bool ym_req(ApiRes* out, const char* method, const char* path, const char* body = 0, int kind = 0, const char* client = YM_CLIENT) {
    memset(out, 0, sizeof *out);
    for (int attempt = 0; attempt < 2; attempt++) {
        Str url = {}; if (strncmp(path, "http", 4)) url.add(g_api); url.add(path);
        char tok[512]; AcquireSRWLockShared(&g_tok_lock); scopy(tok, sizeof tok, g_token); ReleaseSRWLockShared(&g_tok_lock);
        Str h = {};
        if (tok[0]) h.addf("Authorization: OAuth %s\r\n", tok);
        h.addf("X-Yandex-Music-Client: %s\r\nAccept-Language: ru\r\n", client);
        if (kind == 1) h.add("Content-Type: application/x-www-form-urlencoded\r\n");
        if (kind == 2) h.add("Content-Type: application/json\r\n");
        bool ok = http_do(method, url.c(), h.c(), body, body ? strlen(body) : 0, &out->http);
        url.free_(); h.free_();
        out->status = out->http.status;
        out->net_err = !ok;
        if (ok && out->status == 401 && attempt == 0 && g_refresh[0] && ym_refresh_token()) { http_free(&out->http); continue; }
        if (ok && out->http.len && jparse(&out->doc, out->http.body, out->http.len)) {
            out->result = jget(out->doc.root, "result");
            out->error = jget(out->doc.root, "error");
        }
        out->ok = ok && out->status >= 200 && out->status < 300 && out->result;
        if (ok && out->status == 401) InterlockedExchange(&g_auth_failed, 1);
        if (!out->ok) LOG("api %s %s -> %d (%s)", method, path, out->status, out->http.body ? Min<size_t>(out->http.len, 300) ? out->http.body : "" : "");
        return out->ok;
    }
    return false;
}
static const char* api_errtext(ApiRes* r) {
    if (r->net_err) return "Нет соединения с Яндекс Музыкой";
    if (r->status == 451) return "Яндекс Музыка недоступна в этом регионе — проверьте VPN";
    if (r->status == 401 || r->status == 403) return "Нужно войти заново";
    return "Яндекс Музыка ответила ошибкой";
}
static bool oauth_post(const char* path, const char* form, JDoc* doc, HttpRes* hr) {
    Str url = {}; url.add(g_oauth); url.add(path);
    bool ok = http_do("POST", url.c(), "Content-Type: application/x-www-form-urlencoded\r\n", form, strlen(form), hr);
    url.free_();
    if (!ok) return false;
    return jparse(doc, hr->body, hr->len);
}
static SRWLOCK g_refresh_lock = SRWLOCK_INIT;
static bool ym_refresh_token() {
    AcquireSRWLockExclusive(&g_refresh_lock);
    char old[512]; AcquireSRWLockShared(&g_tok_lock); scopy(old, sizeof old, g_token); ReleaseSRWLockShared(&g_tok_lock);
    Str f = {}; f.add("grant_type=refresh_token&refresh_token="); url_enc(&f, g_refresh);
    f.add("&client_id=" YM_CLIENT_ID "&client_secret=" YM_CLIENT_SECRET);
    JDoc d; HttpRes hr; bool ok = false;
    if (oauth_post("/token", f.c(), &d, &hr)) {
        const char* at = jstr(jget(d.root, "access_token"));
        if (at[0]) {
            AcquireSRWLockExclusive(&g_tok_lock);
            scopy(g_token, sizeof g_token, at);
            const char* rt = jstr(jget(d.root, "refresh_token")); if (rt[0]) scopy(g_refresh, sizeof g_refresh, rt);
            ReleaseSRWLockExclusive(&g_tok_lock);
            auth_save(); ok = true;
        }
    }
    d.free_(); http_free(&hr); f.free_();
    ReleaseSRWLockExclusive(&g_refresh_lock);
    LOG("token refresh: %d", ok);
    return ok;
}
static void auth_path(wchar_t* p) { swprintf(p, MAX_PATH, L"%s\\auth.bin", g_dir_app); }
static void auth_save() {
    wchar_t p[MAX_PATH]; auth_path(p);
    Str s = {}; s.add("{\"token\":"); json_esc(&s, g_token); s.add(",\"refresh\":"); json_esc(&s, g_refresh); s.add(",\"uid\":"); json_esc(&s,g_uid);
    char* name=utf8_dup_w(g_user_name); char* login=utf8_dup_w(g_user_login);
    s.add(",\"name\":"); json_esc(&s,name); s.add(",\"login\":"); json_esc(&s,login); s.addf(",\"plus\":%s}",g_has_plus?"true":"false"); free(name); free(login);
    dpapi_save(p, s.c()); s.free_();
}
static bool auth_load() {
    wchar_t p[MAX_PATH]; auth_path(p);
    char* t = dpapi_load(p); if (!t) return false;
    JDoc d; bool ok = false;
    if (jparse(&d, t, strlen(t))) { scopy(g_token, sizeof g_token, jstr(jget(d.root, "token"))); scopy(g_refresh, sizeof g_refresh, jstr(jget(d.root, "refresh"))); ok = g_token[0] != 0;
        scopy(g_uid,sizeof g_uid,jstr(jget(d.root,"uid")));
        wchar_t* name=wdup_utf8(jstr(jget(d.root,"name"))); wcopy(g_user_name,COUNT(g_user_name),name); free(name);
        name=wdup_utf8(jstr(jget(d.root,"login"))); wcopy(g_user_login,COUNT(g_user_login),name); free(name); g_has_plus=jbool(jget(d.root,"plus"),false); }
    d.free_(); SecureZeroMemory(t, strlen(t)); free(t); return ok;
}
static void auth_clear() {
    wchar_t p[MAX_PATH]; auth_path(p); DeleteFileW(p);
    AcquireSRWLockExclusive(&g_tok_lock); g_token[0] = g_refresh[0] = 0; ReleaseSRWLockExclusive(&g_tok_lock);
    g_uid[0] = 0; g_user_name[0] = 0; g_user_login[0] = 0; g_has_plus = false;
}

// ---- device code login ----
struct DeviceCode { char device_code[128]; char user_code[32]; char url[160]; int interval; int expires; };
static bool ym_device_code(DeviceCode* dc) {
    memset(dc, 0, sizeof *dc);
    Str f = {}; f.add("client_id=" YM_CLIENT_ID "&device_id="); f.add(g_device_id); f.add("&device_name="); url_enc(&f, "Plavno (Windows)");
    JDoc d; HttpRes hr; bool ok = false;
    if (oauth_post("/device/code", f.c(), &d, &hr)) {
        scopy(dc->device_code, sizeof dc->device_code, jstr(jget(d.root, "device_code")));
        scopy(dc->user_code, sizeof dc->user_code, jstr(jget(d.root, "user_code")));
        scopy(dc->url, sizeof dc->url, jstr(jget(d.root, "verification_url"), "https://ya.ru/device"));
        dc->interval = Max(2, (int)jnum(jget(d.root, "interval"), 5));
        dc->expires = (int)jnum(jget(d.root, "expires_in"), 300);
        ok = dc->device_code[0] && dc->user_code[0];
    }
    d.free_(); http_free(&hr); f.free_();
    return ok;
}
// 1 = authorized, 0 = pending, -1 = expired/denied, -2 = network
static int ym_device_poll(const char* device_code) {
    Str f = {}; f.add("grant_type=device_code&code="); url_enc(&f, device_code); f.add("&client_id=" YM_CLIENT_ID "&client_secret=" YM_CLIENT_SECRET);
    JDoc d; HttpRes hr; int r = -2;
    if (oauth_post("/token", f.c(), &d, &hr)) {
        const char* at = jstr(jget(d.root, "access_token"));
        if (at[0]) {
            AcquireSRWLockExclusive(&g_tok_lock);
            scopy(g_token, sizeof g_token, at); scopy(g_refresh, sizeof g_refresh, jstr(jget(d.root, "refresh_token")));
            ReleaseSRWLockExclusive(&g_tok_lock);
            auth_save(); r = 1;
        } else {
            const char* e = jstr(jget(d.root, "error"));
            r = (!strcmp(e, "authorization_pending") || !strcmp(e, "slow_down")) ? 0 : -1;
        }
    }
    d.free_(); http_free(&hr); f.free_();
    return r;
}
static bool ym_account(char* err, int errcap) {
    ApiRes r; bool ok = ym_req(&r, "GET", "/account/status");
    if (ok) {
        J* acc = jget(r.result, "account");
        jid(jget(acc, "uid"), g_uid, sizeof g_uid);
        const char* name = jstr(jget(acc, "displayName"));
        if (!name[0]) name = jstr(jget(acc, "fullName"));
        if (!name[0]) name = jstr(jget(acc, "firstName"));
        if (!name[0]) name = jstr(jget(acc, "login"), "Вы");
        wchar_t* w = wdup_utf8(name); wcopy(g_user_name, 128, w); free(w);
        w = wdup_utf8(jstr(jget(acc, "login"))); wcopy(g_user_login, 128, w); free(w);
        g_has_plus = jbool(jpath(r.result, "plus.hasPlus"), false);
        ok = g_uid[0] != 0;
        if (!ok) scopy(err, errcap, "Не удалось получить аккаунт — войдите заново");
    } else scopy(err, errcap, api_errtext(&r));
    api_free(&r); if(ok) auth_save(); return ok;
}

// ---- catalog ----
static void parse_track_array(J* arr, Vec<Track*>* out) { JFOR(t, arr) { J* tt = jget(t, "track"); Track* tr = track_parse(tt ? tt : t); if (tr) out->push(tr); } }
static bool ym_tracks(Vec<Track*>* ids_in_out, int from, int count) {
    // fills details for tracks [from, from+count)
    Str b = {}; b.add("track-ids=");
    int n = 0;
    for (int i = from; i < from + count && i < ids_in_out->n; i++) { char k[80]; track_key((*ids_in_out)[i], k, sizeof k); if (n++) b.add("%2C"); url_enc(&b, k); }
    b.add("&with-positions=false");
    ApiRes r; bool ok = ym_req(&r, "POST", "/tracks", b.c(), 1);
    if (ok) JFOR(t, r.result) track_parse(t);
    api_free(&r); b.free_(); return ok;
}
static bool ym_likes(Vec<Track*>* out, char* err, int errcap) {
    Str p = {}; p.addf("/users/%s/likes/tracks?if-modified-since-revision=0", g_uid);
    ApiRes r; bool ok = ym_req(&r, "GET", p.c()); p.free_();
    if (ok) {
        AcquireSRWLockExclusive(&g_db_lock); for(int i=0;i<g_liked.cap;i++) if(g_liked.e[i].h) g_liked.e[i].v=0; ReleaseSRWLockExclusive(&g_db_lock);
        JFOR(t, jpath(r.result, "library.tracks")) {
            char id[48], al[24]; jid(jget(t, "id"), id, sizeof id); jid(jget(t, "albumId"), al, sizeof al);
            if (!id[0]) continue;
            Track* tr = track_stub(id, al); out->push(tr); set_liked(id, true);
        }
    } else scopy(err, errcap, api_errtext(&r));
    api_free(&r); return ok;
}
static bool ym_playlists(Vec<Playlist*>* out, char* err, int errcap) {
    Str p = {}; p.addf("/users/%s/playlists/list", g_uid);
    ApiRes r; bool ok = ym_req(&r, "GET", p.c()); p.free_();
    if (ok) JFOR(pl, r.result) { Playlist* x = playlist_parse(pl); if (x) out->push(x); }
    else scopy(err, errcap, api_errtext(&r));
    api_free(&r); return ok;
}
static bool ym_playlist_tracks(const char* uid, const char* kind, Vec<Track*>* out, char* err, int errcap) {
    Str p = {}; p.addf("/users/%s/playlists/%s", uid, kind);
    ApiRes r; bool ok = ym_req(&r, "GET", p.c()); p.free_();
    if (ok) {
        Vec<Track*> stubs = {};
        JFOR(it, jget(r.result, "tracks")) {
            J* t = jget(it, "track");
            if (t) { Track* tr = track_parse(t); if (tr) out->push(tr); }
            else { char id[48], al[24]; jid(jget(it, "id"), id, sizeof id); jid(jget(it, "albumId"), al, sizeof al); if (id[0]) { Track* tr = track_stub(id, al); out->push(tr); if (!tr->full) stubs.push(tr); } }
        }
        for (int i = 0; i < stubs.n; i += 200) ym_tracks(&stubs, i, 200);
        stubs.free_();
    } else scopy(err, errcap, api_errtext(&r));
    api_free(&r); return ok;
}
struct SearchRes { Vec<Track*> tracks; Vec<Album*> albums; Vec<Artist*> artists; Vec<Playlist*> playlists; };
static bool ym_search(const char* text, SearchRes* out, char* err, int errcap) {
    Str p = {}; p.add("/search?text="); url_enc(&p, text); p.add("&nocorrect=false&type=all&page=0&playlist-in-best=true");
    ApiRes r; bool ok = ym_req(&r, "GET", p.c()); p.free_();
    if (ok) {
        JFOR(t, jpath(r.result, "tracks.results")) { Track* x = track_parse(t); if (x) out->tracks.push(x); }
        JFOR(a, jpath(r.result, "albums.results")) { Album* x = album_parse(a); if (x) out->albums.push(x); }
        JFOR(a, jpath(r.result, "artists.results")) { Artist* x = artist_parse(a); if (x) out->artists.push(x); }
        JFOR(a, jpath(r.result, "playlists.results")) { Playlist* x = playlist_parse(a); if (x) out->playlists.push(x); }
    } else scopy(err, errcap, api_errtext(&r));
    api_free(&r); return ok;
}
static bool ym_album(const char* id, Album** alb, Vec<Track*>* out, char* err, int errcap) {
    Str p = {}; p.addf("/albums/%s/with-tracks", id);
    ApiRes r; bool ok = ym_req(&r, "GET", p.c()); p.free_();
    if (ok) {
        *alb = album_parse(r.result);
        JFOR(vol, jget(r.result, "volumes")) JFOR(t, vol) { Track* x = track_parse(t); if (x) out->push(x); }
    } else scopy(err, errcap, api_errtext(&r));
    api_free(&r); return ok;
}
static bool ym_artist(const char* id, Artist** art, Vec<Track*>* tracks, Vec<Album*>* albums, char* err, int errcap) {
    Str p = {}; p.addf("/artists/%s/brief-info", id);
    ApiRes r; bool ok = ym_req(&r, "GET", p.c()); p.free_();
    if (ok) {
        *art = artist_parse(jget(r.result, "artist"));
        JFOR(t, jget(r.result, "popularTracks")) { Track* x = track_parse(t); if (x) tracks->push(x); }
        JFOR(a, jget(r.result, "albums")) { Album* x = album_parse(a); if (x) albums->push(x); }
        if (!albums->n) JFOR(a, jget(r.result, "alsoAlbums")) { Album* x = album_parse(a); if (x) albums->push(x); }
    } else scopy(err, errcap, api_errtext(&r));
    api_free(&r); return ok;
}
static bool ym_like(Track* t, bool like) {
    Str p = {}; p.addf("/users/%s/likes/tracks/%s", g_uid, like ? "add-multiple" : "remove");
    char k[80]; track_key(t, k, sizeof k);
    Str b = {}; b.add("track-ids="); url_enc(&b, k);
    ApiRes r; bool ok = ym_req(&r, "POST", p.c(), b.c(), 1);
    api_free(&r); p.free_(); b.free_(); return ok;
}
static bool ym_dislike(Track* t) {
    Str p = {}; p.addf("/users/%s/dislikes/tracks/add-multiple", g_uid);
    char k[80]; track_key(t, k, sizeof k);
    Str b = {}; b.add("track-ids="); url_enc(&b, k);
    ApiRes r; bool ok = ym_req(&r, "POST", p.c(), b.c(), 1);
    api_free(&r); p.free_(); b.free_(); return ok;
}

// ---- My Wave (rotor sessions) ----
struct WaveBatch { char session[160]; char batch[160]; Vec<Track*> tracks; bool legacy; };
static void parse_sequence(J* seq, Vec<Track*>* out) { JFOR(it, seq) { Track* x = track_parse(jget(it, "track")); if (x && x->available) out->push(x); if (x && jbool(jget(it, "liked"), false)) set_liked(x->id, true); } }
static bool ym_wave_new(const char* const* seeds, int nseeds, WaveBatch* out, char* err, int errcap) {
    Str b = {}; b.add("{\"seeds\":[");
    for (int i = 0; i < nseeds; i++) { if (i) b.addc(','); json_esc(&b, seeds[i]); }
    b.add("],\"includeTracksInResponse\":true}");
    ApiRes r; bool ok = ym_req(&r, "POST", "/rotor/session/new", b.c(), 2); b.free_();
    if (ok) {
        scopy(out->session, sizeof out->session, jstr(jget(r.result, "radioSessionId")));
        scopy(out->batch, sizeof out->batch, jstr(jget(r.result, "batchId")));
        parse_sequence(jget(r.result, "sequence"), &out->tracks);
        ok = out->session[0] && out->tracks.n;
    }
    if (!ok) {
        // legacy station API fallback
        api_free(&r);
        Str p = {}; p.addf("/rotor/station/%s/tracks?settings2=true", nseeds ? seeds[0] : "user:onyourwave");
        ok = ym_req(&r, "GET", p.c()); p.free_();
        if (ok) {
            out->legacy = true; scopy(out->session, sizeof out->session, nseeds ? seeds[0] : "user:onyourwave");
            scopy(out->batch, sizeof out->batch, jstr(jget(r.result, "batchId")));
            parse_sequence(jget(r.result, "sequence"), &out->tracks);
            ok = out->tracks.n > 0;
        }
        if (!ok) scopy(err, errcap, api_errtext(&r));
    }
    api_free(&r); return ok;
}
static bool ym_wave_more(const char* session, bool legacy, Vec<Track*>* recent, WaveBatch* out) {
    ApiRes r; bool ok;
    if (!legacy) {
        Str b = {}; b.add("{\"queue\":[");
        for (int i = 0; i < recent->n; i++) { char k[80]; track_key((*recent)[i], k, sizeof k); if (i) b.addc(','); json_esc(&b, k); }
        b.add("]}");
        Str p = {}; p.addf("/rotor/session/%s/tracks", session);
        ok = ym_req(&r, "POST", p.c(), b.c(), 2); b.free_(); p.free_();
    } else {
        Str p = {}; p.addf("/rotor/station/%s/tracks?settings2=true", session);
        if (recent->n) { p.add("&queue="); p.add((*recent)[recent->n - 1]->id); }
        ok = ym_req(&r, "GET", p.c()); p.free_();
    }
    if (ok) { scopy(out->batch, sizeof out->batch, jstr(jget(r.result, "batchId"))); parse_sequence(jget(r.result, "sequence"), &out->tracks); }
    api_free(&r); return ok && out->tracks.n;
}
static void ym_wave_feedback(const char* session, bool legacy, const char* batch, const char* type, Track* t, double played) {
    char ts[40]; iso_now(ts, sizeof ts);
    char k[80] = ""; if (t) track_key(t, k, sizeof k);
    Str b = {}; Str p = {};
    if (!legacy) {
        b.add("{\"event\":{\"type\":"); json_esc(&b, type); b.add(",\"timestamp\":"); json_esc(&b, ts);
        if (t) { b.add(",\"trackId\":"); json_esc(&b, k); }
        if (played >= 0) b.addf(",\"totalPlayedSeconds\":%.1f", played);
        b.add("}");
        if (batch && batch[0]) { b.add(",\"batchId\":"); json_esc(&b, batch); }
        b.add("}");
        p.addf("/rotor/session/%s/feedback", session);
    } else {
        b.add("{\"type\":"); json_esc(&b, type); b.add(",\"timestamp\":"); json_esc(&b, ts);
        if (t) { b.add(",\"trackId\":"); json_esc(&b, k); }
        if (played >= 0) b.addf(",\"totalPlayedSeconds\":%.1f", played);
        b.add("}");
        p.addf("/rotor/station/%s/feedback", session);
        if (batch && batch[0]) { p.add("?batch-id="); url_enc(&p, batch); }
    }
    ApiRes r; ym_req(&r, "POST", p.c(), b.c(), 2); api_free(&r); b.free_(); p.free_();
}

// ---- stream URL resolve ----
struct StreamInfo { char url[4096]; int codec; bool enc; u8 key[16]; int bitrate; bool preview; int dur_ms; };
static bool ym_file_info(Track* t, int quality, StreamInfo* si) {
    const char* q = quality == 0 ? "lossless" : quality == 1 ? "hq" : "nq";
    const char* codecs_list = quality == 0 ? "flac,mp3" : "mp3";
    const char* codecs_join = quality == 0 ? "flacmp3" : "mp3";
    const char* transport = "raw";
    char ts[24]; snprintf(ts, sizeof ts, "%lld", (long long)unix_now());
    Str msg = {}; msg.add(ts); msg.add(t->id); msg.add(q); msg.add(codecs_join); msg.add(transport);
    char sig[64]; hmac_sha256_b64(YM_DESKTOP_KEY, msg.c(), sig); msg.free_();
    size_t sl = strlen(sig); if (sl) sig[sl - 1] = 0;
    Str p = {}; p.addf("/get-file-info?ts=%s&trackId=", ts); url_enc(&p, t->id);
    p.addf("&quality=%s&codecs=", q); url_enc(&p, codecs_list); p.addf("&transports=%s&sign=", transport); url_enc(&p, sig);
    ApiRes r; bool ok = ym_req(&r, "GET", p.c(), 0, 0, YM_DESKTOP_CLIENT); p.free_();
    if (ok) {
        J* di = jget(r.result, "downloadInfo");
        const char* url = jstr(jget(di, "url"));
        if (!url[0]) url = jstr(jat(jget(di, "urls"), 0));
        const char* codec = jstr(jget(di, "codec"));
        si->codec = !strcmp(codec, "flac") ? CODEC_FLAC : !strcmp(codec, "mp3") ? CODEC_MP3 : CODEC_NONE;
        si->bitrate = (int)jnum(jget(di, "bitrate"), 0);
        si->enc = !strcmp(jstr(jget(di, "transport")), "encraw");
        si->preview=jbool(jget(di,"preview"),false)||jbool(jget(di,"isPreview"),false);
        const char* key = jstr(jget(di, "key"));
        if (si->enc) { if (strlen(key) < 32 || !hex_decode(key, si->key, 16)) si->enc = false, si->codec = CODEC_NONE; }
        scopy(si->url, sizeof si->url, url);
        ok = url[0] && si->codec != CODEC_NONE;
    }
    api_free(&r); return ok;
}
static bool ym_download_info(Track* t, int quality, StreamInfo* si) {
    Str p = {}; p.addf("/tracks/%s/download-info", t->id);
    ApiRes r; bool ok = ym_req(&r, "GET", p.c()); p.free_();
    const char* best = 0; int bestbr = 0;
    if (ok) JFOR(d, r.result) {
        if (strcmp(jstr(jget(d, "codec")), "mp3") || jbool(jget(d, "preview"), false)) continue;
        int br = (int)jnum(jget(d, "bitrateInKbps"), 0);
        bool better = quality == 2 ? (!best || abs(br - 192) < abs(bestbr - 192)) : br > bestbr;
        if (better) { best = jstr(jget(d, "downloadInfoUrl")); bestbr = br; }
    }
    ok = false;
    if (best && best[0]) {
        HttpRes x; char* bestc = xstrdup(best);
        if (http_do("GET", bestc, 0, 0, 0, &x) && x.status == 200 && x.body) {
            auto tag = [&](const char* name, char* out, int cap) {
                char o[32], c[32]; snprintf(o, 32, "<%s>", name); snprintf(c, 32, "</%s>", name);
                const char* a = strstr(x.body, o); const char* b = a ? strstr(a, c) : 0;
                out[0] = 0; if (a && b) { a += strlen(o); int n = Min((int)(b - a), cap - 1); memcpy(out, a, n); out[n] = 0; }
            };
            char host[256], path[2048], tsv[64], s[128];
            tag("host", host, sizeof host); tag("path", path, sizeof path); tag("ts", tsv, sizeof tsv); tag("s", s, sizeof s);
            if (host[0] && path[0]) {
                Str m = {}; m.add(YM_SALT); m.add(path + 1); m.add(s);
                char sign[33]; md5_hex(m.c(), sign); m.free_();
                snprintf(si->url, sizeof si->url, "%s://%s/get-mp3/%s/%s%s", strncmp(g_api, "http://", 7) ? "https" : "http", host, sign, tsv, path);
                si->codec = CODEC_MP3; si->bitrate = bestbr; si->enc = false; ok = true;
            }
        }
        http_free(&x); free(bestc);
    }
    api_free(&r); return ok;
}
static bool ym_resolve(Track* t, int quality, StreamInfo* si) {
    memset(si, 0, sizeof *si);
    if (ym_file_info(t, quality, si)) return true;
    LOG("file-info failed for %s, trying download-info", t->id);
    memset(si, 0, sizeof *si);
    return ym_download_info(t, quality, si);
}
static void cover_url(const char* uri, int px, char* out, int cap) {
    if (strstr(uri, "sndcdn.com/")) { // SoundCloud: named sizes instead of WxH
        const char* nm = px <= 100 ? "large" : px <= 300 ? "t300x300" : "t500x500";
        Str o = {}; const char* p = strstr(uri, "%%");
        if (p) { o.add(uri, (int)(p - uri)); o.add(nm); o.add(p + 2); } else o.add(uri);
        scopy(out, cap, o.c()); o.free_(); return;
    }
    static const int sizes[] = { 50, 100, 200, 300, 400, 600, 800, 1000 };
    int s = 1000; for (int i = 0; i < COUNT(sizes); i++) if (sizes[i] >= px) { s = sizes[i]; break; }
    char sz[24]; snprintf(sz, sizeof sz, "%dx%d", s, s);
    Str o = {};
    if (strncmp(uri, "http", 4)) o.add(strncmp(g_api, "http://", 7) ? "https://" : "http://");
    const char* p = strstr(uri, "%%");
    if (p) { o.add(uri, (int)(p - uri)); o.add(sz); o.add(p + 2); } else o.add(uri);
    scopy(out, cap, o.c()); o.free_();
}
