// Plavno — UI: Liquid Glass chrome, shared components
#pragma once
#define TOP_H 88.f   // first content line below the floating top bar
#define BAR_Y 14.f
#define BAR_H 46.f
#define CAP_H 76.f
#include "player_bar_layout.h"
#define CAP_M 16.f
static float CX, CW; // content area (full window: content flows under the glass)
static Rect g_maxbtn, g_nodrag[16]; static int g_nnodrag; static bool g_max_hover, g_max_down;
static float g_np_t; static bool g_np_open; static bool g_queue_open;
static void nodrag(Rect r) { if (g_nnodrag < 16) g_nodrag[g_nnodrag++] = r; }
struct Hdr { const wchar_t* title; float scroll; };
static Hdr g_hdr;
static double g_search_due; static char g_search_sent[512];
static TextBuf g_search;
static Rect g_tabbar;
static float g_cap_appear;
// content column: centred, at most maxw wide
static void content_col(Rect area, float maxw, float* x, float* w) { float pad = 40; *w = Min(maxw, area.w - pad * 2); *x = area.x + (area.w - *w) * 0.5f; }

// ---------------- context menu ----------------
enum { MA_NONE, MA_PLAYNEXT, MA_ADDQ, MA_WAVE, MA_ALBUM, MA_ARTIST, MA_LIKE, MA_LINK, MA_DISLIKE, MA_DOWNLOAD, MA_BROWSER, MA_ART0 = 32 };
struct Menu { bool open; float x, y; Track* t; int acts[10]; int n; u32 serial; };
static Menu g_menu;
static void menu_open_track(Track* t, float x, float y) {
    if (!t) return;
    g_menu.open = true; g_menu.x = x; g_menu.y = y; g_menu.t = t; g_menu.n = 0; g_menu.serial++;
    int* a = g_menu.acts; int n = 0;
    if (is_sc(t)) {
        if (t->full && !t->available) { a[n++] = MA_LIKE; if (t->artist_id[0]) a[n++] = MA_ARTIST; a[n++] = MA_BROWSER; a[n++] = MA_LINK; g_menu.n = n; request_redraw(); return; }
        a[n++] = MA_PLAYNEXT; a[n++] = MA_ADDQ; a[n++] = MA_WAVE; a[n++] = MA_LIKE;
        if (t->artist_id[0]) a[n++] = MA_ARTIST;
        a[n++] = MA_BROWSER; a[n++] = MA_LINK;
        g_menu.n = n; request_redraw(); return;
    }
    a[n++] = MA_DOWNLOAD; a[n++] = MA_PLAYNEXT; a[n++] = MA_ADDQ; a[n++] = MA_WAVE; a[n++] = MA_LIKE;
    if (t->album_id[0]) a[n++] = MA_ALBUM;
    if (t->artist_id[0]) a[n++] = MA_ARTIST;
    a[n++] = MA_LINK;
    if (Q.wave && q_cur() == t) a[n++] = MA_DISLIKE;
    g_menu.n = n; request_redraw();
}
// several credited artists: a small menu to pick the one to open
static void menu_open_artists(Track* t, float x, float y) {
    if (!t) return;
    if (is_sc(t) || t->nart <= 1) { if (t->artist_id[0]) { g_np_open = false; nav_go(P_ARTIST, t->artist_id); } return; }
    g_menu.open = true; g_menu.x = x; g_menu.y = y; g_menu.t = t; g_menu.serial++;
    int n = 0; for (int i = 0; i < t->nart && n < 6; i++) g_menu.acts[n++] = MA_ART0 + i;
    g_menu.n = n; request_redraw();
}
static void menu_exec(int act, Track* t) {
    switch (act) {
        case MA_DOWNLOAD: {
            Download* d=download_find(t);
            if(d && (d->state==DL_DONE || d->state==DL_ACTIVE || d->state==DL_QUEUED)) { bool ready=d->state==DL_DONE; download_remove(d); toast(ready?L"Скачанный файл удалён. Трек остался в медиатеке.":L"Скачивание отменено",I_DOWNLOAD); }
            else download_request(t); break;
        }
        case MA_PLAYNEXT: q_insert_next(t); break;
        case MA_ADDQ: q_append(t); break;
        case MA_WAVE: if (is_sc(t)) { sc_radio_start(t); break; } { char seed[80]; snprintf(seed, sizeof seed, "track:%s", t->id); const char* s[1] = { seed }; wchar_t ti[160]; swprintf(ti, 160, L"Волна по треку «%s»", t->title ? t->title : L""); wave_start_seeds(s, 1, ti); toast(L"Запускаем волну по треку", I_WAVE); break; }
        case MA_ALBUM: nav_go(P_ALBUM, t->album_id); g_np_open = false; break;
        case MA_ARTIST: if (!is_sc(t) && t->nart > 1) { menu_open_artists(t, g_menu.x, g_menu.y); break; } nav_go(P_ARTIST, t->artist_id); g_np_open = false; break;
        default: if (act >= MA_ART0 && act < MA_ART0 + 6 && act - MA_ART0 < t->nart && t->art_ids[act - MA_ART0][0]) { nav_go(P_ARTIST, t->art_ids[act - MA_ART0]); g_np_open = false; } break;
        case MA_LIKE: toggle_like(t); break;
        case MA_BROWSER: case MA_LINK: if (is_sc(t)) {
            const char* u = t->sc && t->sc->permalink && t->sc->permalink[0] ? t->sc->permalink : 0; char tmp[64];
            if (!u) { snprintf(tmp, sizeof tmp, "https://soundcloud.com/tracks/%s", sc_num(t)); u = tmp; }
            wchar_t* w = wdup_utf8(u);
            if (act == MA_BROWSER) ShellExecuteW(g_hwnd, L"open", w, 0, 0, SW_SHOWNORMAL); else { clip_set(w); toast(L"Ссылка скопирована", I_COPY); }
            free(w); break;
        } else {
            char u[200]; if (t->album_id[0]) snprintf(u, sizeof u, "https://music.yandex.ru/album/%s/track/%s", t->album_id, t->id); else snprintf(u, sizeof u, "https://music.yandex.ru/track/%s", t->id);
            wchar_t* w = wdup_utf8(u); clip_set(w); free(w); toast(L"Ссылка скопирована", I_COPY); break;
        }
        case MA_DISLIKE: {
            ActJob* j = job_new<ActJob>(act_run, act_done); j->kind = AJ_DISLIKE; j->t = t; job_submit(j);
            EngState es = fes(); wave_fb("dislike", t, es.pos);
            q_next(true); toast(L"Больше не будем предлагать этот трек", I_DISLIKE); break;
        }
    }
}
static const wchar_t* menu_label(int a, Track* t) {
    switch (a) {
        case MA_DOWNLOAD: { Download* d=download_find(t); return d && d->state==DL_DONE?L"Удалить скачанное":d && (d->state==DL_ACTIVE||d->state==DL_QUEUED)?L"Отменить скачивание":L"Скачать трек"; }
        case MA_PLAYNEXT: return L"Играть следующим"; case MA_ADDQ: return L"Добавить в очередь"; case MA_WAVE: return is_sc(t) ? L"Похожие треки" : L"Моя волна по треку";
        case MA_BROWSER: return L"Открыть на SoundCloud";
        case MA_ALBUM: return L"Перейти к альбому"; case MA_ARTIST: return is_sc(t) ? L"Перейти к автору" : L"Перейти к исполнителю";
        case MA_LIKE: return track_liked(t) ? L"Убрать из «Мне нравится»" : L"Мне нравится";
        case MA_LINK: return L"Скопировать ссылку"; case MA_DISLIKE: return L"Не рекомендовать";
    }
    if (a >= MA_ART0 && a < MA_ART0 + 6 && t && a - MA_ART0 < t->nart && t->art_names[a - MA_ART0]) return t->art_names[a - MA_ART0];
    return L"";
}
static int menu_icon(int a) {
    switch (a) { case MA_BROWSER: return I_EXT; case MA_DOWNLOAD: return I_DOWNLOAD; case MA_PLAYNEXT: return I_LIST; case MA_ADDQ: return I_PLUS; case MA_WAVE: return I_WAVE; case MA_ALBUM: return I_DISC; case MA_ARTIST: return I_USER; case MA_LIKE: return I_HEART; case MA_LINK: return I_COPY; case MA_DISLIKE: return I_DISLIKE; }
    if (a >= MA_ART0 && a < MA_ART0 + 6) return I_USER;
    return -1;
}
// glass panel that grows out of the click point like a drop
static void menu_draw() {
    u64 mid = ID("menu");
    float t = anim(mid, g_menu.open ? 1.f : 0.f, g_menu.open ? 0.36f : 0.2f, g_menu.open ? 0.74f : 1.f);
    if (t < 0.01f && !g_menu.open) return;
    float w = 256, ih = 38, h = g_menu.n * ih + 12;
    float x = Min(g_menu.x, g.w - w - 10), y = g_menu.y; bool up = false;
    if (y + h > g.h - 10) { y = Max(10.f, g_menu.y - h); up = true; }
    Rect r = { x, y, w, h };
    if (g_menu.open) {
        ui_block({ 0, 0, g.w, g.h }, mid ^ 1);
        if ((ui.lpress || ui.rpress) && !r.has(ui.mx, ui.my)) { g_menu.open = false; ui.lpress = false; ui.rpress = false; }
        for (int i = 0; i < ui.nkeys; i++) if (ui.keys[i] == VK_ESCAPE) g_menu.open = false;
    }
    float ax = Clamp(g_menu.x, r.x + 18, r.r() - 18), ay = up ? r.b() - 18 : r.y + 18;
    Rect from = { ax - 18, ay - 18, 36, 36 };
    float k = Max(0.f, t);
    Rect cur = rect_lerp(from, r, k);
    if (cur.w < 1 || cur.h < 1) return;
    float rad = lerpf(18, 20, sat(k));
    GlassStyle st = glass_style(GS_PANEL); st.tint = 0x9A24232Cu;
    glass_rrect(cur, Min(rad, cur.h * 0.5f), st, sat(t * 2.5f));
    float ca = sat((t - 0.45f) / 0.55f);
    push_clip(cur);
    push_alpha(ca);
    for (int i = 0; i < g_menu.n; i++) {
        Rect ir = { r.x + 6, r.y + 6 + i * ih, w - 12, ih };
        u64 id = IDi(mid, i * 7 + g_menu.serial * 131);
        int f = g_menu.open && t > 0.6f ? ui_button(id, ir) : 0;
        float hv = hover_t(id, f & B_HOVER);
        if (hv > 0.01f) fill_rrect(ir, 12, with_a(0x22FFFFFFu, hv));
        int ic = menu_icon(g_menu.acts[i]);
        bool liked = g_menu.acts[i] == MA_LIKE && track_liked(g_menu.t);
        icon(ic, ir.x + 20, ir.cy(), 17, liked ? C_LAV : mix_col(C_TXT2, C_TXT, hv), liked);
        text(F_BODY, menu_label(g_menu.acts[i], g_menu.t), ir.x + 42, ir.y, ir.w - 48, ir.h, C_TXT);
        if (f & B_CLICK) { int a = g_menu.acts[i]; Track* tr = g_menu.t; g_menu.open = false; menu_exec(a, tr); }
    }
    pop_alpha();
    pop_clip();
}

