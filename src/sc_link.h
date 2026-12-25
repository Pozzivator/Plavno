// Plavno — SoundCloud links: whatever the user pastes -> a canonical https://soundcloud.com/… address (or a short
// link to follow). Pure string work plus the manual redirect walk for short links; no UI here (tests/sc_import_test.cpp).
#pragma once

enum { SCTAB_NONE, SCTAB_LIKES, SCTAB_SETS, SCTAB_ALBUMS };
struct ScLink { char url[1024]; int tab; bool short_link; };
static bool sci_host_main(const char* h) { return !strcmp(h, "soundcloud.com") || !strcmp(h, "www.soundcloud.com") || !strcmp(h, "m.soundcloud.com"); }
static bool sci_host_short(const char* h) { return !strcmp(h, "on.soundcloud.com") || !strcmp(h, "snd.sc") || !strcmp(h, "soundcloud.app.goo.gl"); }
static const char* sci_domain(const char* text) {   // first mention of a SoundCloud address
    static const char* doms[] = { "soundcloud.com", "snd.sc/", "soundcloud.app.goo.gl" };
    for (const char* p = text; *p; p++) for (int k = 0; k < 3; k++) if (!_strnicmp(p, doms[k], strlen(doms[k]))) return p;
    return 0;
}
static bool sci_stop(char c) { return !c || c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '"' || c == '\'' || c == '<' || c == '>' || c == '(' || c == ')' || c == ','; }
// text -> canonical https://soundcloud.com/… link (or a short link to follow); false + a message otherwise
static bool sci_link(const char* text, ScLink* out, char* err, int errcap) {
    memset(out, 0, sizeof *out); err[0] = 0;
    char tok[1024];
    const char* hit = sci_domain(text);
    if (hit) {   // share texts: "Listen to … on #SoundCloud https://on.soundcloud.com/…"
        const char* a = hit; while (a > text && !sci_stop(a[-1])) a--;
        const char* b = hit; while (!sci_stop(*b)) b++;
        int n = Min((int)(b - a), 1000); memcpy(tok, a, n); tok[n] = 0;
    } else {     // a bare profile or path: "forss", "forss/sets/soulhack"
        const char* a = text; while (*a == ' ' || *a == '\t' || *a == '\r' || *a == '\n') a++;
        const char* b = a; while (!sci_stop(*b)) b++;
        const char* rest = b; while (*rest == ' ' || *rest == '\t' || *rest == '\r' || *rest == '\n') rest++;
        if (a == b) { scopy(err, errcap, "Вставьте ссылку на плейлист, альбом или профиль SoundCloud"); return false; }
        bool plain = !*rest && *a != '/';
        for (const char* c = a; c < b && plain; c++) if (!(isalnum((u8)*c) || *c == '-' || *c == '_' || *c == '/')) plain = false;
        if (!plain) { scopy(err, errcap, "Это не похоже на ссылку SoundCloud — она начинается с soundcloud.com или on.soundcloud.com"); return false; }
        snprintf(tok, sizeof tok, "soundcloud.com/%.*s", (int)Min((ptrdiff_t)900, b - a), a);
    }
    char* t = tok;
    if (!_strnicmp(t, "https://", 8)) t += 8; else if (!_strnicmp(t, "http://", 7)) t += 7;
    char host[128]; int hn = 0;
    while (t[hn] && t[hn] != '/' && t[hn] != '?' && t[hn] != '#' && hn < 127) { host[hn] = (char)tolower((u8)t[hn]); hn++; }
    host[hn] = 0;
    const char* rest = t + hn;
    char path[900]; int pn = 0;
    for (const char* c = rest; *c && *c != '?' && *c != '#' && pn < 899; c++) path[pn++] = *c;
    path[pn] = 0;
    while (pn > 1 && path[pn - 1] == '/') path[--pn] = 0;
    const char* query = strchr(rest, '?');
    if (sci_host_short(host)) {
        if (pn <= 1) { scopy(err, errcap, "Короткая ссылка неполная — скопируйте её целиком"); return false; }
        snprintf(out->url, sizeof out->url, "https://%s%s", host, path); out->short_link = true; return true;
    }
    if (!sci_host_main(host)) { scopy(err, errcap, "Нужна ссылка с soundcloud.com — на плейлист, альбом или профиль"); return false; }
    // a track opened from a set: …/track?in=author/sets/name -> the set itself
    if (query) {
        const char* in = strstr(query, "in=");
        if (in && (in == query + 1 || in[-1] == '&')) {
            char v[600]; int vn = 0;
            for (const char* c = in + 3; *c && *c != '&' && *c != '#' && vn < 590; c++) {
                if (c[0] == '%' && c[1] == '2' && (c[2] == 'F' || c[2] == 'f')) { v[vn++] = '/'; c += 2; } else v[vn++] = *c;
            }
            v[vn] = 0;
            if (strstr(v, "/sets/")) { snprintf(path, sizeof path, "/%s", v); pn = (int)strlen(path); }
        }
    }
    char segs[900]; scopy(segs, sizeof segs, path); char* seg[8]; int ns = 0;
    for (char* c = segs; ns < 8; ) {
        while (*c == '/') c++;
        if (!*c) break;
        seg[ns++] = c; char* e = strchr(c, '/'); if (!e) break; *e = 0; c = e + 1;
    }
    if (!ns) { scopy(err, errcap, "Это главная страница SoundCloud — нужна ссылка на плейлист, альбом или профиль"); return false; }
    if (!_stricmp(seg[0], "you")) { scopy(err, errcap, "Ссылки soundcloud.com/you/… работают только в вашем браузере. Откройте свой профиль и скопируйте его адрес — soundcloud.com/имя"); return false; }
    if (!_stricmp(seg[0], "discover")) { scopy(err, errcap, "Подборки SoundCloud (discover) не импортируются — откройте плейлист автора и скопируйте ссылку на него"); return false; }
    static const char* reserved[] = { "charts", "search", "stream", "feed", "upload", "settings", "messages", "notifications", "pages", "terms-of-use",
        "stations", "jobs", "mobile", "pro", "people", "tags", "popular", "signin", "signup", "logout", "premium", "go", "artists", "imprint", "connect", "apps", "for" };
    for (int i = 0; i < COUNT(reserved); i++) if (!_stricmp(seg[0], reserved[i])) { scopy(err, errcap, "Это служебная страница SoundCloud — нужна ссылка на плейлист, альбом или профиль"); return false; }
    Str u = {}; u.add("https://soundcloud.com/"); u.add(seg[0]);
    if (ns >= 2) {
        const char* s1 = seg[1];
        static const char* tabs[] = { "tracks", "popular-tracks", "toptracks", "reposts", "followers", "following", "comments", "spotlight" };
        bool prof = false; for (int i = 0; i < COUNT(tabs); i++) if (!_stricmp(s1, tabs[i])) prof = true;
        if (!_stricmp(s1, "sets")) {
            if (ns >= 3) { u.add("/sets/"); u.add(seg[2]); if (ns >= 4 && !strncmp(seg[3], "s-", 2)) { u.add("/"); u.add(seg[3]); } }
            else out->tab = SCTAB_SETS;
        }
        else if (!_stricmp(s1, "likes")) out->tab = SCTAB_LIKES;
        else if (!_stricmp(s1, "albums")) out->tab = SCTAB_ALBUMS;
        else if (!prof) { u.add("/"); u.add(s1); if (ns >= 3 && !strncmp(seg[2], "s-", 2)) { u.add("/"); u.add(seg[2]); } }   // a track: the resolver explains
    }
    scopy(out->url, sizeof out->url, u.c()); u.free_();
    return true;
}
// short links redirect to the full address; followed by hand so that a dead link gets its own message
static bool sci_follow(ScLink* lk, char* err, int errcap) {
    scnet_wait();
    char url[1024]; scopy(url, sizeof url, lk->url);
    bool nr = t_no_redirect; t_no_redirect = true; bool ok = false;
    for (int hop = 0; hop < 6 && !ok; hop++) {
        HttpRes r; bool got = http_do("GET", url, "Accept: text/html\r\n", 0, 0, &r, 0, 0, 0, 0, 12000);
        int st = got ? r.status : 0; char loc[1024]; scopy(loc, sizeof loc, got ? t_location : ""); http_free(&r);
        if (!got) { scopy(err, errcap, "Короткая ссылка не открылась — проверьте интернет"); break; }
        if (st >= 300 && st < 400 && loc[0]) {
            if (loc[0] == '/') {   // relative target: same scheme and host
                char abs[1024]; const char* h = strstr(url, "://"); const char* e = h ? strchr(h + 3, '/') : 0;
                int bn = e ? (int)(e - url) : (int)strlen(url); snprintf(abs, sizeof abs, "%.*s%s", bn, url, loc); scopy(loc, sizeof loc, abs);
            }
            scopy(url, sizeof url, loc);
            ScLink nl; char e2[240];
            if (sci_link(url, &nl, e2, sizeof e2)) { if (!nl.short_link) { *lk = nl; ok = true; } continue; }
            scopy(err, errcap, e2); break;
        }
        if (st == 404 || st == 410) scopy(err, errcap, "Короткая ссылка не найдена — возможно, она устарела");
        else scopy(err, errcap, "Короткая ссылка не раскрылась — откройте её в браузере и скопируйте полный адрес");
        break;
    }
    t_no_redirect = nr;
    if (!ok && !err[0]) scopy(err, errcap, "Короткая ссылка ведёт по кругу — откройте её в браузере и скопируйте полный адрес");
    return ok;
}
