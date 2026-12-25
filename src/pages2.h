// Plavno — pages
#pragma once
// ---------------- My Wave: light ribbons through a clear optical lens ----------------
// The ribbons follow the music (spectrum from viz.h, analysed on the audio thread): bass drives amplitude, thickness,
// glow and a short beat pulse; mids / highs add a fine ripple to the thin trailing lines. Tunables:
#define WAVE_REACT       2.6f  // average reaction relative to the previous wave (2..3x: alive, not nervous)
#define WAVE_PEAK        4.0f  // hard cap for peaks (x the previous maximum)
#define WAVE_SMOOTH_UP   0.70f // per-frame lerp at 60 Hz, like AnalyserNode.smoothingTimeConstant (rise)
#define WAVE_SMOOTH_DOWN 0.84f //   ... (fall)
#define WAVE_PAUSE_FADE  0.8f  // s: after a pause the ribbons settle into a calm breathing
#define WAVE_COVER_ALPHA 0.80f // the current cover inside the glass
#define WAVE_COVER_FADE  0.5f  // s: cover crossfade on track change
static struct { float bass, mid, high, beat, band[VIZ_BANDS], live, phase, vib; } g_wv = { 0, 0, 0, 0, { 0 }, 0, 2.1f, 0 };
static WaveFx wave_drive(bool live) {
    VizOut vo; viz_read(&vo);
    float fr = ui.rdt * 60.f; // real time: the wave is paced at 30 fps, not every display frame
    float ku = 1.f - powf(WAVE_SMOOTH_UP, fr), kd = 1.f - powf(WAVE_SMOOTH_DOWN, fr);
    auto sm = [&](float& v, float t) { v += (t - v) * (t > v ? ku : kd); };
    if (live) { // paused: hold the last picture and let the live factor fade it out
        sm(g_wv.bass, vo.bass); sm(g_wv.mid, vo.mid); sm(g_wv.high, vo.high);
        for (int b = 0; b < VIZ_BANDS; b++) sm(g_wv.band[b], vo.band[b]);
        g_wv.beat += (vo.beat - g_wv.beat) * (1.f - powf(vo.beat > g_wv.beat ? 0.35f : 0.80f, fr));
    }
    float tau = live ? 0.22f : WAVE_PAUSE_FADE / 3.f;
    g_wv.live += ((live ? 1.f : 0.f) - g_wv.live) * (1.f - expf(-ui.rdt / tau));
    float L = g_anim_min ? 0.f : g_wv.live; // reduced motion: calm, unmoving ribbons
    float b = g_wv.bass * L, m = g_wv.mid * L, h = g_wv.high * L, bt = g_wv.beat * L;
    float bs = b * b * (3 - 2 * b);
    WaveFx f; memset(&f, 0, sizeof f);
    float drive = Min(WAVE_PEAK, WAVE_REACT * (0.75f * bs + 0.25f * m) + 1.6f * bt);
    float breath = g_anim_min ? 0.f : 0.045f * sinf((float)fmod(ui.t, 5200.0) * (2 * PI_F / 5.2f)) * (1.f - L);
    f.amp = 0.26f * (1.f + breath) + 0.08f * drive;
    f.thick = 1.f + 0.55f * bs + 0.35f * bt;
    f.glow = 1.f + 1.3f * bs + 1.4f * bt;
    f.rip = (0.004f + 0.020f * m + 0.016f * h) * L * (WAVE_REACT / 2.6f);
    f.beat = bt; f.bright = 1.f + 0.22f * bt; f.bass = bs; f.mid = m; f.high = h;
    for (int i = 0; i < VIZ_BANDS; i++) f.band[i] = g_wv.band[i] * L;
    if (!g_anim_min) {
        g_wv.phase += ui.rdt * lerpf(0.21f, 1.f + 0.5f * bs, L);
        g_wv.vib += ui.rdt * (5.f + 13.f * h) * L;
        // both are seamless modulo 200*pi (every frequency multiplier is a multiple of 0.01): keeps floats precise
        if (g_wv.phase > 628.31853f) g_wv.phase -= 628.31853f;
        if (g_wv.vib > 628.31853f) g_wv.vib -= 628.31853f;
    }
    f.vib = g_wv.vib;
    return f;
}
static float wave_band_at(const WaveFx& fx, float k) { // linear interpolation over the octave bands (as in the shader)
    k = Clamp(k, 0.f, (float)(VIZ_BANDS - 1)); int i = (int)k; float t = k - i;
    return i >= VIZ_BANDS - 1 ? fx.band[VIZ_BANDS - 1] : lerpf(fx.band[i], fx.band[i + 1], t);
}
// No shader compiler / older adapter (and the Linux port): the same ribbons as polylines with a soft glow stroke.
static void wave_fallback(Rect r, float phase, const WaveFx& fx, const u32* cols) {
    D2D();
    ID2D1BitmapBrush* br = safe_gradient_brush(r, with_a(cols[0], 0.8f), with_a(cols[1], 0.8f), 3);
    if (!br) return;
    float op = g.alpha;
    const int NP = 120;
    for (int j = 0; j < 9; j++) {
        ID2D1PathGeometry* geo = 0;
        if (FAILED(g.f->CreatePathGeometry(&geo)) || !geo) continue;
        ID2D1GeometrySink* sink = 0;
        float z = (j - 4) / 4.f, tr = z * z;
        if (SUCCEEDED(geo->Open(&sink))) {
            for (int i = 0; i <= NP; i++) {
                float q = -1.f + 2.f * i / NP;
                float a = q * 3.1f - phase * 0.38f + j * 0.105f, b = q * 5.4f + phase * 0.21f - j * 0.085f;
                float r1 = q * 23.f + fx.vib * (1.f + 0.13f * j) + j * 1.7f, r2 = q * 41.f - fx.vib * 1.37f + j * 2.3f;
                float rk = fx.rip * (0.35f + wave_band_at(fx, sat(q * 0.5f + 0.5f) * 7.f)) * tr;
                float yy = sinf(a) * fx.amp + sinf(b) * 0.10f + z * 0.095f + (sinf(r1) * 0.6f + sinf(r2) * 0.4f) * rk;
                D2D1_POINT_2F pt = D2D1::Point2F(r.x + (q + 1) * r.w * 0.5f, r.y + (yy + 1) * r.h * 0.5f);
                if (!i) sink->BeginFigure(pt, D2D1_FIGURE_BEGIN_HOLLOW); else sink->AddLine(pt);
            }
            sink->EndFigure(D2D1_FIGURE_END_OPEN); sink->Close(); sink->Release();
            float thick = (1.f + 0.12f * (4 - abs(j - 4))) * lerpf(fx.thick, 1.f, 0.4f * tr);
            if (fx.glow > 1.04f) { br->SetOpacity(op * Min(0.42f, 0.06f * (fx.glow - 1.f))); g.dc->DrawGeometry(geo, br, 5.f * thick * fx.thick, g.round_stroke); }
            br->SetOpacity(op * Min(1.f, 0.92f * fx.bright)); g.dc->DrawGeometry(geo, br, 1.6f * thick, g.round_stroke);
        }
        geo->Release();
    }
    br->SetOpacity(op);
}
// the current cover, sharp at screen resolution, lives inside the glass; crossfades when the track changes
static struct { char uri[512], prev[512]; double t0; } g_wcov = { "", "", -100 };
static bool soft_cover(const char* uri, float dip, Rect r, float rad, float a) {
    if (!uri || !uri[0] || a <= 0.003f || g_dry) return false;
    Img* m = img_req(uri, dip);
    if (!m || m->state != 2 || !m->brush || m->w <= 0 || m->h <= 0) return false;
    D2D();
    float s = Max(r.w / m->w, r.h / m->h); // aspect fill
    D2D1_MATRIX_3X2_F mt = D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation(r.cx() - m->w * s * 0.5f, r.cy() - m->h * s * 0.5f);
    m->brush->SetTransform(mt); m->brush->SetOpacity(a * g.alpha);
    g.dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2(), rad, rad), m->brush);
    return true;
}
static bool wave_cover(Rect lens, float rad, float dip) {
    Track* t = g_np_track;
    const char* want = t && t->cover ? t->cover : "";
    if (strcmp(want, g_wcov.uri)) {
        // switch once the new picture is decoded (or there is none): the old cover then fades straight into it
        Img* nm = want[0] ? img_req(want, dip) : 0;
        if (!want[0] || (nm && nm->state >= 2)) { scopy(g_wcov.prev, sizeof g_wcov.prev, g_wcov.uri); scopy(g_wcov.uri, sizeof g_wcov.uri, want); g_wcov.t0 = ui.t; }
    }
    float k = g_anim_min ? 1.f : sat((float)((ui.t - g_wcov.t0) / WAVE_COVER_FADE));
    k = k * k * (3 - 2 * k);
    if (k < 1) { ui_wake_in(1.0 / 60); soft_cover(g_wcov.prev, dip, lens, rad, WAVE_COVER_ALPHA * (1 - k)); }
    bool any = soft_cover(g_wcov.uri, dip, lens, rad, WAVE_COVER_ALPHA * k);
    return any || k < 1;
}
static void wave_surface(Rect r, bool live) {
    WaveFx fx; memset(&fx, 0, sizeof fx);
    if (!g_dry) {
        fx = wave_drive(live);
        bool busy = live || g_wv.live > 0.004f;
        if (!g_anim_min) ui_wake_in(ui.win_focused ? (busy ? 1.0 / 30 : 1.0 / 20) : (busy ? 1.0 / 15 : 0.25));
    }
    float cx = r.cx(), cy = r.cy();
    u32 cols[3] = { mix_col(g_pal[0], SK(lav, 0xFF), 0.3f), mix_col(g_pal[1], 0xFF89D6EBu, 0.34f), mix_col(g_pal[2], 0xFFD9B8F5u, 0.22f) };
    if (!g_dry) {
        radial(cx - r.w * 0.14f, cy + 2, r.w * 0.40f, r.h * 0.56f, with_a(cols[0], 0.16f), cols[0] & 0xFFFFFFu);
        radial(cx + r.w * 0.17f, cy - 18, r.w * 0.35f, r.h * 0.54f, with_a(cols[1], 0.13f), cols[1] & 0xFFFFFFu);
    }
    // One architectural lens, not a metaball. Parallax is tiny; it never moves content or hit targets.
    bool over = mouse_in(r);
    float dx = over ? Clamp((ui.mx-cx)*0.035f, -9.f, 9.f) : 0.f;
    float dy = over ? Clamp((ui.my-cy)*0.035f, -6.f, 6.f) : 0.f;
    float ox = animp(ID("wave_px"), dx, 0.65f, 1.f), oy = animp(ID("wave_py"), dy, 0.65f, 1.f);
    float w0 = Min(246.f, r.w*0.43f), h0 = Min(216.f, r.h*0.76f);
    float w = w0 * (1 + 0.014f*fx.bass + 0.020f*fx.beat), h = h0 * (1 - 0.008f*fx.bass + 0.012f*fx.beat);
    Rect lens = { cx-w*0.5f+ox, cy-h*0.5f+oy, w, h };
    float rad = Min(68.f, w*0.30f);
    // cover first, the ribbons over it, then the glass bends and lights both
    if (!g_dry) wave_cover(lens, rad, ceilf(w0 * 1.1f / 8.f) * 8.f);
    if (!lg_waves(r, g_wv.phase, fx, cols) && !g_dry) wave_fallback(r, g_wv.phase, fx, cols);
    GlassStyle st = glass_style(GS_LENS);
    st.frost = 0; st.blur = 0; st.zoom = 1.02f; st.refract = 14; st.bevel = 24;
    st.chroma = 0.4f; st.tint = 0x0CFFFFFFu; st.sat = 1.10f; st.rim = 1.25f;
    st.shadow = 0.17f; st.shadow_blur = 24; st.shadow_dy = 14;
    glass_rrect(lens, rad, gs_glow(st, lens, over ? 0.65f : 0.f, 0.5f));
    stroke_rrect(lens.inset(4), Min(64.f, w*0.30f-4), 0x0DFFFFFFu, 0.8f);
}
static void page_wave(Rect area) {
    Scroll* sc; u64 sid = page_scroll_id();
    float off = scroll_begin(sid, area, &sc);
    g_hdr.title = L"Моя волна"; g_hdr.scroll = off;
    float x, w; content_col(area, 1080, &x, &w);
    float y = area.y - off + TOP_H;
    EngState es = fes();
    bool on = wave_active() && es.track, playing = on && !es.paused;
    float density = Clamp((g.h-580.f)/120.f, 0.f, 1.f);
    float hero_h = lerpf(300.f, 386.f, density);
    float lw = w * 0.43f, rw = w * 0.59f;
    Rect art = { x + w-rw+26, y+2, rw, hero_h-8 };
    wave_surface(art, es.track && !es.paused); // the ribbons follow whatever is playing, not only the wave
    text(F_TINY, L"ЛИЧНЫЙ ПОТОК", x+4, y+lerpf(31.f, 55.f, density), lw, 18, C_LAV2);
    text(F_HUGE, L"Моя волна", x, y+lerpf(57.f, 85.f, density), lw+10, 62, C_TXT);
    text(F_BODY, S.wave_source==1 ? L"Яндекс и SoundCloud — в одной очереди." : S.wave_source==2 ? L"По вашим лайкам и похожим трекам." : L"Музыка, которая чувствует ваше настроение.", x+4, y+lerpf(121.f, 159.f, density), lw-8, 24, C_TXT2);
    static const wchar_t* sources[]={L"Яндекс",L"Микс",L"SoundCloud"};
    int selected=S.wave_source;bool was_active=wave_active();
    if(segmented(ID("wave_source"),{x,y+lerpf(158.f,204.f,density),Min(lw-4,360.f),36},sources,3,&selected)){
        S.wave_source=selected;settings_changed();if(was_active || Q.starting)wave_start();
    }
    const wchar_t* bl = Q.starting ? L"Подбираем…" : playing ? L"Пауза" : on ? L"Продолжить" : L"Слушать волну";
    if (pill_btn(ID("wavebtn"), { x+2, y+lerpf(204.f, 250.f, density), 188, 50 }, bl, playing ? I_PAUSE : I_PLAY, true, !Q.starting)) { if (on) play_pause(); else wave_start(); }
    if (Q.starting) spinner(x+218, y+lerpf(229.f, 275.f, density), 9, C_LAV2);
    if (on) {
        wchar_t sub[400]; swprintf(sub, 400, L"%s · %s", es.track->artists ? es.track->artists : L"", es.track->title ? es.track->title : L"");
        text(F_SMALL, sub, x+4, y+lerpf(260.f, 306.f, density), lw-6, 20, C_TXT2);
    }
    y += hero_h + lerpf(24.f, 36.f, density);
    // Related settings sit side by side; no second oversized play control in the illustration.
    static const wchar_t* divs[] = { L"Любимое", L"Незнакомое", L"Популярное" };
    static const wchar_t* moods[] = { L"Бодрое", L"Весёлое", L"Спокойное", L"Грустное" };
    bool changed = false;
    float gap = 32, sw = (w-gap)*0.5f;
    for (int row = 0; S.wave_source!=2 && row < 2; row++) {
        int n = row == 0 ? 3 : 4;
        int* v = row == 0 ? &S.wave_div : &S.wave_mood;
        int sel = *v - 1; float sx = x + row*(sw+gap);
        text(F_TINY, row == 0 ? L"ХАРАКТЕР" : L"НАСТРОЕНИЕ", sx+14, y, sw, 16, C_TXT3);
        if (segmented(ID(row ? "moodseg" : "divseg"), { sx, y+24, sw, 44 }, row == 0 ? divs : moods, n, &sel, true)) { *v = sel+1; changed = true; }
    }
    if(S.wave_source==2)text(F_SMALL,L"SoundCloud: лайки → похожие треки. Без лайков — по исполнителям текущей музыки.",x+4,y,w-8,42,C_TXT2);
    y += S.wave_source==2?68:110;
    if (changed) { settings_changed(); if (wave_active()) { wave_start(); toast(L"Волна перестроена под настройки", I_WAVE); } }
    // --- Mood queue by phrase ---
    {
        static TextBuf mood_tb;
        text(F_TINY, L"ОЧЕРЕДЬ ПО НАСТРОЕНИЮ", x + 14, y, w - 28, 16, C_TXT3);
        y += 24;
        float btn_w = 156.f;
        Rect mf = { x, y, w - btn_w - 12.f, 44.f };
        int mr = textfield(ID("mood_phrase"), mf, &mood_tb, L"Опишите настроение, например «ночная дорога»…", I_WAVE);
        if (pill_btn(ID("mood_go"), { mf.r() + 12.f, y + 1.f, btn_w, 42.f }, g_mood_busy ? L"Подбираем…" : L"Подобрать", I_WAVE, true, !g_mood_busy) || (mr == 2 && !g_mood_busy)) {
            ui.focus = 0;
            mood_queue_start(mood_tb.s);
        }
        y += 54.f;
        static const wchar_t* presets[] = { L"ночная дорога", L"дождь за окном", L"фокус и код", L"тренировка", L"утренний кофе" };
        float px = x;
        for (int i = 0; i < COUNT(presets); i++) {
            float pw = text_w(F_SMALL, presets[i]) + 28.f;
            if (px + pw > x + w) break;
            Rect cr = { px, y, pw, 30.f };
            u64 cid = IDi(ID("mood_chip"), i);
            int cf = ui_button(cid, cr);
            float ch = hover_t(cid, (cf & B_HOVER) != 0);
            fill_rrect(cr, 15.f, with_a(mix_col(0x1CFFFFFFu, 0x34FFFFFFu, ch), 1.f));
            stroke_rrect(cr, 15.f, with_a(0x22FFFFFFu, 1.f), 1.f);
            text(F_SMALL, presets[i], cr.x, cr.y, cr.w, cr.h, mix_col(C_TXT2, C_TXT, ch), AL_C);
            if (cf & B_CLICK) { tb_set(&mood_tb, presets[i]); mood_queue_start(presets[i]); }
            px += pw + 8.f;
        }
        y += 54.f;
    }
    if (Q.wave && Q.items.n > Q.idx+1) {
        section_title(L"Дальше в волне", x+4, y, w-8); y += 42;
        for (int i = Q.idx+1, k = 0; i < Q.items.n && k < 5; i++, k++) {
            track_row(IDp(Q.items[i], 901), { x-8, y, w+16, 58 }, Q.items[i], i, &Q.items, Q.title, TR_COVER);
            y += 60;
        }
    }
    y += CAP_H + 60;
    scroll_end(sid, area, sc, y - (area.y-off));
}