// ---------------- toast: a glass drop that buds off the tab bar ----------------
static bool toast_geom(Rect* out, float* tt, bool attached) {
    double age = ui.t - g_toast.t0;
    bool show = g_toast.id && age < g_toast.dur;
    if (show) ui_wake_in(g_toast.dur - age + 0.01);
    float t = anim(ID("toast"), show ? 1.f : 0.f, show ? 0.5f : 0.36f, show ? 0.7f : 1.f);
    *tt = t;
    if (t < 0.004f) return false;
    float tw = text_w(F_BODYB, g_toast.msg);
    float fullw = Min(g.w - 40, tw + 66), k = sat(t);
    float w = lerpf(40, fullw, sat(t * 1.15f)), h = lerpf(26, 42, k);
    float cx = attached ? g_tabbar.cx() : g.w * 0.5f;
    float top = attached ? lerpf(g_tabbar.y + 10, g_tabbar.b() + 16, t) : lerpf(-h, 14, t);
    *out = { cx - w * 0.5f, top, w, h };
    return true;
}
static void toast_content(Rect r, float t) {
    push_alpha(sat((t - 0.5f) * 2.4f));
    u32 ic = g_toast.err ? C_ERR : C_LAV;
    icon(g_toast.ic, r.x + 24, r.cy(), 17, ic, g_toast.ic == I_HEART);
    text(F_BODYB, g_toast.msg, r.x + 42, r.y, r.w - 54, r.h, C_TXT);
    pop_alpha();
}
static void toast_standalone() {
    Rect r; float t;
    if (!toast_geom(&r, &t, false)) return;
    GlassStyle st = glass_style(GS_BAR); st.tint = 0x8A16151Bu;
    glass_rrect(r, r.h * 0.5f, st, sat(t * 3));
    toast_content(r, t);
}

