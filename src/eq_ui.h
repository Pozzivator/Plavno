// Plavno — equalizer sheet. Controls are shared by the player and Settings.
#pragma once
static const wchar_t* eq_preset_names[] = {
    L"Ровно", L"Бас", L"Вокал", L"Электро", L"Рок", L"Акустика", L"Классика", L"Свой"
};
static const float eq_presets[7][EQ_N] = {
    { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { 6, 5, 3, 1, 0, 0, 0, 0, 0, 0 },
    { -3, -2, -1, 0, 1, 3, 3, 1, 0, -1 },
    { 4, 4, 2, 0, -2, 0, 1, 3, 3, 2 },
    { 3, 2, 1, -1, -2, 1, 3, 3, 2, 1 },
    { 1, 1, 0, 1, 2, 2, 1, 1, 2, 2 },
    { 0, 0, 0, 0, -1, -1, 0, 1, 2, 2 }
};
static int g_eq_focus = -1;
static void eq_choose(int i) {
    S.eq_preset = Clamp(i, 0, 7);
    if (i < 7) { for (int b = 0; b < EQ_N; b++) S.eq_gain[b] = eq_presets[i][b]; S.eq_pre = 0; }
    else if (S.eq_have_custom) { memcpy(S.eq_gain,S.eq_custom,sizeof S.eq_gain); S.eq_pre=S.eq_custom_pre; }
    else { memcpy(S.eq_custom,S.eq_gain,sizeof S.eq_gain); S.eq_custom_pre=S.eq_pre; S.eq_have_custom=true; }
    S.eq_on = true; settings_changed(); request_redraw();
}
static void eq_manual() {
    S.eq_preset=7; S.eq_on=true; S.eq_have_custom=true;
    memcpy(S.eq_custom,S.eq_gain,sizeof S.eq_gain); S.eq_custom_pre=S.eq_pre;
    settings_changed(); request_redraw();
}
static bool eq_band_slider(int b, float x, float y, float h, bool enabled) {
    u64 id = IDi(ID("eqband"), b);
    Rect hit = { x-25, y-8, 50, h+16 };
    int f = ui_button(id, hit);
    bool dragging = ui.active == id && ui.ldown, changed = false;
    if (f & B_PRESS) g_eq_focus = b;
    if (f & B_DBL) { S.eq_gain[b] = 0; changed = true; }
    else if ((f & B_PRESS) || dragging) {
        float v = 12.f - 24.f * sat((ui.my-y)/h);
        v = roundf(v*2.f)/2.f;
        if (v != S.eq_gain[b]) { S.eq_gain[b] = v; changed = true; }
    }
    if ((f & B_HOVER) && ui.wheel != 0 && !ui.consumed_wheel) {
        S.eq_gain[b] = Clamp(S.eq_gain[b] + (ui.wheel > 0 ? 0.5f : -0.5f), -12.f, 12.f);
        ui.consumed_wheel = true; g_eq_focus = b; changed = true;
    }
    float hv = hover_t(id, f & B_HOVER), v = S.eq_gain[b];
    float ky = y + (12-v)/24.f*h, z = y+h*0.5f;
    float sy = Min(ky, z), sh = Max(2.f, fabsf(ky-z));
    u32 col = enabled ? C_LAV : C_TXT3;
    fill_rrect({ x-2, y, 4, h }, 2, 0x20FFFFFFu);
    fill_rrect({ x-2, sy, 4, sh }, 2, with_a(col, 0.76f));
    line(x-5, z, x+5, z, 0x70FFFFFFu, 1);
    if (g_eq_focus == b && g_eq_open) stroke_rrect({ x-22, y-8, 44, h+16 }, 12, SK(lav, 0x38), 1);
    if (dragging) {
        GlassStyle st = glass_style(GS_LENS); st.zoom = 1.05f; st.refract = 4; st.bevel = 7;
        st.tint = SK(lav, 0x6C); st.chroma = 0.45f;
        glass_rrect({ x-19, ky-12, 38, 24 }, 12, st);
        fill_rrect({ x-6, ky-1, 12, 2 }, 1, C_TXT);
    } else {
        GlassStyle rest=glass_style(GS_CLEAR); rest.tint=enabled?0xA6D5C9F7u:0x88958F9Fu;
        rest.refract=3; rest.bevel=4; rest.zoom=1.03f; rest.rim=1.2f; rest.shadow=0;
        glass_rrect({x-14,ky-7,28,14},7,gs_glow(rest,{x-14,ky-7,28,14},hv));
        line(x-6,ky-2,x+6,ky-2,0x88FFFFFFu,.8f);
    }
    return changed;
}
static void eq_curve(Rect r, bool enabled) {
    if (g_dry) return;
    static EqParams previous;
    static ID2D1PathGeometry* path;
    static float pw, ph;
    static int prate;
    EqParams p = eq_settings(); int rate = g_eng.rate ? g_eng.rate : 48000;
    bool update = !path || !eq_same(previous, p) || pw != r.w || ph != r.h || prate != rate;
    if (update) {
        SAFE_RELEASE(path);
        previous = p; pw = r.w; ph = r.h; prate = rate;
        if (SUCCEEDED(g.f->CreatePathGeometry(&path))) {
            ID2D1GeometrySink* sink = 0;
            if (SUCCEEDED(path->Open(&sink))) {
                for (int i = 0; i <= 180; i++) {
                    double f = eq_freq[0] * pow(512.0, i/180.0);
                    float db = (float)eq_response_db(p, f, rate);
                    D2D1_POINT_2F pt = D2D1::Point2F(r.w*i/180.f, r.h*(0.5f-Clamp(db, -15.f, 15.f)/30.f));
                    if (!i) sink->BeginFigure(pt, D2D1_FIGURE_BEGIN_HOLLOW); else sink->AddLine(pt);
                }
                sink->EndFigure(D2D1_FIGURE_END_OPEN); sink->Close(); sink->Release();
            }
        }
    }
    for (int i = -1; i <= 1; i++) {
        float y = r.cy() + i*r.h*0.4f;
        line(r.x, y, r.r(), y, i ? 0x10FFFFFFu : 0x25FFFFFFu, 1);
    }
    text(F_TINY, L"+12", r.x-36, r.y-3, 28, 16, C_TXT3);
    text(F_TINY, L"0", r.x-36, r.cy()-8, 28, 16, C_TXT3, AL_R);
    text(F_TINY, L"−12", r.x-36, r.b()-13, 28, 16, C_TXT3);
    if (path) {
        D2D();
        push_translate(r.x, r.y);
        g.dc->DrawGeometry(path, brush(with_a(enabled ? C_LAV : C_TXT3, 0.10f)), 7, g.round_stroke);
        g.dc->DrawGeometry(path, brush(enabled ? C_LAV2 : C_TXT3), 1.8f, g.round_stroke);
        pop_xform();
    }
}
static void eq_overlay() {
    float a = anim(ID("eq_sheet"), g_eq_open ? 1.f : 0.f, 0.38f, 1.f);
    if (a < 0.002f) { lg.saved_valid = false; return; }
    if (g_eq_open && !lg.saved_valid) lg_save_backdrop();
    Rect full = { 0, 0, g.w, g.h };
    ui_block(full, ID("eqblock")); nodrag(full);
    float w = Min(864.f, g.w-48), h = Min(584.f, g.h-96);
    Rect p = { (g.w-w)*0.5f, Max(72.f, (g.h-h)*0.5f), w, h };
    if (g_eq_open && ui.lpress && !p.has(ui.mx, ui.my)) { g_eq_open = false; g_eq_focus = -1; }
    if (g_eq_open && !ui.ctrl) for (int i = 0; i < ui.nkeys; i++) {
        int k = ui.keys[i];
        if (k == VK_LEFT) g_eq_focus = Max(0, g_eq_focus-1);
        else if (k == VK_RIGHT || k == VK_TAB) g_eq_focus = (g_eq_focus+1)%EQ_N;
        else if ((k == VK_UP || k == VK_DOWN) && g_eq_focus >= 0) {
            int b = g_eq_focus; S.eq_gain[b] = Clamp(S.eq_gain[b]+(k == VK_UP ? 0.5f : -0.5f), -12.f, 12.f); eq_manual();
        } else if (k == VK_HOME && g_eq_focus >= 0) { S.eq_gain[g_eq_focus] = 0; eq_manual(); }
    }
    fill_rect(full, with_a(0xFF08070Du, a*0.62f));
    push_alpha(a); push_translate(0, (1-a)*12);
    GlassStyle st = glass_style(GS_PANEL);
    st.tint = 0xD223222Cu; st.frost = 0.95f; st.blur = 18; st.rim = 0.8f; st.refract = 3;
    st.shadow = 0.45f; st.shadow_blur = 32; st.shadow_dy = 14;
    glass_rrect(p, 28, st);
    text(F_TITLE, L"Эквалайзер", p.x+28, p.y+18, w-390, 42, C_TXT);
    text(F_SMALL, L"10 полос · звук меняется сразу", p.x+30, p.y+60, w-140, 20, C_TXT2);
    text(F_SMALL, S.eq_on ? L"Включён" : L"Выключен", p.r()-266, p.y+28, 90, 36, C_TXT2, AL_R);
    if (toggle(ID("eq_on"), { p.r()-164, p.y+28, 64, 36 }, &S.eq_on)) settings_changed();
    if (gbtn(ID("eq_close"), { p.r()-64, p.y+25, 36, 36 }, I_X, C_TXT2, 17, false, GS_BUTTON)) { g_eq_open = false; g_eq_focus = -1; }
    int preset = S.eq_preset;
    if (segmented(ID("eq_presets"), { p.x+24, p.y+94, w-48, 38 }, eq_preset_names, 8, &preset)) eq_choose(preset);
    float chart_h = h < 560 ? 62.f : 82.f;
    float x0 = p.x+62, bandw = (w-124)/9.f;
    eq_curve({ x0, p.y+150, w-124, chart_h }, S.eq_on);
    float top = p.y+150+chart_h+34, bottom = p.b()-148;
    static const wchar_t* hz[] = { L"31", L"63", L"125", L"250", L"500", L"1к", L"2к", L"4к", L"8к", L"16к" };
    bool changed = false;
    for (int b = 0; b < EQ_N; b++) {
        float x = x0+b*bandw; wchar_t db[24]; float v = S.eq_gain[b];
        if (fabsf(v) < 0.05f) wcscpy(db, L"0"); else swprintf(db, 24, L"%+.1f", v);
        text(F_SMALLB, db, x-31, top-28, 62, 20, S.eq_on ? C_LAV2 : C_TXT3, AL_C);
        if (eq_band_slider(b, x, top, bottom-top, S.eq_on)) changed = true;
        text(F_SMALLB, hz[b], x-29, bottom+16, 58, 20, C_TXT2, AL_C);
    }
    if (changed) eq_manual();
    float fy = p.b()-82;
    sep(p.x+28, fy-17, w-56);
    text(F_SMALLB, L"Предусиление", p.x+30, fy, 106, 28, C_TXT2);
    if (slider(ID("eq_pre"), { p.x+146, fy+4, 140, 20 }, &S.eq_pre, -12, 6, C_LAV, 2)) { S.eq_pre = roundf(S.eq_pre*2.f)*0.5f; eq_manual(); }
    wchar_t pre[40]; swprintf(pre, 40, L"%+.1f дБ", S.eq_pre);
    text(F_SMALLB, pre, p.x+300, fy, 74, 28, C_LAV2);
    text(F_SMALL, L"Автоуровень", p.x+397, fy, 94, 28, C_TXT2);
    if (toggle(ID("eq_auto"), { p.x+496, fy-4, 64, 36 }, &S.eq_auto)) settings_changed();
    static EqParams trim_params; static int trim_rate; static float trim;
    EqParams ep = eq_settings(); int rate = g_eng.rate ? g_eng.rate : 48000;
    if (trim_rate != rate || !eq_same(trim_params, ep)) { trim = eq_trim_db(ep, rate); trim_params = ep; trim_rate = rate; }
    if (S.eq_auto && trim > 0.1f) {
        wchar_t t[40]; swprintf(t, 40, L"−%.1f дБ", trim);
        text(F_TINY, t, p.x+568, fy, 70, 28, C_TXT3);
    }
    if (pill_btn(ID("eq_reset"), { p.r()-140, fy-3, 110, 34 }, L"Сбросить", I_REFRESH)) { eq_choose(0); g_eq_focus = -1; }
    text(F_SMALL, L"Колесо — точнее · двойной щелчок — 0 дБ · ←/→ и ↑/↓ — полосы", p.x+30, p.b()-32, w-60, 20, C_TXT3);
    pop_xform(); pop_alpha();
}