// ---------------- history ----------------
static void hist_day(long long at, wchar_t* out, int cap) {
    auto local = [](long long sec) { unsigned long long v = (unsigned long long)sec * 10000000ULL + 116444736000000000ULL; FILETIME u = { (DWORD)v, (DWORD)(v >> 32) }, l; FileTimeToLocalFileTime(&u, &l); return (long long)((((unsigned long long)l.dwHighDateTime << 32) | l.dwLowDateTime) / 864000000000ULL); };
    long long d = local(at), today = local(unix_ms() / 1000);
    if (d == today) wcopy(out, cap, L"Сегодня");
    else if (d == today - 1) wcopy(out, cap, L"Вчера");
    else {
        unsigned long long v = (unsigned long long)d * 864000000000ULL; FILETIME f = { (DWORD)v, (DWORD)(v >> 32) }; SYSTEMTIME s; FileTimeToSystemTime(&f, &s);
        swprintf(out, cap, L"%02d.%02d.%04d", s.wDay, s.wMonth, s.wYear);
    }
}
static void week_time(int sec, wchar_t* out, int cap) {
    if (sec < 3600) swprintf(out, cap, L"%d мин", sec / 60);
    else swprintf(out, cap, L"%d ч %d мин", sec / 3600, sec / 60 % 60);
}
// «Итоги недели»: hours, days and favourite artists of the last seven days
static float week_card(float x, float y, float w) {
    static Week wk; static u32 ver; static double at;
    if (ver != g_plays_ver || ui.t - at > 60) { week_compute(&wk); ver = g_plays_ver; at = ui.t; }
    if (!wk.plays) return 0;
    bool wide = w >= 720;
    float h = wide ? 288.f : 312.f + wk.ntop * 44;
    Rect r = { x, y, w, h };
    shadow(r, 28, 26, 0.34f, 10);
    fill_rrect_grad(r, 28, (C_LAVD & 0x00FFFFFFu) | 0xF0000000u, 0xF0201B33u, false);
    stroke_rrect(r, 28, 0x2CFFFFFFu, 1);
    float lx = x + 28, lw = wide ? w * 0.44f - 28 : w - 56;
    text(F_TINY, L"ИТОГИ НЕДЕЛИ", lx, y + 24, lw, 16, 0xC8FFFFFFu);
    wchar_t s[200]; week_time(wk.sec, s, 200);
    wchar_t big[64]; if (wk.est) swprintf(big, 64, L"≈ %s", s); else wcopy(big, 64, s);
    text(F_LARGE, big, lx, y + 44, lw, 46, 0xFFFFFFFFu);
    swprintf(s, 200, L"%d %s · %d %s", wk.tracks, plural_ru(wk.tracks, L"трек", L"трека", L"треков"), wk.artists, plural_ru(wk.artists, L"артист", L"артиста", L"артистов"));
    text(F_BODY, s, lx, y + 94, lw, 22, 0xD8FFFFFFu);
    // seven days
    static const wchar_t* wd[] = { L"вс", L"пн", L"вт", L"ср", L"чт", L"пт", L"сб" };
    int top = 1; for (int i = 0; i < 7; i++) top = Max(top, wk.day_sec[i]);
    float bw = Min(34.f, (lw - 6 * 8) / 7.f), base = y + 196;
    for (int i = 0; i < 7; i++) {
        float bx = lx + i * (bw + 8), bh = 4 + 60.f * wk.day_sec[i] / top;
        fill_rrect({ bx, base - bh, bw, bh }, Min(6.f, bh * 0.5f), wk.day_sec[i] == top ? 0xF4FFFFFFu : 0x52FFFFFFu);
        text(F_TINY, wd[wk.day_wday[i]], bx - 4, base + 6, bw + 8, 16, 0xA8FFFFFFu, AL_C);
    }
    if (wk.song[0]) {
        text(F_TINY, L"ТРЕК НЕДЕЛИ", lx, y + 224, lw, 14, 0xA8FFFFFFu);
        swprintf(s, 200, L"%s · %d %s", wk.song, wk.song_count, plural_ru(wk.song_count, L"раз", L"раза", L"раз"));
        text(F_SMALLB, s, lx, y + 242, lw, 18, 0xFFFFFFFFu);
    }
    float rx = wide ? x + w * 0.44f + 28 : lx, rw = wide ? x + w - 28 - rx : lw, ry = wide ? y + 24 : y + 276;
    text(F_TINY, L"ЛЮБИМЫЕ АРТИСТЫ", rx, ry, rw, 16, 0xC8FFFFFFu); ry += 28;
    for (int i = 0; i < wk.ntop; i++) {
        WeekTop& a = wk.top[i];
        wchar_t num[8]; swprintf(num, 8, L"%d", i + 1);
        text(F_H3, num, rx, ry, 22, 24, 0x90FFFFFFu);
        text(F_BODYB, a.name, rx + 28, ry - 1, rw - 28 - 110, 20, 0xFFFFFFFFu);
        week_time(a.sec, s, 200);
        text(F_SMALL, s, rx + rw - 110, ry - 1, 110, 20, 0xC0FFFFFFu, AL_R);
        float frac = wk.top[0].sec > 0 ? (float)a.sec / wk.top[0].sec : 0;
        fill_rrect({ rx + 28, ry + 26, rw - 28, 4 }, 2, 0x26FFFFFFu);
        fill_rrect({ rx + 28, ry + 26, Max(4.f, (rw - 28) * frac), 4 }, 2, 0xE8FFFFFFu);
        ry += 44;
    }
    if (wk.est) { text(F_SMALL, L"≈ часть недели восстановлена по старой истории: время там посчитано приблизительно", x + 4, y + h + 6, w - 8, 20, C_TXT3); h += 28; }
    return h;
}
static void page_history(Rect area) {
    Scroll* sc; u64 sid = page_scroll_id();
    float off = scroll_begin(sid, area, &sc);
    g_hdr.title = L"История"; g_hdr.scroll = off;
    float x, w; content_col(area, 1120, &x, &w);
    float y = area.y - off + TOP_H;
    large_title(L"История", x, y, w - 180);
    static double arm; bool armed = arm > 0 && ui.t - arm < 3;
    if (armed) ui_wake_in(3 - (ui.t - arm));
    if (g_hist.n && pill_btn(ID("hist_clear"), { x + w - 160, y + 4, 160, 40 }, armed ? L"Точно?" : L"Очистить", I_TRASH)) {
        if (armed) { history_clear(); plays_clear(); arm = 0; } else arm = ui.t;
    }
    y += 66;
    if (!g_hist.n) { empty_state({ x, y + 30, w, 200 }, I_CLOCK, L"Пока ничего", L"Здесь появятся треки, которые вы послушали хотя бы 20 секунд"); y += 260; }
    else {
        static Vec<Track*> list; list.clear();
        for (int i = 0; i < g_hist.n; i++) {
            Track* t = g_hist[i].t; list.push(t);
            // refresh what was saved (loudness, all artists) once the account is available
            if (!g_dry && t->restored && !g_session_offline && !InterlockedExchange(&t->req, 1)) g_need.push(t);
        }
        { float ch = week_card(x, y + 4, w); if (ch > 0) y += ch + 20; }
        wchar_t prev[32] = L"";
        for (int i = 0; i < g_hist.n; i++) {
            wchar_t day[32]; hist_day(g_hist[i].at, day, 32);
            if (wcscmp(day, prev)) { wcopy(prev, 32, day); section_title(day, x, y + 8, w); y += 48; }
            Rect rr = { x - 10, y, w + 20, 58 };
            if (rr.b() >= area.y && rr.y <= area.b()) track_row(IDp(list[i], 39), rr, list[i], i, &list, L"История", TR_COVER | TR_ALBUM);
            y += 60;
        }
    }
    y += CAP_H + 80;
    scroll_end(sid, area, sc, y - (area.y - off));
}

