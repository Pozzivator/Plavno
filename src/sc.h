// Plavno — SoundCloud: public api-v2 with the web client_id (no account needed): search, authors, playlists,
// related tracks, local favourites and HLS stream resolution (AAC in fMP4, legacy MP3).
// Label uploads that are only offered as encrypted HLS (DRM) are shown as unavailable and are never decrypted.
#pragma once
#define SC_API "https://api-v2.soundcloud.com"
#define SC_FALLBACK_CID "swtEGNKrP2w6Z5B8DVvAurWCwNQBlgMd"
#define SC_HDRS "Accept: application/json, text/javascript, */*; q=0.01\r\nOrigin: https://soundcloud.com\r\nReferer: https://soundcloud.com/\r\n"
enum { SCT_AAC_HQ, SCT_AAC_LQ, SCT_MP3_HLS, SCT_MP3, SCT_N };
struct ScInfo { char* permalink; char* auth; char* tr[SCT_N]; int kbps[SCT_N]; char* user_url; bool snipped, drm, blocked, known; double fetched; };   // known: availability restored from disk
static char g_sc_cid[40]; static SRWLOCK g_sc_lock = SRWLOCK_INIT, g_sc_refresh_lock = SRWLOCK_INIT; static volatile LONG g_sc_cid_dirty;
static Vec<Track*> g_sc_favs; static u32 g_sc_fav_rev;   // UI thread

// ---------------- client_id (public web key, rotates rarely) ----------------
static bool sc_find_cid(const char* body, char* out) {
    static const char* keys[] = { "client_id:\"", "client_id=\"", "\"client_id\":\"", "client_id=" };
    for (int k = 0; k < 4; k++) for (const char* p = body; (p = strstr(p, keys[k])); ) {
        p += strlen(keys[k]); int n = 0; while (n < 40 && ((p[n] >= '0' && p[n] <= '9') || (p[n] >= 'a' && p[n] <= 'z') || (p[n] >= 'A' && p[n] <= 'Z'))) n++;
        if (n == 32) { memcpy(out, p, 32); out[32] = 0; return true; }
    }
    return false;
}
static bool sc_discover_cid(char* out) {
    HttpRes r; bool ok = http_do("GET", "https://soundcloud.com/", "Accept: text/html\r\n", 0, 0, &r, 0, 0, 0, 0, 12000) && r.status == 200;
    Vec<char*> urls = {};
    if (ok) for (const char* q = r.body; (q = strstr(q, "https://a-v2.sndcdn.com/assets/")); q++) { const char* e = strchr(q, '"'); if (e && e - q < 200) urls.push(xstrndup(q, e - q)); }
    http_free(&r);
    bool found = false;
    for (int i = urls.n - 1, tries = 0; i >= 0 && !found && tries < 6; i--, tries++) {
        HttpRes a; if (http_do("GET", urls[i], 0, 0, 0, &a, 0, 0, 0, 0, 15000) && a.status == 200) found = sc_find_cid(a.body, out);
        http_free(&a);
    }
    for (int i = 0; i < urls.n; i++) free(urls[i]);
    urls.free_();
    LOG("soundcloud client_id discovery: %d", found);
    return found;
}
static void sc_cid_get(char* out) { AcquireSRWLockShared(&g_sc_lock); scopy(out, 40, g_sc_cid[0] ? g_sc_cid : SC_FALLBACK_CID); ReleaseSRWLockShared(&g_sc_lock); }
static void sc_cid_set(const char* v) { AcquireSRWLockExclusive(&g_sc_lock); scopy(g_sc_cid, sizeof g_sc_cid, v); ReleaseSRWLockExclusive(&g_sc_lock); }
static bool sc_cid_refresh(const char* bad) {   // after 401/403: one thread rediscovers, the others reuse its result
    AcquireSRWLockExclusive(&g_sc_refresh_lock);
    char cur[40]; sc_cid_get(cur); bool changed = strcmp(cur, bad) != 0;
    if (!changed) { char fresh[40]; if (sc_discover_cid(fresh) && strcmp(fresh, bad)) { sc_cid_set(fresh); InterlockedExchange(&g_sc_cid_dirty, 1); changed = true; } }
    ReleaseSRWLockExclusive(&g_sc_refresh_lock);
    return changed;
}

