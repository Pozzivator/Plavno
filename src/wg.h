// Plavno — Liquid Glass widgets
#pragma once
static void icon_hover_glass(Rect r,float h,u32 bg) { GlassStyle st=glass_style(GS_CLEAR); st.tint=bg; st.shadow=0; st.refract=3; glass_rrect(r,Min(r.w,r.h)*.5f,st,h); }
static void scroll_glass_thumb(Rect r,float a) { GlassStyle st=glass_style(GS_CLEAR); st.tint=0xA8FFFFFFu; st.shadow=0; st.bevel=3; st.refract=2; glass_rrect(r,r.w*.5f,st,a); }
static ChoiceDrag* choice_slot(u64 id) {
    static struct { u64 id; ChoiceDrag state; } slots[48]; static int n;
    for(int i=0;i<n;i++) if(slots[i].id==id) return &slots[i].state;
    if(n==COUNT(slots)) n=0; slots[n].id=id; slots[n].state={}; return &slots[n++].state;
}
// press: glass swells under the finger and wobbles back on release
static float swell(u64 id, bool held, float amount = 0.035f) { return anim(IDi(id, 0x60), held ? 1.f + amount : 1.f, held ? 0.2f : 0.5f, held ? 0.9f : 0.42f); }
// pointer light inside the glass (needs frames while the pointer moves over it)
static GlassStyle gs_glow(GlassStyle s, Rect r, float h, float k = 1.f) {
    if (h > 0.01f && ui.mouse_in) { s.glow = 0.12f * h * k; s.gx = ui.mx; s.gy = ui.my; s.grad = Max(26.f, Min(r.w, r.h) * 1.15f); g_pointer_glass = true; }
    return s;
}
// round / capsule glass button with an icon
static bool gbtn(u64 id, Rect r, int ic, u32 c = C_TXT, float isz = 20, bool fill = false, int kind = GS_BUTTON, u32 tint = 0, float alpha = 1.f) {
    int f = ui_button(id, r);
    float h = hover_t(id, f & B_HOVER), sw = swell(id, f & B_HELD);
    if (!g_dry) {
        push_scale(sw, r.cx(), r.cy());
        GlassStyle st = glass_style(kind); if (tint) st.tint = tint;
        glass_rrect(r, Min(r.w, r.h) * 0.5f, gs_glow(st, r, h), alpha);
        push_alpha(alpha);
        icon(ic, r.cx(), r.cy(), isz, mix_col(c, 0xFFFFFFFFu, 0.15f * h), fill);
        pop_alpha();
        pop_xform();
    }
    return (f & B_CLICK) != 0;
}
// glass pill with a label: primary = lavender-tinted glass
static bool pill_btn(u64 id, Rect r, const wchar_t* label, int ic = -1, bool primary = false, bool enabled = true) {
    int f = enabled ? ui_button(id, r) : 0;
    float h = hover_t(id, f & B_HOVER), sw = swell(id, f & B_HELD, 0.05f);
    if (!g_dry) {
        push_scale(sw, r.cx(), r.cy());
        push_alpha(enabled ? 1.f : 0.5f);
        GlassStyle st = glass_style(primary ? GS_TINT : GS_BUTTON);
        if (primary) st.tint = mix_col(st.tint, SK(lav2, 0xD6), h * 0.7f);
        glass_rrect(r, r.h * 0.5f, gs_glow(st, r, h, primary ? 1.4f : 1.f));
        u32 tc = primary ? 0xFF1E1A2Eu : C_TXT;
        float tw = text_w(F_BODYB, label), iw = ic >= 0 ? 26.f : 0;
        float x0 = r.cx() - (tw + iw) * 0.5f;
        if (ic >= 0) icon(ic, x0 + 9, r.cy(), 18, tc);
        text(F_BODYB, label, x0 + iw, r.y, tw + 4, r.h, tc);
        pop_alpha();
        pop_xform();
    }
    return (f & B_CLICK) != 0;
}
// ---------------- liquid selection ----------------
// A selection pill that flows between targets: the leading edge runs ahead, the trailing edge catches up,
// so the pill stretches like a drop of liquid; while it travels (or is held) it turns into a clear lens.
struct LSel { float x0, x1, lens, stretch; };
static LSel liquid_sel(u64 id, float t0, float t1, float force_lens) {
    float c0 = anim_peek(IDi(id, 1), t0), c1 = anim_peek(IDi(id, 2), t1);
    float d = (t0 + t1) - (c0 + c1);
    float lead = 0.20f, lag = 0.36f, mid = 0.3f;
    float r0 = d > 1 ? lag : d < -1 ? lead : mid, r1 = d > 1 ? lead : d < -1 ? lag : mid;
    LSel s;
    s.x0 = anim_ex(IDi(id, 1), t0, r0, 0.78f, 0.04f);
    s.x1 = anim_ex(IDi(id, 2), t1, r1, 0.78f, 0.04f);
    if (s.x1 < s.x0 + 8) s.x1 = s.x0 + 8;
    float tw = Max(1.f, t1 - t0), cw = s.x1 - s.x0;
    s.stretch = Clamp((cw - tw) / tw, -0.3f, 1.5f);
    float mv = (fabsf(s.x0 - t0) + fabsf(s.x1 - t1)) / Max(10.f, tw * 0.22f);
    s.lens = anim(IDi(id, 3), Max(force_lens, sat(mv)), 0.16f, 1.f);
    return s;
}
// ---------------- switch ----------------
// iOS 26 switch: the white thumb turns into a magnifying glass lens while pressed / travelling
static bool toggle(u64 id, Rect r, bool* v) {
    int f = ui_button(id, r);
    bool ch = false;
    if (f & B_CLICK) { *v = !*v; ch = true; }
    bool held = (f & B_HELD) != 0;
    float t = anim(IDi(id, 0x54), *v ? 1.f : 0.f, 0.38f, 0.72f);
    float trav = fabsf(t - (*v ? 1.f : 0.f));
    float lens = anim(IDi(id, 0x55), held || trav > 0.05f ? 1.f : 0.f, held ? 0.16f : 0.34f, held ? 1.f : 0.62f);
    float h = hover_t(id, f & B_HOVER);
    if (!g_dry) {
        Rect tr = { r.r() - 54, r.cy() - 15, 54, 30 };
        u32 offc = mix_col(0x30FFFFFFu, 0x40FFFFFFu, h);
        GlassStyle track=glass_style(GS_CHIP); track.tint=mix_col(offc,SK(lav, 0xC8),sat(t)); track.shadow=0; glass_rrect(tr,15,gs_glow(track,tr,h));
        float kw0 = 32, kh0 = 26;
        float kcx = lerpf(tr.x + 2 + kw0 * 0.5f, tr.r() - 2 - kw0 * 0.5f, t);
        float lw = lerpf(kw0, 38, lens), lh = lerpf(kh0, 30, lens);
        Rect kn = { kcx - lw * 0.5f, tr.cy() - lh * 0.5f, lw, lh };
        if (lens < 0.99f) {
            push_alpha(1 - lens);
            shadow(kn, lh * 0.5f, 5, 0.35f, 1.5f);
            GlassStyle thumb=glass_style(GS_CLEAR); thumb.tint=0xCCFFFFFFu; thumb.refract=3; thumb.bevel=5; thumb.shadow=0; glass_rrect(kn,lh*.5f,thumb);
            pop_alpha();
        }
        if (lens > 0.01f) { GlassStyle st = glass_style(GS_LENS); st.zoom = 1.08f; st.refract = 8; st.bevel = 12; glass_rrect(kn, lh * 0.5f, st, lens); }
        if (lens > 0.01f || trav > 0.001f) ui.animating = true;
    }
    return ch;
}
// ---------------- slider ----------------
// returns 1 while the value changes, 2 on release after dragging. knob: 0 none, 1 on hover, 2 always
static int slider(u64 id, Rect r, float* v, float lo, float hi, u32 c = C_LAV, int knob = 1) {
    int f = ui_button(id, r, IDC_HAND);
    int res = 0;
    bool drag = ui.active == id && ui.ldown;
    if ((f & B_PRESS) || drag) {
        float x = Clamp((ui.mx - r.x) / Max(1.f, r.w), 0.f, 1.f);
        float nv = lo + (hi - lo) * x;
        if (nv != *v) { *v = nv; res = 1; }
    }
    if (ui.active == id && ui.lrelease) res = 2;
    float h = anim(IDi(id, 0x56), (f & B_HOVER) || drag ? 1.f : 0.f, 0.25f, 1.f);
    float lens = anim(IDi(id, 0x57), drag ? 1.f : 0.f, drag ? 0.16f : 0.32f, drag ? 1.f : 0.66f);
    if (!g_dry) {
        float th = lerpf(4, 6, h);
        float t = (hi > lo) ? sat((*v - lo) / (hi - lo)) : 0;
        Rect tr = { r.x, r.cy() - th * 0.5f, r.w, th };
        fill_rrect(tr, th * 0.5f, 0x2EFFFFFFu);
        if (t > 0) fill_rrect({ tr.x, tr.y, Max(th, tr.w * t), th }, th * 0.5f, mix_col(c, 0xFFFFFFFFu, h * 0.12f));
        float kx = r.x + r.w * t;
        float ka = knob == 2 ? 1.f : knob == 1 ? h : 0.f;
        if (ka > 0.01f && lens < 0.99f) {
            float kr = lerpf(knob == 2 ? 8.f : 0.f, 8.f, h) * (1 - lens * 0.3f);
            push_alpha(ka * (1 - lens));
            if (kr > 0.3f) { shadow({ kx - kr, r.cy() - kr, kr * 2, kr * 2 }, kr, 4, 0.45f, 1); GlassStyle thumb=glass_style(GS_CLEAR); thumb.tint=0xC8F3EFFBu; thumb.shadow=0; thumb.bevel=4; thumb.refract=3; glass_rrect({kx-kr,r.cy()-kr,kr*2,kr*2},kr,thumb); }
            pop_alpha();
        }
        if (lens > 0.01f) {
            float lw = lerpf(16, 30, lens), lh = lerpf(16, 24, lens);
            GlassStyle st = glass_style(GS_LENS); st.zoom = 1.10f; st.refract = 6; st.bevel = 9; st.chroma = 0.65f;
            glass_rrect({ kx - lw * 0.5f, r.cy() - lh * 0.5f, lw, lh }, lh * 0.5f, st, lens);
            ui.animating = true;
        }
    }
    return res;
}
// ---------------- segmented control ----------------
// glass capsule with a liquid selection; allow_none: clicking the selected item clears it (*sel = -1)
static bool segmented(u64 id, Rect r, const wchar_t* const* labels, int n, int* sel, bool allow_none = false, bool bg = true) {
    bool ch = false;
    float w = r.w / n;
    int held=-1, pressed=-1;
    ChoiceDrag* gesture=choice_slot(id);
    for (int i = 0; i < n; i++) {
        Rect cr = { r.x + w * i, r.y, w, r.h };
        int f = ui_button(IDi(id, i), cr);
        if (f & B_HELD) held = i;
        if(f&B_PRESS) pressed=i;
        if (!g_dry) { float hv = hover_t(IDi(id, i), (f & B_HOVER) && *sel != i); if (hv > 0.01f) fill_rrect(cr.inset(3), (r.h - 6) * 0.5f, with_a(0x12FFFFFFu, hv)); }
    }
    int under=Clamp((int)((ui.mx-r.x)/Max(1.f,w)),0,n-1);
    bool cancel=ui.cancelled; for(int k=0;k<ui.nkeys;k++) if(ui.keys[k]==VK_ESCAPE) cancel=true;
    bool was_drag=gesture->dragging || (gesture->active && fabsf(ui.mx-gesture->x)>6.f);
    int selected=choice_drag_update(gesture,pressed,ui.ldown,ui.lrelease,cancel,ui.mx,under,r.inset(-18).has(ui.mx,ui.my),g_dry);
    if(selected>=0) { if(*sel!=selected) { *sel=selected; ch=true; } else if(allow_none&&!was_drag) { *sel=-1; ch=true; } }
    int si = *sel >= 0 ? *sel : (int)anim_peek(IDi(id, 0x70), 0);
    if (*sel >= 0) anim_set(IDi(id, 0x70), (float)*sel);
    float va = anim(IDi(id, 0x71), *sel >= 0 ? 1.f : 0.f, 0.3f, 0.8f);
    float t0 = r.x + 3 + w * si, t1 = t0 + w - 6;
    if(gesture->dragging) { float cx=Clamp(ui.mx,r.x+w*.5f,r.r()-w*.5f); t0=cx-w*.5f+3; t1=cx+w*.5f-3; }
    LSel ls = liquid_sel(id,t0,t1,gesture->dragging?1.f:held>=0&&held==*sel?.7f:0.f);
    if (!g_dry) {
        if (bg) { GlassStyle st = glass_style(GS_CHIP); glass_rrect(r, r.h * 0.5f, st); }
        float sq = Clamp(ls.stretch, 0.f, 1.f) * 3.f;
        float kh = (r.h - 6) * Max(0.2f, va);
        Rect kn = { ls.x0, r.cy() - kh * 0.5f + sq * 0.5f, ls.x1 - ls.x0, kh - sq };
        float solid = va * (1 - ls.lens);
        if(solid>.01f) { GlassStyle rest=glass_style(GS_TINT); rest.tint=SK(lav, 0xC2); rest.rim=1.15f; glass_rrect(kn,kn.h*.5f,rest,solid); }
        if (ls.lens > 0.01f && va > 0.01f) {
            GlassStyle st = glass_style(GS_LENS); st.tint = SK(lav, 0x30); st.zoom = 1.04f;
            glass_rrect(kn.inset(-2), (kn.h + 4) * 0.5f, st, ls.lens * va);
        }
        for (int i = 0; i < n; i++) {
            float cx0 = r.x + w * i, cx1 = cx0 + w;
            float ov = sat((Min(cx1, kn.r()) - Max(cx0, kn.x)) / Max(1.f, w * 0.6f));
            text(F_SMALLB, labels[i], cx0, r.y, w, r.h, mix_col(C_TXT2, 0xFF1E1A2Eu, ov * solid), AL_C);
        }
    }
    return ch;
}

