// Plavno — player capsule, Now Playing, frame composition
#pragma once
static Rect g_cap_cover = { 0, 0, 52, 52 };
static bool g_seek_drag; static float g_seek_val;
static float g_vol_before_mute = 0.7f;

static void play_icon_morph(float cx, float cy, float size, float t /*0 pause .. 1 play*/, u32 c) {
    if (g_dry) return;
    D2D();
    static const float pa[8][2] = { { 6, 4 }, { 10.4f, 4 }, { 10.4f, 20 }, { 6, 20 }, { 13.6f, 4 }, { 18, 4 }, { 18, 20 }, { 13.6f, 20 } };
    static const float pl[8][2] = { { 7.5f, 4 }, { 13.8f, 7.9f }, { 13.8f, 16.1f }, { 7.5f, 20 }, { 13.8f, 7.9f }, { 20.2f, 12 }, { 20.2f, 12 }, { 13.8f, 16.1f } };
    float k = size / 24.f, ox = cx - size * 0.5f, oy = cy - size * 0.5f;
    ID2D1PathGeometry* geo = 0; g.f->CreatePathGeometry(&geo); if (!geo) return;
    ID2D1GeometrySink* s = 0; geo->Open(&s);
    for (int q = 0; q < 2; q++) {
        D2D1_POINT_2F p[4];
        for (int i = 0; i < 4; i++) { const float* a = pa[q * 4 + i]; const float* b = pl[q * 4 + i]; p[i] = D2D1::Point2F(ox + lerpf(a[0], b[0], t) * k, oy + lerpf(a[1], b[1], t) * k); }
        s->BeginFigure(p[0], D2D1_FIGURE_BEGIN_FILLED); s->AddLine(p[1]); s->AddLine(p[2]); s->AddLine(p[3]); s->EndFigure(D2D1_FIGURE_END_CLOSED);
    }
    s->Close(); s->Release();
    g.dc->FillGeometry(geo, brush(c));
    g.dc->DrawGeometry(geo, brush(c), 1.6f * k, g.round_stroke);
    geo->Release();
}
// lavender liquid-glass drop with a morphing play/pause glyph
static void play_button(u64 id, float cx, float cy, float rad, bool paused, bool busy) {
    Rect r = { cx - rad, cy - rad, rad * 2, rad * 2 };
    int f = ui_button(id, r);
    float h = hover_t(id, f & B_HOVER), sw = swell(id, f & B_HELD, 0.1f);
    float m = anim(IDi(id, 3), paused ? 1.f : 0.f, 0.28f, 1.f);
    if (!g_dry) {
        push_scale(sw, cx, cy);
        GlassStyle st = glass_style(GS_TINT);
        st.tint = mix_col(SK(lav, 0xD2), SK(lav2, 0xE2), h); st.shadow = 0.42f; st.shadow_blur = rad * 0.8f; st.shadow_dy = rad * 0.2f;
        st.bevel = rad * 0.6f; st.refract = rad * 0.4f;
        glass_rrect(r, rad, gs_glow(st, r, h, 1.6f));
        if (busy) spinner(cx, cy, rad * 0.42f, 0xFF1E1A2Eu);
        else play_icon_morph(cx + rad * 0.04f * m, cy, rad * 0.95f, m, 0xFF1E1A2Eu);
        pop_xform();
    }
    if (f & B_CLICK) play_pause();
}
static void track_titles(Track* t, float x, float y, float w, float a, float dy, int f1, int f2, float h1, float h2, bool center) {
    if (!t) return;
    push_alpha(a); push_translate(0, dy);
    if (t->full) {
        wchar_t ti[300]; track_subtitle(t, ti, 300);
        text(f1, ti, x, y, w, h1, C_TXT, center ? AL_C : AL_L);
        text(f2, t->artists, x, y + h1, w, h2, C_TXT2, center ? AL_C : AL_L);
    } else { skeleton({ x, y + 4, w * 0.6f, 11 }, 5); skeleton({ x, y + h1 + 4, w * 0.4f, 9 }, 4); }
    pop_xform(); pop_alpha();
}
// titles swap quickly (slide + fade) even when covers blend over a long crossfade
static float title_k() { double age = ui.t - g_np_switch_t; float k = (float)sat((float)(age / 0.6)); if (k < 1) ui_wake_in(1.0 / 60); return k * k * (3 - 2 * k); }
static void titles_swap(Track* t, float x, float y, float w, float d, int f1, int f2, float h1, float h2, bool center) {
    float k = g_np_prev && t == g_np_track ? title_k() : 1.f;
    if (k < 1) track_titles(g_np_prev, x, y, w, sat(1 - k * 1.7f), -d * k, f1, f2, h1, h2, center);
    track_titles(t, x, y, w, k < 1 ? sat((k - 0.35f) / 0.65f) : 1.f, d * (1 - k), f1, f2, h1, h2, center);
}
static float switch_k() { double age = ui.t - g_np_switch_t; float k = (float)sat((float)(age / Max(0.45, g_np_switch_dur))); if (k < 1) ui_wake_in(1.0 / 60); return k * k * (3 - 2 * k); }
static void seek_bar(u64 id, Rect r, EngState& es, bool big) {
    float dur = (float)Max(0.0, es.dur);
    float pos = g_seek_drag && ui.active == id ? g_seek_val : (float)es.pos;
    float v = dur > 0 ? pos : 0;
    int sr = slider(id, r, &v, 0, Max(1.f, dur), big ? (cur_skin().light ? 0xF01B1A22u : 0xF0FFFFFFu) : C_LAV, 1);
    if (sr == 1 && dur > 0) { g_seek_drag = true; g_seek_val = v; }
    if (sr == 2 && g_seek_drag) { g_seek_drag = false; eng_seek(g_seek_val); }
    wchar_t a[16], b[16]; fmt_time(a, 16, pos); fmt_time(b, 16, dur);
    if (big) {
        text(F_SMALL, a, r.x, r.b() + 4, 80, 18, C_TXT2);
        text(F_SMALL, b, r.r() - 80, r.b() + 4, 80, 18, C_TXT2, AL_R);
    } else {
        text(F_SMALL, a, r.x - 52, r.y, 44, r.h, C_TXT3, AL_R);
        text(F_SMALL, b, r.r() + 8, r.y, 44, r.h, C_TXT3);
    }
}
static void volume_ctl(u64 id, float x, float cy, float w) {
    int ic = S.volume <= 0.001f ? I_MUTE : S.volume < 0.5f ? I_VOL1 : I_VOL;
    if (icon_btn(IDi(id, 1), { x, cy - 16, 32, 32 }, ic, C_TXT2, 18)) {
        if (S.volume > 0.001f) { g_vol_before_mute = S.volume; S.volume = 0; } else S.volume = Max(0.05f, g_vol_before_mute);
        eng_volume(S.volume); g_settings_dirty = true;
    }
    Rect sr = { x + 38, cy - 10, w - 38, 20 };
    float v = S.volume;
    if (slider(IDi(id, 2), sr, &v, 0, 1, C_TXT, 1)) { S.volume = v; eng_volume(v); g_settings_dirty = true; }
    if (mouse_in({ x, cy - 16, w, 32 }) && ui.wheel != 0 && !ui.consumed_wheel) { S.volume = Clamp(S.volume + ui.wheel / 1200.f, 0.f, 1.f); eng_volume(S.volume); g_settings_dirty = true; ui.consumed_wheel = true; }
}
// "СВЕДЕНИЕ" — a drop that buds off a glass bar while two tracks are mixing (drawn inside the drop)
static float xf_drop_t(EngState& es) { float a = anim(ID("xfdrop"), es.xf >= 0 ? 1.f : 0.f, 0.62f, 0.6f); if (es.xf >= 0) ui_wake_in(1.0 / 30); return a; }
static Rect xf_drop_rect(float a, float cx, float top, bool down = false) {
    float bw = lerpf(36, 132, sat(a)), bh = lerpf(16, 28, sat(a));
    if (down) return { cx - bw * 0.5f, lerpf(top - 10 - bh, top + 12, a), bw, bh }; // "top" is the bar's bottom edge here
    return { cx - bw * 0.5f, lerpf(top + 10, top - 40, a), bw, bh };
}
static void xf_drop_content(Rect b, float a, EngState& es) {
    push_alpha(sat((a - 0.55f) * 2.5f));
    icon(I_MIX, b.x + 18, b.cy(), 14, C_LAV2, false, 2.4f);
    wchar_t lbl[40];
    if (es.dj_active && es.dj_bpm >= 60.f) swprintf(lbl, 40, L"DJ · %.0f BPM", es.dj_bpm);
    else wcopy(lbl, 40, L"СВЕДЕНИЕ");
    text(F_TINY, lbl, b.x + 31, b.y, b.w - 36, b.h, C_TXT);
    float p = es.xf >= 0 ? es.xf : 1;
    fill_rrect({ b.x + 14, b.b() - 4, (b.w - 28) * p, 2 }, 1, C_LAV);
    pop_alpha();
}
// ---------------- floating glass player ----------------
static void player_capsule() {
    EngState es = fes();
    Track* t = es.track ? es.track : q_cur();
    float appear = anim(ID("capin"), t ? 1.f : 0.f, 0.55f, 0.8f);
    g_cap_appear = t ? appear : 0.f;
    if (appear < 0.01f || !t) return;
    PlayerBarLayout layout = player_bar_layout(g.w, g.h, appear);
    float w = layout.w, h = layout.h;
    Rect r = { layout.x, layout.y, w, h };
    ui_block(r, ID("capblock"));
    float hide = sat(g_np_t * 3.f); // fades out while Now Playing opens
    push_alpha(1 - hide * 0.999f);
    float lw = Min(324.f, w * 0.31f), rw = Min(330.f, w * 0.31f);
    float mx0 = r.x + lw + 14, mx1 = r.r() - rw;
    float mcx = (mx0 + mx1) * 0.5f;
    // glass: capsule + the mixing drop
    float xa = xf_drop_t(es);
    GlassShape sh[2]; int n = 0;
    sh[n++] = { r, h * 0.5f };
    Rect xb = { 0, 0, 0, 0 };
    if (xa > 0.004f) { xb = xf_drop_rect(xa, mcx, r.y); sh[n++] = { xb, xb.h * 0.5f }; }
    GlassStyle st = glass_style(GS_BAR); st.smooth = 18;
    st = gs_glow(st, r, mouse_in(r) ? 1.f : 0.f, 0.55f);
    glass_shapes(sh, n, st);
    if (xa > 0.3f) xf_drop_content(xb, xa, es);
    // left: cover + titles (click -> Now Playing)
    Rect lb = { r.x + 8, r.y + 8, lw, h - 16 };
    int lf = ui_button(ID("caplb"), lb);
    float lh = hover_t(ID("caplb"), lf & B_HOVER);
    if (lh > 0.01f) fill_rrect(lb, lb.h * 0.5f, with_a(0x12FFFFFFu, lh));
    Rect cv = { r.x + 12, r.y + 12, 52, 52 }; g_cap_cover = cv;
    float k = switch_k();
    if (g_np_t < 0.01f) {
        shadow(cv, 16, 10, 0.45f, 3);
        if (g_np_prev && k < 1 && g_np_prev->cover) draw_img(img_req(g_np_prev->cover, 52), cv, 16, 1 - k);
        if (t->cover) draw_img(img_req(t->cover, 52), cv, 16, g_np_prev && k < 1 ? k : 1.f); else { fill_rrect(cv, 16, 0xFF34343Du); icon(I_MUSIC, cv.cx(), cv.cy(), 22, C_TXT3); }
        stroke_rrect(cv, 16, 0x1CFFFFFFu, 1);
    }
    float tx = cv.r() + 14, tw = lb.r() - tx - 12;
    push_clip({ tx - 4, r.y + 6, tw + 8, h - 12 });
    titles_swap(t, tx, r.y + 17, tw, 14, F_BODYB, F_SMALL, 21, 19, false);
    pop_clip();
    if (lf & B_CLICK) g_np_open = true;
    // centre: transport + progress
    float cy = r.y + 29;
    if (icon_btn(ID("cshuf"), { mcx - 108, cy - 15, 30, 30 }, I_SHUFFLE, S.shuffle ? C_LAV2 : C_TXT3, 15)) q_toggle_shuffle();
    if (icon_btn(ID("cprev"), { mcx - 66, cy - 17, 34, 34 }, I_PREV, C_TXT, 18)) q_prev();
    play_button(ID("cplay"), mcx, cy, 21, es.paused || !es.track, es.loading || (es.buffering && !es.paused));
    if (icon_btn(ID("cnext"), { mcx + 32, cy - 17, 34, 34 }, I_NEXT, C_TXT, 18)) q_next(true);
    if (icon_btn(ID("crep"), { mcx + 78, cy - 15, 30, 30 }, I_REPEAT, S.repeat ? C_LAV2 : C_TXT3, 15)) { S.repeat = (S.repeat + 1) % 3; settings_changed(); q_update_next(); }
    if (S.repeat == 2) text(F_TINY, L"1", mcx + 78, cy - 15, 30, 30, C_LAV2, AL_C);
    float pw = Min(540.f, (mx1 - mx0) - 110);
    seek_bar(ID("cseek"), { mcx - pw * 0.5f, r.y + 52, pw, 18 }, es, false);
    // right: like, volume, lyrics, equalizer, queue
    float x = r.r() - rw + 6;
    bool liked = es.track && track_liked(es.track);
    float pop = anim(ID("caplikepop"), 1.f, 0.35f, 0.45f);
    push_scale(pop, x + 16, r.cy());
    if (icon_btn(ID("clike"), { x, r.cy() - 16, 32, 32 }, I_HEART, liked ? C_LAV2 : C_TXT2, 18, liked) && es.track) { toggle_like(es.track); anim_set(ID("caplikepop"), 0.55f); }
    pop_xform();
    x += 36;
    volume_ctl(ID("cvol"), x, r.cy(), Max(66.f, rw - 194));
    if (gbtn(ID("clyr"), { r.r() - 140, r.cy() - 18, 36, 36 }, I_LYRICS, C_TXT2, 17, false, GS_CLEAR)) lyr_open(true); // Now Playing with the text
    if (gbtn(ID("ceq"), { r.r() - 96, r.cy() - 18, 36, 36 }, I_SLIDERS, S.eq_on ? C_LAV2 : C_TXT2, 17, false, GS_CLEAR)) { g_eq_open = true; ui.focus = 0; }
    if (gbtn(ID("cqueue"), { r.r() - 52, r.cy() - 18, 36, 36 }, I_LIST, C_TXT, 17, false, GS_CLEAR)) { g_np_open = true; g_queue_open = true; g_lyr.open = false; }
    pop_alpha();
}