// ---------------- living background: an aurora tinted by the current cover ----------------
static const u32 k_pal_def[4] = { 0xFF8C7BF2u, 0xFFE58AC4u, 0xFF62A6F4u, 0xFFB8A7F0u };
static u32 g_pal[4] = { 0xFF8C7BF2u, 0xFFE58AC4u, 0xFF62A6F4u, 0xFFB8A7F0u };     // as drawn («Новогодний режим» whitens it)
static u32 g_pal_raw[4] = { 0xFF8C7BF2u, 0xFFE58AC4u, 0xFF62A6F4u, 0xFFB8A7F0u }; // as taken from the artwork
static u32 g_pal_from[4], g_pal_to[4] = { 0xFF8C7BF2u, 0xFFE58AC4u, 0xFF62A6F4u, 0xFFB8A7F0u };
static double g_pal_t0 = -100; static u64 g_pal_key = 1;
static float g_drift_t = 0;
static void palette_tick() {
    g_ny = anim(ID("nymode"), S.snow ? 1.f : 0.f, 0.9f, 1.f);
    Track* t = g_np_track;
    const u32* want = cur_skin().blobs; u64 key = 0x5C1A0000ull + (u64)g_skin; // no artwork: the skin's own aurora
    if (t && t->cover) {
        Img* m = img_req(t->cover, 0, IMG_PAL);
        if (m && m->has_pal) { want = m->pal; key = m->key; }
        else if (m && m->state == 3) { want = cur_skin().blobs; key = 0x5C1A0000ull + (u64)g_skin; }
        else key = g_pal_key; // keep the current colours until the new palette is ready
    }
    if (key != g_pal_key) {
        memcpy(g_pal_from, g_pal_raw, sizeof g_pal_raw); memcpy(g_pal_to, want, sizeof g_pal_to);
        g_pal_t0 = ui.t; g_pal_key = key;
    }
    float k = (float)sat((float)((ui.t - g_pal_t0) / 1.4));
    if (k < 1) { ui_wake_in(1.0 / 30); k = k * k * (3 - 2 * k); for (int i = 0; i < 4; i++) g_pal_raw[i] = mix_col(g_pal_from[i], g_pal_to[i], k); }
    else memcpy(g_pal_raw, g_pal_to, sizeof g_pal_raw);
    for (int i = 0; i < 4; i++) g_pal[i] = ny_tone(g_pal_raw[i], NY_PAL_DESAT * g_ny, NY_PAL_WHITE * g_ny);
}
// vivid: 0 = calm graphite main UI, 1 = Now Playing / login
static void aurora(float vivid, float alpha, bool drift) {
    if(desktop_background(alpha)) return;
#ifdef __linux__
    // CPU renderer: the slow drift (a few px/s) steps at 5 Hz; frames in between reuse the cached background
    static double drift_last; if (drift && !g_anim_min) { if (drift_last > 0) g_drift_t += (float)Min(ui.t - drift_last, 0.25) * 0.5f; ui_wake_in(ui.win_focused ? 0.2 : 0.5); } drift_last = ui.t;
    float t = floorf(g_drift_t * 10.f) * 0.1f * 0.07f + 1.7f;
#else
    if (drift && !g_anim_min) { g_drift_t += ui.rdt * 0.5f; ui_wake_in(ui.win_focused ? 1.0 / 10 : 1.0 / 4); } // < 1 px per frame even at 10 fps
    float t = g_drift_t * 0.07f + 1.7f;
#endif
    u32 base = ny_tone(mix_col(C_BG, mix_col(cur_skin().deep, g_pal[0], 0.20f), vivid), NY_BASE_DESAT * g_ny, NY_BASE_WHITE * g_ny, NY_BASE);
    float ba = lerpf(0.40f, 0.92f, vivid), vign = lerpf(0.4f, NY_VIGN, g_ny);
    u32 pc[4]; // the player keeps a little more of the cover's colour than the pages
    for (int i = 0; i < 4; i++) pc[i] = g_ny < 0.002f ? g_pal[i] : ny_tone(g_pal_raw[i], NY_PAL_DESAT * g_ny, NY_PAL_WHITE * g_ny * lerpf(1.f, NY_NP_K, vivid));
    bool lite = cur_skin().light;
    if (lite) { // white skin: pastel fields, almost no vignette, no darkening toward the bottom
        base = mix_col(C_BG, cur_skin().bg3, 0.5f * vivid); vign = 0.06f; ba *= 0.75f;
        for (int i = 0; i < 4; i++) pc[i] = mix_col(pc[i], 0xFFFFFFFFu, 0.45f);
    }
    BgBlob b[4] = {
        { g.w * (0.16f + 0.08f * sinf(t * 1.3f)), g.h * (0.10f + 0.10f * cosf(t * 0.9f)), g.w * 0.48f, g.h * 0.58f, with_a(pc[0], ba) },
        { g.w * (0.88f + 0.06f * cosf(t * 1.1f)), g.h * (0.18f + 0.12f * sinf(t * 0.8f)), g.w * 0.40f, g.h * 0.52f, with_a(pc[1], ba * 0.85f) },
        { g.w * (0.60f + 0.14f * sinf(t * 0.7f)), g.h * (0.95f + 0.05f * cosf(t * 1.4f)), g.w * 0.56f, g.h * 0.46f, with_a(pc[2], ba * 0.8f) },
        { g.w * (0.30f + 0.12f * cosf(t * 0.6f)), g.h * (0.66f + 0.10f * sinf(t * 1.2f)), g.w * 0.30f, g.h * 0.36f, with_a(pc[3], ba * 0.6f) } };
    float fr = NY_FROST * g_ny; // «Новогодний режим»: frost creeps in from the window edges, the middle stays clear for text
    if (lg_background(base, b, 4, lite ? 0.f : lerpf(0.55f, 0.22f, vivid), vign, alpha, fr, NY_ICE)) return;
    push_alpha(alpha);
    fill_rect({ 0, 0, g.w, g.h }, base);
    for (int i = 0; i < 4; i++) radial(b[i].x, b[i].y, b[i].rx * 1.2f, b[i].ry * 1.2f, with_a(b[i].c, ((b[i].c >> 24) / 255.f) * 0.8f), b[i].c & 0xFFFFFFu);
    fill_rrect_grad({ 0, g.h * 0.4f, g.w, g.h * 0.6f }, 0, C_BG & 0xFFFFFFu, with_a(base, lerpf(0.55f, 0.2f, vivid)), true);
    if (fr > 0.004f) {
        u32 ice = NY_ICE & 0xFFFFFFu, ia = ice | 0xFF000000u;
        fill_rrect_grad({ 0, 0, g.w, g.h * 0.30f }, 0, with_a(ia, fr * 0.8f), ice, true);
        fill_rrect_grad({ 0, g.h * 0.58f, g.w, g.h * 0.42f + 1 }, 0, ice, with_a(ia, fr), true);
    }
    pop_alpha();
}
static void draw_background(bool drift) { aurora(0.f, 1.f, drift); }
// iOS 26 scroll-edge effect: content melts into frosted glass under the floating bars
static void scroll_edges(float scroll_off) {
    float a = sat(scroll_off / 36.f);
    if (a > 0.01f) { GlassStyle st = glass_style(GS_EDGE); st.fade_b = 58; glass_rrect({ 0, 0, g.w, 106 }, 0, st, a); }
    if (g_cap_appear > 0.01f) { GlassStyle st = glass_style(GS_EDGE); st.fade_t = 72; st.tint = 0x46232329u; glass_rrect({ 0, g.h - CAP_H - CAP_M - 44, g.w, CAP_H + CAP_M + 44 }, 0, st, g_cap_appear * (1 - sat(g_np_t * 3))); }
}