// single-line text field; returns 1 on change, 2 on Enter
static int textfield(u64 id, Rect r, TextBuf* t, const wchar_t* placeholder, int ic = I_SEARCH, bool autofocus = false) {
    int f = ui_button(id, r, IDC_IBEAM);
    int res = 0;
    if (f & B_PRESS) ui.focus = id;
    if (autofocus && !ui.focus) ui.focus = id;
    bool foc = ui.focus == id;
    float tx = r.x + (ic >= 0 ? 40.f : 16.f), tw = r.w - (tx - r.x) - 36;
    if (foc) {
        for (int i = 0; i < ui.nchars; i++) { wchar_t ch = ui.chars[i]; if (ch >= 32 && ch != 127) { tb_insert(t, &ch, 1); res = 1; } }
        for (int i = 0; i < ui.nkeys; i++) {
            int k = ui.keys[i];
            int a = Min(t->caret, t->anchor), b = Max(t->caret, t->anchor);
            if (k == VK_BACK) { if (a != b) tb_del_sel(t); else if (t->caret > 0) { t->anchor = t->caret - 1; if (ui.ctrl) { while (t->anchor > 0 && t->s[t->anchor - 1] == ' ') t->anchor--; while (t->anchor > 0 && t->s[t->anchor - 1] != ' ') t->anchor--; } tb_del_sel(t); } res = 1; }
            else if (k == VK_DELETE) { if (a != b) tb_del_sel(t); else if (t->caret < t->len) { t->anchor = t->caret + 1; tb_del_sel(t); } res = 1; }
            else if (k == VK_LEFT) { if (t->caret > 0) t->caret--; if (!ui.shift) t->anchor = t->caret; }
            else if (k == VK_RIGHT) { if (t->caret < t->len) t->caret++; if (!ui.shift) t->anchor = t->caret; }
            else if (k == VK_HOME) { t->caret = 0; if (!ui.shift) t->anchor = 0; }
            else if (k == VK_END) { t->caret = t->len; if (!ui.shift) t->anchor = t->len; }
            else if (k == VK_RETURN) res = 2;
            else if (k == VK_ESCAPE) { ui.focus = 0; }
            else if (ui.ctrl && k == 'A') { t->anchor = 0; t->caret = t->len; }
            else if (ui.ctrl && (k == 'C' || k == 'X') && a != b) { wchar_t tmp[256]; memcpy(tmp, t->s + a, (b - a) * 2); tmp[b - a] = 0; clip_set(tmp); if (k == 'X') { tb_del_sel(t); res = 1; } }
            else if (ui.ctrl && k == 'V') { wchar_t* c = clip_get(); if (c) { int n = 0; for (wchar_t* p = c; *p; p++) if (*p == '\r' || *p == '\n' || *p == '\t') *p = ' '; n = (int)wcslen(c); tb_insert(t, c, n); free(c); res = 1; } }
        }
        if (ui.lpress && !(f & B_HOVER) && ui.hot != id) ui.focus = 0;
        // caret placement by click
        if ((f & B_PRESS) || (ui.active == id && ui.ldown)) {
            float x = ui.mx - tx + t->scroll; int best = 0; float bd = 1e9f;
            for (int i = 0; i <= t->len; i++) {
                wchar_t tmp[256]; memcpy(tmp, t->s, i * 2); tmp[i] = 0;
                float w = i ? text_w(F_BODY, tmp) : 0; float d = fabsf(w - x);
                if (d < bd) { bd = d; best = i; }
            }
            t->caret = best; if (f & B_PRESS) { if (!ui.shift) t->anchor = best; }
            if (f & B_DBL) { t->anchor = 0; t->caret = t->len; }
        }
        ui_wake_in(0.53 - fmod(ui.t, 0.53));
    }
    float fo = anim(IDi(id, 0x46), foc ? 1.f : 0.f, 0.25f, 1.f);
    float h = hover_t(id, f & B_HOVER);
    if (!g_dry) {
        float rad = r.h * 0.5f;
        GlassStyle st = glass_style(GS_BUTTON); st.rim = 1.f + 0.5f * fo; st.tint = mix_col(0x30202028u, 0x40262330u, fo);
        glass_rrect(r, rad, gs_glow(st, r, h * 0.7f));
        if (fo > 0.01f) stroke_rrect(r, rad, with_a(C_LAV, 0.55f * fo), 1.4f);
        if (ic >= 0) icon(ic, r.x + 22, r.cy(), 18, mix_col(C_TXT3, C_LAV, fo));
        wchar_t pre[256]; memcpy(pre, t->s, t->caret * 2); pre[t->caret] = 0;
        float cw = t->caret ? text_w(F_BODY, pre) : 0;
        if (cw - t->scroll > tw) t->scroll = cw - tw; if (cw - t->scroll < 0) t->scroll = cw;
        Rect cl = { tx, r.y, tw + 2, r.h };
        push_clip(cl);
        if (t->len) {
            if (foc && t->anchor != t->caret) {
                int a = Min(t->caret, t->anchor), b = Max(t->caret, t->anchor);
                wchar_t tmp[256]; memcpy(tmp, t->s, a * 2); tmp[a] = 0; float xa = a ? text_w(F_BODY, tmp) : 0;
                memcpy(tmp, t->s, b * 2); tmp[b] = 0; float xb = text_w(F_BODY, tmp);
                fill_rect({ tx + xa - t->scroll, r.cy() - 10, xb - xa, 20 }, with_a(C_LAV, 0.35f));
            }
            text(F_BODY, t->s, tx - t->scroll, r.y, 4000, r.h, C_TXT);
        } else text(F_BODY, placeholder, tx, r.y, tw, r.h, C_TXT3);
        if (foc && fmod(ui.t, 1.06) < 0.53) fill_rect({ tx + cw - t->scroll, r.cy() - 9, 1.5f, 18 }, C_LAV);
        pop_clip();
    }
    if (t->len) {
        Rect xr = { r.r() - 34, r.cy() - 13, 26, 26 };
        if (icon_btn(IDi(id, 0x58), xr, I_X, C_TXT3, 14)) { tb_set(t, L""); res = 1; ui.focus = id; }
    }
    return res;
}

