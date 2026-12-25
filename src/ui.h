// Plavno — immediate-mode UI with spring animations
#pragma once
#include "choice_drag.h"
static bool g_anim_min;  // effective reduced motion: "Минимум" in settings, or "Авто" + Windows animation effects off
static bool g_sys_reduced; // Windows: Settings → Accessibility → Visual effects → Animation effects is off
static bool g_need_frame;
static void request_redraw() { g_need_frame = true; }
// pointer activity (movement over the client area or the caption, clicks): the text view in Now Playing hides
// its back button and the window controls after a few still seconds and brings them back on the first move
static double g_ptr_t; static int g_ptr_x = -99999, g_ptr_y = -99999; static bool g_chrome_hidden;
static void ptr_moved(int sx, int sy) { // screen pixels; repeated messages for a still pointer are ignored
    if (sx == g_ptr_x && sy == g_ptr_y) return;
    g_ptr_x = sx; g_ptr_y = sy; g_ptr_t = now_sec();
    if (g_chrome_hidden) request_redraw();
}
static void ptr_poke() { g_ptr_t = now_sec(); if (g_chrome_hidden) request_redraw(); }

struct UI {
    float mx, my; bool mouse_in;
    bool ldown, lpress, lrelease, rpress, dbl, cancelled; float wheel;
    wchar_t chars[32]; int nchars; int keys[16]; int nkeys; bool ctrl, shift;
    u64 hot, hot_next, active, focus, hot_scroll, hot_scroll_next;
    float press_x, press_y; double press_t;
    double t, t_prev; float dt; u32 frame;
    float rdt; // real seconds since the previous drawn frame (<= 0.1; 0 in dry passes): effects paced by ui_wake_in
    bool animating; double wake_at; LPCWSTR cursor;
    Rect clips[16]; int nclip;
    bool win_focused; bool consumed_wheel;
    u64 block; // id of a modal blocker (overlay)
    u64 hsig;  // hash of hovered regions (lets a dry pass detect hover changes)
};
static UI ui;

static inline u64 ID(const char* s) { return fnv64s(s) | 1; }
static inline u64 IDi(u64 base, i64 i) { return hmix(base, (u64)i) | 1; }
static inline u64 IDp(const void* p, u64 salt = 0) { return hmix((u64)(uintptr_t)p, salt) | 1; }

// ---------------- springs ----------------
struct AnimE { u64 id; float x, v, t; u32 frame; };
static AnimE g_anims[8192];
static int g_nanims;
static AnimE* anim_slot(u64 id, float init, bool* fresh) {
    *fresh = false;
    if (g_nanims > 6000) { memset(g_anims, 0, sizeof g_anims); g_nanims = 0; }
    for (u32 i = (u32)id & 8191;; i = (i + 1) & 8191) {
        AnimE* e = &g_anims[i];
        if (e->id == id) return e;
        if (!e->id) { e->id = id; e->x = e->t = init; e->v = 0; e->frame = ui.frame; g_nanims++; *fresh = true; return e; }
    }
}
// response: seconds for one "period"; damping: 1 = critical, <1 bouncy (iOS-like 0.8..0.9)
static float anim_ex(u64 id, float target, float response, float damping, float eps, float init_from = NAN) {
    bool fresh; AnimE* e = anim_slot(id, init_from == init_from ? init_from : target, &fresh);
    e->t = target;
    if (e->frame != ui.frame) {
        float dt = ui.dt; e->frame = ui.frame;
        if (g_anim_min) { e->x = e->t; e->v = 0; }
        else if (e->x != e->t || e->v != 0) {
            float w = 2 * PI_F / Max(0.01f, response), k = w * w, c = 2 * damping * w;
            int n = Max(1, (int)ceilf(dt * 240.f)); float h = dt / n;
            for (int i = 0; i < n; i++) { float a = -k * (e->x - e->t) - c * e->v; e->v += a * h; e->x += e->v * h; }
            if (fabsf(e->x - e->t) < eps && fabsf(e->v) < eps * 8) { e->x = e->t; e->v = 0; }
        }
    }
    if (e->x != e->t || e->v != 0) ui.animating = true;
    return e->x;
}
static float anim(u64 id, float target, float response = 0.32f, float damping = 0.86f) { return anim_ex(id, target, response, damping, 0.0015f); }
static float animp(u64 id, float target, float response = 0.36f, float damping = 1.f) { return anim_ex(id, target, response, damping, 0.08f); }
static float anim_from(u64 id, float from, float target, float response = 0.36f, float damping = 0.86f) { return anim_ex(id, target, response, damping, 0.0015f, from); }
static void anim_set(u64 id, float x) { bool f; AnimE* e = anim_slot(id, x, &f); e->x = e->t = x; e->v = 0; }
static float anim_peek(u64 id, float def) { bool f; AnimE* e = anim_slot(id, def, &f); return e->x; }
static void anim_kick(u64 id, float v) { bool f; AnimE* e = anim_slot(id, 0, &f); e->v += v; ui.animating = true; }