// download folder helpers (downloads_ui.h)
static void download_choose_folder(); static void download_set_folder(const wchar_t* p); static void download_move_ask();
static void path_short(const wchar_t* p, wchar_t* out, int cap, int keep);
// ---------------- search ----------------
static char g_search_sent2[2][512]; static bool g_sc_more;
// SoundCloud route status under the search field: shield + what the bypass is doing right now
static float sc_status_line(float x, float y, float w, bool in_settings) {
    LONG st = g_bp_state; wchar_t msg[220]; u32 col = C_TXT2; bool busy = st == BPS_PROBING, fail = st == BPS_FAIL;
    if (busy) {
        int k = (int)g_bp_step, n = (int)g_bp_steps;
        if (g_bp_upstream[0]) wcopy(msg, COUNT(msg), L"Проверяем подключение через ваш прокси…");
        else if (n > 1 && k > 1) swprintf(msg, COUNT(msg), L"Подбираем способ обхода блокировки · %d из %d…", k, n);
        else wcopy(msg, COUNT(msg), L"Обход блокировок включён · проверяем доступ к SoundCloud…");
        ui_wake_in(1.0 / 20);
    } else if (st == BPS_OK || fail) { bp_get_status(msg, COUNT(msg)); if (fail) col = C_ERR; else col = C_LAV2; }
    else wcopy(msg, COUNT(msg), S.sc_mode == 1 ? L"Обход блокировок выключен в настройках" : g_bp_upstream[0] ? L"SoundCloud через ваш прокси" : L"Обход блокировок включён — без VPN");
    float h = 34;
    if (busy) spinner(x + 13, y + h * 0.5f, 7, C_LAV2); else icon(fail ? I_X : I_SHIELD, x + 13, y + h * 0.5f, 17, fail ? C_ERR : C_LAV2);
    float bw = 0;
    if (fail || (st == BPS_OK && !in_settings)) {
        bw = fail ? 128 : 0;
        if (fail && pill_btn(ID("sc_retry") ^ (in_settings ? 7 : 0), { x + w - 124, y, 124, h }, L"Повторить", I_REFRESH)) scnet_probe(true);
        if (fail && !in_settings) { bw += 132; if (pill_btn(ID("sc_settings"), { x + w - 124 - 132, y, 124, h }, L"Настройки", I_SLIDERS)) nav_go(P_SETTINGS, "", "", 0, true); }
    }
    text(F_SMALL, msg, x + 32, y, w - 36 - bw, h, col);
    return h;
}
static void page_search(Rect area) {
    Scroll* sc; u64 sid = page_scroll_id();
    float off = scroll_begin(sid, area, &sc);
    g_hdr.title = L"Поиск"; g_hdr.scroll = off;
    float x, w; content_col(area, 1120, &x, &w);
    float y = area.y - off + TOP_H;
    large_title(L"Поиск", x, y, w); y += 58;
    int src = Clamp(S.search_src, 0, 1);
    static const wchar_t* srcl[] = { L"Яндекс Музыка", L"SoundCloud" };
    float segw = 300; bool inline_seg = w >= 660 + 18 + segw;
    Rect fr = { x, y, inline_seg ? Min(w - segw - 18, 660.f) : Min(w, 660.f), 52 };
    int r = textfield(ID("searchfield"), fr, &g_search, src ? L"Треки, авторы и плейлисты SoundCloud" : L"Треки, альбомы, исполнители", I_SEARCH);
    if (r) g_search_due = ui.t + (r == 2 ? 0 : 0.33);
    Rect segr = inline_seg ? Rect{ fr.r() + 18, y + 5, segw, 42 } : Rect{ x, y + 64, Min(w, segw), 42 };
    if (segmented(ID("search_src"), segr, srcl, 2, &src)) {
        S.search_src = src; g_settings_dirty = true; g_search_due = ui.t; g_sc_more = false; ui.focus = ID("searchfield");
        if (src == 1 && S.sc_mode == 0) { scnet_ensure(); scnet_probe(false); toast(L"SoundCloud: обход блокировок включён", I_SHIELD); }
        else if (src == 1) scnet_ensure();
    }
    if (src == 1 && g_bp_state == BPS_IDLE) scnet_probe(false);
    y += inline_seg ? 66 : 120;
    if (src == 1) { y += sc_status_line(x + 2, y - 4, Min(w, 860.f), false) + 12; }
    else y += 8;
    char* q = utf8_dup_w(g_search.s);
    char* qs = q; while (*qs == ' ') qs++;
    const char* lkey = src ? "scsearch" : "search"; int ljk = src ? LJ_SC_SEARCH : LJ_SEARCH;
    if (g_search_due > 0) { if (ui.t >= g_search_due) { g_search_due = 0; if (strcmp(qs, g_search_sent2[src]) && qs[0]) { scopy(g_search_sent2[src], 512, qs); g_sc_more = false; list_load(lkey, ljk, "", "", qs, true); } } else ui_wake_in(g_search_due - ui.t); }
    List* l = list_get(lkey);
    if (!qs[0]) {
        if (src == 1 && g_sc_favs.n) {
            section_title(L"Мне нравится · SoundCloud", x, y, w); y += 40;
            for (int i = 0; i < g_sc_favs.n; i++) {
                Track* t = g_sc_favs[i]; Rect rr = { x - 10, y, w + 20, 58 };
                if (rr.b() >= area.y && rr.y <= area.b()) track_row(IDp(t, 35), rr, t, i, &g_sc_favs, L"Мне нравится · SoundCloud", TR_COVER);
                y += 60;
            }
            y += 20;
        } else if (src == 1) {
            empty_state({ x, y + 40, w, 200 }, I_CLOUD, L"Ищите на SoundCloud", L"Треки, авторы и плейлисты — без рекламы и без VPN. Сердечко сохраняет трек в «Мне нравится».");
            y += 260;
        } else {
            empty_state({ x, y + 40, w, 200 }, I_SEARCH, L"Что послушаем?", L"Введите название трека, альбома или имя исполнителя");
            y += 260;
        }
    } else if (l->state == LS_ERR) {
        if (error_state({ x, y + 20, w, 220 }, l->err)) { if (src == 1 && scnet_failed_now()) scnet_probe(true); list_load(lkey, ljk, "", "", qs, true); }
        y += 260;
    } else if ((l->state == LS_LOADING || l->state == LS_IDLE) && !l->tracks.n && !l->albums.n && !l->artists.n) {
        for (int i = 0; i < 6; i++) { skeleton({ x + 10, y + 8 + i * 60, 42, 42 }, 9); skeleton({ x + 66, y + 16 + i * 60, 220, 11 }, 5); skeleton({ x + 66, y + 34 + i * 60, 140, 9 }, 4); }
        y += 380;
    } else if (l->state == LS_OK && !l->tracks.n && !l->albums.n && !l->artists.n && !l->pls.n) {
        empty_state({ x, y + 40, w, 200 }, I_SEARCH, L"Ничего не нашлось", src ? L"На SoundCloud по этому запросу пусто — попробуйте иначе" : L"Попробуйте изменить запрос");
        y += 260;
    } else {
        push_alpha(l->state == LS_LOADING ? 0.6f : 1.f);
        if (l->tracks.n) {
            section_title(L"Треки", x, y, w); y += 40;
            int lim = src ? (g_sc_more ? l->tracks.n : 10) : 8;
            for (int i = 0; i < l->tracks.n && i < lim; i++) {
                Rect rr = { x - 10, y, w + 20, 58 };
                if (rr.b() >= area.y && rr.y <= area.b()) track_row(IDp(l->tracks[i], 31), rr, l->tracks[i], i, &l->tracks, L"Поиск", TR_COVER | TR_ALBUM);
                y += 60;
            }
            if (src && l->tracks.n > 10) {
                wchar_t ml[64]; if (g_sc_more) wcopy(ml, 64, L"Свернуть"); else swprintf(ml, 64, L"Ещё %d %s", l->tracks.n - 10, plural_ru(l->tracks.n - 10, L"трек", L"трека", L"треков"));
                y += 6; if (pill_btn(ID("sc_more"), { x, y, 170, 40 }, ml, g_sc_more ? -1 : I_DOWN)) g_sc_more = !g_sc_more; y += 44;
            }
            y += 24;
        }
        if (l->artists.n) {
            section_title(src ? L"Авторы" : L"Исполнители", x, y, w); y += 44;
            float cw; int n = grid_cols(w, 130, 20, &cw); n = Min(n, l->artists.n);
            for (int i = 0; i < n; i++) {
                Artist* a = l->artists[i];
                int rr = card(IDp(a, 32), { x + i * (cw + 20), y, cw, cw + (src ? 50.f : 30.f) }, a->cover ? img_req(a->cover, cw) : 0, a->name, src ? a->genre : 0, true);
                if (rr) nav_go(P_ARTIST, a->id, "", a);
            }
            y += cw + (src ? 70 : 50);
        }
        if (l->albums.n) {
            section_title(L"Альбомы", x, y, w); y += 44;
            float cw; int n = grid_cols(w, 160, 20, &cw);
            int cnt = Min(l->albums.n, n * 2);
            for (int i = 0; i < cnt; i++) {
                Album* a = l->albums[i];
                float cxx = x + (i % n) * (cw + 20), cyy = y + (i / n) * (cw + 68);
                int rr = card(IDp(a, 33), { cxx, cyy, cw, cw + 52 }, a->cover ? img_req(a->cover, cw) : 0, a->title, a->artists);
                if (rr == 1) nav_go(P_ALBUM, a->id, "", a);
                else if (rr == 2) nav_go_play(P_ALBUM, a->id, "", a);
            }
            y += ((cnt + n - 1) / n) * (cw + 68) + 10;
        }
        if (l->pls.n) {
            section_title(L"Плейлисты", x, y, w); y += 44;
            float cw; int n = grid_cols(w, 160, 20, &cw);
            int cnt = src ? Min(l->pls.n, n * 2) : Min(n, l->pls.n);
            for (int i = 0; i < cnt; i++) {
                Playlist* p = l->pls[i];
                float cxx = x + (i % n) * (cw + 20), cyy = y + (i / n) * (cw + 72);
                int rr = card(IDp(p, 34), { cxx, cyy, cw, cw + 52 }, p->cover ? img_req(p->cover, cw) : 0, p->title, p->owner);
                if (rr == 1) nav_go(P_PLAYLIST, p->uid, p->kind, p);
                else if (rr == 2) nav_go_play(P_PLAYLIST, p->uid, p->kind, p);
            }
            y += ((cnt + n - 1) / n) * (cw + 72);
        }
        pop_alpha();
    }
    free(q);
    y += 110;
    scroll_end(sid, area, sc, y - (area.y - off));
}

