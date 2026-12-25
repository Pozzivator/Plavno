// Плавно — listening log for «Итоги недели». Stored locally in %APPDATA%\Plavno\plays.log, one listen per line.
#pragma once

static const int PLAYS_KEEP_DAYS = 60;
// est: restored from the old history (which track, but not how long), so the time is approximate
struct Play { long long at; int sec; bool est; char id[48]; wchar_t* artists; wchar_t* title; }; // artists joined by \x1f
static Vec<Play> g_plays;
static u32 g_plays_ver = 1;

static void plays_path(wchar_t* p) { swprintf(p, MAX_PATH, L"%s\\plays.log", g_dir_app); }
static void play_free(Play& p) { free(p.artists); free(p.title); }
static void plays_clean(wchar_t* s, bool keep_sep) { for (; s && *s; s++) if (*s == L'\t' || *s == L'\n' || *s == L'\r' || (!keep_sep && *s == 0x1f)) *s = L' '; }
static void plays_save() {
    Str s = {};
    for (int i = 0; i < g_plays.n; i++) {
        Play& p = g_plays[i];
        char* a = utf8_dup_w(p.artists); char* t = utf8_dup_w(p.title);
        s.addf("%lld\t%d\t%d\t%s\t", p.at, p.sec, p.est ? 1 : 0, p.id); s.add(a); s.add("\t"); s.add(t); s.add("\n");
        free(a); free(t);
    }
    wchar_t path[MAX_PATH]; plays_path(path);
    file_write_all(path, s.d ? s.d : "", s.n); s.free_();
}
static void plays_push(long long at, int sec, bool est, const Track* t) {
    Play p; p.at = at; p.sec = sec; p.est = est; scopy(p.id, sizeof p.id, t->id);
    wchar_t names[512] = L"";
    if (t->nart > 0) {
        int k = 0;
        for (int i = 0; i < t->nart && i < 6; i++) {
            if (!t->art_names[i]) continue;
            if (k && k < 510) names[k++] = 0x1f;
            for (const wchar_t* c = t->art_names[i]; *c && k < 510; c++) names[k++] = *c;
        }
        names[k] = 0;
    }
    if (!names[0]) wcopy(names, 512, t->artists ? t->artists : L"");
    p.artists = xwcsdup(names); p.title = xwcsdup(t->title ? t->title : L"");
    plays_clean(p.artists, true); plays_clean(p.title, false);
    g_plays.push(p);
}
static void plays_add(const Track* t, double sec) {
    if (!t || sec < 3 || !t->title) return;
    long long now = unix_ms() / 1000;
    plays_push(now, (int)(sec + 0.5), false, t);
    while (g_plays.n && g_plays[0].at < now - PLAYS_KEEP_DAYS * 86400LL) { play_free(g_plays[0]); g_plays.remove(0); }
    g_plays_ver++; plays_save();
}
static void plays_clear() { for (int i = 0; i < g_plays.n; i++) play_free(g_plays[i]); g_plays.clear(); g_plays_ver++; plays_save(); }
static void plays_load() {
    wchar_t path[MAX_PATH]; plays_path(path);
    u8* data = 0; size_t len = 0;
    if (!file_read_all(path, &data, &len)) {
        if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return; // exists but empty (cleared)
        for (int i = g_hist.n - 1; i >= 0; i--) { Track* t = g_hist[i].t; if (t->title) plays_push(g_hist[i].at, t->dur_ms / 1000, true, t); }
        if (g_plays.n) plays_save();
        return;
    }
    char* s = xstrndup((const char*)data, len); free(data);
    for (char* line = s; line && *line;) {
        char* nl = strchr(line, '\n'); if (nl) *nl = 0;
        char* f[6]; int n = 0; char* c = line;
        while (n < 6) { f[n++] = c; char* tab = strchr(c, '\t'); if (!tab) break; *tab = 0; c = tab + 1; }
        if (n == 6) {
            Play p; p.at = atoll(f[0]); p.sec = atoi(f[1]); p.est = atoi(f[2]) != 0; scopy(p.id, sizeof p.id, f[3]);
            p.artists = wdup_utf8(f[4]); p.title = wdup_utf8(f[5]);
            if (p.at > 0 && p.sec >= 0) g_plays.push(p); else play_free(p);
        }
        line = nl ? nl + 1 : 0;
    }
    free(s);
}