// ---------------- requests ----------------
struct ScRes { int status; HttpRes http; JDoc doc; bool ok; };
static void sc_free(ScRes* r) { http_free(&r->http); r->doc.free_(); }
static bool sc_get(ScRes* out, const char* path) {
    memset(out, 0, sizeof *out); scnet_wait();
    for (int attempt = 0; attempt < 3; attempt++) {
        char cid[40]; sc_cid_get(cid);
        Str u = {}; if (strncmp(path, "http", 4)) u.add(SC_API); u.add(path);
        u.add(strchr(path, '?') ? "&" : "?"); u.add("client_id="); u.add(cid); u.add("&app_locale=en");
        http_free(&out->http); out->doc.free_();
        bool ok = http_do("GET", u.c(), SC_HDRS, 0, 0, &out->http, 0, 0, 0, 0, 15000); u.free_();
        out->status = ok ? out->http.status : 0;
        if (ok && out->status == 200) { out->ok = jparse(&out->doc, out->http.body, out->http.len) && out->doc.root; return out->ok; }
        if (!ok) { LOG("soundcloud request failed: err %lu", out->http.err); scnet_failed(); if (attempt == 0) { scnet_wait(); continue; } break; }
        if ((out->status == 401 || out->status == 403) && attempt == 0 && sc_cid_refresh(cid)) continue;
        if (out->status == 429 || out->status >= 500) { Sleep(700 * (attempt + 1)); continue; }
        break;
    }
    return false;
}
static void sc_err(const ScRes* r, char* err, int cap) {
    if (r->status == 0) scopy(err, cap, "Нет связи с SoundCloud. Проверьте интернет или способ подключения в настройках");
    else if (r->status == 401 || r->status == 403) scopy(err, cap, "SoundCloud отклонил запрос — попробуйте позже");
    else if (r->status == 404) scopy(err, cap, "Не найдено на SoundCloud");
    else if (r->status == 429) scopy(err, cap, "SoundCloud просит подождать — повторите через минуту");
    else snprintf(err, cap, "Ошибка SoundCloud (%d)", r->status);
}