// ---------------- Now Playing ----------------
// the queue card hugs its content and flows taller as the wave adds tracks
static float queue_hug_h(float maxh) {
    int n0 = Q.items.n - (Q.idx + 1);
    float want = 70 + Max(1, n0) * 58.f + (Q.wave && n0 > 0 ? 50 : 0) + 14;
    float ph = animp(ID("qph"), Min(maxh, Max(210.f, want)), 0.5f, 0.85f);
    return Clamp(ph, 120.f, maxh);
}
static void queue_content(Rect p, float a) {
    push_alpha(a);
    text(F_H3, L"Далее", p.x + 22, p.y + 16, p.w - 44, 26, C_TXT);
    wchar_t src[200]; swprintf(src, 200, L"Из: %s", Q.title[0] ? Q.title : L"очередь");
    text(F_SMALL, src, p.x + 22, p.y + 42, p.w - 44, 18, C_TXT2);
    Rect la = { p.x + 8, p.y + 70, p.w - 16, p.h - 78 };
    Scroll* sc; u64 sid = ID("npqueue");
    float off = scroll_begin(sid, la, &sc);
    float y = la.y - off, rh = 58;
    int first = Q.idx + 1, n = Q.items.n - first;
    if (n <= 0) { text(F_SMALL, Q.wave ? L"Подбираем продолжение волны…" : L"Очередь закончится на этом треке", la.x + 14, la.y + 6, la.w - 28, 20, C_TXT2); }
    int i0 = Max(0, (int)(off / rh) - 1), i1 = Min(n, (int)((off + la.h) / rh) + 2);
    for (int i = i0; i < i1; i++) {
        Track* t = Q.items[first + i];
        Rect r = { la.x, y + i * rh, la.w - 6, rh - 4 };
        need_details(t);
        u64 id = IDp(t, 4040 + first + i);
        int f = ui_button(id, r);
        float h = hover_t(id, f & B_HOVER);
        if (h > 0.01f) fill_rrect(r, 16, with_a(0x16FFFFFFu, h));
        Rect cr = { r.x + 8, r.cy() - 20, 40, 40 };
        if (t->cover) draw_img(img_req(t->cover, 40), cr, 10); else skeleton(cr, 10);
        track_titles(t, cr.r() + 12, r.y + 8, r.w - 72, 1, 0, F_BODYB, F_SMALL, 21, 18, false);
        if (f & B_CLICK) q_play_at(first + i);
        if (f & B_RCLICK) menu_open_track(t, ui.mx, ui.my);
    }
    float foot = 0;
    if (Q.wave && n > 0) {
        float fy = y + n * rh + 4; foot = 50;
        icon(I_WAVE, la.x + 28, fy + 21, 18, C_LAV2, false, 2.2f);
        text(F_SMALL, L"Дальше волна подберёт ещё", la.x + 60, fy + 11, la.w - 72, 20, C_TXT3);
    }
    scroll_end(sid, la, sc, n * rh + 10 + foot);
    pop_alpha();
}
// The text view keeps only the music on screen: after NP_IDLE_HIDE s without pointer movement the back button and
// the window controls fade out; the first move brings them back. Never while the pointer rests on them or a menu is open.
#define NP_IDLE_HIDE 3.0
static float np_chrome(Rect cb, float le) {
    bool text = g_np_open && g_lyr.open && le > 0.5f;
    static bool was_text; if (text && !was_text) g_ptr_t = Max(g_ptr_t, ui.t); was_text = text; // counts from the opening
    Rect wc = wc_rect();
    bool over = (ui.mouse_in && (cb.inset(-10).has(ui.mx, ui.my) || wc.inset(-10).has(ui.mx, ui.my))) || g_max_hover || g_max_down
             || g_menu.open || g_eq_open || ui.active;
    double idle = ui.t - g_ptr_t;
    bool hide = text && !over && idle >= NP_IDLE_HIDE;
    if (!g_dry) { g_chrome_hidden = hide; if (text && !hide && !over) ui_wake_in(NP_IDLE_HIDE - idle + 0.02); }
    float a = anim(ID("npchrome"), hide ? 0.f : 1.f, hide ? 0.9f : 0.22f, 1.f);
    g_wc_alpha = a;
    return a;
}
static void np_overlay() {
    float t = g_np_t;
    if (t < 0.002f) { if (!g_np_open) g_queue_open = false; return; }
    EngState es = fes();
    Track* tr = g_np_track ? g_np_track : es.track;
    if (!tr) { g_np_open = false; return; }
    Rect full = { 0, 0, g.w, g.h };
    if (g_np_open) ui_block(full, ID("npblock"));
    // vivid aurora painted from the artwork
    float ba = sat(t * 1.25f);
    bool drift = !g_anim_min && !es.paused && es.track;
    aurora(1.f, ba, drift);
    push_alpha(ba);
    if (!cur_skin().light) fill_rrect_grad({ 0, g.h * 0.5f, g.w, g.h * 0.5f }, 0, 0x00000000u, with_a(0x46000000u, 1 - 0.35f * g_ny), true);
    pop_alpha();
    snow_draw(ba);
    // layout. Right: the queue card, or the text in its place (one glass card morphs between them).
    // Wide windows always show the queue; narrower ones only when it or the text was asked for.
    bool qside = g.w >= 1060 || g_queue_open;
    u64 lkid = ID("nplk");
    if (t < 0.02f) anim_set(lkid, g_lyr.open ? 1.f : 0.f); // opening straight into the text: no morph from the queue
    float lk = anim(lkid, g_lyr.open ? 1.f : 0.f, 0.50f, 0.94f), le = sat(lk);
    float qw1 = Min(Clamp(g.w * 0.44f, 400.f, 660.f), g.w - 480.f);
    float qw = lerpf(qside ? 404.f : 0.f, qw1, le);
    Rect L = { 0, 0, g.w - qw, g.h };
    float S2 = Clamp(Min(L.w - 160, g.h - 392), 150.f, 450.f);
    float top = Max(72.f, (g.h - (S2 + 324)) * 0.5f);
    Rect big = { L.cx() - S2 * 0.5f, top, S2, S2 };
    float ps = anim(ID("npps"), es.paused ? 0.86f : 1.f, 0.6f, 0.7f);
    Rect cr = rect_lerp(g_cap_cover, big, t);
    float rad = lerpf(16, 30, t);
    float sc = lerpf(1.f, ps, sat(t));
    float k = switch_k();
    push_scale(sc, cr.cx(), cr.cy());
    shadow(cr, rad, lerpf(10, 54, t), lerpf(0.45f, 0.62f, t) * (0.6f + 0.4f * ps), lerpf(3, 26, t));
    if (g_np_prev && k < 1 && g_np_prev->cover) draw_img(img_req(g_np_prev->cover, S2), cr, rad, 1 - k);
    if (tr->cover) draw_img(img_req(tr->cover, S2), cr, rad, g_np_prev && k < 1 ? k : 1.f);
    else { fill_rrect(cr, rad, 0xFF34343Du); icon(I_MUSIC, cr.cx(), cr.cy(), cr.w * 0.3f, C_TXT3); }
    stroke_rrect(cr, rad, 0x22FFFFFFu, 1);
    pop_xform();
    float ca = sat((t - 0.35f) / 0.65f);
    if (ca > 0.01f) {
        push_alpha(ca); push_translate(0, (1 - ca) * 26);
        float w = Min(L.w - 80, S2 + 160), x = L.cx() - w * 0.5f, y = big.b() + 26;
        titles_swap(tr, x + 50, y, w - 100, 18, F_NPT, F_H3, 34, 26, true);
        bool liked = track_liked(tr);
        float pop = anim(ID("nplikepop"), 1.f, 0.35f, 0.45f);
        push_scale(pop, x + w - 21, y + 31);
        if (gbtn(ID("nplike"), { x + w - 42, y + 10, 42, 42 }, I_HEART, liked ? C_LAV2 : C_TXT, 20, liked, GS_CLEAR)) { toggle_like(tr); anim_set(ID("nplikepop"), 0.5f); }
        pop_xform();
        if (gbtn(ID("npmore"), { x, y + 10, 42, 42 }, I_MORE, C_TXT, 20, false, GS_CLEAR)) menu_open_track(tr, x, y + 58);
        {   // title → its single / album; artist → the artist page (a choice when there are several)
            if (!is_sc(tr) && tr->album_id[0]) { Rect tir = { x + 60, y, w - 120, 34 }; int f = ui_button(ID("nptitle"), tir); if (f & B_CLICK) { g_np_open = false; nav_go(P_ALBUM, tr->album_id); } }
            if (tr->artist_id[0]) {
                Rect ar = { x + 60, y + 34, w - 120, 26 }; int f = ui_button(ID("npartist"), ar);
                if (f & B_CLICK) { if (!is_sc(tr) && tr->nart > 1) menu_open_artists(tr, Max(x, ui.mx - 128.f), y + 64); else { g_np_open = false; nav_go(P_ARTIST, tr->artist_id); } }
            }
        }
        y += 80;
        seek_bar(ID("npseek"), { x + 16, y, w - 32, 20 }, es, true);
        y += 86;
        float cx = L.cx();
        // transport in a glass capsule; the mixing drop buds off its bottom and nudges the volume row down
        Rect cc = { cx - 196, y - 36, 392, 72 };
        float xa = xf_drop_t(es);
        GlassShape sh[2]; int n = 0;
        sh[n++] = { cc, 36 };
        Rect xb = { 0, 0, 0, 0 };
        if (xa > 0.004f) { xb = xf_drop_rect(xa, cx, cc.b(), true); sh[n++] = { xb, xb.h * 0.5f }; }
        GlassStyle st = glass_style(GS_BAR); st.smooth = 18; st.tint = 0x3A18171Du;
        glass_shapes(sh, n, gs_glow(st, cc, mouse_in(cc) ? 1.f : 0.f, 0.6f));
        if (xa > 0.3f) xf_drop_content(xb, xa, es);
        if (icon_btn(ID("npshuf"), { cx - 166, y - 18, 36, 36 }, I_SHUFFLE, S.shuffle ? C_LAV2 : C_TXT2, 18)) q_toggle_shuffle();
        if (icon_btn(ID("npprev"), { cx - 104, y - 22, 44, 44 }, I_PREV, C_TXT, 26)) q_prev();
        play_button(ID("npplay"), cx, y, 29, es.paused || !es.track, es.loading || (es.buffering && !es.paused));
        if (icon_btn(ID("npnext"), { cx + 60, y - 22, 44, 44 }, I_NEXT, C_TXT, 26)) q_next(true);
        if (icon_btn(ID("nprep"), { cx + 130, y - 18, 36, 36 }, I_REPEAT, S.repeat ? C_LAV2 : C_TXT2, 18)) { S.repeat = (S.repeat + 1) % 3; settings_changed(); q_update_next(); }
        if (S.repeat == 2) text(F_TINY, L"1", cx + 130, y - 18, 36, 36, C_LAV2, AL_C);
        y += 66 + 30 * sat(xa);
        volume_ctl(ID("npvol"), cx - 184, y, 252);
        if (gbtn(ID("npeq"), { cx + 104, y - 18, 36, 36 }, I_SLIDERS, S.eq_on ? C_LAV2 : C_TXT2, 18, false, GS_CLEAR)) { g_eq_open = true; ui.focus = 0; }
        if (gbtn(ID("nplyr"), { cx + 148, y - 18, 36, 36 }, I_LYRICS, g_lyr.open ? C_LAV2 : C_TXT2, 18, false, GS_CLEAR, g_lyr.open ? SK(lav2, 0x30) : 0)) lyr_open(!g_lyr.open);
        pop_xform(); pop_alpha();
    }
    {
        float qa = sat((t - 0.5f) * 2.f);
        Rect lr = { g.w - qw1 + 6, 74, qw1 - 28, g.h - 98 }, pr = lr;
        float pa = qa, sx = (1 - qa) * 40;
        if (qside) { Rect qr = { g.w - 398, 74, 376, queue_hug_h(g.h - 98) }; pr = rect_lerp(qr, lr, le); }
        else { pa *= sat(le); sx += (1 - sat(le)) * 40; } // no queue card here: the text card slides in on its own
        if (pa > 0.004f) {
            push_translate(sx, 0);
            GlassStyle st = glass_style(GS_PANEL); st.tint = 0x5A141318u;
            glass_rrect(pr, 28, st, pa);
            float qca = qside ? qa * (1 - sat(le / 0.45f)) : 0.f, lca = qa * sat((le - 0.45f) / 0.55f);
            if (qca > 0.004f) queue_content(pr, qca);
            if (lca > 0.004f) lyr_panel(pr, lr.w, lca, tr);
            pop_xform();
        }
    }
    // close
    Rect cb = { 22, BAR_Y, 46, 46 };
    float ia = sat(t * 2) * np_chrome(cb, le);
    if (ia > 0.02f) {
        nodrag(cb);
        if (gbtn(ID("npclose"), cb, I_DOWN, C_TXT, 22, false, GS_BAR, 0, ia)) { g_np_open = false; g_queue_open = false; }
    }
}