// ---------------- top bar: logo · liquid tab bar (+ back drop) · account · window controls ----------------
struct TabIt { int page; int ic; const wchar_t* label; };
static const TabIt g_tabs[] = { { P_WAVE, I_WAVE, L"Моя волна" }, { P_SEARCH, I_SEARCH, L"Поиск" }, { P_LIKES, I_HEART, L"Мне нравится" }, { P_PLAYLISTS, I_LIB, L"Плейлисты" }, { P_DOWNLOADS, I_DOWNLOAD, L"Загрузки" }, { P_HISTORY, I_CLOCK, L"История" } };
static bool g_tab_drag;
static ChoiceDrag g_tab_gesture;
static void logo(Rect r, float a = 1.f) {
    GlassStyle st = glass_style(GS_TINT); st.shadow = 0.25f; st.shadow_blur = 10; st.shadow_dy = 3;
    glass_rrect(r, r.w * 0.5f, st, a);
    push_alpha(a);
    icon(I_WAVE, r.cx(), r.cy(), r.w * 0.6f, 0xFF1E1A2Eu, false, 2.6f);
    pop_alpha();
}
static void nav_tab(int i) { nav_go(g_tabs[i].page, "", "", 0, true); if (g_tabs[i].page == P_SEARCH) ui.focus = ID("searchfield"); }
static void top_bar(float alpha) {
    if (alpha < 0.01f) return;
    push_alpha(alpha);
    // left: logo + wordmark (drag area)
    logo({ 22, BAR_Y + 8, 30, 30 });
    text(F_H3, L"Плавно", 62, BAR_Y, 120, BAR_H, C_TXT);
    // layout of the tab bar
    float iw[COUNT(g_tabs)], total = 8; bool labels = true;
    for (int i = 0; i < COUNT(g_tabs); i++) { iw[i] = 50 + text_w(F_BODYB, g_tabs[i].label) + 16; total += iw[i]; }
    float right_w = 12 + 120 + 12 + 46 + 14, left_w = 190 + 58;
    if (g.w * 0.5f - total * 0.5f < left_w || g.w * 0.5f + total * 0.5f > g.w - right_w) {
        float x0 = left_w, x1 = g.w - right_w;
        if (x1 - x0 < total) { labels = false; total = 8; for (int i = 0; i < COUNT(g_tabs); i++) { iw[i] = 56; total += 56; } }
    }
    float bx = roundf(g.w * 0.5f - total * 0.5f);
    bx = Clamp(bx, left_w, Max(left_w, g.w - right_w - total));
    Rect bar = { bx, BAR_Y, total, BAR_H };
    g_tabbar = bar;
    nodrag(bar);
    int sel = -1; int pg = g_nav[0].page;
    for (int i = 0; i < COUNT(g_tabs); i++) if (g_tabs[i].page == pg) sel = i;
    u64 tid = ID("tabs");
    Rect tr[COUNT(g_tabs)]; int fl[COUNT(g_tabs)]; float x = bar.x + 4; int pi = -1, pressed=-1; bool hov_any = false;
    for (int i = 0; i < COUNT(g_tabs); i++) {
        tr[i] = { x, bar.y + 4, iw[i], BAR_H - 8 }; x += iw[i];
        fl[i] = ui_button(IDi(tid, i), tr[i]);
        if (ui.active == IDi(tid, i)) pi = i;
        if(fl[i]&B_PRESS) pressed=i;
        if (fl[i] & B_HOVER) hov_any = true;
    }
    int under=0; for(int i=0;i<COUNT(g_tabs);i++) if(ui.mx>=tr[i].x) under=i;
    bool cancel=ui.cancelled; for(int i=0;i<ui.nkeys;i++) if(ui.keys[i]==VK_ESCAPE) cancel=true;
    int chosen=choice_drag_update(&g_tab_gesture,pressed,ui.ldown,ui.lrelease,cancel,ui.mx,under,bar.inset(-24).has(ui.mx,ui.my),g_dry);
    g_tab_drag=g_tab_gesture.dragging;
    if(chosen>=0) sel=chosen;
    float t0, t1, force = 0;
    if (g_tab_drag) {
        float wc = iw[under], cx = Clamp(ui.mx, bar.x + 4 + wc * 0.5f, bar.r() - 4 - wc * 0.5f);
        t0 = cx - wc * 0.5f; t1 = cx + wc * 0.5f; force = 1;
    } else {
        int si = sel >= 0 ? sel : (int)anim_peek(ID("tabs_last"), 0);
        t0 = tr[si].x; t1 = tr[si].r();
        if (pi >= 0 && pi == sel && ui.ldown) force = 0.75f;
    }
    if (sel >= 0) anim_set(ID("tabs_last"), (float)sel);
    LSel ls = liquid_sel(tid, t0, t1, force);
    float va = anim(ID("tabs_va"), sel >= 0 || g_tab_drag ? 1.f : 0.f, 0.3f, 0.85f);
    // back drop: buds out of the bar's left end and flows back into it
    float bk = anim(ID("backdrop"), g_nnav > 1 ? 1.f : 0.f, 0.56f, 0.64f);
    GlassShape sh[3]; int n = 0;
    sh[n++] = { bar, BAR_H * 0.5f };
    Rect bb = { 0, 0, 0, 0 };
    if (bk > 0.004f) {
        float d = lerpf(24, 46, sat(bk)), cx = lerpf(bar.x + 28, bar.x - 12 - 23, bk);
        bb = { cx - d * 0.5f, bar.cy() - d * 0.5f, d, d };
        sh[n++] = { bb, d * 0.5f };
        nodrag(bb);
    }
    Rect tsr; float tt = 0; bool has_toast = g_np_t < 0.5f && toast_geom(&tsr, &tt, true);
    if (has_toast) sh[n++] = { tsr, tsr.h * 0.5f };
    GlassStyle st = glass_style(GS_BAR); st.smooth = 15;
    st = gs_glow(st, bar, hov_any ? 1.f : 0.f, 0.8f);
    glass_shapes(sh, n, st);
    // Glass selection is always behind labels: moving lenses must never warp or duplicate text.
    float sq = Clamp(ls.stretch, 0.f, 1.f) * 4.f;
    Rect kn = { ls.x0, bar.y + 4 + sq * 0.5f, ls.x1 - ls.x0, BAR_H - 8 - sq };
    float solid = va * (1 - ls.lens);
    if (solid > 0.01f) { GlassStyle rest=glass_style(GS_CLEAR); rest.tint=0x36FFFFFFu; rest.zoom=1.02f; rest.shadow=0; glass_rrect(kn,kn.h*.5f,rest,solid); }
    if (ls.lens > 0.01f && va > 0.01f) {
        GlassStyle ln = glass_style(GS_LENS); ln.zoom = 1.04f; ln.tint = 0x12FFFFFFu;
        glass_rrect(kn.inset(-3), (kn.h + 6) * 0.5f, ln, ls.lens * va);
    }
    for (int i = 0; i < COUNT(g_tabs); i++) {
        float hv = hover_t(IDi(tid, i), (fl[i] & B_HOVER) && i != sel && !g_tab_drag);
        if (hv > 0.01f) fill_rrect(tr[i], tr[i].h * 0.5f, with_a(0x10FFFFFFu, hv));
        float ov = sat((Min(tr[i].r(), kn.r()) - Max(tr[i].x, kn.x)) / Max(1.f, tr[i].w * 0.7f)) * va;
        u32 c = mix_col(C_TXT, C_LAV2, ov);
        float s = swell(IDi(tid, i), (fl[i] & B_HELD) != 0, 0.06f);
        push_scale(s, tr[i].cx(), tr[i].cy());
        if (labels) {
            icon(g_tabs[i].ic, tr[i].x + 27, tr[i].cy(), 19, c, g_tabs[i].ic == I_HEART && ov > 0.5f);
            text(F_BODYB, g_tabs[i].label, tr[i].x + 44, tr[i].y, tr[i].w - 50, tr[i].h, c);
        } else icon(g_tabs[i].ic, tr[i].cx(), tr[i].cy(), 20, c, g_tabs[i].ic == I_HEART && ov > 0.5f);
        pop_xform();
    }
    // Commit only on the real input pass. The release hover probe must not reset the drag.
    if(chosen>=0 && !g_dry) { if(getenv("PLAVNO_DEBUG")) LOG("tab gesture committed %d",chosen); nav_tab(chosen); }
    // back
    if (bk > 0.3f) {
        int f = ui_button(ID("back"), bb);
        float hv = hover_t(ID("back"), f & B_HOVER);
        if (hv > 0.01f) fill_circle(bb.cx(), bb.cy(), bb.w * 0.5f - 3, with_a(0x14FFFFFFu, hv));
        push_alpha(sat((bk - 0.3f) / 0.5f));
        icon(I_LEFT, bb.cx() - 1, bb.cy(), 20, C_TXT);
        pop_alpha();
        if (f & B_CLICK) nav_back();
    }
    if (has_toast) toast_content(tsr, tt);
    // account
    Rect ar = { g.w - 12 - 120 - 12 - 46, BAR_Y, 46, 46 };
    nodrag(ar);
    {
        u64 aid = ID("acct");
        int f = ui_button(aid, ar);
        float hv = hover_t(aid, f & B_HOVER), sw = swell(aid, f & B_HELD);
        bool on = g_nav[0].page == P_SETTINGS;
        push_scale(sw, ar.cx(), ar.cy());
        GlassStyle as = glass_style(GS_BAR); as.rim = on ? 1.5f : 1.f;
        glass_rrect(ar, 23, gs_glow(as, ar, hv));
        Rect dsc = ar.inset(7);
        fill_rrect_grad(dsc, dsc.w * 0.5f, C_LAV2, C_LAVD, true);
        wchar_t ini[2] = { g_user_name[0] ? (wchar_t)towupper(g_user_name[0]) : L'Я', 0 };
        text(F_BODYB, ini, dsc.x, dsc.y, dsc.w, dsc.h, 0xFF1E1A2Eu, AL_C);
        if (on) stroke_circle(ar.cx(), ar.cy(), 21.5f, with_a(C_LAV2, 0.9f), 1.5f);
        pop_xform();
        if (f & B_CLICK) nav_go(P_SETTINGS, "", "", 0, true);
    }
    pop_alpha();
}
// window controls: a small glass capsule (close glows red). g_wc_alpha < 1: faded out by the Now Playing text view
static float g_wc_alpha = 1.f;
static Rect wc_rect() { float bw = 40, bh = 34; return { g.w - 12 - bw * 3, BAR_Y + (BAR_H - bh) * 0.5f, bw * 3, bh }; }
static void window_controls() {
    float bw = 40, bh = 34;
    Rect cap = wc_rect();
    if (g_wc_alpha < 0.02f) { g_maxbtn = Rect{ 0, 0, 0, 0 }; return; } // hidden: the strip is plain caption again
    push_alpha(g_wc_alpha);
    nodrag(cap);
    GlassStyle st = glass_style(GS_BUTTON); st.shadow = 0.18f;
    glass_rrect(cap, bh * 0.5f, st);
    bool maxd = IsZoomed(g_hwnd) != 0;
    for (int i = 0; i < 3; i++) {
        Rect r = { cap.x + bw * i, cap.y, bw, bh };
        u64 id = IDi(ID("winbtn"), i);
        int f = 0;
        if (i == 1) { g_maxbtn = r; if (g_max_hover) f |= B_HOVER; }
        else f = ui_button(id, r, IDC_ARROW);
        float h = hover_t(id, f & B_HOVER);
        if (h > 0.01f) {
            if (i == 2) { fill_circle(r.cx(), r.cy(), 14, with_a(0xFFE5484Du, h)); }
            else fill_circle(r.cx(), r.cy(), 14, with_a(0x1EFFFFFFu, h));
        }
        u32 c = mix_col(C_TXT2, 0xFFFFFFFFu, h);
        if (i == 0) line(r.cx() - 5.5f, r.cy(), r.cx() + 5.5f, r.cy(), c, 1.5f);
        else icon(i == 1 ? (maxd ? I_RESTORE : I_MAX) : I_X, r.cx(), r.cy(), i == 2 ? 14.f : 12.5f, c, false, 1.6f);
        if (f & B_CLICK) {
            if (i == 0) ShowWindow(g_hwnd, SW_MINIMIZE);
            else if (i == 2) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
        }
    }
    pop_alpha();
}