// ---------------- track list pages ----------------
static void tracks_block(Rect area, float* y, float x, float w, List* l, const wchar_t* src, int flags, float off) {
    float rh = 60;
    float base = *y;
    int n = l->tracks.n;
    int first = Max(0, (int)((area.y - base) / rh) - 2), last = Min(n, (int)((area.b() - base) / rh) + 2);
    for (int i = first; i < last; i++) {
        Track* t = l->tracks[i];
        track_row(IDp(t, (u64)(uintptr_t)l), { x - 10, base + i * rh, w + 20, rh - 2 }, t, i, &l->tracks, src, flags);
    }
    // prefetch details a screen ahead
    for (int i = last; i < Min(n, last + 30); i++) need_details(l->tracks[i]);
    *y = base + n * rh;
    (void)off;
}
static void list_buttons(float x, float y, List* l, const wchar_t* src, u64 id) {
    if (pill_btn(IDi(id, 1), { x, y, 144, 44 }, L"Слушать", I_PLAY, true, l->tracks.n > 0)) q_set(&l->tracks, 0, src, false);
    if (pill_btn(IDi(id, 2), { x + 156, y, 164, 44 }, L"Перемешать", I_SHUFFLE, false, l->tracks.n > 0)) q_set(&l->tracks, 0, src, true);
}
// ---- search inside «Мне нравится» ----
static TextBuf g_likes_q;
static wchar_t g_lq_w[8][64]; static int g_lq_n;
static wchar_t lq_low(wchar_t c) {
    if (c >= L'A' && c <= L'Z') return (wchar_t)(c + 32);
    if (c >= 0x410 && c <= 0x42F) return (wchar_t)(c + 32);
    if (c == 0x401 || c == 0x451) return 0x435; // ё → е
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return (wchar_t)(c + 32);
    return c;
}
static void lq_prepare() {
    g_lq_n = 0; const wchar_t* s = g_likes_q.s;
    while (*s && g_lq_n < 8) {
        while (*s == L' ' || *s == L',') s++;
        int k = 0; while (*s && *s != L' ' && *s != L',') { if (k < 63) g_lq_w[g_lq_n][k++] = lq_low(*s); s++; }
        if (k) { g_lq_w[g_lq_n][k] = 0; g_lq_n++; }
    }
}
static bool lq_in(const wchar_t* hay, const wchar_t* w) {
    if (!hay) return false;
    for (const wchar_t* p = hay; *p; p++) { int k = 0; while (w[k] && p[k] && lq_low(p[k]) == w[k]) k++; if (!w[k]) return true; }
    return false;
}
static bool lq_match(Track* t) {
    for (int i = 0; i < g_lq_n; i++) { const wchar_t* w = g_lq_w[i]; if (!lq_in(t->title, w) && !lq_in(t->artists, w) && !lq_in(t->album, w) && !lq_in(t->version, w)) return false; }
    return true;
}
// rows that match the query; a row plays the whole list from its own position,
// so after the found track playback simply continues with the next liked one
static void likes_filtered(Rect area, float* py, float x, float w, Vec<Track*>* list, const wchar_t* src, int flags, int salt) {
    float y = *py; int shown = 0, pending = 0;
    for (int i = 0; i < list->n; i++) {
        Track* t = (*list)[i];
        if (!t->full) { need_details(t); pending++; continue; }
        if (!lq_match(t)) continue;
        Rect rr = { x - 10, y, w + 20, 58 };
        if (rr.b() >= area.y && rr.y <= area.b()) track_row(IDp(t, salt), rr, t, i, list, src, flags);
        y += 60; shown++;
    }
    if (!shown) {
        if (pending) { for (int i = 0; i < 4; i++) { skeleton({ x, y + 8 + i * 60, 42, 42 }, 9); skeleton({ x + 56, y + 16 + i * 60, 220, 11 }, 5); skeleton({ x + 56, y + 34 + i * 60, 140, 9 }, 4); } y += 260; }
        else { empty_state({ x, y + 20, w, 200 }, I_SEARCH, L"Ничего не нашлось", L"Попробуйте другое название, исполнителя или альбом"); y += 240; }
    }
    *py = y;
}
static int g_likes_src;   // 0: Яндекс Музыка, 1: SoundCloud favourites (the switch shows once there are any)
static void page_likes(Rect area) {
    Scroll* sc; u64 sid = page_scroll_id();
    float off = scroll_begin(sid, area, &sc);
    g_hdr.title = L"Мне нравится"; g_hdr.scroll = off;
    float x, w; content_col(area, 1120, &x, &w);
    float y = area.y - off + TOP_H;
    List* l = list_load("likes", LJ_LIKES);
    bool has_sc = g_sc_favs.n > 0; if (!has_sc) g_likes_src = 0;
    bool scl = g_likes_src == 1;
    // hero
    Rect hero = { x, y, 150, 150 };
    shadow(hero, 24, 24, 0.42f, 9);
    fill_rrect_grad(hero, 24, C_LAV2, 0xFF7E6AD8u, true);
    fill_rrect_grad({ hero.x, hero.y, hero.w, hero.h * 0.6f }, 24, 0x40FFFFFFu, 0x00FFFFFFu, true);
    GlassStyle sheen=glass_style(GS_CLEAR); sheen.tint=0x30FFFFFFu; sheen.bevel=18; sheen.zoom=1.03f; sheen.shadow=0; glass_rrect(hero,24,sheen);
    icon(I_HEART, hero.cx(), hero.cy(), 62, 0xFF1E1A2Eu, true);
    float tx = hero.r() + 26;
    text(F_TINY, L"ПЛЕЙЛИСТ", tx, y + 18, 200, 16, C_TXT3);
    text(F_LARGE, L"Мне нравится", tx, y + 34, w - 180, 46, C_TXT);
    wchar_t sub[64] = L"";
    if (scl) swprintf(sub, 64, L"%d %s · SoundCloud", g_sc_favs.n, plural_ru(g_sc_favs.n, L"трек", L"трека", L"треков"));
    else if (l->state == LS_OK) swprintf(sub, 64, L"%d %s", l->tracks.n, plural_ru(l->tracks.n, L"трек", L"трека", L"треков"));
    text(F_SMALL, sub, tx, y + 80, 300, 18, C_TXT2);
    if (scl) {
        if (pill_btn(ID("scfav_play"), { tx, y + 108, 144, 44 }, L"Слушать", I_PLAY, true)) q_set(&g_sc_favs, 0, L"Мне нравится · SoundCloud", false);
        if (pill_btn(ID("scfav_shuf"), { tx + 156, y + 108, 164, 44 }, L"Перемешать", I_SHUFFLE)) q_set(&g_sc_favs, 0, L"Мне нравится · SoundCloud", true);
    } else list_buttons(tx, y + 108, l, L"Мне нравится", ID("likesbtn"));
    y += 180;
    if (has_sc) {
        static const wchar_t* srcl[] = { L"Яндекс Музыка", L"SoundCloud" };
        int s = g_likes_src; if (segmented(ID("likes_src"), { x, y, Min(w, 300.f), 42 }, srcl, 2, &s)) { g_likes_src = s; sc->target = sc->pos = 0; }
        y += 62;
    }
    {   // search inside the list
        Rect fr = { x, y, Min(w - 52, 520.f), 46 };
        textfield(ID("likes_q"), fr, &g_likes_q, L"Поиск в «Мне нравится»", I_SEARCH);
        if (g_likes_q.len && icon_btn(ID("likes_qx"), { fr.r() + 8, fr.y + 5, 36, 36 }, I_X, C_TXT2, 16)) tb_set(&g_likes_q, L"");
        y += 64;
    }
    lq_prepare(); bool filt = g_lq_n > 0;
    if (scl && filt) likes_filtered(area, &y, x, w, &g_sc_favs, L"Мне нравится · SoundCloud", TR_COVER, 36);
    else if (scl) {
        for (int i = 0; i < g_sc_favs.n; i++) {
            Track* t = g_sc_favs[i]; Rect rr = { x - 10, y, w + 20, 58 };
            if (rr.b() >= area.y && rr.y <= area.b()) track_row(IDp(t, 36), rr, t, i, &g_sc_favs, L"Мне нравится · SoundCloud", TR_COVER);
            y += 60;
        }
    } else if (l->state == LS_ERR) { if (error_state({ x, y, w, 220 }, l->err)) list_load("likes", LJ_LIKES, "", "", 0, true); y += 240; }
    else if (l->state == LS_LOADING && !l->tracks.n) { for (int i = 0; i < 8; i++) { skeleton({ x, y + 8 + i * 60, 42, 42 }, 9); skeleton({ x + 56, y + 16 + i * 60, 220, 11 }, 5); skeleton({ x + 56, y + 34 + i * 60, 140, 9 }, 4); } y += 500; }
    else if (l->state == LS_OK && !l->tracks.n) { empty_state({ x, y + 20, w, 200 }, I_HEART, L"Здесь пока пусто", L"Отмечайте треки сердечком — они появятся здесь"); y += 240; }
    else if (filt) likes_filtered(area, &y, x, w, &l->tracks, L"Мне нравится", TR_COVER | TR_ALBUM, 37);
    else tracks_block(area, &y, x, w, l, L"Мне нравится", TR_COVER | TR_ALBUM, off);
    y += 120;
    scroll_end(sid, area, sc, y - (area.y - off));
}
static void page_playlists(Rect area) {
    Scroll* sc; u64 sid = page_scroll_id();
    float off = scroll_begin(sid, area, &sc);
    g_hdr.title = L"Плейлисты"; g_hdr.scroll = off;
    float x, w; content_col(area, 1120, &x, &w);
    float y = area.y - off + TOP_H;
    large_title(L"Плейлисты", x, y, w);
    {   // SoundCloud import: always at hand next to the title
        bool wide = w >= 640; float bw = wide ? 238.f : 150.f, bw2 = wide ? 228.f : 150.f;
        if (pill_btn(ID("sci_top"), { x + w - bw, y + 2, bw, 42 }, wide ? L"Импорт из SoundCloud" : L"SoundCloud", I_CLOUD)) sci_open();
        if (pill_btn(ID("xi_top"), { x + w - bw - 10 - bw2, y + 2, bw2, 42 }, wide ? L"Из других сервисов" : L"Сервисы", I_LIB)) xi_open();
    }
    y += 64;
    List* l = list_load("playlists", LJ_PLAYLISTS);
    List* lk = list_get("likes");
    float cw; int n = grid_cols(w, 170, 22, &cw);
    if (l->state == LS_ERR) { if (error_state({ x, y, w, 220 }, l->err)) list_load("playlists", LJ_PLAYLISTS, "", "", 0, true); y += 240; }
    else {
        int total = 1 + l->pls.n;
        if (l->state == LS_LOADING && !l->pls.n) total = 1 + n * 2 - 1;
        for (int i = 0; i < total; i++) {
            float cx2 = x + (i % n) * (cw + 22), cy2 = y + (i / n) * (cw + 72);
            Rect r = { cx2, cy2, cw, cw + 54 };
            if (r.b() < area.y || r.y > area.b()) continue;
            if (i == 0) {
                wchar_t sub[64]; swprintf(sub, 64, L"%d %s", lk->tracks.n, plural_ru(lk->tracks.n, L"трек", L"трека", L"треков"));
                int rr = card(ID("likescard"), r, 0, L"Мне нравится", sub, false, C_LAV);
                if (rr == 1) nav_go(P_LIKES, "", "", 0, false);
                else if (rr == 2 && lk->tracks.n) q_set(&lk->tracks, 0, L"Мне нравится", false);
                continue;
            }
            if (i - 1 >= l->pls.n) { skeleton({ r.x, r.y, cw, cw }, 16); skeleton({ r.x, r.y + cw + 12, cw * 0.6f, 11 }, 5); continue; }
            Playlist* p = l->pls[i - 1];
            wchar_t sub[64]; swprintf(sub, 64, L"%d %s", p->count, plural_ru(p->count, L"трек", L"трека", L"треков"));
            int rr = card(IDp(p, 41), r, p->cover ? img_req(p->cover, cw) : 0, p->title, sub);
            if (rr == 1) nav_go(P_PLAYLIST, p->uid, p->kind, p);
            else if (rr == 2) nav_go_play(P_PLAYLIST, p->uid, p->kind, p);
        }
        y += ((total + n - 1) / n) * (cw + 72);
    }
    y = sci_library(area, x, y, w);
    y += 110;
    scroll_end(sid, area, sc, y - (area.y - off));
}
// playlist / album / artist detail
static void page_detail(Rect area) {
    Scroll* sc; u64 sid = page_scroll_id();
    float off = scroll_begin(sid, area, &sc);
    Nav* nv = nav_cur();
    float x, w; content_col(area, 1120, &x, &w);
    float y = area.y - off + TOP_H;
    char key[96]; List* l; List* lt = 0;   // lt: SoundCloud author tab with its own track list
    const wchar_t* kind = L""; const wchar_t* title = L""; wchar_t sub[300] = L""; char* cover = 0; bool round = false;
    bool scp = nv->page == P_PLAYLIST && !strcmp(nv->a, "sc"), sca = nv->page == P_ARTIST && !strncmp(nv->a, "sc:", 3);
    bool scs = nv->page == P_PLAYLIST && !strcmp(nv->a, "scs"); ScSaved* sv = scs ? scs_find(nv->b) : 0;   // saved SoundCloud copy
    static char sc_tab_key[96]; static int sc_tab;
    if (scs) {
        snprintf(key, sizeof key, "scs:%s", nv->b); l = list_get(key);
        if (!sv) { l->tracks.n = 0; l->state = LS_OK; l->gen = 0; }
        else if (l->gen != sv->rev || l->state != LS_OK) {
            l->tracks.n = 0; for (int i = 0; i < sv->tracks.n; i++) l->tracks.push(sv->tracks[i]);
            l->gen = sv->rev; l->state = LS_OK; l->t_ok = now_sec();
        }
        kind = sv && sv->likes ? L"Лайки SoundCloud" : sv && sc_is_album(sv->set_type) ? L"Альбом SoundCloud" : L"Плейлист SoundCloud";
        if (sv) {
            Playlist* p = sv->pl; title = p->title; cover = sv->likes ? 0 : p->cover;
            wchar_t ago[80]; sci_ago(sv->updated, ago, 80); int n = sv->tracks.n;
            if (sv->likes) swprintf(sub, 300, L"%d %s · %s", n, plural_ru(n, L"трек", L"трека", L"треков"), ago);
            else swprintf(sub, 300, L"%s · %d %s · %s", p->owner ? p->owner : L"", n, plural_ru(n, L"трек", L"трека", L"треков"), ago);
            if (!sv->auto_tried && !g_dry && !g_sci_job && unix_now() - sv->updated > 12 * 3600) sci_refresh(sv, true);   // quietly, once per session
        } else title = L"Плейлист удалён";
    } else if (scp) {
        snprintf(key, sizeof key, "pl:sc:%s", nv->b); l = list_load(key, LJ_SC_PLAYLIST, nv->a, nv->b);
        Playlist* p = (Playlist*)nv->ptr; if (!p) p = l->pl; kind = (p && p->album) || (l->pl && l->pl->album) ? L"Альбом SoundCloud" : L"Плейлист SoundCloud";
        if (p) { title = p->title; cover = p->cover; int n = p->count ? p->count : l->tracks.n; swprintf(sub, 300, L"%s · %d %s", p->owner ? p->owner : L"", n, plural_ru(n, L"трек", L"трека", L"треков")); }
    } else if (sca) {
        snprintf(key, sizeof key, "ar:%s", nv->a); l = list_load(key, LJ_SC_USER, nv->a);
        if (strcmp(sc_tab_key, key)) { scopy(sc_tab_key, sizeof sc_tab_key, key); sc_tab = 0; }
        if (sc_tab > 0) { char k2[112]; snprintf(k2, sizeof k2, "%s:%d", key, sc_tab); lt = list_load(k2, LJ_SC_USERLIST, nv->a, sc_tab == 1 ? "0" : "1"); }
        Artist* a = l->artist ? l->artist : (Artist*)nv->ptr; kind = L"Автор SoundCloud"; round = true;
        if (a) { title = a->name; cover = a->cover; if (a->genre) wcopy(sub, 300, a->genre); }
    } else if (nv->page == P_PLAYLIST) {
        snprintf(key, sizeof key, "pl:%s:%s", nv->a, nv->b); l = list_load(key, LJ_PLAYLIST, nv->a, nv->b);
        Playlist* p = (Playlist*)nv->ptr; kind = L"ПЛЕЙЛИСТ";
        if (p) { title = p->title; cover = p->cover; swprintf(sub, 300, L"%s · %d %s", p->owner ? p->owner : L"", p->count ? p->count : l->tracks.n, plural_ru(p->count ? p->count : l->tracks.n, L"трек", L"трека", L"треков")); }
    } else if (nv->page == P_ALBUM) {
        snprintf(key, sizeof key, "al:%s", nv->a); l = list_load(key, LJ_ALBUM, nv->a);
        Album* a = l->album ? l->album : (Album*)nv->ptr;
        if (a) {
            kind = a->type ? a->type : L"Альбом"; title = a->title; cover = a->cover;
            int n = l->tracks.n ? l->tracks.n : a->count;
            if (a->year) swprintf(sub, 300, L"%s · %d · %d %s", a->artists ? a->artists : L"", a->year, n, plural_ru(n, L"трек", L"трека", L"треков"));
            else swprintf(sub, 300, L"%s · %d %s", a->artists ? a->artists : L"", n, plural_ru(n, L"трек", L"трека", L"треков"));
        }
    } else {
        snprintf(key, sizeof key, "ar:%s", nv->a); l = list_load(key, LJ_ARTIST, nv->a);
        Artist* a = l->artist ? l->artist : (Artist*)nv->ptr; kind = L"ИСПОЛНИТЕЛЬ"; round = true;
        if (a) { title = a->name; cover = a->cover; if (a->genre) wcopy(sub, 300, a->genre); }
    }
    g_hdr.title = title; g_hdr.scroll = off;
    if (nv->autoplay && l->state == LS_OK) { nv->autoplay = false; if (l->tracks.n) q_set(&l->tracks, 0, title, false); }
    List* lb = lt ? lt : l;   // list behind the play buttons and the track rows
    float hs = Min(184.f, w * 0.3f);
    Rect cr = { x, y, hs, hs };
    if (!round) shadow(cr, 22, 28, 0.5f, 12);
    if (cover) draw_img(img_req(cover, hs), cr, round ? -1.f : 22.f);
    else if (sv && sv->likes) sci_badge(cr, 22, I_HEART, hs * 0.3f, true);
    else { if (round) fill_circle(cr.cx(), cr.cy(), hs * 0.5f, 0xFF34343Du); else fill_rrect(cr, 20, 0xFF34343Du); icon(round ? I_USER : I_MUSIC, cr.cx(), cr.cy(), hs * 0.3f, C_TXT3); }
    if (!round) stroke_rrect(cr, 22, 0x18FFFFFFu, 1);
    float tx = cr.r() + 28, tw = w - hs - 28;
    float ty = y + hs * 0.5f - 66;
    wchar_t kup[64]; wcopy(kup, 64, kind); CharUpperW(kup);
    text(F_TINY, kup, tx, ty, tw, 16, C_TXT3);
    if (title && title[0]) text(F_TITLE, title, tx, ty + 18, tw, 40, C_TXT); else skeleton({ tx, ty + 26, 240, 22 }, 8);
    text(F_SMALL, sub, tx, ty + 60, tw, 18, C_TXT2);
    list_buttons(tx, ty + 88, lb, title, IDp(l, 5));
    if (scs) {   // saved copy: refresh from SoundCloud, open there, remove from the library
        float bx = tx + 332;
        if (sv) {
            if (sci_job_has(sv->id)) { Rect br = { bx, ty + 88, 44, 44 }; glass_rrect(br, 22, glass_style(GS_BUTTON)); spinner(br.cx(), br.cy(), 9, C_LAV2); }
            else if (gbtn(IDp(l, 81), { bx, ty + 88, 44, 44 }, I_REFRESH, C_TXT, 18)) sci_refresh(sv, false);
            bx += 54;
            if (sv->pl->url) {
                if (gbtn(IDp(l, 82), { bx, ty + 88, 44, 44 }, I_EXT, C_TXT, 18)) { wchar_t* w = wdup_utf8(sv->pl->url); ShellExecuteW(g_hwnd, L"open", w, 0, 0, SW_SHOWNORMAL); free(w); }
                bx += 54;
            }
            static char del_id[40]; static double del_t;
            bool armed = !strcmp(del_id, sv->id) && ui.t - del_t < 4.0;
            if (armed) {
                ui_wake_in(4.0 - (ui.t - del_t) + 0.02);
                if (pill_btn(IDp(l, 83), { bx, ty + 88, 136, 44 }, L"Удалить?", I_TRASH)) {
                    del_id[0] = 0; g_scs_del = sv; toast(L"Удалено из медиатеки", I_TRASH);
                    if (g_nnav > 1) nav_back(); else nav_go(P_PLAYLISTS, "", "", 0, true);
                }
            } else if (gbtn(IDp(l, 83), { bx, ty + 88, 44, 44 }, I_TRASH, C_TXT2, 18)) { scopy(del_id, sizeof del_id, sv->id); del_t = ui.t; }
        }
    }
    else if (scp || sca) {   // SoundCloud: save into the library / import the profile, open the page in the browser
        const char* url = 0;
        if (sca) { Artist* a = l->artist ? l->artist : (Artist*)nv->ptr; if (a && a->url) url = a->url;
            for (int i = 0; i < l->tracks.n && !url; i++) { Track* t = l->tracks[i]; if (t->sc && t->sc->user_url && t->sc->user_url[0] && !strcmp(t->artist_id, nv->a)) url = t->sc->user_url; } }
        else { Playlist* p = l->pl ? l->pl : (Playlist*)nv->ptr; url = p ? p->url : 0; }
        float bx = tx + 332;
        if (scp) {
            ScSaved* have = scs_find(nv->b);
            if (have) { if (pill_btn(IDp(l, 84), { bx, ty + 88, 156, 44 }, L"Сохранён", I_CHECK)) nav_go(P_PLAYLIST, "scs", have->id, have->pl); }
            else {
                bool busy = sci_job_has(nv->b); Playlist* p = l->pl ? l->pl : (Playlist*)nv->ptr;
                if (pill_btn(IDp(l, 84), { bx, ty + 88, 156, 44 }, busy ? L"Сохраняем…" : L"Сохранить", I_PLUS, false, !busy && l->state == LS_OK && l->tracks.n > 0)) sci_save_playlist(nv->b, p, l->tracks.n);
            }
            bx += 166;
        } else if (url) { if (pill_btn(IDp(l, 84), { bx, ty + 88, 136, 44 }, L"Импорт", I_PLUS)) sci_open(url); bx += 146; }
        if (url && gbtn(IDp(l, 78), { bx, ty + 88, 44, 44 }, I_EXT, C_TXT, 18)) { wchar_t* w = wdup_utf8(url); ShellExecuteW(g_hwnd, L"open", w, 0, 0, SW_SHOWNORMAL); free(w); }
    }
    else if(nv->page==P_ALBUM || nv->page==P_PLAYLIST) {
        int done=0; for(int i=0;i<l->tracks.n;i++) if(download_ready(l->tracks[i])) done++;
        bool complete=l->tracks.n>0 && done==l->tracks.n;
        if(pill_btn(IDp(l,77),{tx+332,ty+88,176,44},complete?L"Скачано":nv->page==P_ALBUM?L"Скачать альбом":L"Скачать всё",complete?I_CHECK:I_DOWNLOAD,false,l->state==LS_OK&&l->tracks.n>0)) {
            if(complete) nav_go(P_DOWNLOADS,"","",0,true); else download_request_many(l->tracks);
        }
    }
    if (nv->page == P_ARTIST && !sca) {
        if (pill_btn(IDp(l, 6), { tx + 332, ty + 88, 124, 44 }, L"Волна", I_WAVE)) {
            char seed[80]; snprintf(seed, sizeof seed, "artist:%s", nv->a); const char* s[1] = { seed };
            wchar_t ti[160]; swprintf(ti, 160, L"Волна: %s", title); wave_start_seeds(s, 1, ti);
        }
    }
    y += hs + 36;
    if (sca && l->state == LS_OK) {   // author: popular / all uploads / liked by the author
        static const wchar_t* tabs[] = { L"Популярное", L"Все треки", L"Лайки автора" };
        int tsel = sc_tab; if (segmented(IDp(l, 79), { x, y, Min(w, 420.f), 42 }, tabs, 3, &tsel)) sc_tab = tsel;
        y += 62;
        if (lt && lt->state == LS_ERR) { if (error_state({ x, y, w, 220 }, lt->err)) { char k2[112]; snprintf(k2, sizeof k2, "%s:%d", key, sc_tab); list_load(k2, LJ_SC_USERLIST, nv->a, sc_tab == 1 ? "0" : "1", 0, true); } y += 240; }
        else if (lt && lt->state != LS_OK && !lt->tracks.n) { for (int i = 0; i < 6; i++) { skeleton({ x, y + 8 + i * 60, 42, 42 }, 9); skeleton({ x + 56, y + 16 + i * 60, 220, 11 }, 5); skeleton({ x + 56, y + 34 + i * 60, 140, 9 }, 4); } y += 380; }
        else if (!lb->tracks.n) { empty_state({ x, y + 10, w, 200 }, I_MUSIC, sc_tab == 2 ? L"Автор пока ничего не лайкнул" : L"Треков пока нет", sc_tab == 2 ? L"Или скрыл свои лайки" : L"Загляните позже"); y += 230; }
        else tracks_block(area, &y, x, w, lb, title, TR_COVER | TR_ALBUM, off);
        if (l->pls.n) {
            y += 30; section_title(L"Плейлисты и альбомы", x, y, w); y += 44;
            float cw; int n = grid_cols(w, 160, 20, &cw);
            for (int i = 0; i < l->pls.n; i++) {
                Playlist* p = l->pls[i];
                Rect r = { x + (i % n) * (cw + 20), y + (i / n) * (cw + 68), cw, cw + 52 };
                if (r.b() < area.y || r.y > area.b()) continue;
                wchar_t s2[64]; swprintf(s2, 64, L"%d %s", p->count, plural_ru(p->count, L"трек", L"трека", L"треков"));
                int rr = card(IDp(p, 43), r, p->cover ? img_req(p->cover, cw) : 0, p->title, s2);
                if (rr == 1) nav_go(P_PLAYLIST, p->uid, p->kind, p); else if (rr == 2) nav_go_play(P_PLAYLIST, p->uid, p->kind, p);
            }
            y += ((l->pls.n + n - 1) / n) * (cw + 68);
        }
    }
    else if (scs && (!sv || !sv->tracks.n)) {
        empty_state({ x, y + 10, w, 200 }, I_CLOUD, sv ? L"Плейлист пуст" : L"Этого плейлиста больше нет в медиатеке", sv ? L"На SoundCloud в нём не осталось треков — обновите позже" : L"Импортируйте его снова по ссылке");
        y += 230;
    }
    else if (l->state == LS_ERR) { if (error_state({ x, y, w, 220 }, l->err)) list_load(key, scp ? LJ_SC_PLAYLIST : sca ? LJ_SC_USER : nv->page == P_PLAYLIST ? LJ_PLAYLIST : nv->page == P_ALBUM ? LJ_ALBUM : LJ_ARTIST, nv->a, nv->b, 0, true); y += 240; }
    else if (l->state == LS_LOADING && !l->tracks.n) { for (int i = 0; i < 6; i++) { skeleton({ x, y + 8 + i * 60, 42, 42 }, 9); skeleton({ x + 56, y + 16 + i * 60, 220, 11 }, 5); skeleton({ x + 56, y + 34 + i * 60, 140, 9 }, 4); } y += 380; }
    else {
        if (nv->page == P_ARTIST && l->tracks.n) { section_title(L"Популярные треки", x, y, w); y += 42; }
        tracks_block(area, &y, x, w, l, title, nv->page == P_ALBUM ? TR_NUM : (TR_COVER | TR_ALBUM), off);
        if (nv->page == P_ARTIST && l->albums.n) {
            y += 30; section_title(L"Альбомы", x, y, w); y += 44;
            float cw; int n = grid_cols(w, 160, 20, &cw);
            for (int i = 0; i < l->albums.n; i++) {
                Album* a = l->albums[i];
                Rect r = { x + (i % n) * (cw + 20), y + (i / n) * (cw + 68), cw, cw + 52 };
                if (r.b() < area.y || r.y > area.b()) continue;
                wchar_t s2[64]; if (a->year) swprintf(s2, 64, L"%d · %s", a->year, a->type ? a->type : L""); else wcopy(s2, 64, a->type ? a->type : L"");
                int rr = card(IDp(a, 42), r, a->cover ? img_req(a->cover, cw) : 0, a->title, s2);
                if (rr == 1) nav_go(P_ALBUM, a->id, "", a); else if (rr == 2) nav_go_play(P_ALBUM, a->id, "", a);
            }
            y += ((l->albums.n + n - 1) / n) * (cw + 68);
        }
    }
    y += 120;
    scroll_end(sid, area, sc, y - (area.y - off));
}