// ---------------- parsing ----------------
static char* sc_art(const char* u) {   // "...-large.jpg" -> "...-%%.jpg" (cover_url picks the size)
    if (!u || !u[0]) return 0;
    const char* p = strstr(u, "-large.");
    if (!p) return xstrdup(u);
    Str s = {}; s.add(u, (int)(p - u) + 1); s.add("%%"); s.add(p + 6); char* r = xstrdup(s.c()); s.free_(); return r;
}
static const char* sc_num(const Track* t) { return t->id + 3; } // "sc:123" -> "123"
static Track* sc_track_parse(J* t) {
    if (!t || t->type != J_OBJ) return 0;
    char num[24]; if (!jid(jget(t, "id"), num, sizeof num)) return 0;
    char id[48]; snprintf(id, sizeof id, "sc:%s", num);
    AcquireSRWLockExclusive(&g_db_lock);
    Track* tr = (Track*)g_tracks.get(id);
    if (!tr) { tr = (Track*)xcalloc(sizeof(Track)); scopy(tr->id, sizeof tr->id, id); tr->src = SRC_SC; tr->available = true; g_tracks.put(id, tr); }
    if (!tr->sc) tr->sc = (ScInfo*)xcalloc(sizeof(ScInfo));
    ReleaseSRWLockExclusive(&g_db_lock);
    J* title = jget(t, "title");
    if (!title || title->type != J_STR) return tr;   // stub (playlists): details are fetched in batches
    ScInfo* si = tr->sc; J* u = jget(t, "user");
    if (!tr->full) {   // display fields never change once set: the UI reads them without locks
        tr->title = wdup_utf8(jstr(title));
        tr->artists = wdup_utf8(jstr(jget(u, "username"), "SoundCloud"));
        char uid[20]; if (jid(jget(u, "id"), uid, sizeof uid)) snprintf(tr->artist_id, sizeof tr->artist_id, "sc:%s", uid);
        const char* art = jstr(jget(t, "artwork_url")); if (!art[0]) art = jstr(jget(u, "avatar_url"));
        tr->cover = sc_art(art);
        tr->dur_ms = (int)jnum(jget(t, "duration"), 0);
        tr->expl = jbool(jpath(t, "publisher_metadata.explicit"), false);
        si->permalink = xstrdup(jstr(jget(t, "permalink_url")));
        si->user_url = xstrdup(jstr(jget(u, "permalink_url")));
        tr->full = true;
    }
    J* media = jget(t, "media");
    if (media) {   // stream data is refreshable; previous strings are leaked on purpose (a stream thread may hold them)
        const char* au = jstr(jget(t, "track_authorization")); if (au[0]) si->auth = xstrdup(au);
        char* nt[SCT_N] = {}; int kb[SCT_N] = {}; bool drm = false, snipped = false;
        JFOR(x, jget(media, "transcodings")) {
            const char* url = jstr(jget(x, "url")); const char* preset = jstr(jget(x, "preset"));
            J* f = jget(x, "format"); const char* proto = jstr(jget(f, "protocol")); const char* mime = jstr(jget(f, "mime_type"));
            if (!url[0]) continue;
            if (strstr(proto, "encrypted")) { drm = true; continue; }
            bool mp3 = !strcmp(mime, "audio/mpeg") || !strncmp(mime, "audio/mpeg;", 11);
            int k = -1, kbps = 0;
            if (!strcmp(proto, "hls") && !strncmp(mime, "audio/mp4", 9)) { const char* q = strstr(preset, "aac_"); kbps = q ? atoi(q + 4) : 160; k = kbps < 128 ? SCT_AAC_LQ : SCT_AAC_HQ; }
            else if (!strcmp(proto, "hls") && mp3) { k = SCT_MP3_HLS; kbps = 128; }
            else if (!strcmp(proto, "progressive") && mp3) { k = SCT_MP3; kbps = 128; }
            if (k < 0 || (nt[k] && kb[k] >= kbps)) continue;   // opus / ABR masters are skipped
            if (jbool(jget(x, "snipped"), false)) snipped = true;
            nt[k] = xstrdup(url); kb[k] = kbps;
        }
        bool any = false;
        for (int k = 0; k < SCT_N; k++) { si->tr[k] = nt[k]; si->kbps[k] = kb[k]; any |= nt[k] != 0; }
        const char* pol = jstr(jget(t, "policy"));
        si->blocked = !strcmp(pol, "BLOCK"); si->snipped = snipped || !strcmp(pol, "SNIP"); si->drm = drm && !any;
        tr->available = any && !si->blocked && jbool(jget(t, "streamable"), true);
        si->fetched = now_sec();
    }
    return tr;
}
static void sc_count_text(int n, const wchar_t* one, const wchar_t* few, const wchar_t* many, wchar_t* out, int cap) {
    if (n >= 1000000) swprintf(out, cap, L"%.1f млн %s", n / 1e6, many);
    else if (n >= 10000) swprintf(out, cap, L"%d тыс. %s", n / 1000, many);
    else swprintf(out, cap, L"%d %s", n, plural_ru(n, one, few, many));
}
static Artist* sc_user_parse(J* u) {
    if (!u || u->type != J_OBJ) return 0;
    char num[20]; if (!jid(jget(u, "id"), num, sizeof num)) return 0;
    char id[24]; snprintf(id, sizeof id, "sc:%s", num);
    AcquireSRWLockExclusive(&g_db_lock);
    Artist* a = (Artist*)g_artists.get(id);
    if (!a) { a = (Artist*)xcalloc(sizeof(Artist)); scopy(a->id, sizeof a->id, id); g_artists.put(id, a); }
    ReleaseSRWLockExclusive(&g_db_lock);
    if (!a->name && jget(u, "username")) {
        a->cover = sc_art(jstr(jget(u, "avatar_url")));
        wchar_t g[80]; sc_count_text((int)jnum(jget(u, "followers_count"), 0), L"подписчик", L"подписчика", L"подписчиков", g, COUNT(g));
        a->genre = xwcsdup(g);
        a->name = wdup_utf8(jstr(jget(u, "username")));
    }
    if (!a->url) { const char* pu = jstr(jget(u, "permalink_url")); if (pu[0]) a->url = xstrdup(pu); }
    return a;
}
static Playlist* sc_playlist_parse(J* p) {
    if (!p || p->type != J_OBJ) return 0;
    char num[24]; if (!jid(jget(p, "id"), num, sizeof num)) return 0;
    Playlist* pl = (Playlist*)xcalloc(sizeof(Playlist)); scopy(pl->uid, sizeof pl->uid, "sc"); scopy(pl->kind, sizeof pl->kind, num);
    pl->title = wdup_utf8(jstr(jget(p, "title"))); pl->count = (int)jnum(jget(p, "track_count"), 0);
    const char* art = jstr(jget(p, "artwork_url"));
    if (!art[0]) art = jstr(jget(jat(jget(p, "tracks"), 0), "artwork_url"));
    if (!art[0]) art = jstr(jpath(p, "user.avatar_url"));
    pl->cover = sc_art(art); pl->owner = wdup_utf8(jstr(jpath(p, "user.username")));
    const char* pu = jstr(jget(p, "permalink_url")); if (pu[0]) pl->url = xstrdup(pu);
    const char* st = jstr(jget(p, "set_type")); pl->album = (st[0] && strcmp(st, "playlist")) || jbool(jget(p, "is_album"));
    return pl;
}
static void sc_parse_tracks(J* arr, Vec<Track*>* out) {
    JFOR(x, arr) { J* t = jget(x, "track"); Track* tr = sc_track_parse(t ? t : x); if (tr && out->find(tr) < 0) out->push(tr); }
}
// playable tracks first (stable): label uploads behind DRM stay visible at the end
static void sc_playable_first(Vec<Track*>* v) {
    Vec<Track*> bad = {}; int w = 0;
    for (int i = 0; i < v->n; i++) { Track* t = (*v)[i]; if (t->full && !t->available) bad.push(t); else (*v)[w++] = t; }
    v->n = w; for (int i = 0; i < bad.n; i++) v->push(bad[i]); bad.free_();
}
// details for stub tracks (≤ 50 ids per request); extra: "&playlistId=…&playlistSecretToken=…" for private playlists
// stale: also tracks known only from a saved copy (no fresh availability yet)
static bool sc_fill(Vec<Track*>* v, int from, int count, const char* extra = 0, bool stale = false) {
    bool ok = true; int end = Min(v->n, from + count);
    for (int i = from; i < end; ) {
        Str q = {}; q.add("/tracks?ids="); int n = 0;
        for (; i < end && n < 50; i++) {
            Track* t = (*v)[i];
            if (t->full && !(stale && t->sc && t->sc->fetched <= 0)) continue;
            if (n) q.add("%2C"); q.add(sc_num(t)); n++;
        }
        if (extra) q.add(extra);
        if (n) { ScRes r; if (sc_get(&r, q.c())) JFOR(x, r.doc.root) sc_track_parse(x); else ok = false; sc_free(&r); }
        q.free_();
    }
    return ok;
}
static bool sc_refresh(Track* t) {
    if (!is_sc(t)) return false;
    char path[64]; snprintf(path, sizeof path, "/tracks/%s", sc_num(t));
    ScRes r; bool ok = sc_get(&r, path) && sc_track_parse(r.doc.root) == t; sc_free(&r); return ok;
}

