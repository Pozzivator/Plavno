// Plavno — SoundCloud import: playlists, albums and public likes are saved into the library by link.
// Accepted: soundcloud.com/… (www./m.), on.soundcloud.com and snd.sc short links, private playlists with their
// secret key (…/sets/name/s-XXXX), profiles (their playlists and likes to pick from) and bare profile names.
// Copies live in %APPDATA%\Plavno\soundcloud_playlists.json together with the track details, so they open
// instantly and offline; they refresh from SoundCloud on demand or when opened (at most every 12 hours).
#pragma once

// ---------------- saved copies ----------------
struct ScSaved {
    char id[40];         // playlist id, or "likes:<user id>"
    char secret[48];     // secret token of a private playlist ("s-…")
    char set_type[16];   // "album", "ep", … (empty for ordinary playlists)
    bool likes, auto_tried;
    Playlist* pl;        // card and header data (uid "scs", kind = id)
    Vec<Track*> tracks;
    i64 imported, updated; u32 rev;
};
static Vec<ScSaved*> g_scs; static u32 g_scs_rev; static ScSaved* g_scs_del;   // UI thread
static ScSaved* scs_find(const char* id) { for (int i = 0; i < g_scs.n; i++) if (!strcmp(g_scs[i]->id, id)) return g_scs[i]; return 0; }
static bool sc_is_album(const char* set_type) { return set_type && set_type[0] && strcmp(set_type, "playlist"); }
static void scs_path(wchar_t* p) { swprintf(p, MAX_PATH, L"%s\\soundcloud_playlists.json", g_dir_app); }
static void scs_save() {
    Str s = {}; s.add("{\"version\":1,\"items\":[");
    for (int i = 0; i < g_scs.n; i++) {
        ScSaved* v = g_scs[i]; Playlist* p = v->pl;
        if (i) s.add(",");
        s.add("{\"id\":"); json_esc(&s, v->id); s.add(",\"secret\":"); json_esc(&s, v->secret); s.add(",\"set_type\":"); json_esc(&s, v->set_type);
        s.addf(",\"likes\":%s,\"imported\":%lld,\"updated\":%lld,\"title\":", v->likes ? "true" : "false", (long long)v->imported, (long long)v->updated);
        sc_json_w(&s, p->title); s.add(",\"owner\":"); sc_json_w(&s, p->owner);
        s.add(",\"permalink_url\":"); json_esc(&s, p->url ? p->url : ""); s.add(",\"artwork_url\":"); sc_art_json(&s, p->cover);
        s.add(",\"tracks\":[");
        for (int k = 0; k < v->tracks.n; k++) { if (k) s.add(","); sc_track_json(&s, v->tracks[k]); }
        s.add("]}");
    }
    s.add("]}");
    wchar_t p[MAX_PATH]; scs_path(p);
    if (!file_write_all(p, s.c(), s.n)) LOG("soundcloud library: write failed %lu", GetLastError());
    s.free_();
}
static void scs_load() {
    wchar_t p[MAX_PATH]; scs_path(p); u8* raw = 0; size_t len = 0;
    if (!file_read_all(p, &raw, &len)) return;
    JDoc d = {};
    if (jparse(&d, (char*)raw, len)) JFOR(x, jget(d.root, "items")) {
        const char* id = jstr(jget(x, "id")); if (!id[0] || strlen(id) >= 24 || scs_find(id)) continue;
        ScSaved* v = (ScSaved*)xcalloc(sizeof(ScSaved));
        scopy(v->id, sizeof v->id, id); scopy(v->secret, sizeof v->secret, jstr(jget(x, "secret"))); scopy(v->set_type, sizeof v->set_type, jstr(jget(x, "set_type")));
        v->likes = jbool(jget(x, "likes")); v->imported = (i64)jnum(jget(x, "imported")); v->updated = (i64)jnum(jget(x, "updated"));
        Playlist* pl = (Playlist*)xcalloc(sizeof(Playlist)); scopy(pl->uid, sizeof pl->uid, "scs"); scopy(pl->kind, sizeof pl->kind, id);
        pl->title = wdup_utf8(jstr(jget(x, "title"))); pl->owner = wdup_utf8(jstr(jget(x, "owner")));
        const char* u = jstr(jget(x, "permalink_url")); if (u[0]) pl->url = xstrdup(u);
        pl->cover = sc_art(jstr(jget(x, "artwork_url")));
        JFOR(t, jget(x, "tracks")) { Track* tr = sc_track_parse(t); sc_track_restore(t, tr); if (tr && v->tracks.find(tr) < 0) v->tracks.push(tr); }
        pl->count = v->tracks.n; v->pl = pl; v->rev = ++g_scs_rev;
        g_scs.push(v);
    }
    d.free_(); free(raw);
    LOG("soundcloud library: %d saved", g_scs.n);
}
static void scs_remove(ScSaved* v) {
    int i = g_scs.find(v); if (i < 0) return;
    g_scs.remove(i); v->tracks.free_(); g_scs_rev++;
    // the Playlist and its strings stay allocated: navigation entries may still point at them
    free(v); scs_save();
}
static void sci_ago(i64 t, wchar_t* out, int cap) {
    i64 d = unix_now() - t; if (d < 0) d = 0;
    if (d < 90) wcopy(out, cap, L"обновлено только что");
    else if (d < 3600) swprintf(out, cap, L"обновлено %d мин назад", (int)(d / 60));
    else if (d < 86400) swprintf(out, cap, L"обновлено %d ч назад", (int)(d / 3600));
    else if (d < 2 * 86400) wcopy(out, cap, L"обновлено вчера");
    else { int n = (int)(d / 86400); swprintf(out, cap, L"обновлено %d %s назад", n, plural_ru(n, L"день", L"дня", L"дней")); }
}

// ---------------- links ----------------
#include "sc_link.h"