static void ui_wake_in(double sec) { double t = ui.t + sec; if (t < ui.wake_at) ui.wake_at = t; }

// ---------------- hit testing ----------------
static Rect ui_clip() { return ui.nclip ? ui.clips[ui.nclip - 1] : Rect{ -1e6f, -1e6f, 2e6f, 2e6f }; }
static void ui_push_clip(Rect r, bool draw = true) {
    Rect c = ui.nclip ? rect_isect(ui_clip(), r) : r;
    if (ui.nclip < 16) ui.clips[ui.nclip++] = c;
    if (draw && !g_dry) push_clip(r);
}
static void ui_pop_clip(bool draw = true) { if (ui.nclip) ui.nclip--; if (draw && !g_dry) pop_clip(); }
static bool mouse_in(Rect r) {
    bool in = ui.mouse_in && r.has(ui.mx, ui.my) && ui_clip().has(ui.mx, ui.my);
    if (in) ui.hsig = hmix(ui.hsig, ((u64)(i64)(r.x * 2) << 32) ^ ((u64)(i64)(r.y * 2) << 16) ^ (u64)(i64)(r.w * 2 + r.h * 64));
    return in;
}
// register a hit region; returns true when this id is the topmost hovered element
static bool ui_hit(u64 id, Rect r) {
    if (mouse_in(r)) ui.hot_next = id;
    return ui.hot == id;
}
static void ui_block(Rect r, u64 id) { // modal surface: swallows hover/scroll below it
    if (mouse_in(r)) { ui.hot_next = id; ui.hot_scroll_next = id; }
}
enum { B_HOVER = 1, B_HELD = 2, B_CLICK = 4, B_RCLICK = 8, B_DBL = 16, B_PRESS = 32 };
static int ui_button(u64 id, Rect r, LPCWSTR cursor = IDC_HAND) {
    int f = 0;
    bool h = ui_hit(id, r);
    if (h) { f |= B_HOVER; if (cursor) ui.cursor = cursor; }
    if (h && ui.lpress) { ui.active = id; f |= B_PRESS; ui.press_x = ui.mx; ui.press_y = ui.my; ui.press_t = ui.t; }
    if (h && ui.dbl) f |= B_DBL;
    if (ui.active == id) {
        if (ui.ldown) f |= B_HELD;
        if (ui.lrelease) { if (h || mouse_in(r)) f |= B_CLICK; }
    }
    if (h && ui.rpress) f |= B_RCLICK;
    return f;
}