// ---------------- catalogue ----------------
static bool sc_search(const char* text, SearchRes* out, char* err, int errcap) {
    Str e = {}; url_enc(&e, text); char path[1400]; ScRes r;
    snprintf(path, sizeof path, "/search/tracks?q=%s&limit=40&offset=0&linked_partitioning=1", e.c());
    if (!sc_get(&r, path)) { sc_err(&r, err, errcap); sc_free(&r); e.free_(); return false; }
    sc_parse_tracks(jget(r.doc.root, "collection"), &out->tracks); sc_free(&r);
    sc_playable_first(&out->tracks);
    snprintf(path, sizeof path, "/search/users?q=%s&limit=12", e.c());
    if (sc_get(&r, path)) JFOR(x, jget(r.doc.root, "collection")) { Artist* a = sc_user_parse(x); if (a) out->artists.push(a); }
    sc_free(&r);
    snprintf(path, sizeof path, "/search/playlists?q=%s&limit=12", e.c());
    if (sc_get(&r, path)) JFOR(x, jget(r.doc.root, "collection")) { Playlist* p = sc_playlist_parse(x); if (p && p->count > 0) out->playlists.push(p); }
    sc_free(&r); e.free_();
    return true;
}
// author page: profile, popular tracks (or latest uploads) and playlists/albums
static bool sc_user(const char* num, Artist** art, Vec<Track*>* tracks, Vec<Playlist*>* pls, char* err, int errcap) {
    char path[160]; ScRes r;
    snprintf(path, sizeof path, "/users/%s", num);
    if (!sc_get(&r, path)) { sc_err(&r, err, errcap); sc_free(&r); return false; }
    *art = sc_user_parse(r.doc.root); sc_free(&r);
    snprintf(path, sizeof path, "/users/%s/toptracks?limit=50&linked_partitioning=1", num);
    if (sc_get(&r, path)) sc_parse_tracks(jget(r.doc.root, "collection"), tracks);
    sc_free(&r);
    if (tracks->n < 5) {
        snprintf(path, sizeof path, "/users/%s/tracks?limit=50&linked_partitioning=1", num);
        if (sc_get(&r, path)) sc_parse_tracks(jget(r.doc.root, "collection"), tracks);
        sc_free(&r);
    }
    snprintf(path, sizeof path, "/users/%s/playlists?limit=40&linked_partitioning=1", num);
    if (sc_get(&r, path)) JFOR(x, jget(r.doc.root, "collection")) { Playlist* p = sc_playlist_parse(x); if (p && p->count > 0) pls->push(p); }
    sc_free(&r);
    return true;
}
// all uploads (which = 0) or public likes (which = 1), following pages
static bool sc_user_list(const char* num, int which, Vec<Track*>* out, char* err, int errcap) {
    char path[200]; snprintf(path, sizeof path, which ? "/users/%s/track_likes?limit=100&linked_partitioning=1" : "/users/%s/tracks?limit=100&linked_partitioning=1", num);
    Str next = {}; next.add(path); bool ok = false;
    for (int page = 0; page < 6 && next.n; page++) {
        ScRes r; if (!sc_get(&r, next.c())) { if (!page) sc_err(&r, err, errcap); sc_free(&r); break; }
        ok = true; sc_parse_tracks(jget(r.doc.root, "collection"), out);
        const char* nh = jstr(jget(r.doc.root, "next_href")); next.n = 0; if (nh[0]) next.add(nh);
        sc_free(&r);
    }
    next.free_();
    return ok;
}
static bool sc_playlist(const char* num, Playlist** pl, Vec<Track*>* out, char* err, int errcap) {
    char path[120]; snprintf(path, sizeof path, "/playlists/%s?representation=full", num);
    ScRes r; if (!sc_get(&r, path)) { sc_err(&r, err, errcap); sc_free(&r); return false; }
    if (pl) *pl = sc_playlist_parse(r.doc.root);
    sc_parse_tracks(jget(r.doc.root, "tracks"), out); sc_free(&r);
    sc_fill(out, 0, out->n);
    return true;
}
static bool sc_related(Track* t, Vec<Track*>* out) {
    char path[96]; snprintf(path, sizeof path, "/tracks/%s/related?limit=40&linked_partitioning=1", sc_num(t));
    ScRes r; bool ok = sc_get(&r, path); if (ok) sc_parse_tracks(jget(r.doc.root, "collection"), out); sc_free(&r);
    for (int i = out->n - 1; i >= 0; i--) if ((*out)[i] == t || !(*out)[i]->available) out->remove(i);
    return ok;
}