// ---------------- resolve: what the link points at ----------------
struct SciCand { char id[40], secret[48], set_type[16], uid[24]; bool likes, on, saved; int count; wchar_t* title; wchar_t* owner; char* cover; char* url; };
static void scic_free(SciCand* c) { if (!c) return; free(c->title); free(c->owner); free(c->cover); free(c->url); free(c); }
static SciCand* scic_playlist(J* p) {
    char num[24]; if (!p || p->type != J_OBJ || !jid(jget(p, "id"), num, sizeof num)) return 0;
    SciCand* c = (SciCand*)xcalloc(sizeof(SciCand)); scopy(c->id, sizeof c->id, num);
    scopy(c->secret, sizeof c->secret, jstr(jget(p, "secret_token")));
    scopy(c->set_type, sizeof c->set_type, jstr(jget(p, "set_type")));
    if (!c->set_type[0] && jbool(jget(p, "is_album"))) scopy(c->set_type, sizeof c->set_type, "album");
    jid(jpath(p, "user.id"), c->uid, sizeof c->uid);
    c->count = (int)jnum(jget(p, "track_count"), 0);
    c->title = wdup_utf8(jstr(jget(p, "title"))); c->owner = wdup_utf8(jstr(jpath(p, "user.username")));
    const char* art = jstr(jget(p, "artwork_url"));
    if (!art[0]) art = jstr(jget(jat(jget(p, "tracks"), 0), "artwork_url"));
    if (!art[0]) art = jstr(jpath(p, "user.avatar_url"));
    c->cover = sc_art(art);
    const char* u = jstr(jget(p, "permalink_url")); if (u[0]) c->url = xstrdup(u);
    return c;
}
struct SciResJob : Job {
    u32 gen; ScLink lk; bool ok, profile; char err[240];
    char uid[24]; wchar_t* name; char* avatar; char* user_url; int nlikes; Vec<SciCand*> cands;
};
static void sci_res_run(Job* jb) {
    SciResJob* j = (SciResJob*)jb;
    if (j->lk.short_link && !sci_follow(&j->lk, j->err, sizeof j->err)) return;
    Str path = {}; path.add("/resolve?url="); url_enc(&path, j->lk.url);
    ScRes r; bool got = sc_get(&r, path.c()); path.free_();
    if (!got) {
        if (r.status == 404) scopy(j->err, sizeof j->err, strstr(j->lk.url, "/sets/") ? "Плейлист не найден. Если он приватный, нужна ссылка с секретным ключом — …/sets/название/s-…" : "Ничего не нашли по этой ссылке — проверьте адрес");
        else sc_err(&r, j->err, sizeof j->err);
        sc_free(&r); return;
    }
    J* root = r.doc.root; const char* kind = jstr(jget(root, "kind"));
    if (!strcmp(kind, "playlist")) {
        SciCand* c = scic_playlist(root);
        if (!c) scopy(j->err, sizeof j->err, "SoundCloud ответил что-то непонятное — попробуйте ещё раз");
        else if (c->count <= 0) { scopy(j->err, sizeof j->err, "В этом плейлисте пока нет треков"); scic_free(c); }
        else { c->on = true; j->cands.push(c); j->ok = true; }
    } else if (!strcmp(kind, "user")) {
        j->profile = true; jid(jget(root, "id"), j->uid, sizeof j->uid);
        j->name = wdup_utf8(jstr(jget(root, "username"))); j->avatar = sc_art(jstr(jget(root, "avatar_url")));
        const char* pu = jstr(jget(root, "permalink_url")); if (pu[0]) j->user_url = xstrdup(pu);
        j->nlikes = (int)jnum(jget(root, "likes_count"), 0);
        if (j->nlikes > 0) {
            SciCand* c = (SciCand*)xcalloc(sizeof(SciCand)); snprintf(c->id, sizeof c->id, "likes:%s", j->uid); c->likes = true;
            scopy(c->uid, sizeof c->uid, j->uid); c->count = j->nlikes; c->title = xwcsdup(L"Лайки"); c->owner = xwcsdup(j->name);
            c->cover = j->avatar ? xstrdup(j->avatar) : 0;
            if (j->user_url) { Str s = {}; s.add(j->user_url); s.add("/likes"); c->url = xstrdup(s.c()); s.free_(); }
            j->cands.push(c);
        }
        sc_free(&r);
        char p2[160]; snprintf(p2, sizeof p2, "/users/%s/playlists?limit=50&linked_partitioning=1", j->uid);
        Str next = {}; next.add(p2);
        for (int page = 0; page < 4 && next.n; page++) {
            ScRes r2; if (!sc_get(&r2, next.c())) { sc_free(&r2); break; }
            JFOR(x, jget(r2.doc.root, "collection")) { SciCand* c = scic_playlist(x); if (c && c->count > 0) j->cands.push(c); else scic_free(c); }
            const char* nh = jstr(jget(r2.doc.root, "next_href")); next.clear(); if (nh[0]) next.add(nh);
            sc_free(&r2);
        }
        next.free_();
        j->ok = j->cands.n > 0;
        if (!j->ok) scopy(j->err, sizeof j->err, "У этого профиля нет открытых плейлистов и лайков");
        return;
    } else if (!strcmp(kind, "track")) scopy(j->err, sizeof j->err, "Это ссылка на трек. Для импорта нужна ссылка на плейлист, альбом или профиль");
    else if (!strcmp(kind, "system-playlist") || strstr(kind, "station")) scopy(j->err, sizeof j->err, "Подборки SoundCloud не импортируются — откройте плейлист автора и скопируйте ссылку на него");
    else scopy(j->err, sizeof j->err, "По этой ссылке нет плейлиста или профиля");
    sc_free(&r);
}

