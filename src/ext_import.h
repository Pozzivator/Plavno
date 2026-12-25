// ext_import.h — playlists from other services (Spotify, Deezer, Apple Music, a plain «Artist — Title» list)
// are matched track by track against Yandex Music and saved as a new private playlist of the account.
struct XiEntry { char* artist; char* title; };
enum { XI_IDLE, XI_RUN, XI_DONE, XI_ERROR };
struct XiJob : Job {
    char* src; bool is_text;
    volatile LONG stage, ndone, ntotal, nfound, cancel;
    char name[200]; char err[240]; char kind[24]; int added, missed; bool ok;
};
static struct { bool open; int st; TextBuf tb; u32 nav; char err[240]; XiJob* job; wchar_t name[200]; int added, missed, total; } g_xi;
static const char* XI_UA = "User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0 Safari/537.36\r\nAccept-Language: en-US,en;q=0.8\r\n";
static char* xi_get(const char* url) {   // body as a 0-terminated string, 0 on failure
    HttpRes r; bool ok = http_do("GET", url, XI_UA, 0, 0, &r);
    char* s = ok && r.status >= 200 && r.status < 300 && r.body ? xstrndup(r.body, r.len) : 0;
    if (!s) LOG("xi get %s -> %d", url, r.status);
    http_free(&r); return s;
}
static void xi_add(Vec<XiEntry>* es, const char* artist, const char* title) {
    if (!title || !title[0]) return;
    XiEntry e; e.artist = xstrdup(artist ? artist : ""); e.title = xstrdup(title); es->push(e);
}
static void xi_free(Vec<XiEntry>* es) { for (int i = 0; i < es->n; i++) { free((*es)[i].artist); free((*es)[i].title); } es->free_(); }
// id after a marker such as "playlist/" (letters, digits, '.', '-', '_')
static bool xi_id_after(const char* s, const char* mark, char* out, int cap) {
    const char* p = strstr(s, mark); if (!p) return false; p += strlen(mark);
    int n = 0; while (*p && n < cap - 1 && (isalnum((u8)*p) || *p == '.' || *p == '-' || *p == '_')) out[n++] = *p++;
    out[n] = 0; return n > 0;
}
static char* xi_script(const char* h, const char* mark) {   // contents of the <script …mark…> tag
    const char* p = strstr(h, mark); if (!p) return 0;
    p = strchr(p, '>'); if (!p) return 0; p++;
    const char* e = strstr(p, "</script>"); if (!e) return 0;
    return xstrndup(p, e - p);
}
static bool xi_spotify(const char* u, Vec<XiEntry>* es, XiJob* j) {
    const char* kinds[] = { "playlist", "album", "track" }; char id[64] = ""; const char* kind = 0;
    for (int i = 0; i < 3 && !kind; i++) { char m1[24], m2[24]; snprintf(m1, 24, "%s/", kinds[i]); snprintf(m2, 24, "%s:", kinds[i]); if (xi_id_after(u, m1, id, sizeof id) || xi_id_after(u, m2, id, sizeof id)) kind = kinds[i]; }
    if (!kind) { scopy(j->err, sizeof j->err, "Нужна ссылка на плейлист, альбом или трек Spotify"); return false; }
    char url[200]; snprintf(url, sizeof url, "https://open.spotify.com/embed/%s/%s", kind, id);
    char* h = xi_get(url); if (!h) { scopy(j->err, sizeof j->err, "Spotify не открылся — проверьте ссылку и интернет"); return false; }
    char* js = xi_script(h, "id=\"__NEXT_DATA__\""); free(h);
    JDoc d = {}; bool ok = js && jparse(&d, js, strlen(js));
    J* e = ok ? jpath(d.root, "props.pageProps.state.data.entity") : 0;
    if (e) {
        scopy(j->name, sizeof j->name, jstr(jget(e, "name"), jstr(jget(e, "title"), "Spotify")));
        J* tl = jget(e, "trackList");
        if (tl && tl->type == J_ARR) { JFOR(t, tl) xi_add(es, jstr(jget(t, "subtitle")), jstr(jget(t, "title"))); }
        else xi_add(es, jstr(jget(e, "subtitle")), jstr(jget(e, "title"), jstr(jget(e, "name"))));
    } else scopy(j->err, sizeof j->err, "Не получилось прочитать страницу Spotify — плейлист закрыт?");
    d.free_(); free(js); return e != 0;
}
static bool xi_deezer(const char* u, Vec<XiEntry>* es, XiJob* j) {
    char id[32] = ""; bool album = false; char* page = 0;
    if (!xi_id_after(u, "/playlist/", id, sizeof id)) album = xi_id_after(u, "/album/", id, sizeof id);
    if (!id[0] && (strstr(u, "link.deezer.com") || strstr(u, "page.link"))) {   // short link: follow it and look for the target
        page = xi_get(u);
        if (page) { if (!xi_id_after(page, "/playlist/", id, sizeof id)) album = xi_id_after(page, "/album/", id, sizeof id); free(page); }
    }
    for (char* c = id; *c; c++) if (!isdigit((u8)*c)) { *c = 0; break; }
    if (!id[0]) { scopy(j->err, sizeof j->err, "Нужна ссылка на плейлист или альбом Deezer"); return false; }
    char url[200]; snprintf(url, sizeof url, "https://api.deezer.com/%s/%s", album ? "album" : "playlist", id);
    char* h = xi_get(url); JDoc d = {};
    bool ok = h && jparse(&d, h, strlen(h)) && !jget(d.root, "error");
    if (!ok) { scopy(j->err, sizeof j->err, "Deezer не отдал плейлист — он приватный или ссылка неверная"); d.free_(); free(h); return false; }
    scopy(j->name, sizeof j->name, jstr(jget(d.root, "title"), "Deezer"));
    if (album) { const char* aa = jstr(jpath(d.root, "artist.name")); JFOR(t, jpath(d.root, "tracks.data")) xi_add(es, jstr(jpath(t, "artist.name"), aa), jstr(jget(t, "title"))); }
    d.free_(); free(h);
    if (!album) for (int at = 0; at < 3000 && !j->cancel; at += 100) {
        snprintf(url, sizeof url, "https://api.deezer.com/playlist/%s/tracks?index=%d&limit=100", id, at);
        h = xi_get(url); if (!h) break;
        int got = 0;
        if (jparse(&d, h, strlen(h))) { JFOR(t, jget(d.root, "data")) { xi_add(es, jstr(jpath(t, "artist.name")), jstr(jget(t, "title"))); got++; } }
        bool more = got > 0 && jget(d.root, "next");
        d.free_(); free(h); if (!more) break;
    }
    return true;
}
static char* xi_unesc(const char* raw, int n) {   // a JSON string body → UTF-8
    Str s = {}; s.add("[\""); s.add(raw, n); s.add("\"]");
    JDoc d = {}; char* r = jparse(&d, s.c(), s.n) ? xstrdup(jstr(jat(d.root, 0))) : 0;
    d.free_(); s.free_(); return r;
}
static char* xi_apple_artist(const char* h, const char* song_url) {   // artistName of a song in serialized-server-data
    const char* sl = strrchr(song_url, '/'); if (!sl) return 0;
    char sid[32]; int n = 0; for (const char* p = sl + 1; isdigit((u8)*p) && n < 31; p++) sid[n++] = *p; sid[n] = 0;
    if (!n) return 0;
    char key[48]; snprintf(key, sizeof key, "\"id\":\"%s\"", sid);
    for (const char* p = strstr(h, key); p; p = strstr(p + 1, key)) {
        const char* lim = p - Min<size_t>(4000, (size_t)(p - h));
        for (const char* q = p; q > lim; q--) if (!strncmp(q, "\"artistName\":\"", 14)) {
            const char* b = q + 14; const char* e = b; while (*e && *e != '"') { if (*e == '\\' && e[1]) e++; e++; }
            return xi_unesc(b, (int)(e - b));
        }
    }
    return 0;
}
static bool xi_apple(const char* u, Vec<XiEntry>* es, XiJob* j) {
    char* h = xi_get(u); if (!h) { scopy(j->err, sizeof j->err, "Apple Music не открылся — проверьте ссылку"); return false; }
    char* js = xi_script(h, "application/ld+json"); JDoc d = {};
    bool ok = js && jparse(&d, js, strlen(js));
    if (ok) {
        scopy(j->name, sizeof j->name, jstr(jget(d.root, "name"), "Apple Music"));
        J* by = jget(d.root, "byArtist"); const char* aa = by && by->type == J_ARR ? jstr(jget(jat(by, 0), "name")) : jstr(jget(by, "name"));
        J* tr = jget(d.root, "track"); if (!tr) tr = jget(d.root, "tracks");
        JFOR(t, tr) {
            char* ar = aa[0] ? 0 : xi_apple_artist(h, jstr(jget(t, "url")));
            xi_add(es, ar ? ar : aa, jstr(jget(t, "name"))); free(ar);
        }
        if (!es->n && !strcmp(jstr(jget(d.root, "@type")), "MusicRecording")) xi_add(es, aa, jstr(jget(d.root, "name")));
    } else scopy(j->err, sizeof j->err, "Не получилось прочитать страницу Apple Music");
    d.free_(); free(js); free(h); return ok;
}
// «Исполнитель — Трек» per line (also « - », « – », tab); a line without a separator is searched as is
static bool xi_text(const char* s, Vec<XiEntry>* es, XiJob* j) {
    scopy(j->name, sizeof j->name, "Импортированный плейлист");
    const char* seps[] = { " \xE2\x80\x94 ", " \xE2\x80\x93 ", " - ", "\t" };
    while (*s && es->n < 1000) {
        const char* e = s; while (*e && *e != '\n' && *e != '\r') e++;
        char* ln = xstrndup(s, e - s); s = *e ? e + 1 : e;
        char* a = ln; while (*a == ' ' || isdigit((u8)*a)) a++;          // «12. », «03 »
        if (a > ln && (*a == '.' || *a == ')')) a++; else if (a > ln && a[-1] != ' ') a = ln;
        while (*a == ' ') a++;
        for (char* z = a + strlen(a); z > a && (z[-1] == ' ' || z[-1] == '\t'); ) *--z = 0;
        if (*a) {
            char* hit = 0; int sl = 0;
            for (int k = 0; k < 4 && !hit; k++) { hit = strstr(a, seps[k]); sl = (int)strlen(seps[k]); }
            if (hit) { *hit = 0; xi_add(es, a, hit + sl); } else xi_add(es, "", a);
        }
        free(ln);
    }
    return true;
}
// ---- matching ----
static void xi_normw(const wchar_t* s, wchar_t* o, int cap) {
    int n = 0, depth = 0; wchar_t* w = xwcsdup(s ? s : L""); CharLowerBuffW(w, (DWORD)wcslen(w));
    for (wchar_t* p = w; *p && n < cap - 1; p++) {
        if (*p == '(' || *p == '[') { depth++; continue; }
        if (*p == ')' || *p == ']') { if (depth) depth--; continue; }
        if (depth) continue;
        if ((p == w || p[-1] == ' ') && (!wcsncmp(p, L"feat", 4) || !wcsncmp(p, L"ft.", 3))) break;
        wchar_t c = *p == 0x451 ? 0x435 : *p;   // ё → е
        if (IsCharAlphaNumericW(c)) o[n++] = c;
    }
    o[n] = 0; free(w);
}
static void xi_norm(const char* s, wchar_t* o, int cap) { wchar_t* w = wdup_utf8(s ? s : ""); xi_normw(w, o, cap); free(w); }
static Track* xi_match(XiEntry* e) {
    char a1[200]; scopy(a1, sizeof a1, e->artist);   // the first credited artist is enough
    const char* cut[] = { ", ", " & ", " feat", " ft.", " x ", " и " };
    for (int k = 0; k < 6; k++) { char* c = strstr(a1, cut[k]); if (c) *c = 0; }
    Str q = {}; if (a1[0]) { q.add(a1); q.addc(' '); } q.add(e->title);
    SearchRes sr = {}; char err[200]; Track* best = 0; int bs = -1;
    if (ym_search(q.c(), &sr, err, sizeof err)) {
        wchar_t qn[160], an[120], tn[160], ta[300];
        xi_norm(e->title, qn, 160); xi_norm(a1, an, 120);
        for (int i = 0; i < sr.tracks.n && i < 10; i++) {
            Track* t = sr.tracks[i]; if (!t->album_id[0]) continue;
            xi_normw(t->title, tn, 160); xi_normw(t->artists, ta, 300);
            int s = 0;
            if (qn[0] && !wcscmp(tn, qn)) s += 3; else if (qn[0] && tn[0] && (wcsstr(tn, qn) || wcsstr(qn, tn))) s += 2;
            if (an[0] && ta[0] && (wcsstr(ta, an) || wcsstr(an, ta))) s += 2;
            if (t->available) s += 1;
            if (s > bs) { bs = s; best = t; }
        }
        if (best && (a1[0] ? bs < 4 : bs < 1 && sr.tracks.n == 0)) best = 0;
        if (!best && !a1[0] && sr.tracks.n && sr.tracks[0]->album_id[0]) best = sr.tracks[0];
    }
    sr.tracks.free_(); sr.albums.free_(); sr.artists.free_(); sr.playlists.free_(); q.free_();
    return best;
}
static void xi_run(Job* jb) {
    XiJob* j = (XiJob*)jb; Vec<XiEntry> es = {};
    const char* u = j->src; bool ok;
    if (j->is_text) ok = xi_text(u, &es, j);
    else if (strstr(u, "spotify")) ok = xi_spotify(u, &es, j);
    else if (strstr(u, "deezer")) ok = xi_deezer(u, &es, j);
    else if (strstr(u, "music.apple.com") || strstr(u, "itunes.apple.com")) ok = xi_apple(u, &es, j);
    else { ok = false; scopy(j->err, sizeof j->err, "Эта ссылка не поддерживается. Подойдут Spotify, Deezer, Apple Music — или вставьте список треков"); }
    if (ok && !es.n) { ok = false; scopy(j->err, sizeof j->err, "В плейлисте не нашлось треков"); }
    Vec<Track*> found = {};
    if (ok) {
        InterlockedExchange(&j->ntotal, es.n); InterlockedExchange(&j->stage, 1);
        for (int i = 0; i < es.n && !j->cancel; i++) {
            Track* t = xi_match(&es[i]);
            if (t && found.find(t) < 0) { found.push(t); InterlockedIncrement(&j->nfound); }
            InterlockedIncrement(&j->ndone);
        }
        if (j->cancel) { ok = false; scopy(j->err, sizeof j->err, "Импорт отменён"); }
        else if (!found.n) { ok = false; scopy(j->err, sizeof j->err, "Ни один трек не нашёлся в Яндекс Музыке"); }
    }
    if (ok) {   // a new private playlist, then the tracks in chunks
        InterlockedExchange(&j->stage, 2);
        Str p = {}; p.addf("/users/%s/playlists/create", g_uid);
        Str b = {}; b.add("title="); url_enc(&b, j->name); b.add("&visibility=private");
        ApiRes r; ok = ym_req(&r, "POST", p.c(), b.c(), 1); p.free_(); b.free_();
        int rev = 1;
        if (ok) { jid(jget(r.result, "kind"), j->kind, sizeof j->kind); rev = (int)jnum(jget(r.result, "revision"), 1); ok = j->kind[0] != 0; }
        if (!ok) scopy(j->err, sizeof j->err, r.status ? "Яндекс Музыка не дала создать плейлист" : api_errtext(&r));
        api_free(&r);
        for (int at = 0; ok && at < found.n; at += 100) {
            Str d = {}; d.addf("[{\"op\":\"insert\",\"at\":%d,\"tracks\":[", at);
            int cnt = Min(100, found.n - at);
            for (int k = 0; k < cnt; k++) d.addf("%s{\"id\":\"%s\",\"albumId\":\"%s\"}", k ? "," : "", found[at + k]->id, found[at + k]->album_id);
            d.add("]}]");
            Str bb = {}; bb.add("diff="); url_enc(&bb, d.c()); bb.addf("&revision=%d", rev);
            Str pp = {}; pp.addf("/users/%s/playlists/%s/change-relative", g_uid, j->kind);
            ApiRes r2; bool ok2 = ym_req(&r2, "POST", pp.c(), bb.c(), 1);
            if (ok2) { rev = (int)jnum(jget(r2.result, "revision"), rev + 1); j->added += cnt; }
            else if (!j->added) { ok = false; scopy(j->err, sizeof j->err, "Не получилось добавить треки в плейлист"); }
            api_free(&r2); d.free_(); bb.free_(); pp.free_();
        }
        j->missed = es.n - j->added;
    }
    j->ok = ok; found.free_(); xi_free(&es);
}
static void xi_done(Job* jb) {
    XiJob* j = (XiJob*)jb;
    if (g_xi.job == j) {
        g_xi.job = 0;
        if (j->ok) {
            g_xi.st = XI_DONE; wchar_t* n = wdup_utf8(j->name); wcopy(g_xi.name, 200, n); free(n);
            g_xi.added = j->added; g_xi.missed = j->missed; g_xi.total = (int)j->ntotal;
            list_load("playlists", LJ_PLAYLISTS, "", "", 0, true);
            if (!g_xi.open) toast(L"Плейлист импортирован — он в «Плейлистах»", I_LIB);
        } else { g_xi.st = XI_ERROR; scopy(g_xi.err, sizeof g_xi.err, j->err[0] ? j->err : "Не получилось импортировать"); if (!g_xi.open) toast_u8(g_xi.err); }
    }
    free(j->src); j->src = 0;
    request_redraw();
}
static void xi_start(const char* src, bool is_text) {
    if (g_xi.job) { toast(L"Импорт уже идёт — подождите немного", I_LIB); return; }
    if (!g_uid[0]) { toast(L"Сначала войдите в аккаунт", I_USER, true); return; }
    XiJob* j = job_new<XiJob>(xi_run, xi_done); j->src = xstrdup(src); j->is_text = is_text;
    g_xi.job = j; g_xi.st = XI_RUN; g_xi.err[0] = 0; job_submit(j); request_redraw();
}
static void xi_close() { if (!g_xi.open) return; g_xi.open = false; if (ui.focus == ID("xi_field")) ui.focus = 0; if (g_xi.st == XI_DONE || g_xi.st == XI_ERROR) g_xi.st = XI_IDLE; request_redraw(); }
static void xi_open() {
    if (g_xi.open) return;
    g_xi.open = true; g_xi.nav = g_nav_serial; ui.focus = ID("xi_field");
    if (g_xi.st != XI_RUN && !g_xi.tb.len) {   // a supported link in the clipboard: take it
        wchar_t* c = clip_get();
        if (c) { if (wcslen(c) < 250 && (wcsstr(c, L"spotify.com/") || wcsstr(c, L"deezer.") || wcsstr(c, L"music.apple.com/"))) tb_set(&g_xi.tb, c); free(c); }
    }
    request_redraw();
}
static void xi_go_link() { if (!g_xi.tb.len) return; char* u = utf8_dup_w(g_xi.tb.s); char* a = u; while (*a == ' ') a++; xi_start(a, false); free(u); }
static void xi_go_clip() {
    wchar_t* c = clip_get();
    if (!c || !c[0]) { toast(L"В буфере обмена пусто — скопируйте список треков", I_LIST, true); free(c); return; }
    char* u = utf8_dup_w(c); free(c);
    char* a = u; while (*a == ' ' || *a == '\r' || *a == '\n') a++;
    if (!strncmp(a, "http", 4) && !strchr(a, '\n')) { wchar_t* w = wdup_utf8(a); tb_set(&g_xi.tb, w); free(w); xi_start(a, false); }
    else xi_start(a, true);
    free(u);
}
static void xi_overlay() {
    if (g_xi.open && (g_state != ST_READY || g_xi.nav != g_nav_serial || g_np_open)) xi_close();
    float a = anim(ID("xi_sheet"), g_xi.open ? 1.f : 0.f, 0.36f, 1.f);
    if (a < 0.002f) return;
    Rect full = { 0, 0, g.w, g.h };
    ui_block(full, ID("xiblock")); nodrag(full);
    float w = Min(620.f, g.w - 48);
    float top = Max(64.f, g.h * 0.5f - 280.f);
    float ch = g_xi.st == XI_IDLE ? 236.f : g_xi.st == XI_RUN ? 150.f : g_xi.st == XI_DONE ? 196.f : 150.f;
    float h = anim(ID("xi_h"), Min(g.h - top - 40, 156.f + ch), 0.34f, 0.92f);
    Rect p = { (g.w - w) * 0.5f, top, w, h };
    if (g_xi.open && ui.lpress && !p.has(ui.mx, ui.my)) xi_close();
    fill_rect(full, with_a(0xFF08070Du, a * 0.55f));
    push_alpha(a); push_translate(0, (1 - a) * 12);
    GlassStyle st = glass_style(GS_PANEL);
    st.tint = 0xD223222Cu; st.frost = 0.95f; st.blur = 18; st.rim = 0.8f; st.refract = 3;
    st.shadow = 0.45f; st.shadow_blur = 32; st.shadow_dy = 14;
    glass_rrect(p, 28, st);
    ui_push_clip(p);
    sci_badge({ p.x + 24, p.y + 24, 44, 44 }, 14, I_LIB, 22);
    text(F_H2, L"Импорт из других сервисов", p.x + 82, p.y + 20, w - 160, 28, C_TXT);
    text(F_SMALL, L"Spotify, Deezer, Apple Music или список треков", p.x + 82, p.y + 48, w - 160, 20, C_TXT2);
    if (gbtn(ID("xi_close"), { p.r() - 62, p.y + 28, 36, 36 }, I_X, C_TXT2, 17, false, GS_BUTTON)) xi_close();
    u64 fid = ID("xi_field");
    float fy = p.y + 90, cy = p.y + 156, by = p.b() - 24 - 46;
    bool busy = g_xi.st == XI_RUN;
    int fres = textfield(fid, { p.x + 24, fy, w - 48 - 148, 46 }, &g_xi.tb, L"Ссылка на плейлист или альбом", I_LIB);
    if (fres == 1 && !busy && (g_xi.st == XI_ERROR || g_xi.st == XI_DONE)) g_xi.st = XI_IDLE;
    bool can = g_xi.tb.len > 0 && !busy;
    if ((pill_btn(ID("xi_find"), { p.r() - 24 - 136, fy, 136, 46 }, L"Импорт", -1, can, can) || (fres == 2 && can)) && g_xi.open) xi_go_link();
    switch (g_xi.st) {
    case XI_IDLE: {
        static const struct { const wchar_t* a; const wchar_t* b; } hints[] = {
            { L"Spotify", L"open.spotify.com/playlist/… или /album/…" },
            { L"Deezer", L"deezer.com/…/playlist/…, link.deezer.com/…" },
            { L"Apple Music", L"music.apple.com/…/playlist/… или /album/…" },
            { L"VK, YouTube и другие", L"скопируйте список «Исполнитель — Трек»" } };
        for (int i = 0; i < 4; i++) {
            float yy = cy + i * 34;
            icon(i == 3 ? I_LIST : I_MUSIC, p.x + 42, yy + 15, 16, C_LAV2);
            text(F_SMALLB, hints[i].a, p.x + 66, yy, w - 100, 30, C_TXT);
            float aw = text_w(F_SMALLB, hints[i].a);
            text(F_SMALL, hints[i].b, p.x + 66 + aw + 10, yy, w - 100 - aw - 10, 30, C_TXT3);
        }
        text(F_SMALL, L"Треки найдутся в Яндекс Музыке и сохранятся новым плейлистом", p.x + 28, by, w - 300, 46, C_TXT3);
        if (pill_btn(ID("xi_clip"), { p.r() - 24 - 250, by, 250, 46 }, L"Вставить список треков", I_LIST)) xi_go_clip();
        break;
    }
    case XI_RUN: {
        XiJob* j = g_xi.job; if (!j) break;
        int stg = (int)j->stage, done = (int)j->ndone, total = (int)j->ntotal, fnd = (int)j->nfound;
        wchar_t t1[300], t2[160];
        if (stg == 0) { wcopy(t1, 300, L"Читаем плейлист…"); wcopy(t2, 160, L"Получаем список треков"); }
        else {
            wchar_t* n = wdup_utf8(j->name); swprintf(t1, 300, stg == 1 ? L"Ищем треки «%s»" : L"Сохраняем «%s»", n); free(n);
            swprintf(t2, 160, L"Проверено %d из %d · найдено %d", done, total, fnd);
        }
        text(F_BODYB, t1, p.x + 28, cy + 4, w - 56, 22, C_TXT);
        text(F_SMALL, t2, p.x + 28, cy + 30, w - 56, 20, C_TXT2);
        Rect bar = { p.x + 28, cy + 64, w - 56, 8 };
        float fa = anim(ID("xi_prog"), stg == 0 ? 0.03f : stg == 2 ? 1.f : sat((float)done / (float)Max(1, total)), 0.3f, 1.f);
        fill_rrect(bar, 4, 0x1CFFFFFFu); fill_rrect({ bar.x, bar.y, Max(8.f, bar.w * fa), bar.h }, 4, C_LAV);
        if (stg == 0) spinner(p.r() - 40, cy + 14, 9, C_LAV);
        ui_wake_in(0.12);
        text(F_SMALL, L"Окно можно закрыть — импорт продолжится", p.x + 28, by, w - 320, 46, C_TXT3);
        if (pill_btn(ID("xi_cancel"), { p.r() - 24 - 140 - 12 - 140, by, 140, 46 }, L"Отменить")) InterlockedExchange(&j->cancel, 1);
        if (pill_btn(ID("xi_hide"), { p.r() - 24 - 140, by, 140, 46 }, L"Скрыть")) xi_close();
        break;
    }
    case XI_DONE: {
        Rect ic = { p.cx() - 30, cy, 60, 60 };
        GlassStyle gs = glass_style(GS_CLEAR); gs.tint = SK(lav, 0x30); glass_rrect(ic, 30, gs);
        icon(I_CHECK, ic.cx(), ic.cy(), 26, C_LAV2, false, 2.4f);
        wchar_t t1[300], t2[200];
        swprintf(t1, 300, L"Готово — «%s»", g_xi.name);
        text(F_H3, t1, p.x + 24, cy + 72, w - 48, 26, C_TXT, AL_C);
        swprintf(t2, 200, L"Добавлено %d из %d %s", g_xi.added, g_xi.total, plural_ru(g_xi.total, L"трека", L"треков", L"треков"));
        if (g_xi.missed > 0) { wchar_t m[80]; swprintf(m, 80, L" · не нашлось: %d", g_xi.missed); wcscat(t2, m); }
        text(F_SMALL, t2, p.x + 24, cy + 100, w - 48, 20, C_TXT2, AL_C);
        if (pill_btn(ID("xi_more"), { p.r() - 24 - 210 - 12 - 170, by, 170, 46 }, L"Ещё ссылка", I_PLUS)) { g_xi.st = XI_IDLE; tb_set(&g_xi.tb, L""); ui.focus = fid; }
        if (pill_btn(ID("xi_open"), { p.r() - 24 - 210, by, 210, 46 }, L"К плейлистам", I_LIB, true)) { xi_close(); g_xi.st = XI_IDLE; tb_set(&g_xi.tb, L""); nav_go(P_PLAYLISTS, "", "", 0, true); }
        break;
    }
    case XI_ERROR: {
        wchar_t* e = wdup_utf8(g_xi.err); float eh = text_h(F_WRAPS, e, w - 118);
        Rect eb = { p.x + 24, cy, w - 48, Max(50.f, eh + 28) };
        fill_rrect(eb, 16, 0x1AF08BA0u);
        icon(I_X, eb.x + 26, eb.y + eb.h * 0.5f, 16, C_ERR, false, 2.2f);
        text(F_WRAPS, e, eb.x + 50, eb.y + 14, eb.w - 70, 0, C_TXT);
        free(e);
        if (pill_btn(ID("xi_clip2"), { p.r() - 24 - 250, by, 250, 46 }, L"Вставить список треков", I_LIST)) xi_go_clip();
        break;
    }
    }
    ui_pop_clip();
    pop_xform(); pop_alpha();
}