// ---------------- settings ----------------
static double g_perf_t; static float g_cpu; static size_t g_ram_ws, g_ram_priv; static u64 g_cpu_last, g_cpu_wall; static u64 g_cache_bytes; static double g_cache_t;
static void perf_update() {
    if (g_perf_t > 0 && ui.t - g_perf_t < 2.0) return;
    g_perf_t = ui.t;
    PROCESS_MEMORY_COUNTERS_EX pm; memset(&pm, 0, sizeof pm); pm.cb = sizeof pm;
    if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pm, sizeof pm)) { g_ram_ws = pm.WorkingSetSize; g_ram_priv = pm.PrivateUsage; }
    FILETIME c, e, k, u; GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
    u64 cpu = (((u64)k.dwHighDateTime << 32) | k.dwLowDateTime) + (((u64)u.dwHighDateTime << 32) | u.dwLowDateTime);
    FILETIME now; GetSystemTimeAsFileTime(&now); u64 wall = ((u64)now.dwHighDateTime << 32) | now.dwLowDateTime;
    SYSTEM_INFO si; GetSystemInfo(&si);
    if (g_cpu_wall) g_cpu = (float)((double)(cpu - g_cpu_last) / (double)Max<u64>(1, wall - g_cpu_wall) * 100.0 / Max(1, (int)si.dwNumberOfProcessors));
    g_cpu_last = cpu; g_cpu_wall = wall;
    if (ui.t - g_cache_t > 5) { g_cache_t = ui.t; g_cache_bytes = cache_size_bytes(); }
}
// a settings group: frosted glass panel
static float set_card(float x, float y, float w, float h, const wchar_t* title) {
    text(F_TINY, title, x + 18, y, w, 16, C_TXT3);
    Rect r = { x, y + 22, w, h };
    GlassStyle st = glass_style(GS_PANEL); st.shadow = 0.26f; st.shadow_blur = 22; st.shadow_dy = 8; st.tint = 0x6E1E1D25u;
    glass_rrect(r, 24, st);
    return y + 22;
}
static void set_label(float x, float y, float w, const wchar_t* t, const wchar_t* d) {
    if (d) { text(F_BODYB, t, x, y + 12, w, 20, C_TXT); text(F_SMALL, d, x, y + 33, w, 18, C_TXT2); }
    else text(F_BODYB, t, x, y, w, 64, C_TXT);
}
static void sep(float x, float y, float w) { fill_rect({ x, y, w, 1 }, 0x12FFFFFFu); }
static void page_settings(Rect area) {
    Scroll* sc; u64 sid = page_scroll_id();
    float off = scroll_begin(sid, area, &sc);
    g_hdr.title = L"Настройки"; g_hdr.scroll = off;
    float w = Min(780.f, area.w - 80), x = area.x + (area.w - w) * 0.5f;
    float y = area.y - off + TOP_H;
    large_title(L"Настройки", x + 4, y, w); y += 66;
    float rx = x + 22, rw = w - 44, cw = 300;
#ifndef __linux__
    float ry=set_card(x,y,w,220,L"СЛУШАЕМ ВМЕСТЕ");
    const wchar_t* rs=room_thread?L"Вы — ведущий":room_follow?L"Вы слушаете ведущего":L"Создайте комнату или вставьте приглашение";
    set_label(rx,ry,rw-182,rs,L"Через интернет · без VPN и настройки роутера");
    if(room_thread || room_follow) {
        if(pill_btn(ID("room_leave"),{x+w-190,ry+12,168,40},L"Выйти",I_X)) activity_leave();
    } else if(pill_btn(ID("room_host"),{x+w-190,ry+12,168,40},L"Создать",I_USER,true)) room_start_host();
    static TextBuf invite;
    if(room_thread) {
        wchar_t link[256]; swprintf(link,256,L"plavno://room/%hs/%hs",room_id,room_key);
        text(F_SMALL,L"Приглашение действует, пока открыта эта комната. Не публикуйте его.",rx,ry+70,rw,20,C_TXT2);
        text(F_SMALL,room_ready ? L"Комната готова — скопируйте приглашение другу" : L"Подключаемся к Cloudflare…",rx,ry+100,rw-168,42,C_TXT);
        if(pill_btn(ID("room_copy"),{x+w-178,ry+100,156,40},L"Копировать",I_COPY,false,room_ready)) { clip_set(link); toast(L"Приглашение скопировано",I_COPY); }
    } else {
        int ir=textfield(ID("room_invite"),{rx,ry+76,rw-172,44},&invite,L"Вставьте приглашение plavno://room/…",I_KEY);
        if(pill_btn(ID("room_join"),{x+w-178,ry+78,156,40},L"Подключиться",I_USER,true,!room_follow) || (ir==2&&!room_follow)) {
            char* v=utf8_dup_w(invite.s); room_join(v); free(v); ui.focus=0;
        }
        if(room_follow) text(F_SMALL,room_failures?L"Переподключаемся…":room_last_good>0?L"Следуем за ведущим · свой аккаунт, своя громкость":L"Подключаемся…",rx,ry+128,rw,20,C_TXT2);
    }
    if(room_error[0]) { wchar_t* er=wdup_utf8(room_error); text(F_SMALL,er,rx,ry+156,rw,20,C_ERR); free(er); }
    text(F_SMALL,L"Комната работает, пока ведущий онлайн · свой аккаунт и своя громкость у каждого",rx,ry+190,rw,18,C_TXT3);
    y=ry+220+28;
#endif
    // --- mixing
    float cy = set_card(x, y, w, 64 * 5, L"СВЕДЕНИЕ ТРЕКОВ");
    set_label(rx, cy, rw - 80, L"Плавный переход", L"Конец трека мягко перетекает в начало следующего");
    if (toggle(ID("s_xf"), { x + w - 84, cy + 14, 64, 36 }, &S.xf_on)) settings_changed();
    sep(rx, cy + 64, rw); cy += 64;
    push_alpha(S.xf_on ? 1.f : 0.4f);
    set_label(rx, cy, rw - cw, L"Длительность перехода", L"Сколько секунд треки звучат вместе");
    wchar_t v[32]; swprintf(v, 32, L"%.0f с", S.xf_len);
    text(F_BODYB, v, x + w - 70, cy, 50, 64, C_LAV2, AL_R);
    float xl = S.xf_len;
    int sr = slider(ID("s_xflen"), { x + w - 70 - 214, cy + 22, 194, 20 }, &xl, 1, 12, C_LAV, 2);
    if (sr && S.xf_on) { S.xf_len = roundf(xl); settings_changed(); }
    pop_alpha();
    sep(rx, cy + 64, rw); cy += 64;
    set_label(rx, cy, rw - 80, L"Умное сведение", L"Пропускает тишину и подстраивает переход под затухание трека");
    if (toggle(ID("s_smart"), { x + w - 84, cy + 14, 64, 36 }, &S.smart)) settings_changed();
    sep(rx, cy + 64, rw); cy += 64;
    set_label(rx, cy, rw - 80, L"DJ-переходы", L"Подгоняет темп (BPM), сводит в такт и плавно меняет бас");
    if (toggle(ID("s_dj"), { x + w - 84, cy + 14, 64, 36 }, &S.dj_mode)) settings_changed();
    sep(rx, cy + 64, rw); cy += 64;
    set_label(rx, cy, rw - 80, L"Альбомы без пауз", L"Треки одного альбома идут встык, как задумал артист");
    if (toggle(ID("s_gap"), { x + w - 84, cy + 14, 64, 36 }, &S.gapless)) settings_changed();
    y = cy + 64 + 28;
    // --- sound
    cy = set_card(x, y, w, 64 * 3, L"ЗВУК");
    set_label(rx, cy, rw - cw - 20, L"Качество", L"«Без потерь» — FLAC, если он есть у трека");
    static const wchar_t* ql[] = { L"Экономия", L"Высокое", L"Без потерь" };
    int qs = 2 - S.quality;
    if (segmented(ID("s_q"), { x + w - 22 - cw, cy + 12, cw, 40 }, ql, 3, &qs)) { S.quality = 2 - qs; settings_changed(); toast(L"Качество применится со следующего трека", I_ZAP); }
    sep(rx, cy + 64, rw); cy += 64;
    set_label(rx, cy, rw - 80, L"Выравнивание громкости", L"Все треки звучат одинаково громко");
    if (toggle(ID("s_norm"), { x + w - 84, cy + 14, 64, 36 }, &S.norm)) settings_changed();
    sep(rx, cy + 64, rw); cy += 64;
    set_label(rx, cy, rw - 188, L"Эквалайзер", S.eq_on ? L"Включён · 10 полос, пресеты и предусиление" : L"10 полос, пресеты и защита от перегруза");
    if (pill_btn(ID("s_eq"), { x + w - 22 - 158, cy + 12, 158, 40 }, L"Настроить", I_SLIDERS)) { g_eq_open = true; ui.focus = 0; }
    y = cy + 64 + 28;
    // --- offline downloads
    int misplaced=download_target_offline()?0:download_misplaced(download_target_display());
    cy=set_card(x,y,w,64*(3+(misplaced>0)),L"СКАЧИВАНИЕ");
    set_label(rx,cy,rw-80,L"Лайкнутые автоматически",L"Существующие и новые лайки · снятие лайка не удаляет скачанное");
    bool auto_dl=g_download_auto;
    if(toggle(ID("s_auto_download"),{x+w-84,cy+14,64,36},&auto_dl)) {
        if(!auto_dl||downloads_allowed()) { download_set_auto(auto_dl); if(auto_dl) { List* likes=list_load("likes",LJ_LIKES); if(likes->state==LS_OK) download_sync_likes(likes->tracks,S.quality); } }
    }
    sep(rx,cy+64,rw); cy+=64;
    set_label(rx,cy,rw-188,L"Файлы на устройстве",L"Качество — как в настройках звука · MP3/FLAC");
    if(pill_btn(ID("s_downloads"),{x+w-22-158,cy+12,158,40},L"Открыть",I_DOWNLOAD)) nav_go(P_DOWNLOADS,"","",0,true);
    sep(rx,cy+64,rw); cy+=64;
    {
        wchar_t ps[MAX_PATH],d2[MAX_PATH+40]; path_short(download_target_display(),ps,COUNT(ps),64);
        swprintf(d2,COUNT(d2),L"%s%s",ps,!S.dl_dir[0]?L" · стандартная":download_target_offline()?L" · недоступна, сохраняем в стандартную":L"");
        set_label(rx,cy,rw-(S.dl_dir[0]?232:188),L"Папка для треков",d2);
        if(pill_btn(ID("s_dl_dir"),{x+w-22-158,cy+12,158,40},L"Изменить",I_FOLDER)) download_choose_folder();
        if(S.dl_dir[0] && gbtn(ID("s_dl_dir_reset"),{x+w-22-158-48,cy+13,38,38},I_X,C_TXT3,15)) download_set_folder(L"");
    }
    if(misplaced>0) {
        sep(rx,cy+64,rw); cy+=64;
        wchar_t mv[120]; swprintf(mv,COUNT(mv),L"%d %s лежат в другой папке",misplaced,plural_ru(misplaced,L"скачанный трек",L"скачанных трека",L"скачанных треков"));
        set_label(rx,cy,rw-188,L"Перенести уже скачанные",mv);
        if(pill_btn(ID("s_dl_move"),{x+w-22-158,cy+12,158,40},g_download_moving?L"Переносим…":L"Перенести",I_FOLDER,false,!g_download_moving)) download_move_ask();
    }
    y=cy+64+28;
    // --- SoundCloud
    {
        static TextBuf proxy_tb; static bool proxy_init;
        if(!proxy_init) { proxy_init=true; wchar_t* w0=wdup_utf8(S.sc_proxy); tb_set(&proxy_tb,w0); free(w0); }
        cy=set_card(x,y,w,64*2+174,L"SOUNDCLOUD");
        set_label(rx,cy,rw-240,L"Обход блокировок",L"Автоподбор при первом запросе · результат зависит от сети");
        static const wchar_t* bl[]={L"Авто",L"Выключен"};
        int bm=S.sc_mode;
        if(segmented(ID("s_sc_mode"),{x+w-22-220,cy+12,220,40},bl,2,&bm)) { S.sc_mode=bm; settings_changed(); sc_net_apply(true); }
        sep(rx,cy+64,rw); cy+=64;
        sc_status_line(rx,cy+15,rw-(g_bp_state==BPS_FAIL?0:158),true);
        if(g_bp_state!=BPS_FAIL && pill_btn(ID("s_sc_check"),{x+w-22-146,cy+12,146,40},g_bp_state==BPS_PROBING?L"Проверяем…":L"Проверить",I_REFRESH,false,g_bp_state!=BPS_PROBING)) scnet_probe(true);
        sep(rx,cy+64,rw); cy+=64;
        text(F_BODYB,L"Свой прокси",rx,cy+10,rw,20,C_TXT);
        text(F_SMALL,L"Если обход не помогает: socks5://логин:пароль@хост:порт или хост:порт",rx,cy+31,rw-20,18,C_TXT2);
        Rect fr={rx,cy+60,rw-160,44};
        int tr=textfield(ID("s_sc_proxy"),fr,&proxy_tb,L"не используется",I_KEY);
        char* cur=utf8_dup_w(proxy_tb.s); char* c0=cur; while(*c0==' ') c0++; for(char* e=c0+strlen(c0);e>c0&&e[-1]==' ';) *--e=0;
        bool changed=strcmp(c0,S.sc_proxy)!=0;
        BpUp tmp; bool valid=!c0[0] || bp_parse_upstream(c0,&tmp);
        if(pill_btn(ID("s_sc_proxy_apply"),{fr.r()+12,fr.y+2,148,40},L"Применить",I_CHECK,changed,changed&&valid) || (tr==2&&changed&&valid)) {
            scopy(S.sc_proxy,sizeof S.sc_proxy,c0); settings_changed(); sc_net_apply(true); ui.focus=0;
            toast(c0[0]?L"Свой прокси сохранён — проверяем подключение":L"Свой прокси отключён",I_SHIELD);
        }
        if(c0[0] && !valid) text(F_SMALL,L"Не похоже на адрес прокси",fr.x+16,fr.b()+2,fr.w,16,C_ERR);
        free(cur);
        if(pill_btn(ID("sc_diagnostic_report"),{rx,cy+116,220,40},L"Сохранить отчёт",I_DOWNLOAD)){
            wchar_t file[MAX_PATH];if(scnet_report(file,MAX_PATH))toast(L"Отчёт SoundCloud сохранён на рабочем столе. Его можно отправить разработчику.",I_CHECK);else toast(L"Не удалось сохранить отчёт",I_X,true);
        }
        text(F_SMALL,L"Без паролей, токенов, адреса прокси и истории прослушиваний",rx+234,cy+123,rw-234,24,C_TXT3);
        y=cy+174+28;
    }
    // --- theme (gfx.h: g_skins): live previews; «Новогодний режим» frosts any of them
    {
        float ty = set_card(x, y, w, 64 + 96, L"ТЕМА");
        set_label(rx, ty, rw, g_skins[S.skin].name, g_skins[S.skin].sub);
        int n = N_SKINS;
        float gap = 12, tw = Min(92.f, (rw - gap * (n - 1)) / n), th = 58;
        float tx = rx + (rw - (tw * n + gap * (n - 1))) * 0.5f, ty2 = ty + 64;
        for (int i = 0; i < n; i++) {
            const Skin& sk = g_skins[i];
            Rect tile = { tx + (tw + gap) * i, ty2, tw, th + 22 };
            u64 bid = IDi(ID("s_skin"), i);
            int fl = ui_button(bid, tile);
            bool on = S.skin == i;
            if ((fl & B_CLICK) && !on) { S.skin = i; on = true; settings_changed(); toast(sk.name, I_SPARK); }
            float hv = hover_t(bid, (fl & B_HOVER) != 0), sel = anim(IDi(bid, 1), on ? 1.f : 0.f, 0.3f, 1.f);
            if (g_dry) continue;
            Rect pv = { tile.x, tile.y, tile.w, th };
            push_scale(press_s(bid, (fl & B_HELD) != 0), pv.cx(), pv.cy());
            fill_rrect(pv, 14, sk.bg2);
            ui_push_clip(pv.inset(1));
            radial(pv.x + pv.w * 0.22f, pv.y + pv.h * 0.20f, pv.w * 0.60f, pv.h * 0.80f, with_a(sk.blobs[0], 0.85f), sk.blobs[0] & 0xFFFFFFu);
            radial(pv.r() - pv.w * 0.12f, pv.b() - pv.h * 0.08f, pv.w * 0.55f, pv.h * 0.75f, with_a(sk.lavd, 0.75f), sk.lavd & 0xFFFFFFu);
            ui_pop_clip();
            fill_rrect({ pv.x + 10, pv.b() - 21, pv.w * 0.46f, 7 }, 3.5f, sk.lav);
            fill_rrect({ pv.x + 10, pv.b() - 10, pv.w * 0.30f, 4 }, 2, with_a(sk.txt, 0.5f));
            stroke_rrect(pv, 14, on ? sk.lav : mix_col(0x1AFFFFFFu, 0x40FFFFFFu, hv), on ? 2.f : 1.f);
            if (sel > 0.01f) {
                Rect chk = { pv.r() - 21, pv.y + 5, 16, 16 };
                fill_rrect(chk, 8, with_a(sk.lav, sel));
                icon(I_CHECK, chk.cx(), chk.cy(), 10, with_a(0xFF1E1A2Eu, sel), false, 2.2f);
            }
            pop_xform();
            text(F_TINY, sk.name, tile.x - 6, pv.b() + 4, tile.w + 12, 16, on ? C_TXT : C_TXT2, AL_C);
        }
        y = ty + 64 + 96 + 28;
    }
    // --- phone remote
    {
        char url[200]; bool have = S.remote && remote_url(url, sizeof url);
        float qs = 150;
        cy = set_card(x, y, w, have ? 64 + qs + 70 : 64, L"ТЕЛЕФОН");
        set_label(rx, cy, rw - 80, L"Управление с телефона", !S.remote ? L"Пауза, треки и громкость с телефона по домашнему Wi-Fi" : have ? L"Наведите камеру телефона на код" : g_remote.failed ? L"Не получилось открыть порт" : L"Не вижу домашней сети");
        if (toggle(ID("s_remote"), { x + w - 84, cy + 14, 64, 36 }, &S.remote)) { settings_changed(); request_redraw(); }
        if (have) {
            static Qr qr; static char made[200];
            if (strcmp(made, url)) { scopy(made, sizeof made, url); if (!qr_encode(url, &qr)) qr.size = 0; }
            float qy = cy + 68;
            if (qr.size) {
                fill_rrect({ rx, qy, qs, qs }, 14, 0xFFFFFFFFu);
                float cell = floorf((qs - 16) * g.scale / qr.size) / g.scale, off = (qs - cell * qr.size) * 0.5f;
                for (int j = 0; j < qr.size; j++) for (int i = 0; i < qr.size; i++) if (qr.m[j][i]) fill_rect({ rx + off + i * cell, qy + off + j * cell, cell + 0.02f, cell + 0.02f }, 0xFF000000u);
            }
            float tx = rx + qs + 22, tw = x + w - 22 - tx;
            wchar_t* wu = wdup_utf8(url);
            text(F_SMALLB, wu, tx, qy + 4, tw, 18, C_TXT);
            text(F_SMALL, L"Телефон и компьютер — в одной сети Wi-Fi.", tx, qy + 34, tw, 18, C_TXT2);
            text(F_SMALL, L"Windows спросит про доступ — разрешите частные сети.", tx, qy + 54, tw, 18, C_TXT2);
            text(F_SMALL, L"Ссылка секретная: кто её знает, тот управляет.", tx, qy + 74, tw, 18, C_TXT2);
            if (pill_btn(ID("s_rcopy"), { tx, qy + 106, 150, 40 }, L"Копировать", I_COPY)) { clip_set(wu); toast(L"Ссылка скопирована", I_COPY); }
            if (tw >= 330 && pill_btn(ID("s_rnew"), { tx + 162, qy + 106, 170, 40 }, L"Новая ссылка", I_REFRESH)) { remote_new_key(); toast(L"Старая ссылка больше не работает", I_SHIELD); }
            free(wu);
            cy += qs + 70;
        }
        y = cy + 64 + 28;
    }
    // --- interface & performance
    perf_update(); ui_wake_in(2.0);
    cy = set_card(x, y, w, 64 * 6, L"ИНТЕРФЕЙС И ПРОИЗВОДИТЕЛЬНОСТЬ");
#ifdef __linux__
#define SYS_NAME L"системы"
#else
#define SYS_NAME L"Windows"
#endif
    // "Авто" follows the system reduced-motion switch (Windows: Visual effects → Animation effects)
    const wchar_t* asub = S.anim_mode == 1 ? L"Всегда плавные переходы и живая волна" : S.anim_mode == 2 ? L"«Минимум» — меньше движения и нагрузки"
                        : g_sys_reduced ? L"По настройке " SYS_NAME L" — сейчас минимум" : L"По настройке " SYS_NAME L" — сейчас плавные";
    set_label(rx, cy, rw - 320, L"Анимации", asub);
    static const wchar_t* al[] = { L"Авто", L"Плавные", L"Минимум" };
    if (segmented(ID("s_anim"), { x + w - 22 - 300, cy + 12, 300, 40 }, al, 3, &S.anim_mode)) settings_changed();
    sep(rx, cy + 64, rw); cy += 64;
    set_label(rx, cy, rw - 386, L"Стекло", S.glass_mode == 2 ? L"Сквозь окно видно то, что за ним" : L"«Прозрачное» — просвечивающее окно");
    static const wchar_t* gl[] = { L"Жидкое", L"Спокойное", L"Прозрачное" };
    if (segmented(ID("s_glass"), { x + w - 22 - 370, cy + 12, 370, 40 }, gl, 3, &S.glass_mode)) {
        settings_changed(); request_redraw();
    }
    sep(rx, cy + 64, rw); cy += 64;
    set_label(rx, cy, rw - 80, L"Крупнее на большом экране", L"В развёрнутом окне интерфейс растёт вместе с ним");
    if (toggle(ID("s_bigui"), { x + w - 84, cy + 14, 64, 36 }, &S.big_ui)) { settings_changed(); request_redraw(); }
    sep(rx, cy + 64, rw); cy += 64;
    set_label(rx, cy, rw - 80, L"Новогодний режим", S.snow && g_anim_min ? L"Снег замер: анимации на минимуме" : L"Тихий снег, иней по краям и светлые морозные тона");
    if (toggle(ID("s_snow"), { x + w - 84, cy + 14, 64, 36 }, &S.snow)) { settings_changed(); if (S.snow) toast(L"С наступающим! Пошёл снег", I_SNOW); }
    sep(rx, cy + 64, rw); cy += 64;
    wchar_t pm[200];
    size_t mem = g_ram_priv ? g_ram_priv : g_ram_ws;
    swprintf(pm, 200, L"Память %.0f МБ · процессор %.1f %% · стекло %s", mem / 1048576.0, g_cpu, S.glass_mode==2 ? L"прозрачное" : g_glass_quiet ? L"спокойное" : lg_glass_ok() ? L"на видеокарте" : L"упрощённое");
    set_label(rx, cy, rw - 80, L"Сейчас", pm);
    icon(I_ZAP, x + w - 44, cy + 32, 20, C_LAV);
    sep(rx, cy + 64, rw); cy += 64;
    wchar_t cm[120]; swprintf(cm, 120, L"Обложки на диске: %.0f МБ (не больше 250 МБ)", g_cache_bytes / 1048576.0);
    set_label(rx, cy, rw - 200, L"Кэш обложек", cm);
    if (pill_btn(ID("s_clear"), { x + w - 22 - 146, cy + 12, 146, 40 }, L"Очистить", I_TRASH)) { Job* j = job_new<Job>(cache_clear_run, 0); job_submit(j, &g_pool_img); g_cache_bytes = 0; g_cache_t = ui.t; toast(L"Кэш обложек очищен", I_TRASH); }
    y = cy + 64 + 28;
    // --- Windows and Discord
#ifndef __linux__
    {
        float iy = set_card(x, y, w, 64 * (S.widget_on ? 5 : 4) + 20, L"WINDOWS И DISCORD");
        set_label(rx, iy, rw - 80, L"Виджет на рабочем столе", L"Обложка и строчка текста прямо поверх обоев · перетаскивается мышью");
        if (toggle(ID("s_widget"), { x + w - 84, iy + 14, 64, 36 }, &S.widget_on)) { settings_changed(); widget_apply(); }
        sep(rx, iy + 64, rw); iy += 64;
        if (S.widget_on) {
            set_label(rx, iy, rw - 80, L"Виджет поверх всех окон", L"Выключено — виджет лежит прямо на обоях под другими окнами");
            if (toggle(ID("s_widget_top"), { x + w - 84, iy + 14, 64, 36 }, &S.widget_top)) { settings_changed(); widget_apply(); }
            sep(rx, iy + 64, rw); iy += 64;
        }
        set_label(rx, iy, rw - 80, L"Сворачивать в трей", L"Крестик прячет окно, музыка играет. Выход — через значок у часов");
        if (toggle(ID("s_tray"), { x + w - 84, iy + 14, 64, 36 }, &S.close_tray)) settings_changed();
        sep(rx, iy + 64, rw); iy += 64;
        set_label(rx, iy, rw - 80, L"Статус в Discord", L"Друзья видят трек, исполнителя и обложку");
        if (toggle(ID("s_discord"), { x + w - 84, iy + 14, 64, 36 }, &S.discord)) settings_changed();
        sep(rx, iy + 64, rw); iy += 64;
        static TextBuf idb; if (ui.focus != ID("s_dcid")) { wchar_t* wid = wdup_utf8(S.discord_id); if (wcscmp(idb.s, wid)) tb_set(&idb, wid); free(wid); }
        textfield(ID("s_dcid"), { rx, iy + 10, rw - 172, 44 }, &idb, L"Application ID из Discord Developer Portal", I_KEY);
        {   // keep the digits only
            char* v = utf8_dup_w(idb.s); char id[24]; int n = 0;
            for (const char* c = v; *c && n < 20; c++) if (*c >= '0' && *c <= '9') id[n++] = *c;
            id[n] = 0; free(v);
            if (ui.focus == ID("s_dcid") && strcmp(id, S.discord_id)) { scopy(S.discord_id, sizeof S.discord_id, id); settings_changed(); }
        }
        if (pill_btn(ID("s_dcportal"), { x + w - 22 - 156, iy + 12, 156, 40 }, L"Где взять", I_EXT)) ShellExecuteW(0, L"open", L"https://discord.com/developers/applications", 0, 0, SW_SHOWNORMAL);
        LONG ds = g_dc.state;
        const wchar_t* dt = !S.discord ? L"Выключено" : strlen(S.discord_id) < 15 ? L"Нужен Application ID" : ds == DC_OK ? L"Подключено к Discord" : ds == DC_REJECTED ? L"Discord не принял этот ID" : L"Ждём запущенный Discord";
        text(F_SMALL, dt, rx, iy + 58, rw, 18, ds == DC_OK && S.discord ? C_LAV2 : C_TXT2);
        if (S.discord) ui_wake_in(2.0);
        y = y + 22 + 64 * (S.widget_on ? 5 : 4) + 20 + 28;
    }
#endif
    // --- account
    cy = set_card(x, y, w, 80, L"АККАУНТ");
    Rect av = { rx, cy + 17, 46, 46 };
    fill_rrect_grad(av, 23, C_LAV2, C_LAVD, true);
    wchar_t ini[2] = { g_user_name[0] ? (wchar_t)towupper(g_user_name[0]) : L'Я', 0 };
    text(F_H3, ini, av.x, av.y, av.w, av.h, 0xFF1E1A2Eu, AL_C);
    text(F_BODYB, g_user_name[0] ? g_user_name : L"Аккаунт Яндекса", rx + 60, cy + 19, rw - 240, 20, C_TXT);
    wchar_t ps[200]; swprintf(ps, 200, L"%s%s%s", g_user_login, g_user_login[0] ? L" · " : L"", g_has_plus ? L"Плюс активен" : L"Без Плюса — только фрагменты треков");
    text(F_SMALL, ps, rx + 60, cy + 41, rw - 240, 18, g_has_plus ? C_LAV2 : C_ERR);
    if (pill_btn(ID("s_logout"), { x + w - 22 - 124, cy + 20, 124, 40 }, L"Выйти", I_LOGOUT)) logout();
    y = cy + 80 + 28;
    // --- updates
    {
        cy = set_card(x, y, w, 64, L"ОБНОВЛЕНИЯ");
        wchar_t us[160];
        if (g_upd.state == UPD_CHECKING) wcopy(us, 160, L"Проверяем GitHub Releases…");
        else if (g_upd.state == UPD_AVAILABLE) {
            wchar_t* wt = wdup_utf8(g_upd.latest_tag);
            swprintf(us, 160, L"Доступна новая версия: %s", wt);
            free(wt);
        }
        else if (g_upd.state == UPD_LATEST) wcopy(us, 160, L"Установлена актуальная версия");
        else if (g_upd.state == UPD_NO_RELEASES) wcopy(us, 160, L"Опубликованных релизов пока нет");
        else if (g_upd.state == UPD_ERR) wcopy(us, 160, L"Не удалось связаться с GitHub");
        else wcopy(us, 160, L"Проверка обновлений из Pozzivator/Plavno");
        set_label(rx, cy, rw - 320, L"Версия " PLAVNO_VERSION_W, us);
        if (g_upd.state == UPD_AVAILABLE) {
            if (pill_btn(ID("s_upd_get"), { x + w - 22 - 146, cy + 12, 146, 40 }, L"Скачать", I_EXT, true)) upd_open_release();
            if (pill_btn(ID("s_upd_chk"), { x + w - 22 - 146 - 10 - 136, cy + 12, 136, 40 }, L"Проверить", I_REFRESH)) upd_check(true);
        } else {
            bool busy = (g_upd.state == UPD_CHECKING);
            if (pill_btn(ID("s_upd_chk"), { x + w - 22 - 156, cy + 12, 156, 40 }, busy ? L"Проверяем…" : L"Проверить", I_REFRESH, false, !busy)) upd_check(true);
        }
        y = cy + 64 + 28;
    }
    text(F_SMALL, L"Плавно 2.6.2 test — неофициальный клиент Яндекс Музыки и SoundCloud. Без рекламы.", x + 18, y, w, 18, C_TXT3);
    y += 26;
    text(F_SMALL, L"Пробел — пауза · Ctrl+←/→ — треки · Ctrl+F — поиск · Ctrl+E — эквалайзер · Ctrl+T — текст", x + 18, y, w, 18, C_TXT3);
    y += 40;
    text(F_SMALL, L"prohor", x, y, w, 18, C_TXT3, AL_C);
    y += CAP_H + 80;
    scroll_end(sid, area, sc, y - (area.y - off));
}