// ---------------- import / refresh ----------------
enum { SCI_M_IMPORT, SCI_M_SAVE, SCI_M_REFRESH, SCI_M_AUTO };
struct SciItem {
    char id[40], secret[48], set_type[16], uid[24]; bool likes, ok, gone; int expect;
    wchar_t* title; wchar_t* owner; char* cover; char* url; char err[200]; Vec<Track*> tracks;
};
struct SciImpJob : Job { int mode; Vec<SciItem*> items; volatile LONG ndone, total, cur; };
static SciImpJob* g_sci_job;   // one import at a time (UI thread owns the pointer until done)
static bool sci_job_has(const char* id) {
    if (!g_sci_job) return false;
    for (int i = 0; i < g_sci_job->items.n; i++) if (!strcmp(g_sci_job->items[i]->id, id)) return true;
    return false;
}
static void sci_set(wchar_t** dst, const char* v) { free(*dst); *dst = wdup_utf8(v); }
static void sci_fetch_playlist(SciImpJob* j, SciItem* it, LONG base) {
    char path[200]; snprintf(path, sizeof path, "/playlists/%s?representation=full%s%s", it->id, it->secret[0] ? "&secret_token=" : "", it->secret);
    ScRes r;
    if (!sc_get(&r, path)) {
        it->gone = r.status == 404;
        if (it->gone) scopy(it->err, sizeof it->err, "плейлист удалён или стал приватным"); else sc_err(&r, it->err, sizeof it->err);
        sc_free(&r); return;
    }
    J* root = r.doc.root;
    SciCand* c = scic_playlist(root);
    if (c) {
        free(it->title); it->title = c->title; c->title = 0; free(it->owner); it->owner = c->owner; c->owner = 0;
        free(it->cover); it->cover = c->cover; c->cover = 0; if (c->url) { free(it->url); it->url = c->url; c->url = 0; }
        scopy(it->set_type, sizeof it->set_type, c->set_type); if (c->secret[0]) scopy(it->secret, sizeof it->secret, c->secret);
        scic_free(c);
    }
    sc_parse_tracks(jget(root, "tracks"), &it->tracks); sc_free(&r);
    char extra[160] = ""; if (it->secret[0]) snprintf(extra, sizeof extra, "&playlistId=%s&playlistSecretToken=%s", it->id, it->secret);
    bool all = true; int n = it->tracks.n;
    for (int k = 0; k < n; k += 50) {
        if (!sc_fill(&it->tracks, k, 50, extra[0] ? extra : 0, true)) all = false;
        InterlockedExchange(&j->ndone, base + Min(Min(k + 50, n), Max(it->expect, 1)));
    }
    if (all) for (int k = it->tracks.n - 1; k >= 0; k--) if (!it->tracks[k]->full) it->tracks.remove(k);   // deleted or hidden on SoundCloud
    it->ok = true;
}
static void sci_fetch_likes(SciImpJob* j, SciItem* it, LONG base) {
    char path[200]; ScRes r;
    snprintf(path, sizeof path, "/users/%s", it->uid);
    if (sc_get(&r, path)) {
        const char* name = jstr(jget(r.doc.root, "username"));
        if (name[0]) { sci_set(&it->owner, name); Str t = {}; t.add("Лайки · "); t.add(name); sci_set(&it->title, t.c()); t.free_(); }
        char* av = sc_art(jstr(jget(r.doc.root, "avatar_url"))); if (av) { free(it->cover); it->cover = av; }
        const char* pu = jstr(jget(r.doc.root, "permalink_url"));
        if (pu[0]) { Str s = {}; s.add(pu); s.add("/likes"); free(it->url); it->url = xstrdup(s.c()); s.free_(); }
    } else if (r.status == 404) { it->gone = true; scopy(it->err, sizeof it->err, "профиль удалён"); sc_free(&r); return; }
    sc_free(&r);
    snprintf(path, sizeof path, "/users/%s/track_likes?limit=200&linked_partitioning=1", it->uid);
    Str next = {}; next.add(path); bool failed = false;
    for (int page = 0; page < 20 && next.n && it->tracks.n < 3000; page++) {
        if (!sc_get(&r, next.c())) { sc_err(&r, it->err, sizeof it->err); sc_free(&r); failed = true; break; }
        sc_parse_tracks(jget(r.doc.root, "collection"), &it->tracks);
        const char* nh = jstr(jget(r.doc.root, "next_href")); next.clear(); if (nh[0]) next.add(nh);
        sc_free(&r);
        InterlockedExchange(&j->ndone, base + Min(it->tracks.n, Max(it->expect, 1)));
    }
    next.free_();
    it->ok = !failed;
}
static void sci_imp_run(Job* jb) {
    SciImpJob* j = (SciImpJob*)jb; LONG base = 0;
    for (int i = 0; i < j->items.n; i++) {
        SciItem* it = j->items[i]; InterlockedExchange(&j->cur, i);
        if (it->likes) sci_fetch_likes(j, it, base); else sci_fetch_playlist(j, it, base);
        base += Max(it->expect, 1); InterlockedExchange(&j->ndone, base);
        LOG("soundcloud import %s: %d tracks, ok %d", it->id, it->tracks.n, it->ok);
    }
}
static void sci_item_free(SciItem* it) { free(it->title); free(it->owner); free(it->cover); free(it->url); it->tracks.free_(); free(it); }

