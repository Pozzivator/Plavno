// Listening history: the last HIST_MAX different tracks, newest first. Stored locally in %APPDATA%\Plavno.
#pragma once
static const int HIST_MAX = 200;
struct HistItem { Track* t; long long at; }; // at: unix seconds
static Vec<HistItem> g_hist;
static long long unix_ms() {
    FILETIME ft; GetSystemTimeAsFileTime(&ft);
    return (long long)((((unsigned long long)ft.dwHighDateTime << 32 | ft.dwLowDateTime) - 116444736000000000ULL) / 10000);
}
static void history_path(wchar_t* p) { swprintf(p, MAX_PATH, L"%s\\history.json", g_dir_app); }
static void history_save() {
    Str s = {}; s.add("{\"version\":1,\"items\":[");
    for (int i = 0; i < g_hist.n; i++) {
        Track* t = g_hist[i].t; if (i) s.add(",");
        s.addf("{\"at\":%lld,", g_hist[i].at);
        if (is_sc(t)) { s.add("\"sc\":"); sc_track_json(&s, t); }
        else {
            s.add("\"ym\":{\"id\":"); json_esc(&s, t->id);
            s.add(",\"album_id\":"); json_esc(&s, t->album_id);
            s.add(",\"artist_id\":"); json_esc(&s, t->artist_id);
            s.add(",\"title\":"); sc_json_w(&s, t->title);
            s.add(",\"version\":"); sc_json_w(&s, t->version);
            s.add(",\"artists\":"); sc_json_w(&s, t->artists);
            s.add(",\"album\":"); sc_json_w(&s, t->album);
            s.add(",\"cover\":"); json_esc(&s, t->cover ? t->cover : "");
            s.addf(",\"dur\":%d,\"expl\":%d}", t->dur_ms, t->expl ? 1 : 0);
        }
        s.add("}");
    }
    s.add("]}");
    wchar_t p[MAX_PATH], tmp[MAX_PATH]; history_path(p); swprintf(tmp, MAX_PATH, L"%s.tmp", p);
    if (file_write_all(tmp, s.c(), s.n)) MoveFileExW(tmp, p, MOVEFILE_REPLACE_EXISTING);
    s.free_();
}
static void history_load() {
    wchar_t p[MAX_PATH]; history_path(p); u8* raw = 0; size_t len = 0;
    if (!file_read_all(p, &raw, &len)) return;
    JDoc d = {};
    if (jparse(&d, (char*)raw, len)) JFOR(x, jget(d.root, "items")) {
        if (g_hist.n >= HIST_MAX) break;
        Track* t = 0;
        J* sc = jget(x, "sc"); J* ym = jget(x, "ym");
        if (sc) { t = sc_track_parse(sc); if (t) sc_track_restore(sc, t); }
        else if (ym) {
            const char* id = jstr(jget(ym, "id"));
            if (id[0]) {
                t = track_stub(id, jstr(jget(ym, "album_id")));
                if (!t->title) {
                    scopy(t->artist_id, sizeof t->artist_id, jstr(jget(ym, "artist_id")));
                    t->title = wdup_utf8(jstr(jget(ym, "title")));
                    const char* ver = jstr(jget(ym, "version")); t->version = ver[0] ? wdup_utf8(ver) : 0;
                    t->artists = wdup_utf8(jstr(jget(ym, "artists")));
                    t->album = wdup_utf8(jstr(jget(ym, "album")));
                    const char* cv = jstr(jget(ym, "cover")); t->cover = cv[0] ? xstrdup(cv) : 0;
                    t->dur_ms = (int)jnum(jget(ym, "dur"), 0);
                    t->expl = jnum(jget(ym, "expl"), 0) != 0;
                    t->full = true; t->restored = true;
                }
            }
        }
        if (t) { HistItem h = { t, (long long)jnum(jget(x, "at"), 0) }; g_hist.push(h); }
    }
    d.free_(); free(raw);
}
static void history_add(Track* t) {
    for (int i = 0; i < g_hist.n; i++) if (g_hist[i].t == t) { g_hist.remove(i); break; }
    HistItem h = { t, unix_ms() / 1000 };
    g_hist.insert(0, h);
    while (g_hist.n > HIST_MAX) g_hist.remove(g_hist.n - 1);
    history_save();
}
static void history_clear() { g_hist.clear(); history_save(); }