// ---------------- shared bits ----------------
static void eq_bars(float cx, float cy, float h, u32 c, bool playing) {
    float w = 3, gap = 2.5f, x0 = cx - (3 * w + 2 * gap) * 0.5f;
    for (int i = 0; i < 3; i++) {
        float v = playing && !g_anim_min ? 0.35f + 0.65f * fabsf(sinf((float)ui.t * (5.1f + i * 1.7f) + i * 1.3f)) : (i == 1 ? 0.8f : 0.5f);
        float bh = Max(3.f, h * v);
        fill_rrect({ x0 + i * (w + gap), cy + h * 0.5f - bh, w, bh }, 1.5f, c);
    }
    if (playing && !g_anim_min && ui.win_focused) ui_wake_in(1.0 / 15);
}
static void track_subtitle(Track* t, wchar_t* out, int cap) {
    if (t->version && t->version[0]) swprintf(out, cap, L"%s (%s)", t->title ? t->title : L"", t->version); else wcopy(out, cap, t->title ? t->title : L"");
}
enum { TR_COVER = 1, TR_NUM = 2, TR_ALBUM = 4 };
static const wchar_t* sc_track_note(Track* t) {
    if (!is_sc(t) || !t->full || !t->sc) return 0;
    if (!t->available) return t->sc->drm ? L"· только в приложении SoundCloud" : L"· недоступен в регионе";
    if (t->sc->snipped) return L"· фрагмент 30 с";
    return 0;
}
// a track row; plays `list` from `idx` on click
static void track_row(u64 id, Rect r, Track* t, int idx, Vec<Track*>* list, const wchar_t* src, int flags) {
    need_details(t);
    EngState es = fes();
    bool cur = es.track == t;
    int f = ui_button(id, r);
    bool row_over = mouse_in(r);
    float h = hover_t(id, row_over || (g_menu.open && g_menu.t == t));
    float pr = press_s(id, f & B_HELD);
    bool avail = !t->full || t->available;
    push_scale(lerpf(1.f, pr, 0.4f), r.cx(), r.cy());
    if(h>.01f || cur) { GlassStyle st=glass_style(GS_CHIP); st.tint=cur?SK(lav, 0x26):0x14FFFFFFu; st.shadow=0; st.blur=5; glass_rrect(r,14,st,cur?1.f:h); }
    float x = r.x + 10;
    if (flags & TR_NUM) {
        Rect nr = { x, r.y, 30, r.h };
        if (cur) eq_bars(nr.cx(), r.cy(), 14, C_LAV, !es.paused);
        else if (h > 0.5f) icon(I_PLAY, nr.cx(), r.cy(), 14, C_TXT);
        else { wchar_t n[16]; swprintf(n, 16, L"%d", idx + 1); text(F_SMALL, n, nr.x, nr.y, nr.w, nr.h, C_TXT3, AL_C); }
        x += 40;
    }
    if (flags & TR_COVER) {
        Rect cr = { x, r.cy() - 21, 42, 42 };
        if (t->cover) draw_img(img_req(t->cover, 42), cr, 10);
        else if (t->full) { fill_rrect(cr, 9, 0xFF34343Du); icon(I_MUSIC, cr.cx(), cr.cy(), 18, C_TXT3); }
        else skeleton(cr, 9);
        if (cur || h > 0.01f) {
            float a = cur ? 1.f : h;
            fill_rrect(cr, 9, with_a(0x99000000u, a * 0.8f));
            if (cur) eq_bars(cr.cx(), cr.cy(), 14, C_LAV, !es.paused); else icon(I_PLAY, cr.cx(), cr.cy(), 15, with_a(C_TXT, a));
        }
        x += 54;
    }
    float right = r.r() - 12;
    // duration
    wchar_t dur[16] = L""; if (t->dur_ms) fmt_time(dur, 16, t->dur_ms / 1000.0);
    text(F_SMALL, dur, right - 48, r.y, 48, r.h, C_TXT3, AL_R);
    right -= 58;
    // more + like
    bool liked = track_liked(t);
    Rect mr = { right - 30, r.cy() - 15, 30, 30 };
    if (row_over || h > 0.05f) { push_alpha(h); if (icon_btn(IDi(id, 1), mr, I_MORE, C_TXT2, 18)) menu_open_track(t, mr.x, mr.b() + 4); pop_alpha(); }
    right -= 34;
    Rect lr = { right - 30, r.cy() - 15, 30, 30 };
    if (liked || row_over || h > 0.05f) {
        push_alpha(liked ? 1.f : h);
        float pop = anim(IDi(id, 2), 1.f, 0.35f, 0.5f);
        push_scale(pop, lr.cx(), lr.cy());
        if (icon_btn(IDi(id, 3), lr, I_HEART, liked ? C_LAV : C_TXT2, 17, liked)) { toggle_like(t); anim_set(IDi(id, 2), 0.6f); }
        pop_xform(); pop_alpha();
    }
    right -= 38;
    bool sc = is_sc(t);
    if (!sc) {   // SoundCloud tracks stream only
        Download* dl=download_find(t); bool saved=dl&&dl->state==DL_DONE, busy=dl&&(dl->state==DL_QUEUED||dl->state==DL_ACTIVE);
        Rect dr={right-30,r.cy()-15,30,30};
        if(saved||busy||row_over||h>.05f) {
            push_alpha(saved||busy?1.f:h);
            if(gbtn(IDi(id,5),dr,saved?I_CHECK:I_DOWNLOAD,saved?C_LAV2:C_TXT2,16,false,GS_CLEAR,0,1)) { if(saved||busy) nav_go(P_DOWNLOADS,"","",0,true); else download_request(t); }
            pop_alpha();
        }
        right-=38;
    }
    // texts
    float tw = right - x;
    float aw = 0;
    if ((flags & TR_ALBUM) && tw > 520) { aw = Min(260.f, tw * 0.32f); tw -= aw + 16; }
    if (t->full) {
        wchar_t ti[300]; track_subtitle(t, ti, 300);
        push_alpha(avail ? 1.f : 0.4f);
        text(F_BODYB, ti, x, r.y + r.h * 0.5f - 19, tw, 20, cur ? C_LAV2 : C_TXT);
        float ex = 0;
        if (t->expl) { Rect er = { x, r.cy() + 3, 15, 15 }; fill_rrect(er, 4, 0x33FFFFFFu); text(F_TINY, L"E", er.x, er.y, er.w, er.h, C_TXT2, AL_C); ex = 20; }
        const wchar_t* note = sc_track_note(t);
        if (note) {   // SoundCloud: why it can't play, or that only a preview is available
            float aw2 = Min(text_w(F_SMALL, t->artists ? t->artists : L""), Max(40.f, tw - ex - text_w(F_SMALL, note) - 14));
            text(F_SMALL, t->artists, x + ex, r.cy() + 1, aw2, 19, C_TXT2);
            pop_alpha(); push_alpha(avail ? 1.f : 0.75f);
            text(F_SMALL, note, x + ex + aw2 + 8, r.cy() + 1, tw - ex - aw2 - 8, 19, avail ? C_LAV2 : C_TXT3);
        } else text(F_SMALL, t->artists, x + ex, r.cy() + 1, tw - ex, 19, C_TXT2);
        if (aw > 0 && t->album) text(F_SMALL, t->album, x + tw + 16, r.y, aw, r.h, C_TXT3);
        pop_alpha();
    } else {
        skeleton({ x, r.cy() - 15, Min(tw, 180.f), 11 }, 5);
        skeleton({ x, r.cy() + 5, Min(tw, 110.f), 9 }, 4);
    }
    pop_xform();
    if (f & B_RCLICK) menu_open_track(t, ui.mx, ui.my);
    if ((f & B_CLICK) && !(ui.hot == IDi(id, 1) || ui.hot == IDi(id, 3) || ui.hot == IDi(id,5))) {
        if (!avail && sc && t->sc) toast(t->sc->drm ? L"Этот трек защищён правообладателем и играет только в приложении SoundCloud" : L"Трек недоступен в вашем регионе", I_X, true, 3.4);
        if (cur) play_pause();
        else if (avail && list == &Q.items) q_play_at(idx);
        else if (avail && list) q_set(list, idx, src, false);
    }
}
// album / playlist card; returns 1 = open, 2 = play (a clear glass lens over the artwork)
static int card(u64 id, Rect r, Img* img, const wchar_t* title, const wchar_t* sub, bool round = false, u32 tile = 0, int tile_ic = I_HEART) {
    float cs = r.w;
    if(!round) { GlassStyle surface=glass_style(GS_CHIP); surface.tint=0x18282732u; surface.shadow=0.10f; glass_rrect({r.x-8,r.y-8,r.w+16,r.h+16},24,surface); }
    Rect cr = { r.x, r.y, cs, cs };
    int f = ui_button(id, { r.x, r.y, r.w, r.h });
    bool card_over = mouse_in(r);
    float h = hover_t(id, card_over);
    float s = press_s(id, f & B_HELD);
    float lift = anim(IDi(id, 9), card_over ? 1.f : 0.f, 0.35f, 0.7f);
    float rad = round ? -1.f : 18.f;
    push_scale(s * (1 + 0.025f * lift), cr.cx(), cr.cy());
    if (!round) shadow(cr, 18, 20, 0.28f + 0.25f * lift, 7 + 5 * lift);
    if (tile) {
        fill_rrect_grad(cr, 18, mix_col(tile, 0xFFFFFFFFu, 0.18f), mix_col(tile, 0xFF6B5BD0u, 0.35f), true);
        fill_rrect_grad({ cr.x, cr.y, cs, cs * 0.6f }, 18, 0x3CFFFFFFu, 0x00FFFFFFu, true);
        icon(tile_ic, cr.cx(), cr.cy(), cs * 0.32f, 0xFF1E1A2Eu, true);
    } else draw_img(img, cr, rad);
    if (!round) stroke_rrect(cr, 18, 0x14FFFFFFu, 1);
    int res = 0;
    if (!round && (card_over || h > 0.01f)) {
        Rect pb = { cr.r() - 58, cr.b() - 58, 46, 46 };
        float pt = anim(IDi(id, 8), card_over ? 1.f : 0.f, 0.34f, 0.6f);
        u64 pid = IDi(id, 7);
        int pf = ui_button(pid, pb);
        float ph = hover_t(pid, pf & B_HOVER);
        push_scale(lerpf(0.5f, 1.f, pt) * swell(pid, pf & B_HELD, 0.1f), pb.cx(), pb.cy());
        GlassStyle st = glass_style(GS_CLEAR); st.tint = mix_col(0x30FFFFFFu, SK(lav, 0x60), ph);
        glass_rrect(pb, 23, gs_glow(st, pb, ph), sat(pt));
        push_alpha(sat(pt));
        icon(I_PLAY, pb.cx() + 1.5f, pb.cy(), 19, 0xFFFFFFFFu);
        pop_alpha();
        if (pf & B_CLICK) res = 2;
        pop_xform();
    }
    pop_xform();
    text(F_BODYB, title, r.x + (round ? 0 : 2), cr.b() + 11, cs - 4, 20, C_TXT, round ? AL_C : AL_L);
    if (sub) text(F_SMALL, sub, r.x + (round ? 0 : 2), cr.b() + 32, cs - 4, 18, C_TXT2, round ? AL_C : AL_L);
    if ((f & B_CLICK) && !res && ui.hot != IDi(id, 7)) res = 1;
    return res;
}
static int grid_cols(float w, float minw, float gap, float* cw) { int n = Max(1, (int)((w + gap) / (minw + gap))); *cw = (w - gap * (n - 1)) / n; return n; }
static void section_title(const wchar_t* s, float x, float y, float w) { text(F_H2, s, x, y, w, 28, C_TXT); }
static void large_title(const wchar_t* s, float x, float y, float w) { text(F_LARGE, s, x, y, w, 46, C_TXT); }
static void empty_state(Rect r, int ic, const wchar_t* title, const wchar_t* sub) {
    Rect c = { r.cx() - 42, r.y + 4, 84, 84 };
    GlassStyle st = glass_style(GS_CLEAR); st.tint = SK(lav, 0x26);
    glass_rrect(c, 42, st);
    icon(ic, c.cx(), c.cy(), 34, C_LAV2);
    text(F_H3, title, r.x, r.y + 104, r.w, 24, C_TXT, AL_C);
    if (sub) text(F_SMALL, sub, r.x, r.y + 132, r.w, 20, C_TXT2, AL_C);
}
static bool error_state(Rect r, const char* err) {
    wchar_t* w = wdup_utf8(err);
    empty_state(r, I_X, L"Не получилось загрузить", w);
    free(w);
    return pill_btn(ID("retry") ^ (u64)(uintptr_t)err, { r.cx() - 80, r.y + 166, 160, 42 }, L"Повторить", I_REFRESH);
}