// ---------------- dialog state ----------------
enum { SCI_IDLE, SCI_RESOLVING, SCI_ERROR, SCI_FOUND, SCI_IMPORTING, SCI_DONE };
static struct {
    bool open; int st; u32 gen, nav; TextBuf tb; char err[240]; double due;
    bool profile, tab_saved; int tab; char uid[24]; wchar_t* name; char* avatar; char* user_url; Vec<SciCand*> cands;   // tab_saved: what the link shows is all in the library
    int done_ok, done_tracks, done_fail; char done_err[200]; char done_id[40];
} g_sci;
static void sci_clear_result() {
    for (int i = 0; i < g_sci.cands.n; i++) scic_free(g_sci.cands[i]);
    g_sci.cands.free_(); free(g_sci.name); free(g_sci.avatar); free(g_sci.user_url);
    g_sci.name = 0; g_sci.avatar = 0; g_sci.user_url = 0; g_sci.profile = false; g_sci.tab_saved = false; g_sci.uid[0] = 0;
}
static void sci_res_done(Job* jb) {
    SciResJob* j = (SciResJob*)jb;
    if (j->gen == g_sci.gen && g_sci.st == SCI_RESOLVING) {
        sci_clear_result();
        if (j->ok) {
            g_sci.st = SCI_FOUND; g_sci.profile = j->profile; g_sci.tab = j->lk.tab;
            g_sci.cands = j->cands; memset(&j->cands, 0, sizeof j->cands);
            g_sci.name = j->name; g_sci.avatar = j->avatar; g_sci.user_url = j->user_url; j->name = 0; j->avatar = 0; j->user_url = 0;
            scopy(g_sci.uid, sizeof g_sci.uid, j->uid);
            int match = 0, match_saved = 0;   // a profile tab (…/likes, …/sets, …/albums) preselects what it shows; already saved ones stay off
            for (int i = 0; i < g_sci.cands.n; i++) {
                SciCand* c = g_sci.cands[i]; c->saved = scs_find(c->id) != 0;
                if (!g_sci.profile) { c->on = true; continue; }
                bool album = !c->likes && sc_is_album(c->set_type);
                bool want = g_sci.tab == SCTAB_LIKES ? c->likes : g_sci.tab == SCTAB_SETS ? (!c->likes && !album) : g_sci.tab == SCTAB_ALBUMS ? album : true;
                c->on = want && !c->saved; match += want; match_saved += want && c->saved;
            }
            g_sci.tab_saved = match > 0 && match == match_saved;
            // the tab has nothing of that kind (no albums, say): offer the whole profile instead
            if (g_sci.profile && !match) for (int i = 0; i < g_sci.cands.n; i++) { SciCand* c = g_sci.cands[i]; c->on = !c->saved; }
        } else { g_sci.st = SCI_ERROR; scopy(g_sci.err, sizeof g_sci.err, j->err[0] ? j->err : "Не получилось открыть ссылку"); }
        request_redraw();
    }
    for (int i = 0; i < j->cands.n; i++) scic_free(j->cands[i]);
    j->cands.free_(); free(j->name); free(j->avatar); free(j->user_url);
}
static void sci_resolve() {
    g_sci.due = 0;
    if (g_sci.st == SCI_IMPORTING) return;
    if (!g_sci.tb.len) { g_sci.st = SCI_IDLE; return; }
    char* u = utf8_dup_w(g_sci.tb.s); ScLink lk; char err[240];
    bool ok = sci_link(u, &lk, err, sizeof err); free(u);
    sci_clear_result(); g_sci.gen++;
    if (!ok) { g_sci.st = SCI_ERROR; scopy(g_sci.err, sizeof g_sci.err, err); request_redraw(); return; }
    g_sci.st = SCI_RESOLVING;
    SciResJob* j = job_new<SciResJob>(sci_res_run, sci_res_done); j->gen = g_sci.gen; j->lk = lk; job_submit(j);
    request_redraw();
}
static void sci_reset() { g_sci.gen++; sci_clear_result(); g_sci.st = g_sci_job && g_sci_job->mode == SCI_M_IMPORT ? SCI_IMPORTING : SCI_IDLE; tb_set(&g_sci.tb, L""); g_sci.err[0] = 0; g_sci.due = 0; }
static void sci_close() {
    if (!g_sci.open) return;
    g_sci.open = false; if (ui.focus == ID("sci_field")) ui.focus = 0;
    if (g_sci.st != SCI_IMPORTING) sci_reset();
    request_redraw();
}
static void sci_open(const char* url = 0) {
    if (g_sci.open && !url) return;
    g_sci.open = true; g_sci.nav = g_nav_serial; ui.focus = ID("sci_field");
    if (g_sci.st == SCI_IMPORTING) { request_redraw(); return; }
    if (url && url[0]) { wchar_t* w = wdup_utf8(url); tb_set(&g_sci.tb, w); free(w); sci_resolve(); return; }
    if (!g_sci.tb.len) {   // a SoundCloud link in the clipboard: take it right away
        wchar_t* c = clip_get();
        if (c) {
            char* u = utf8_dup_w(c); ScLink lk; char err[240];
            if (strlen(u) < 4000 && sci_domain(u) && sci_link(u, &lk, err, sizeof err) && strlen(lk.url) < 250) {
                wchar_t* w = wdup_utf8(lk.url); tb_set(&g_sci.tb, w); free(w); sci_resolve();
            }
            free(u); free(c);
        }
    }
    request_redraw();
}
static void sci_imp_done(Job* jb);
static void sci_start(int mode, Vec<SciItem*>* items) {
    SciImpJob* j = job_new<SciImpJob>(sci_imp_run, sci_imp_done);
    j->mode = mode; j->items = *items; memset(items, 0, sizeof *items);
    LONG total = 0; for (int i = 0; i < j->items.n; i++) total += Max(j->items[i]->expect, 1);
    j->total = Max(total, (LONG)1);
    g_sci_job = j; job_submit(j); request_redraw();
}
static SciItem* sci_item_from(const char* id, const char* secret, const char* set_type, const char* uid, bool likes, int expect,
                              const wchar_t* title, const wchar_t* owner, const char* cover, const char* url) {
    SciItem* it = (SciItem*)xcalloc(sizeof(SciItem));
    scopy(it->id, sizeof it->id, id); scopy(it->secret, sizeof it->secret, secret); scopy(it->set_type, sizeof it->set_type, set_type);
    scopy(it->uid, sizeof it->uid, uid); it->likes = likes; it->expect = expect;
    it->title = xwcsdup(title ? title : L""); it->owner = xwcsdup(owner ? owner : L"");
    it->cover = cover ? xstrdup(cover) : 0; it->url = url ? xstrdup(url) : 0;
    return it;
}
static void sci_import_selected() {
    if (g_sci_job) { toast(L"Импорт уже идёт — подождите немного", I_CLOUD); return; }
    Vec<SciItem*> items = {};
    for (int i = 0; i < g_sci.cands.n; i++) {
        SciCand* c = g_sci.cands[i]; if (!c->on) continue;
        wchar_t t[300]; if (c->likes) swprintf(t, 300, L"Лайки · %s", c->owner ? c->owner : L""); else wcopy(t, 300, c->title);
        items.push(sci_item_from(c->id, c->secret, c->set_type, c->uid, c->likes, c->count, t, c->owner, c->cover, c->url));
    }
    if (!items.n) return;
    sci_start(SCI_M_IMPORT, &items); g_sci.st = SCI_IMPORTING;
}
static void sci_refresh(ScSaved* v, bool quiet) {
    if (g_sci_job) { if (!quiet) toast(L"Импорт уже идёт — подождите немного", I_CLOUD); return; }
    Vec<SciItem*> items = {};
    items.push(sci_item_from(v->id, v->secret, v->set_type, v->likes ? v->id + 6 : "", v->likes, v->tracks.n, v->pl->title, v->pl->owner, v->pl->cover, v->pl->url));
    v->auto_tried = true;
    sci_start(quiet ? SCI_M_AUTO : SCI_M_REFRESH, &items);
}
static void sci_save_playlist(const char* id, Playlist* p, int n) {
    if (g_sci_job) { toast(L"Импорт уже идёт — подождите немного", I_CLOUD); return; }
    Vec<SciItem*> items = {};
    items.push(sci_item_from(id, "", "", "", false, p && p->count ? p->count : n, p ? p->title : 0, p ? p->owner : 0, p ? p->cover : 0, p ? p->url : 0));
    sci_start(SCI_M_SAVE, &items);
}
static void sci_imp_done(Job* jb) {
    SciImpJob* j = (SciImpJob*)jb; g_sci_job = 0;
    int ok = 0, tracks = 0, fails = 0, added = 0, removed = 0; bool gone = false; ScSaved* last = 0; char ferr[200] = "";
    for (int i = j->items.n - 1; i >= 0; i--) {   // backwards: the first item ends up first in the library
        SciItem* it = j->items[i];
        if (!it->ok) { fails++; gone |= it->gone; if (!ferr[0]) scopy(ferr, sizeof ferr, it->err); continue; }
        ScSaved* v = scs_find(it->id);
        if (!v) {
            v = (ScSaved*)xcalloc(sizeof(ScSaved)); scopy(v->id, sizeof v->id, it->id);
            v->pl = (Playlist*)xcalloc(sizeof(Playlist)); scopy(v->pl->uid, sizeof v->pl->uid, "scs"); scopy(v->pl->kind, sizeof v->pl->kind, it->id);
            v->imported = unix_now(); g_scs.insert(0, v);
        } else {
            for (int k = 0; k < it->tracks.n; k++) if (v->tracks.find(it->tracks[k]) < 0) added++;
            for (int k = 0; k < v->tracks.n; k++) if (it->tracks.find(v->tracks[k]) < 0) removed++;
        }
        scopy(v->secret, sizeof v->secret, it->secret); scopy(v->set_type, sizeof v->set_type, it->set_type); v->likes = it->likes;
        Playlist* p = v->pl;   // old strings may still be on screen this frame: replaced, not freed
        if (it->title && it->title[0]) { p->title = it->title; it->title = 0; }
        if (it->owner && it->owner[0]) { p->owner = it->owner; it->owner = 0; }
        if (it->cover) { p->cover = it->cover; it->cover = 0; }
        if (it->url) { p->url = it->url; it->url = 0; }
        if (!p->title) p->title = xwcsdup(L"Плейлист SoundCloud");
        v->tracks.free_(); v->tracks = it->tracks; memset(&it->tracks, 0, sizeof it->tracks);
        p->count = v->tracks.n; v->updated = unix_now(); v->rev = ++g_scs_rev; v->auto_tried = true;
        ok++; tracks += v->tracks.n; last = v;
    }
    if (ok) scs_save();
    wchar_t msg[200]; wchar_t* fe = wdup_utf8(ferr);
    if (j->mode == SCI_M_IMPORT) {
        g_sci.done_ok = ok; g_sci.done_tracks = tracks; g_sci.done_fail = fails; scopy(g_sci.done_err, sizeof g_sci.done_err, ferr);
        scopy(g_sci.done_id, sizeof g_sci.done_id, ok == 1 && last ? last->id : "");
        if (g_sci.st == SCI_IMPORTING) g_sci.st = SCI_DONE;
        if (!g_sci.open) {
            if (ok) { swprintf(msg, 200, L"SoundCloud: сохранено %d %s · %d %s", ok, plural_ru(ok, L"плейлист", L"плейлиста", L"плейлистов"), tracks, plural_ru(tracks, L"трек", L"трека", L"треков")); toast(msg, I_CLOUD, false, 3.4); }
            else { swprintf(msg, 200, L"Импорт не удался: %s", fe); toast(msg, I_X, true, 3.6); }
            sci_reset();
        }
    } else if (j->mode == SCI_M_SAVE) {
        if (ok) toast(L"Сохранено в «Плейлисты» — раздел SoundCloud", I_CHECK, false, 3.0);
        else { swprintf(msg, 200, L"Не удалось сохранить: %s", fe); toast(msg, I_X, true, 3.6); }
    } else {
        bool quiet = j->mode == SCI_M_AUTO;
        const wchar_t* head = quiet ? L"Плейлист обновился" : L"Обновлено";
        if (ok && added && removed) { swprintf(msg, 200, L"%s: +%d %s, убрано %d", head, added, plural_ru(added, L"трек", L"трека", L"треков"), removed); toast(msg, I_REFRESH, false, 3.2); }
        else if (ok && added) { swprintf(msg, 200, L"%s: +%d %s", head, added, plural_ru(added, L"трек", L"трека", L"треков")); toast(msg, I_REFRESH); }
        else if (ok && removed) { swprintf(msg, 200, L"%s: убрано %d %s", head, removed, plural_ru(removed, L"трек", L"трека", L"треков")); toast(msg, I_REFRESH); }
        else if (ok && !quiet) toast(L"Обновлено — изменений нет", I_CHECK);
        else if (!ok && gone && !quiet) toast(L"На SoundCloud его больше нет — сохранённая копия осталась", I_CLOUD, true, 3.6);
        else if (!ok && !quiet) { swprintf(msg, 200, L"Не обновилось: %s", fe); toast(msg, I_X, true, 3.6); }
    }
    free(fe);
    for (int i = 0; i < j->items.n; i++) sci_item_free(j->items[i]);
    j->items.free_();
    request_redraw();
}