// ---------------- text editing buffer ----------------
struct TextBuf { wchar_t s[256]; int len, caret, anchor; float scroll; };
static void tb_set(TextBuf* t, const wchar_t* s) { wcopy(t->s, 256, s); t->len = (int)wcslen(t->s); t->caret = t->anchor = t->len; }
static void tb_del_sel(TextBuf* t) {
    int a = Min(t->caret, t->anchor), b = Max(t->caret, t->anchor);
    if (a == b) return;
    memmove(t->s + a, t->s + b, (t->len - b + 1) * 2); t->len -= b - a; t->caret = t->anchor = a;
}
static void tb_insert(TextBuf* t, const wchar_t* s, int n) {
    tb_del_sel(t);
    n = Min(n, 255 - t->len); if (n <= 0) return;
    memmove(t->s + t->caret + n, t->s + t->caret, (t->len - t->caret + 1) * 2);
    memcpy(t->s + t->caret, s, n * 2); t->len += n; t->caret += n; t->anchor = t->caret;
}
static void clip_set(const wchar_t* s) {
    if (!OpenClipboard(g_hwnd)) return;
    EmptyClipboard();
    size_t n = (wcslen(s) + 1) * 2; HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n);
    if (h) { memcpy(GlobalLock(h), s, n); GlobalUnlock(h); SetClipboardData(CF_UNICODETEXT, h); }
    CloseClipboard();
}
static wchar_t* clip_get() {
    if (!OpenClipboard(g_hwnd)) return 0;
    wchar_t* r = 0; HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) { const wchar_t* p = (const wchar_t*)GlobalLock(h); if (p) r = xwcsdup(p); GlobalUnlock(h); }
    CloseClipboard(); return r;
}

// ---------------- widgets ----------------
static float hover_t(u64 id, bool on) { return anim(IDi(id, 0x48), on ? 1.f : 0.f, 0.22f, 1.f); }
static float press_s(u64 id, bool held) { return anim(IDi(id, 0x50), held ? 0.94f : 1.f, held ? 0.18f : 0.38f, held ? 1.f : 0.55f); }