// ---------------- streams ----------------
struct ScPlay { int codec, dur_ms, kbps; bool preview; Vec<char*> urls; };
static void scplay_free(ScPlay* p) { for (int i = 0; i < p->urls.n; i++) free(p->urls[i]); p->urls.free_(); }
static char* sc_abs(const char* base, const char* u, size_t n) {
    Str s = {}; if (strncmp(u, "http://", 7) && strncmp(u, "https://", 8)) s.add(base); s.add(u, (int)n);
    char* r = xstrdup(s.c()); s.free_(); return r;
}
static bool sc_hls(const char* url, ScPlay* out) {
    // no keep-alive: Wine's WinHTTP leaves a gzip+chunked playlist connection half-read and the next request on it fails
    HttpRes r; bool ka = t_no_keepalive; t_no_keepalive = true;
    bool got = http_do("GET", url, 0, 0, 0, &r, 0, 0, 0, 0, 15000); t_no_keepalive = ka;
    if (!got || r.status != 200 || !r.body || strncmp(r.body, "#EXTM3U", 7)) { http_free(&r); return false; }
    char base[2048]; scopy(base, sizeof base, url); char* q = strchr(base, '?'); if (q) *q = 0; char* sl = strrchr(base, '/'); if (sl) sl[1] = 0;
    double total = 0; bool enc = false;
    for (char* line = r.body; line && *line; ) {
        char* nl = strchr(line, '\n'); if (nl) *nl = 0;
        size_t L = strlen(line); if (L && line[L - 1] == '\r') line[--L] = 0;
        if (!strncmp(line, "#EXT-X-MAP:", 11)) { const char* u = strstr(line, "URI=\""); if (u) { u += 5; const char* e = strchr(u, '"'); if (e) out->urls.push(sc_abs(base, u, e - u)); } }
        else if (!strncmp(line, "#EXT-X-KEY:", 11) && !strstr(line, "METHOD=NONE")) enc = true;
        else if (!strncmp(line, "#EXTINF:", 8)) total += atof(line + 8);
        else if (line[0] && line[0] != '#') out->urls.push(sc_abs(base, line, L));
        line = nl ? nl + 1 : 0;
    }
    http_free(&r);
    if (enc || out->urls.n < 1) { scplay_free(out); return false; }
    out->dur_ms = (int)(total * 1000 + 0.5);
    return true;
}
// stream URLs for a track (quality 2 = economy); refreshes stale authorisation once
static bool sc_resolve(Track* t, int quality, ScPlay* out) {
    memset(out, 0, sizeof *out);
    ScInfo* si = t->sc; if (!si) return false;
    if (!si->auth || now_sec() - si->fetched > 1200) sc_refresh(t);
    static const int hq[] = { SCT_AAC_HQ, SCT_AAC_LQ, SCT_MP3_HLS, SCT_MP3 }, lq[] = { SCT_AAC_LQ, SCT_AAC_HQ, SCT_MP3_HLS, SCT_MP3 };
    const int* order = quality == 2 ? lq : hq;
    for (int pass = 0; pass < 2; pass++) {
        bool stale = false;
        for (int i = 0; i < SCT_N && !stale; i++) {
            int k = order[i]; const char* tu = si->tr[k]; if (!tu) continue;
            Str u = {}; u.add(tu); u.add(strchr(tu, '?') ? "&" : "?"); u.add("track_authorization="); url_enc(&u, si->auth ? si->auth : "");
            ScRes r; bool ok = sc_get(&r, u.c()); u.free_();
            const char* url = ok ? jstr(jget(r.doc.root, "url")) : "";
            if (url[0]) {
                out->codec = k <= SCT_AAC_LQ ? CODEC_AAC : CODEC_MP3; out->kbps = si->kbps[k]; out->preview = si->snipped;
                bool good = k == SCT_MP3 ? (out->urls.push(xstrdup(url)), true) : sc_hls(url, out);
                sc_free(&r); if (good) { LOG("sc stream %s: preset %d, %d urls, %d ms", t->id, k, out->urls.n, out->dur_ms); return true; }
                continue;
            }
            stale = r.status == 401 || r.status == 403 || r.status == 404; sc_free(&r);
        }
        if (pass == 0 && !sc_refresh(t)) break;
    }
    return false;
}