// ---------------- login ----------------
static void page_login() {
    float w = 448, h = L_.token_mode ? 556.f : (L_.step == 1 && g_state != ST_CHECKING) ? 540.f : (L_.err[0] ? 470.f : 452.f);
    bool can_offline=download_count(DL_DONE)>0; if(can_offline) h+=58;
    h = animp(ID("loginh"), h, 0.45f, 0.82f); // the card flows to its new height
    Rect c = { (g.w - w) * 0.5f, Max(40.f, (g.h - h) * 0.5f), w, h };
    float t = anim_from(ID("logincard"), 0.f, 1.f, 0.62f, 0.8f);
    push_alpha(sat(t)); push_translate(0, (1 - t) * 30);
    GlassStyle cs = glass_style(GS_PANEL); cs.tint = 0x701C1B22u;
    glass_rrect(c, 34, cs);
    float cx = c.cx(), y = c.y + 40;
    logo({ cx - 38, y, 76, 76 }); y += 96;
    text(F_LARGE, L"Плавно", c.x, y, c.w, 46, C_TXT, AL_C); y += 50;
    text(F_WRAP, L"Яндекс Музыка без рекламы — с плавными переходами между треками", c.x + 50, y, c.w - 100, 0, C_TXT2, AL_C);
    y += 62;
    float bx = c.x + 48, bw = c.w - 96;
    if (g_state == ST_CHECKING || (L_.step == 2)) {
        spinner(cx, y + 30, 16, C_LAV);
        text(F_BODY, L"Входим в аккаунт…", c.x, y + 56, c.w, 24, C_TXT2, AL_C);
    } else if (L_.token_mode) {
        text(F_SMALL, L"1. Нажмите «Получить токен» и войдите в Яндекс", bx, y - 6, bw, 18, C_TXT2, AL_C);
        text(F_SMALL, L"2. Скопируйте адрес страницы (или токен) и вставьте сюда", bx, y + 13, bw, 18, C_TXT2, AL_C);
        int r = textfield(ID("tokenfield"), { bx, y + 42, bw, 48 }, &L_.token, L"y0_AgAAAA… или ссылка с access_token", I_KEY, true);
        if (pill_btn(ID("tokget"), { bx, y + 102, bw * 0.5f - 6, 46 }, L"Получить токен", I_EXT)) {
            char u8[400]; snprintf(u8, sizeof u8, "%s/authorize?response_type=token&client_id=" YM_CLIENT_ID, g_oauth);
            wchar_t* u = wdup_utf8(u8); ShellExecuteW(0, L"open", u, 0, 0, SW_SHOWNORMAL); free(u);
        }
        if (pill_btn(ID("tokgo"), { bx + bw * 0.5f + 6, y + 102, bw * 0.5f - 6, 46 }, L_.busy ? L"Проверяем…" : L"Войти", -1, true, !L_.busy && L_.token.len > 0) || (r == 2 && !L_.busy)) login_with_token(L_.token.s);
        if (pill_btn(ID("tokback"), { cx - 60, y + 162, 120, 38 }, L"Назад")) { L_.token_mode = false; L_.err[0] = 0; }
    } else if (L_.step == 1) {
        text(F_BODY, L"Откройте ya.ru/device и введите код", c.x, y - 6, c.w, 22, C_TXT2, AL_C);
        wchar_t* code = wdup_utf8(L_.dc.user_code);
        Rect cb = { bx, y + 24, bw, 72 };
        GlassStyle ls = glass_style(GS_CLEAR); ls.tint = SK(lav, 0x2C); ls.shadow = 0.15f;
        glass_rrect(cb, 22, ls);
        text(F_CODE, code, cb.x, cb.y, cb.w, cb.h, C_LAV2, AL_C);
        if (pill_btn(ID("openurl"), { bx, y + 112, bw * 0.56f - 6, 46 }, L"Открыть", I_EXT, true)) {
            wchar_t* u = wdup_utf8(L_.dc.url[0] ? L_.dc.url : "https://ya.ru/device"); ShellExecuteW(0, L"open", u, 0, 0, SW_SHOWNORMAL); free(u);
        }
        if (pill_btn(ID("copycode"), { bx + bw * 0.56f + 6, y + 112, bw * 0.44f - 6, 46 }, L"Копировать", I_COPY)) { clip_set(code); toast(L"Код скопирован", I_COPY); }
        free(code);
        double left = L_.dc.expires - (ui.t - L_.t_code);
        wchar_t tl[64], st[120]; fmt_time(tl, 64, Max(0.0, left)); swprintf(st, 120, L"Ждём подтверждения · код действует %s", tl);
        spinner(bx + 10, y + 188, 7, C_LAV);
        text(F_SMALL, st, bx + 26, y + 178, bw - 26, 20, C_TXT2);
        ui_wake_in(1.0);
        if (pill_btn(ID("cancelcode"), { cx - 62, y + 212, 124, 38 }, L"Отмена")) { L_.step = 0; }
    } else {
        if (pill_btn(ID("loginya"), { bx, y + 10, bw, 50 }, L_.busy ? L"Подключаемся…" : L"Войти через Яндекс", L_.busy ? -1 : I_USER, true, !L_.busy)) login_start_device();
        if (pill_btn(ID("logintok"), { bx, y + 72, bw, 44 }, L"Войти по токену", I_KEY)) { L_.token_mode = true; ui.focus = ID("tokenfield"); L_.err[0] = 0; }
        text(F_WRAPS, L"Вход по коду на ya.ru/device — пароль вводится только на сайте Яндекса. Для полных треков нужен Яндекс Плюс.", bx, y + 132, bw, 0, C_TXT3, AL_C);
    }
    if(can_offline && pill_btn(ID("login_offline"),{c.x+48,c.b()-62,c.w-96,42},L"Слушать скачанное",I_DOWNLOAD)) { start_session(true); nav_go(P_DOWNLOADS,"","",0,true); }
    if (L_.err[0]) { wchar_t* e = wdup_utf8(L_.err); text(F_WRAPS, e, c.x + 30, c.b() - (can_offline?100:46), c.w - 60, 0, C_ERR, AL_C); free(e); }
    pop_xform(); pop_alpha();
    login_poll_tick();
}