static void icon_hover_glass(Rect r,float h,u32 bg);
// round icon button with hover disc
static bool icon_btn(u64 id, Rect r, int ic, u32 c = C_TXT, float isz = 20, bool fill = false, u32 bg = 0x14FFFFFFu) {
    int f = ui_button(id, r);
    float h = hover_t(id, f & B_HOVER), s = press_s(id, f & B_HELD);
    if (!g_dry) {
        push_scale(s, r.cx(), r.cy());
        if(h>.01f) icon_hover_glass(r,h,bg);
        icon(ic, r.cx(), r.cy(), isz, mix_col(c, 0xFFFFFFFFu, h * 0.15f), fill);
        pop_xform();
    }
    return (f & B_CLICK) != 0;
}
static void spinner(float cx, float cy, float rad, u32 c) {
    ui.animating = true;
    if (g_dry) return;
    D2D();
    float a0 = (float)fmod(ui.t * 4.2, 2 * PI_F);
    float sweep = 1.2f + 0.9f * sinf((float)ui.t * 2.1f);
    ID2D1PathGeometry* geo = 0; g.f->CreatePathGeometry(&geo); if (!geo) return;
    ID2D1GeometrySink* s = 0; geo->Open(&s);
    s->BeginFigure(D2D1::Point2F(cx + cosf(a0) * rad, cy + sinf(a0) * rad), D2D1_FIGURE_BEGIN_HOLLOW);
    D2D1_ARC_SEGMENT as = { D2D1::Point2F(cx + cosf(a0 + sweep) * rad, cy + sinf(a0 + sweep) * rad), D2D1::SizeF(rad, rad), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, sweep > PI_F ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL };
    s->AddArc(&as); s->EndFigure(D2D1_FIGURE_END_OPEN); s->Close(); s->Release();
    g.dc->DrawGeometry(geo, brush(c), Max(2.f, rad * 0.22f), g.round_stroke);
    geo->Release();
}
static void skeleton(Rect r, float rad) {
    if (g_dry) return;
    float ph = (float)fmod(ui.t * 0.9, 1.6) - 0.3f;
    fill_rrect(r, rad, 0x14FFFFFFu);
    float sx = r.x + r.w * ph;
    push_clip(r);
    fill_rrect_grad({ sx - 60, r.y, 60, r.h }, 0, 0x00FFFFFFu, 0x10FFFFFFu, false);
    fill_rrect_grad({ sx, r.y, 60, r.h }, 0, 0x10FFFFFFu, 0x00FFFFFFu, false);
    pop_clip();
    ui_wake_in(1.0 / 30);
}
static void scroll_glass_thumb(Rect r,float a);
// ---------------- smooth scroll views ----------------
struct Scroll { float pos, target, content, view; double last_act; float drag_off; };
static Scroll* scroll_state(u64 id) {
    static struct { u64 id; Scroll s; } tab[64]; static int n;
    for (int i = 0; i < n; i++) if (tab[i].id == id) return &tab[i].s;
    if (n == 64) n = 0;
    tab[n].id = id; memset(&tab[n].s, 0, sizeof(Scroll)); return &tab[n++].s;
}
// returns scroll offset; content height is reported after layout via scroll_end
static float scroll_begin(u64 id, Rect view, Scroll** out) {
    Scroll* s = scroll_state(id); *out = s;
    s->view = view.h;
    if (mouse_in(view)) ui.hot_scroll_next = id;
    float maxs = Max(0.f, s->content - view.h);
    if (ui.hot_scroll == id && ui.wheel != 0 && !ui.consumed_wheel) {
        s->target -= ui.wheel * 1.15f; ui.consumed_wheel = true; s->last_act = ui.t;
    }
    s->target = Clamp(s->target, 0.f, maxs);
    // spring-smoothed position
    float p = anim_ex(id ^ 0x5C, s->target, 0.28f, 1.f, 0.25f, s->pos);
    s->pos = Clamp(p, -40.f, maxs + 40.f);
    ui_push_clip(view);
    return s->pos;
}
static void scroll_to(Scroll* s, u64 id, float y, bool instant) { s->target = Max(0.f, y); if (instant) { s->pos = s->target; anim_set(id ^ 0x5C, s->target); } }
static void scroll_end(u64 id, Rect view, Scroll* s, float content_h) {
    ui_pop_clip();
    s->content = content_h;
    float maxs = Max(0.f, content_h - view.h);
    if (maxs <= 1) return;
    // overlay scrollbar: appears while scrolling/hovering edge
    Rect bar = { view.r() - 10, view.y + 4, 8, view.h - 8 };
    float th = Max(36.f, bar.h * view.h / content_h);
    float ty = bar.y + (bar.h - th) * sat(s->pos / maxs);
    Rect thumb = { bar.x, ty, bar.w, th };
    u64 bid = IDi(id, 0x5B);
    int f = ui_button(bid, { bar.x - 4, bar.y, bar.w + 6, bar.h }, IDC_ARROW);
    if (f & B_PRESS) { s->drag_off = thumb.has(ui.mx, ui.my) ? ui.my - ty : th * 0.5f; }
    if (ui.active == bid && ui.ldown) {
        float k = sat((ui.my - s->drag_off - bar.y) / Max(1.f, bar.h - th));
        s->target = k * maxs; s->pos = s->target; anim_set(id ^ 0x5C, s->target); s->last_act = ui.t;
    }
    bool nearbar = mouse_in({ view.r() - 18, view.y, 18, view.h });
    bool show = nearbar || ui.t - s->last_act < 0.9 || ui.active == bid;
    if (ui.t - s->last_act < 1.0) ui_wake_in(1.0 - (ui.t - s->last_act) + 0.01);
    float a = anim(IDi(id, 0x5A), show ? 1.f : 0.f, show ? 0.18f : 0.5f, 1.f);
    float wv = anim(IDi(id, 0x59), nearbar || ui.active == bid ? 1.f : 0.f, 0.2f, 1.f);
    if (!g_dry && a > 0.01f) {
        float w = lerpf(4, 7, wv);
        scroll_glass_thumb({ bar.r() - w - 1, ty, w, th },a);
    }
}