// ---------------- local favourites (no SoundCloud account needed) ----------------
static void sc_fav_path(wchar_t* p) { swprintf(p, MAX_PATH, L"%s\\soundcloud_favorites.json", g_dir_app); }
static void sc_json_w(Str* s, const wchar_t* w) { char* u = utf8_dup_w(w ? w : L""); json_esc(s, u); free(u); }
static void sc_art_json(Str* s, const char* cover) { // "...-%%.jpg" back to "...-large.jpg"
    Str art = {}; if (cover) { const char* p = strstr(cover, "%%"); if (p) { art.add(cover, (int)(p - cover)); art.add("large"); art.add(p + 2); } else art.add(cover); }
    json_esc(s, art.c()); art.free_();
}
// a track in the shape of the API's JSON, so sc_track_parse reads it back (stubs stay stubs)
static void sc_track_json(Str* s, Track* t) {
    ScInfo* si = t->sc;
    if (!t->full) { s->addf("{\"id\":%s}", sc_num(t)); return; }
    s->addf("{\"id\":%s,\"title\":", sc_num(t)); sc_json_w(s, t->title);
    s->addf(",\"duration\":%d,\"artwork_url\":", t->dur_ms); sc_art_json(s, t->cover);
    s->add(",\"permalink_url\":"); json_esc(s, si && si->permalink ? si->permalink : "");
    s->addf(",\"publisher_metadata\":{\"explicit\":%s},\"user\":{\"id\":%s,\"username\":", t->expl ? "true" : "false", t->artist_id[0] ? t->artist_id + 3 : "0");
    sc_json_w(s, t->artists); s->add(",\"permalink_url\":"); json_esc(s, si && si->user_url ? si->user_url : ""); s->add("}");
    if (si && (si->fetched > 0 || si->known)) s->addf(",\"plavno_state\":[%d,%d,%d,%d]", t->available ? 1 : 0, si->snipped ? 1 : 0, si->drm ? 1 : 0, si->blocked ? 1 : 0);
    s->add("}");
}
// availability saved by sc_track_json: notes ("фрагмент 30 с", DRM) survive a restart until the next refresh
static void sc_track_restore(J* x, Track* t) {
    J* st = jget(x, "plavno_state"); ScInfo* si = t ? t->sc : 0;
    if (!si || si->fetched > 0 || !st || st->type != J_ARR) return;
    t->available = jnum(jat(st, 0), 1) != 0; si->snipped = jnum(jat(st, 1)) != 0; si->drm = jnum(jat(st, 2)) != 0; si->blocked = jnum(jat(st, 3)) != 0;
    si->known = true;   // written back on the next save even if the track isn't refreshed in between
}
static void sc_fav_save() {
    Str s = {}; s.add("{\"version\":1,\"tracks\":[");
    for (int i = 0; i < g_sc_favs.n; i++) { if (i) s.add(","); sc_track_json(&s, g_sc_favs[i]); }
    s.add("]}");
    wchar_t p[MAX_PATH], tmp[MAX_PATH]; sc_fav_path(p); swprintf(tmp, MAX_PATH, L"%s.tmp", p);
    if (file_write_all(tmp, s.c(), s.n)) MoveFileExW(tmp, p, MOVEFILE_REPLACE_EXISTING); s.free_();
}
static void sc_fav_load() {
    wchar_t p[MAX_PATH]; sc_fav_path(p); u8* raw = 0; size_t len = 0;
    if (!file_read_all(p, &raw, &len)) return;
    JDoc d = {};
    if (jparse(&d, (char*)raw, len)) JFOR(x, jget(d.root, "tracks")) { Track* t = sc_track_parse(x); sc_track_restore(x, t); if (t && g_sc_favs.find(t) < 0) { t->sc_fav = true; g_sc_favs.push(t); } }
    d.free_(); free(raw); g_sc_fav_rev++;
}
static bool sc_fav_toggle(Track* t) {
    if (!is_sc(t)) return false;
    int i = g_sc_favs.find(t);
    if (i >= 0) { g_sc_favs.remove(i); t->sc_fav = false; } else { g_sc_favs.insert(0, t); t->sc_fav = true; }
    g_sc_fav_rev++; sc_fav_save(); return t->sc_fav;
}