// ---------------- keyboard ----------------
static void app_keys() {
    bool typing = ui.focus != 0;
    for (int i = 0; i < ui.nkeys; i++) {
        int k = ui.keys[i];
        if (k == VK_ESCAPE) { if (g_activity_open) { g_activity_open = false; ui.focus = 0; } else if (g_eq_open) { g_eq_open = false; g_eq_focus = -1; } else if (g_sci.open) sci_close(); else if (g_xi.open) xi_close(); else if (g_menu.open) g_menu.open = false; else if (g_np_open) g_np_open = false; else if (!typing && g_nnav > 1) nav_back(); }
        if (g_state != ST_READY) continue;
        if (k == VK_SPACE && !typing) play_pause();
        else if(ui.ctrl && k>='1' && k<='6') { g_np_open=false; nav_tab(k-'1'); }
        else if (ui.ctrl && k == 'E') { g_eq_open = !g_eq_open; ui.focus = 0; }
        else if (ui.ctrl && k == 'T') lyr_open(g_np_open ? !g_lyr.open : true);
        else if (ui.ctrl && k == VK_RIGHT && !typing) q_next(true);
        else if (ui.ctrl && k == VK_LEFT && !typing) q_prev();
        else if (ui.ctrl && k == 'F') { g_np_open = false; nav_go(P_SEARCH, "", "", 0, true); ui.focus = ID("searchfield"); g_search.anchor = 0; g_search.caret = g_search.len; }
        else if (ui.ctrl && k == 'L') { Track* t = fes().track; if (t) toggle_like(t); }
        else if (ui.ctrl && k == VK_UP) { S.volume = Min(1.f, S.volume + 0.05f); eng_volume(S.volume); g_settings_dirty = true; }
        else if (ui.ctrl && k == VK_DOWN) { S.volume = Max(0.f, S.volume - 0.05f); eng_volume(S.volume); g_settings_dirty = true; }
        else if (k == VK_BROWSER_BACK || (k == VK_BACK && !typing)) nav_back();
    }
}