// ---------------- the last seven days ----------------
struct WeekTop { wchar_t name[96]; int sec, count; };
struct Week { int sec, plays, tracks, artists; bool est; int day_sec[7]; int day_wday[7]; WeekTop top[5]; int ntop; wchar_t song[160]; int song_count; };
static long long local_day(long long sec) {
    unsigned long long v = (unsigned long long)sec * 10000000ULL + 116444736000000000ULL;
    FILETIME u = { (DWORD)v, (DWORD)(v >> 32) }, l; FileTimeToLocalFileTime(&u, &l);
    return (long long)((((unsigned long long)l.dwHighDateTime << 32) | l.dwLowDateTime) / 864000000000ULL);
}
static void week_compute(Week* w) {
    memset(w, 0, sizeof *w);
    long long today = local_day(unix_ms() / 1000);
    for (int d = 0; d < 7; d++) w->day_wday[d] = (int)((today - 6 + d + 1) % 7); // 1601-01-01 was a Monday: 0 = Sunday
    struct Art { const wchar_t* s; int len, sec, count; }; struct Song { const char* id; int i, sec, count; };
    Vec<Art> arts = {}; Vec<Song> songs = {};
    for (int i = 0; i < g_plays.n; i++) {
        Play& p = g_plays[i];
        long long d = local_day(p.at) - (today - 6);
        if (d < 0 || d > 6) continue;
        bool counted = p.est || p.sec >= 20; // a skipped track adds its seconds but is not a «listen»
        w->sec += p.sec; w->day_sec[d] += p.sec; w->plays += counted; if (p.est) w->est = true;
        int k = 0; while (k < songs.n && strcmp(songs[k].id, p.id)) k++;
        if (k == songs.n) { Song s = { p.id, i, 0, 0 }; songs.push(s); }
        songs[k].sec += p.sec; songs[k].count += counted;
        for (const wchar_t* a = p.artists; a && *a;) {
            const wchar_t* e = a; while (*e && *e != 0x1f) e++;
            int len = (int)(e - a), m = 0;
            while (m < arts.n && !(arts[m].len == len && !wcsncmp(arts[m].s, a, len))) m++;
            if (m == arts.n) { Art x = { a, len, 0, 0 }; arts.push(x); }
            arts[m].sec += p.sec; arts[m].count += counted;
            a = *e ? e + 1 : e;
        }
    }
    for (int i = 0; i < songs.n; i++) w->tracks += songs[i].count > 0;
    for (int i = 0; i < arts.n; i++) w->artists += arts[i].count > 0;
    while (w->ntop < 5) {
        int best = -1;
        for (int i = 0; i < arts.n; i++) if (arts[i].count > 0 && (best < 0 || arts[i].sec > arts[best].sec)) best = i;
        if (best < 0) break;
        WeekTop& t = w->top[w->ntop++]; int len = Min(arts[best].len, 95);
        wmemcpy(t.name, arts[best].s, len); t.name[len] = 0; t.sec = arts[best].sec; t.count = arts[best].count;
        arts[best].count = 0;
    }
    int song = -1;
    for (int i = 0; i < songs.n; i++) if (songs[i].count > 1 && (song < 0 || songs[i].count > songs[song].count || (songs[i].count == songs[song].count && songs[i].sec > songs[song].sec))) song = i;
    if (song >= 0) {
        Play& p = g_plays[songs[song].i]; wchar_t first[96]; int n = 0;
        while (p.artists[n] && p.artists[n] != 0x1f && n < 95) { first[n] = p.artists[n]; n++; }
        first[n] = 0;
        swprintf(w->song, 160, L"%.60s — %.80s", first, p.title); w->song_count = songs[song].count;
    }
    arts.free_(); songs.free_();
}