// ---------------- dialog ----------------
#define SC_ORANGE0 0xFFF7A77Eu
#define SC_ORANGE1 0xFFE2683Fu
static void sci_badge(Rect r, float rad, int ic, float isz, bool fill = false) {
    fill_rrect_grad(r, rad, SC_ORANGE0, SC_ORANGE1, true);
    fill_rrect_grad({ r.x, r.y, r.w, r.h * 0.55f }, rad, 0x38FFFFFFu, 0x00FFFFFFu, true);
    icon(ic, r.cx(), r.cy(), isz, 0xFF2A1A14u, fill);
}
static void sci_check(float cx, float cy, float on, float hv) {
    if (on < 0.99f) { fill_circle(cx, cy, 11, with_a(0xFFFFFFFFu, 0.05f + 0.05f * hv)); stroke_circle(cx, cy, 10.5f, with_a(0xFFFFFFFFu, 0.30f + 0.15f * hv), 1.5f); }
    if (on > 0.01f) {
        push_alpha(on); fill_circle(cx, cy, 11 * (0.7f + 0.3f * on), C_LAV);
        icon(I_CHECK, cx, cy, 14, 0xFF1E1A2Eu, false, 2.6f); pop_alpha();
    }
}
static float sci_content_h(float w) {
    switch (g_sci.st) {
        case SCI_IDLE: return 150;
        case SCI_RESOLVING: return 104;
        case SCI_ERROR: { wchar_t* e = wdup_utf8(g_sci.err); float h = text_h(F_WRAPS, e, w - 118); free(e); return Max(50.f, h + 28) + 22; }
        case SCI_FOUND: return g_sci.profile ? 72 + g_sci.cands.n * 58.f + 12 + 88 : 112 + 88;
        case SCI_IMPORTING: return 96 + 88;
        case SCI_DONE: return 140 + (g_sci.done_ok && g_sci.done_fail ? 22.f : 0.f) + 88;
    }
    return 120;
}
static void sci_overlay() {
    float a = anim(ID("sci_sheet"), g_sci.open ? 1.f : 0.f, 0.36f, 1.f);
    if (a < 0.002f) return;
    Rect full = { 0, 0, g.w, g.h };
    ui_block(full, ID("sciblock")); nodrag(full);
    float w = Min(620.f, g.w - 48);
    float top = Max(64.f, g.h * 0.5f - 300.f);
    float ht = Min(g.h - top - 40, 156.f + sci_content_h(w));
    float h = anim(ID("sci_h"), ht, 0.34f, 0.92f);
    Rect p = { (g.w - w) * 0.5f, top, w, h };
    if (g_sci.open && ui.lpress && !p.has(ui.mx, ui.my)) sci_close();
    if (g_sci.open && g_sci.due > 0) { if (ui.t >= g_sci.due) { if (!g_dry) sci_resolve(); } else ui_wake_in(g_sci.due - ui.t); }
    fill_rect(full, with_a(0xFF08070Du, a * 0.55f));
    push_alpha(a); push_translate(0, (1 - a) * 12);
    GlassStyle st = glass_style(GS_PANEL);
    st.tint = 0xD223222Cu; st.frost = 0.95f; st.blur = 18; st.rim = 0.8f; st.refract = 3;
    st.shadow = 0.45f; st.shadow_blur = 32; st.shadow_dy = 14;
    glass_rrect(p, 28, st);
    ui_push_clip(p);
    // header
    sci_badge({ p.x + 24, p.y + 24, 44, 44 }, 14, I_CLOUD, 22);
    text(F_H2, L"Импорт из SoundCloud", p.x + 82, p.y + 20, w - 160, 28, C_TXT);
    text(F_SMALL, L"Плейлисты, альбомы и лайки — по ссылке", p.x + 82, p.y + 48, w - 160, 20, C_TXT2);
    if (gbtn(ID("sci_close"), { p.r() - 62, p.y + 28, 36, 36 }, I_X, C_TXT2, 17, false, GS_BUTTON)) sci_close();
    // link field
    u64 fid = ID("sci_field");
    float fy = p.y + 90;
    if (g_sci.open && ui.ctrl && ui.focus != fid) for (int i = 0; i < ui.nkeys; i++) if (ui.keys[i] == 'V') { ui.focus = fid; g_sci.tb.anchor = 0; g_sci.tb.caret = g_sci.tb.len; }
    int fres = textfield(fid, { p.x + 24, fy, w - 48 - 128, 46 }, &g_sci.tb, L"soundcloud.com/…", I_CLOUD);
    if (g_sci.open && fres == 1 && g_sci.st != SCI_IMPORTING) {
        if (g_sci.st == SCI_ERROR || g_sci.st == SCI_DONE) g_sci.st = SCI_IDLE;
        bool blank = true; for (int i = 0; i < g_sci.tb.len; i++) if (!iswspace(g_sci.tb.s[i])) { blank = false; break; }
        if (blank) { g_sci.gen++; sci_clear_result(); g_sci.st = SCI_IDLE; g_sci.err[0] = 0; }   // field cleared: back to the hints
        char* u = utf8_dup_w(g_sci.tb.s); g_sci.due = !blank && sci_domain(u) ? ui.t + 0.45 : 0; free(u);
    }
    if (g_sci.open && fres == 2) sci_resolve();
    bool can_find = g_sci.tb.len > 0 && g_sci.st != SCI_IMPORTING && g_sci.st != SCI_RESOLVING;
    if (pill_btn(ID("sci_find"), { p.r() - 24 - 116, fy, 116, 46 }, L"Найти", -1, can_find && (g_sci.st == SCI_IDLE || g_sci.st == SCI_ERROR), can_find) && g_sci.open) sci_resolve();
    float cy = p.y + 156, by = p.b() - 24 - 46;
    switch (g_sci.st) {
    case SCI_IDLE: {
        static const struct { int ic; const wchar_t* a; const wchar_t* b; } hints[] = {
            { I_LIB, L"Плейлист или альбом", L"soundcloud.com/автор/sets/название" },
            { I_USER, L"Профиль — выберите плейлисты и лайки", L"soundcloud.com/автор" },
            { I_KEY, L"Приватный плейлист", L"ссылка с ключом …/s-…" },
            { I_ZAP, L"Короткие ссылки из приложения", L"on.soundcloud.com/…" } };
        for (int i = 0; i < 4; i++) {
            float yy = cy + 4 + i * 34;
            icon(hints[i].ic, p.x + 42, yy + 15, 16, C_LAV2);
            text(F_SMALLB, hints[i].a, p.x + 66, yy, w - 100, 30, C_TXT);
            float aw = text_w(F_SMALLB, hints[i].a);
            text(F_SMALL, hints[i].b, p.x + 66 + aw + 10, yy, w - 100 - aw - 10, 30, C_TXT3);
        }
        break;
    }
    case SCI_RESOLVING:
        spinner(p.cx(), cy + 30, 13, C_LAV);
        text(F_SMALL, L"Ищем на SoundCloud…", p.x, cy + 54, w, 20, C_TXT2, AL_C);
        break;
    case SCI_ERROR: {
        wchar_t* e = wdup_utf8(g_sci.err); float eh = text_h(F_WRAPS, e, w - 118);
        Rect eb = { p.x + 24, cy, w - 48, Max(50.f, eh + 28) };
        fill_rrect(eb, 16, 0x1CF08BA0u); stroke_rrect(eb, 16, 0x30F08BA0u, 1);
        fill_circle(eb.x + 26, eb.y + 25, 11, 0x30F08BA0u); icon(I_X, eb.x + 26, eb.y + 25, 12, C_ERR, false, 2.4f);
        text(F_WRAPS, e, eb.x + 50, eb.y + 14, eb.w - 70, 0, C_TXT);
        free(e);
        break;
    }
    case SCI_FOUND: {
        if (!g_sci.cands.n) break;
        if (!g_sci.profile) {
            SciCand* c = g_sci.cands[0];
            Rect cv = { p.x + 24, cy, 104, 104 };
            shadow(cv, 16, 18, 0.35f, 6);
            if (c->cover) draw_img(img_req(c->cover, 104), cv, 16); else { fill_rrect(cv, 16, 0xFF34343Du); icon(I_MUSIC, cv.cx(), cv.cy(), 32, C_TXT3); }
            stroke_rrect(cv, 16, 0x18FFFFFFu, 1);
            float tx = cv.r() + 20, tw = p.r() - 24 - tx;
            wchar_t k[80]; swprintf(k, 80, L"%s%s", sc_is_album(c->set_type) ? L"АЛЬБОМ" : L"ПЛЕЙЛИСТ", c->secret[0] ? L" · ПРИВАТНЫЙ" : L"");
            text(F_TINY, k, tx, cy + 10, tw, 16, C_TXT3);
            text(F_H3, c->title, tx, cy + 28, tw, 26, C_TXT);
            wchar_t sb[200]; swprintf(sb, 200, L"%s · %d %s", c->owner ? c->owner : L"", c->count, plural_ru(c->count, L"трек", L"трека", L"треков"));
            text(F_SMALL, sb, tx, cy + 58, tw, 20, C_TXT2);
            if (c->saved) text(F_SMALL, L"Уже в медиатеке — импорт обновит копию", tx, cy + 80, tw, 20, C_LAV2);
            text(F_SMALL, L"Появится в «Плейлистах», раздел SoundCloud", p.x + 28, by, w - 330, 46, C_TXT3);
            if (pill_btn(ID("sci_go"), { p.r() - 24 - 250, by, 250, 46 }, c->saved ? L"Обновить копию" : L"Сохранить в медиатеку", c->saved ? I_REFRESH : I_PLUS, true)) sci_import_selected();
            break;
        }
        Rect av = { p.x + 24, cy, 52, 52 };
        if (g_sci.avatar) draw_img(img_req(g_sci.avatar, 52), av, -1.f); else { fill_circle(av.cx(), av.cy(), 26, 0xFF34343Du); icon(I_USER, av.cx(), av.cy(), 22, C_TXT3); }
        int npl = 0, on = 0, ntr = 0; bool likes = false;
        for (int i = 0; i < g_sci.cands.n; i++) { SciCand* c = g_sci.cands[i]; if (c->likes) likes = true; else npl++; if (c->on) { on++; ntr += c->count; } }
        text(F_H3, g_sci.name ? g_sci.name : L"", av.r() + 14, cy + 4, w - 260, 24, C_TXT);
        wchar_t sb[160];
        if (likes) swprintf(sb, 160, L"%d %s · лайки", npl, plural_ru(npl, L"плейлист", L"плейлиста", L"плейлистов"));
        else swprintf(sb, 160, L"%d %s", npl, plural_ru(npl, L"плейлист", L"плейлиста", L"плейлистов"));
        text(F_SMALL, sb, av.r() + 14, cy + 30, w - 260, 20, C_TXT2);
        bool all = on == g_sci.cands.n;
        if (pill_btn(ID("sci_all"), { p.r() - 24 - 140, cy + 9, 140, 34 }, all ? L"Снять все" : L"Выбрать все"))
            for (int i = 0; i < g_sci.cands.n; i++) g_sci.cands[i]->on = !all;
        float ly = cy + 68;
        Rect view = { p.x + 10, ly, w - 20, Max(0.f, by - 14 - ly) };
        fill_rect({ p.x + 24, ly - 1, w - 48, 1 }, 0x12FFFFFFu);
        Scroll* sc; u64 sid = ID("sci_list");
        float off = scroll_begin(sid, view, &sc);
        for (int i = 0; i < g_sci.cands.n; i++) {
            SciCand* c = g_sci.cands[i];
            Rect rr = { view.x + 6, ly + 6 + i * 58 - off, view.w - 12, 54 };
            if (rr.b() < view.y || rr.y > view.b()) continue;
            u64 rid = IDp(c, 93);
            int f = ui_button(rid, rr);
            float hv = hover_t(rid, f & B_HOVER);
            if (hv > 0.01f) fill_rrect(rr, 14, with_a(0x12FFFFFFu, hv));
            if (f & B_CLICK) c->on = !c->on;
            sci_check(rr.x + 22, rr.cy(), anim(IDi(rid, 1), c->on ? 1.f : 0.f, 0.2f, 0.9f), hv);
            Rect cv = { rr.x + 46, rr.y + 6, 42, 42 };
            if (c->likes) sci_badge(cv, 10, I_HEART, 18, true);
            else if (c->cover) draw_img(img_req(c->cover, 42), cv, 10);
            else { fill_rrect(cv, 10, 0xFF34343Du); icon(I_MUSIC, cv.cx(), cv.cy(), 18, C_TXT3); }
            float tx = cv.r() + 14, tw = rr.r() - 16 - tx - (c->saved ? 104 : 0);
            text(F_BODYB, c->title, tx, rr.y + 8, tw, 20, C_TXT);
            wchar_t s2[120]; swprintf(s2, 120, L"%s%d %s", sc_is_album(c->set_type) ? L"Альбом · " : c->secret[0] ? L"Приватный · " : L"", c->count, plural_ru(c->count, L"трек", L"трека", L"треков"));
            text(F_SMALL, s2, tx, rr.y + 29, tw, 18, C_TXT2);
            if (c->saved) text(F_TINY, L"В МЕДИАТЕКЕ", rr.r() - 16 - 104, rr.y, 104, rr.h, C_LAV2, AL_R);
        }
        scroll_end(sid, view, sc, g_sci.cands.n * 58.f + 12);
        wchar_t sel[120];
        if (on) swprintf(sel, 120, L"Выбрано %d · %d %s", on, ntr, plural_ru(ntr, L"трек", L"трека", L"треков"));
        else wcopy(sel, 120, g_sci.tab_saved ? L"Уже в медиатеке — отметьте, чтобы обновить" : L"Ничего не выбрано");
        text(F_SMALL, sel, p.x + 28, by, w - 320, 46, C_TXT2);
        wchar_t go[64]; swprintf(go, 64, L"Импортировать (%d)", on);
        if (pill_btn(ID("sci_go"), { p.r() - 24 - 236, by, 236, 46 }, go, I_PLUS, true, on > 0)) sci_import_selected();
        break;
    }
    case SCI_IMPORTING: {
        SciImpJob* j = g_sci_job; if (!j || !j->items.n) break;
        int cur = Clamp((int)j->cur, 0, j->items.n - 1); SciItem* it = j->items[cur];
        int done = (int)Min(j->ndone, j->total), total = (int)j->total;
        float fa = anim(ID("sci_prog"), sat((float)done / (float)Max(1, total)), 0.3f, 1.f);
        wchar_t t1[300]; swprintf(t1, 300, L"Импортируем «%s»", it->title ? it->title : L"");
        text(F_BODYB, t1, p.x + 28, cy + 4, w - 56, 22, C_TXT);
        wchar_t t2[120];
        if (j->items.n > 1) swprintf(t2, 120, L"%d из %d · треков: %d из %d", cur + 1, j->items.n, done, total); else swprintf(t2, 120, L"Треков: %d из %d", done, total);
        text(F_SMALL, t2, p.x + 28, cy + 30, w - 56, 20, C_TXT2);
        Rect bar = { p.x + 28, cy + 64, w - 56, 8 };
        fill_rrect(bar, 4, 0x1CFFFFFFu); fill_rrect({ bar.x, bar.y, Max(8.f, bar.w * fa), bar.h }, 4, C_LAV);
        ui_wake_in(0.12);
        text(F_SMALL, L"Окно можно закрыть — импорт продолжится", p.x + 28, by, w - 220, 46, C_TXT3);
        if (pill_btn(ID("sci_hide"), { p.r() - 24 - 140, by, 140, 46 }, L"Скрыть")) sci_close();
        break;
    }
    case SCI_DONE: {
        bool good = g_sci.done_ok > 0;
        Rect ic = { p.cx() - 30, cy, 60, 60 };
        GlassStyle gs = glass_style(GS_CLEAR); gs.tint = good ? SK(lav, 0x30) : 0x30F08BA0u; glass_rrect(ic, 30, gs);
        icon(good ? I_CHECK : I_X, ic.cx(), ic.cy(), 26, good ? C_LAV2 : C_ERR, false, 2.4f);
        wchar_t t1[160], t2[260];
        if (!good) wcopy(t1, 160, L"Не получилось импортировать");
        else if (g_sci.done_ok == 1) wcopy(t1, 160, L"Готово — сохранено в медиатеку");
        else swprintf(t1, 160, L"Готово — сохранено %d %s", g_sci.done_ok, plural_ru(g_sci.done_ok, L"плейлист", L"плейлиста", L"плейлистов"));
        text(F_H3, t1, p.x + 24, cy + 72, w - 48, 26, C_TXT, AL_C);
        wchar_t* fe = wdup_utf8(g_sci.done_err);
        if (good) swprintf(t2, 260, L"%d %s · «Плейлисты», раздел SoundCloud", g_sci.done_tracks, plural_ru(g_sci.done_tracks, L"трек", L"трека", L"треков"));
        else wcopy(t2, 260, fe);
        text(F_SMALL, t2, p.x + 24, cy + 100, w - 48, 20, C_TXT2, AL_C);
        if (good && g_sci.done_fail) { swprintf(t2, 260, L"Не удалось: %d — %s", g_sci.done_fail, fe); text(F_SMALL, t2, p.x + 24, cy + 122, w - 48, 20, C_ERR, AL_C); }
        free(fe);
        float bw = good ? 210.f : 0.f;
        if (pill_btn(ID("sci_more"), { p.r() - 24 - bw - (good ? 12 : 0) - 170, by, 170, 46 }, L"Ещё ссылка", I_PLUS, !good)) { sci_reset(); ui.focus = fid; }
        if (good && pill_btn(ID("sci_open"), { p.r() - 24 - bw, by, bw, 46 }, g_sci.done_id[0] ? L"Открыть" : L"К плейлистам", I_LIB, true)) {
            ScSaved* v = g_sci.done_id[0] ? scs_find(g_sci.done_id) : 0;
            if (v) nav_go(P_PLAYLIST, "scs", v->id, v->pl); else nav_go(P_PLAYLISTS, "", "", 0, true);
            sci_close();
        }
        break;
    }
    }
    ui_pop_clip();
    pop_xform(); pop_alpha();
}
// start of a frame: deferred removals, closing on navigation
static void sci_tick() {
    if (g_scs_del) { ScSaved* v = g_scs_del; g_scs_del = 0; scs_remove(v); }
    if (g_sci.open && (g_state != ST_READY || g_sci.nav != g_nav_serial || g_np_open)) sci_close();
}