// ---------------- frame ----------------
static void app_frame() {
    g_nnodrag = 0; g_wc_alpha = 1.f; if (!g_dry) g_chrome_hidden = false; // np_chrome() sets it again while it hides
    CX = 0; CW = g.w;
    if (!g_dry) app_keys();
    sci_tick();
    if (lg.saved_valid && (g_eq_open || anim_peek(ID("eq_sheet"), 0) > 0.002f)) {
        lg_draw_backdrop();
        eq_overlay();
        window_controls();
        return;
    }
    g_np_t = anim(ID("np"), g_np_open && g_np_track ? 1.f : 0.f, g_np_open ? 0.58f : 0.42f, g_np_open ? 0.82f : 1.f);
    palette_tick();
    if (g_state != ST_READY) {
        aurora(1.f, 1.f, !g_anim_min && ui.win_focused);
        snow_draw(1.f);
        page_login();
        window_controls();
        toast_standalone();
        return;
    }
    bool np_full = g_np_t > 0.999f && g_np_open;
    if (!np_full) {
        int pg = nav_cur()->page;
        EngState es = fes();
        g_hdr.scroll = 0;
        {
            draw_background(pg == P_WAVE && es.track && !es.paused);
            snow_draw(1.f);
            float pt = anim_from(IDi(ID("navanim"), g_nav_serial), 0.f, 1.f, 0.45f, 0.92f);
            Rect area = { (1 - pt) * 26.f * g_nav_dir, 0, g.w, g.h };
            push_alpha(sat(pt * 1.15f) * (g_desktop_mode ? 1.f - sat(g_np_t * 1.25f) : 1.f));
            switch (pg) {
                case P_WAVE: page_wave(area); break;
                case P_SEARCH: page_search(area); break;
                case P_LIKES: page_likes(area); break;
                case P_PLAYLISTS: page_playlists(area); break;
                case P_SETTINGS: page_settings(area); break;
                case P_DOWNLOADS: page_downloads(area); break;
                case P_HISTORY: page_history(area); break;
                case P_ACTIVITY: page_wave(area); if (!g_dry) g_activity_open = true; break;
                default: page_detail(area); break;
            }
            pop_alpha();
            scroll_edges(g_hdr.scroll);
        }
        top_bar(1.f);
        player_capsule();
    }
    np_overlay();
    activity_overlay();
    activity_fab();
    menu_draw();
    sci_overlay();
    xi_overlay();
    eq_overlay();
    window_controls();
    if (g_np_t >= 0.5f) toast_standalone();
}