// ---------------- library section (Плейлисты) ----------------
static void sci_invite(float x, float y, float w) {
    Rect r = { x, y, w, 112 };
    u64 id = ID("sci_invite");
    int f = ui_button(id, r); float hv = hover_t(id, f & B_HOVER);
    GlassStyle st = glass_style(GS_CHIP); st.tint = mix_col(0x18282732u, 0x26302C40u, hv); st.shadow = 0.10f;
    glass_rrect(r, 24, gs_glow(st, r, hv * 0.6f));
    Rect bd = { r.x + 24, r.cy() - 30, 60, 60 };
    sci_badge(bd, 18, I_CLOUD, 28);
    float bw = w >= 700 ? 196.f : 0.f, tx = bd.r() + 20, tw = r.r() - 24 - (bw ? bw + 16 : 0) - tx;
    text(F_H3, L"Перенесите плейлисты из SoundCloud", tx, r.y + 30, tw, 24, C_TXT);
    text(F_SMALL, L"Ссылка на плейлист, альбом или профиль — треки сохранятся здесь", tx, r.y + 58, tw, 20, C_TXT2);
    bool go = (f & B_CLICK) != 0;
    if (bw > 0 && pill_btn(IDi(id, 2), { r.r() - 24 - bw, r.cy() - 22, bw, 44 }, L"Импортировать", I_PLUS, true)) go = true;
    if (go) sci_open();
}
static float sci_library(Rect area, float x, float y, float w) {
    y += 34;
    section_title(L"SoundCloud", x, y, w);
    if (g_scs.n) { wchar_t c[16]; swprintf(c, 16, L"%d", g_scs.n); text(F_BODY, c, x + text_w(F_H2, L"SoundCloud") + 12, y, 60, 28, C_TXT3); }
    y += 48;
    if (!g_scs.n) { sci_invite(x, y, w); return y + 112; }
    float cw; int n = grid_cols(w, 170, 22, &cw);
    for (int i = 0; i < g_scs.n; i++) {
        ScSaved* v = g_scs[i]; Playlist* p = v->pl;
        Rect r = { x + (i % n) * (cw + 22), y + (i / n) * (cw + 72), cw, cw + 54 };
        if (r.b() < area.y || r.y > area.b()) continue;
        wchar_t sub[80]; swprintf(sub, 80, L"%s%d %s", sc_is_album(v->set_type) && !v->likes ? L"Альбом · " : L"", v->tracks.n, plural_ru(v->tracks.n, L"трек", L"трека", L"треков"));
        int rr = v->likes ? card(IDp(v, 44), r, 0, p->title, sub, false, SC_ORANGE1, I_HEART) : card(IDp(v, 44), r, p->cover ? img_req(p->cover, cw) : 0, p->title, sub);
        if (rr == 1) nav_go(P_PLAYLIST, "scs", v->id, p);
        else if (rr == 2) nav_go_play(P_PLAYLIST, "scs", v->id, p);
    }
    return y + ((g_scs.n + n - 1) / n) * (cw + 72) - 18;
}
