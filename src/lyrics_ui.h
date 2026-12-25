// Plavno — karaoke lyrics in Now Playing: the text takes the place of the queue card on the right. The active line is big
// and bright, the current word fills left -> right with a cover-tinted gradient, neighbours dim and soften (cheap fake blur).
#define LYR_IDLE   0.80f  // scale of the inactive lines (the layout size is 1)
#define LYR_ACTIVE 1.14f  // the active line grows up to this; a long one only as far as the card is wide
#define LYR_FOCUS  0.45f  // where the active line's centre rests: fraction of the view height (0.5 = exact centre)
#define LYR_LEAD   0.10f  // s: a line lights up slightly ahead of the voice
#define LYR_HOLD   2.8    // s: after a manual scroll the view waits, then follows the song again
#define LYR_BLUR   1.6f   // px: fake blur of the far lines (offset copies)
#define LYR_PLAIN  0.74f  // scale of unsynced text

struct LyRow { wchar_t* s; float w; int c0, c1; };     // one visual row of a line
struct LyPiece { int row; float xa, xb, t0, t1; };      // the part of a word that lies in one row
struct LyLay { int r0, nr, p0, np, tr0, ntr; float h, th; };
static struct LyrUI {
    bool open;                 // Now Playing shows the text on the right (instead of the queue); kept between openings
    Lyrics* L; char id[48]; bool loading; double t_req;
    Lyrics* lru[8]; int nlru;
    char inflight[6][48];
    char tr_inflight[4][48];
    Lyrics* lay_L; float lay_w; int lay_font, font; bool lay_tr; Vec<LyRow> rows, tr_rows; Vec<LyPiece> pcs; Vec<LyLay> ll; Vec<float> Y, S;
    float scroll, manual_y; bool manual, snap; double manual_t;
    double tpos; Track* ttrack;
} g_lyr;

// ---------------- data ----------------
static void lyr_lru_put(Lyrics* L) {
    for (int i = 0; i < g_lyr.nlru; i++) if (!strcmp(g_lyr.lru[i]->id, L->id)) {
        Lyrics* o = g_lyr.lru[i];
        if (o != L) { if (g_lyr.L == o) g_lyr.L = L; if (g_lyr.lay_L == o) g_lyr.lay_L = 0; ly_free(o); }
        memmove(g_lyr.lru + 1, g_lyr.lru, sizeof(Lyrics*) * i); g_lyr.lru[0] = L; return;
    }
    if (g_lyr.nlru == COUNT(g_lyr.lru)) {
        int v = g_lyr.nlru - 1; while (v > 0 && g_lyr.lru[v] == g_lyr.L) v--;
        Lyrics* o = g_lyr.lru[v]; if (g_lyr.lay_L == o) g_lyr.lay_L = 0; if (g_lyr.L == o) g_lyr.L = 0;
        ly_free(o); memmove(g_lyr.lru + v, g_lyr.lru + v + 1, sizeof(Lyrics*) * (g_lyr.nlru - v - 1)); g_lyr.nlru--;
    }
    memmove(g_lyr.lru + 1, g_lyr.lru, sizeof(Lyrics*) * g_lyr.nlru); g_lyr.lru[0] = L; g_lyr.nlru++;
}
static Lyrics* lyr_lru_find(const char* id) { for (int i = 0; i < g_lyr.nlru; i++) if (!strcmp(g_lyr.lru[i]->id, id)) return g_lyr.lru[i]; return 0; }
static bool lyr_inflight(const char* id, int op) { // op: 0 test, 1 add (false: every slot is busy), -1 remove
    for (int i = 0; i < COUNT(g_lyr.inflight); i++) if (g_lyr.inflight[i][0] && !strcmp(g_lyr.inflight[i], id)) { if (op < 0) g_lyr.inflight[i][0] = 0; return true; }
    if (op > 0) for (int i = 0; i < COUNT(g_lyr.inflight); i++) if (!g_lyr.inflight[i][0]) { scopy(g_lyr.inflight[i], 48, id); return true; }
    return false;
}
static bool lyr_tr_inflight(const char* id, int op) {
    for (int i = 0; i < COUNT(g_lyr.tr_inflight); i++) if (g_lyr.tr_inflight[i][0] && !strcmp(g_lyr.tr_inflight[i], id)) { if (op < 0) g_lyr.tr_inflight[i][0] = 0; return true; }
    if (op > 0) for (int i = 0; i < COUNT(g_lyr.tr_inflight); i++) if (!g_lyr.tr_inflight[i][0]) { scopy(g_lyr.tr_inflight[i], 48, id); return true; }
    return false;
}
static void ly_trans_done(Job* jb) {
    LyTransJob* j = (LyTransJob*)jb;
    lyr_tr_inflight(j->id, -1);
    Lyrics* L = lyr_lru_find(j->id);
    if (L) {
        if (j->ok && j->out.n == j->idx.n) {
            for (int k = 0; k < j->idx.n; k++) {
                int li = j->idx[k];
                if (li >= 0 && li < L->lines.n && j->out[k] && j->out[k][0]) {
                    free(L->lines[li].tr);
                    L->lines[li].tr = j->out[k];
                    L->lines[li].tr_len = (int)wcslen(j->out[k]);
                    j->out[k] = 0;
                }
            }
            L->tr_done = true; L->tr_neterr = false;
            if (g_lyr.lay_L == L) g_lyr.lay_L = 0; // force relayout with translation rows
        } else {
            L->tr_neterr = j->neterr;
        }
    }
    for (int i = 0; i < j->src.n; i++) free(j->src[i]);
    for (int i = 0; i < j->out.n; i++) free(j->out[i]);
    j->src.free_(); j->idx.free_(); j->out.free_();
    request_redraw();
}
static void lyr_want_trans(Lyrics* L) {
    if (!L || !S.lyr_trans || L->kind == LY_NONE) return;
    if (!L->tr_tried) { L->tr_tried = true; L->tr_foreign = ly_is_foreign(L); }
    if (!L->tr_foreign || L->tr_done) return;
    if (lyr_tr_inflight(L->id, 0) || !lyr_tr_inflight(L->id, 1)) return;
    LyTransJob* j = job_new<LyTransJob>(ly_trans_run, ly_trans_done);
    scopy(j->id, sizeof j->id, L->id);
    for (int i = 0; i < L->lines.n; i++) {
        LyLine& l = L->lines[i];
        if (!l.gap && l.s && l.len > 0) {
            j->src.push(xwcsdup(l.s));
            j->idx.push(i);
        }
    }
    if (!j->src.n) { lyr_tr_inflight(L->id, -1); L->tr_done = true; j->src.free_(); j->idx.free_(); free(j); return; }
    job_submit(j);
}
static void ly_job_done(Job* jb) {
    LyJob* j = (LyJob*)jb;
    free(j->title); free(j->artists); free(j->album); free(j->version);
    lyr_inflight(j->id, -1);
    if (j->out) {
        j->out->tr_foreign = ly_is_foreign(j->out);
        j->out->tr_tried = true;
        lyr_lru_put(j->out);
        if (!strcmp(j->out->id, g_lyr.id)) { g_lyr.L = j->out; g_lyr.loading = false; g_lyr.t_req = ui.t; }
        if (S.lyr_trans && j->out->tr_foreign) lyr_want_trans(j->out);
    }
    request_redraw();
}
static void lyr_fetch(Track* t) {
    if (lyr_inflight(t->id, 0) || !lyr_inflight(t->id, 1)) return; // on its way already, or too many at once (asked again later)
    LyJob* j = job_new<LyJob>(ly_job_run, ly_job_done);
    scopy(j->id, sizeof j->id, t->id);
    j->title = xwcsdup(t->title ? t->title : L""); j->artists = xwcsdup(t->artists ? t->artists : L"");
    j->album = xwcsdup(t->album ? t->album : L""); j->version = xwcsdup(t->version ? t->version : L"");
    j->dur_ms = t->dur_ms; j->sc = is_sc(t);
    job_submit(j);
}
static void lyr_want(Track* t) {
    const char* id = t ? t->id : "";
    if (strcmp(id, g_lyr.id)) {
        scopy(g_lyr.id, sizeof g_lyr.id, id);
        g_lyr.L = id[0] ? lyr_lru_find(id) : 0;
        g_lyr.loading = false; g_lyr.manual = false; g_lyr.snap = true; g_lyr.t_req = ui.t;
    }
    if (!id[0]) return;
    bool retry = g_lyr.L && g_lyr.L->neterr && ui.t - g_lyr.t_req > 30;
    if ((!g_lyr.L && !g_lyr.loading) || retry) { lyr_fetch(t); g_lyr.loading = true; g_lyr.t_req = ui.t; }
    else if (g_lyr.loading && !g_lyr.L && !lyr_inflight(id, 0)) { lyr_fetch(t); ui_wake_in(0.3); } // every slot was busy a moment ago
}
// the text lives in Now Playing: turning it on opens the player (when something is playing)
static void lyr_open(bool on) {
    if (on && !g_lyr.open) { g_lyr.snap = true; g_lyr.manual = false; }
    g_lyr.open = on;
    if (on && g_np_track) g_np_open = true;
    request_redraw();
}
static void lyr_open_dir() {
    wchar_t d[MAX_PATH]; ly_dir_user(d); CreateDirectoryW(d, 0);
    ShellExecuteW(g_hwnd, L"open", d, 0, 0, SW_SHOWNORMAL);
}
// overlays first, then history (Esc / mouse "back")
static void ui_back() {
    if (g_np_open) g_np_open = false;
    else nav_back();
    request_redraw();
}

// ---------------- layout (once per lyrics + width) ----------------
static float lyr_meas(const wchar_t* s, int n) {
    wchar_t tmp[512]; n = Clamp(n, 0, 511); memcpy(tmp, s, (size_t)n * sizeof(wchar_t)); tmp[n] = 0;
    return n ? text_w(g_lyr.font, tmp) : 0.f;
}
static void lyr_layout_free() {
    for (int i = 0; i < g_lyr.rows.n; i++) free(g_lyr.rows[i].s);
    for (int i = 0; i < g_lyr.tr_rows.n; i++) free(g_lyr.tr_rows[i].s);
    g_lyr.rows.clear(); g_lyr.tr_rows.clear(); g_lyr.pcs.clear(); g_lyr.ll.clear(); g_lyr.lay_L = 0;
}
static float lyr_meas_f(int font, const wchar_t* s, int n) {
    wchar_t tmp[512]; n = Clamp(n, 0, 511); memcpy(tmp, s, (size_t)n * sizeof(wchar_t)); tmp[n] = 0;
    return n ? text_w(font, tmp) : 0.f;
}
static void lyr_layout(Lyrics* L, float W) {
    lyr_layout_free();
    g_lyr.lay_L = L; g_lyr.lay_w = W; g_lyr.lay_font = g_lyr.font; g_lyr.lay_tr = S.lyr_trans;
    float LH = g.line_h[g_lyr.font];
    int tr_font = F_SMALL;
    float TLH = g.line_h[tr_font];
    struct Tok { int a, b, c, row; float x, w; };
    Vec<Tok> tk = {};
    for (int i = 0; i < L->lines.n; i++) {
        LyLine& l = L->lines[i];
        LyLay y; y.r0 = g_lyr.rows.n; y.nr = 0; y.p0 = g_lyr.pcs.n; y.np = 0; y.tr0 = g_lyr.tr_rows.n; y.ntr = 0; y.th = 0;
        if (l.gap) { y.h = LH * 0.78f; g_lyr.ll.push(y); continue; }
        if (!l.len) { y.h = LH * 0.42f; g_lyr.ll.push(y); continue; }
        tk.clear();
        int c = 0, rs = 0, lastb = 0; float x = 0, xend = 0;
        auto close_row = [&](int end, float w) {
            LyRow R; R.c0 = rs; R.c1 = end; R.w = w;
            R.s = (wchar_t*)xmalloc(((size_t)(end - rs) + 1) * sizeof(wchar_t));
            memcpy(R.s, l.s + rs, (size_t)(end - rs) * sizeof(wchar_t)); R.s[end - rs] = 0;
            g_lyr.rows.push(R); y.nr++;
        };
        while (c < l.len) {
            int a = c; while (c < l.len && !ly_sp(l.s[c])) c++;
            int b = c; while (c < l.len && ly_sp(l.s[c])) c++;
            if (b == a) continue;
            float ww = lyr_meas(l.s + a, b - a), wc = c > b ? lyr_meas(l.s + a, c - a) : ww;
            if (x > 0 && x + ww > W) { close_row(lastb, xend); rs = a; x = 0; }
            Tok t = { a, b, c, g_lyr.rows.n, x, ww }; tk.push(t);
            x += wc; lastb = b; xend = t.x + ww;
        }
        close_row(lastb, xend);
        y.h = y.nr * LH;
        // wrap translation row(s) under the original line
        if (S.lyr_trans && l.tr && l.tr_len > 0) {
            int tc = 0, trs = 0, tlastb = 0; float tx = 0, txend = 0;
            auto close_tr = [&](int end, float w) {
                if (end <= trs) return;
                LyRow R; R.c0 = trs; R.c1 = end; R.w = w;
                R.s = (wchar_t*)xmalloc(((size_t)(end - trs) + 1) * sizeof(wchar_t));
                memcpy(R.s, l.tr + trs, (size_t)(end - trs) * sizeof(wchar_t)); R.s[end - trs] = 0;
                g_lyr.tr_rows.push(R); y.ntr++;
            };
            while (tc < l.tr_len) {
                int a = tc; while (tc < l.tr_len && !ly_sp(l.tr[tc])) tc++;
                int b = tc; while (tc < l.tr_len && ly_sp(l.tr[tc])) tc++;
                if (b == a) continue;
                float ww = lyr_meas_f(tr_font, l.tr + a, b - a), wc = tc > b ? lyr_meas_f(tr_font, l.tr + a, tc - a) : ww;
                if (tx > 0 && tx + ww > W) { close_tr(tlastb, txend); trs = a; tx = 0; }
                tx += wc; tlastb = b; txend = tx - (wc - ww);
            }
            close_tr(tlastb, txend);
            if (y.ntr) { y.th = y.ntr * (TLH + 2.f) + 4.f; y.h += y.th; }
        }
        // word pieces: x of segment boundaries (syllables inside a word are measured)
        auto posx = [&](int ci, bool end, int* row) -> float {
            int q = end ? ci - 1 : ci;
            for (int k = 0; k < tk.n; k++) {
                Tok& t = tk[k];
                if (q < t.c || k == tk.n - 1) {
                    *row = t.row;
                    if (ci <= t.a) return end && k > 0 ? (*row = tk[k - 1].row, tk[k - 1].x + tk[k - 1].w) : t.x;
                    if (ci >= t.b) return t.x + t.w;
                    return t.x + lyr_meas(l.s + t.a, ci - t.a);
                }
            }
            *row = y.r0; return 0;
        };
        for (int k = 0; k < l.nseg; k++) {
            LySeg& sg = L->segs[l.seg0 + k];
            int r0, r1; float xa = posx(sg.c0, false, &r0), xb = posx(sg.c1, true, &r1);
            if (r0 == r1) { LyPiece p = { r0, xa, Max(xa, xb), sg.t0, sg.t1 }; g_lyr.pcs.push(p); y.np++; continue; }
            float tt = sg.t0; int total = Max(1, sg.c1 - sg.c0);
            for (int r = r0; r <= r1; r++) {
                LyRow& R = g_lyr.rows[r];
                int a = Max(sg.c0, R.c0), b = Min(sg.c1, R.c1); if (b <= a) continue;
                float dt = (sg.t1 - sg.t0) * (float)(b - a) / total;
                LyPiece p = { r, r == r0 ? xa : 0.f, r == r1 ? xb : R.w, tt, tt + dt }; g_lyr.pcs.push(p); y.np++; tt += dt;
            }
        }
        g_lyr.ll.push(y);
    }
    tk.free_();
}
// how far the voice has got in a row (-1: not yet)
static float lyr_fill(const LyLay& y, int row, float t) {
    float fx = -1;
    for (int k = 0; k < y.np; k++) {
        const LyPiece& p = g_lyr.pcs[y.p0 + k];
        if (p.row != row) continue;
        if (t >= p.t1) fx = p.xb;
        else { if (t > p.t0) fx = g_anim_min ? p.xb : p.xa + (p.xb - p.xa) * (t - p.t0) / Max(0.01f, p.t1 - p.t0); break; } // reduced motion: whole words, no sweep
    }
    return fx;
}

// ---------------- drawing ----------------
static void lyr_text(const wchar_t* s, float x, float y, ID2D1Brush* b) {
    if (!b || !s || !s[0] || g_dry) return;
    TL* t = tl_get(g_lyr.font, s, g_lyr.lay_w + 240);
    if (!t->lay) return;
    D2D();
    t->lay->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    g.dc->DrawTextLayout(D2D1::Point2F(x, y), t->lay, b, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}
static void lyr_text_soft(const wchar_t* s, float x, float y, u32 c, float a, float bl) {
    if (a < 0.004f) return;
    if (bl < 0.2f) { lyr_text(s, x, y, brush(c, a)); return; }
    float k = a * 0.27f; // four copies add up to ~0.9 of the plain text, so blurred lines don't look bolder
    lyr_text(s, x - bl, y, brush(c, k)); lyr_text(s, x + bl, y, brush(c, k));
    lyr_text(s, x, y - bl * 0.7f, brush(c, k)); lyr_text(s, x, y + bl * 0.7f, brush(c, k));
}
static void lyr_grad_cols(u32* c0, u32* c1) { *c0 = mix_col(0xFFFAF7FFu, g_pal[0], 0.26f); *c1 = mix_col(0xFFFFF4FBu, g_pal[1], 0.40f); }
// the sung part: gradient text clipped at the fill edge, the edge itself softened by three thin strips
static void lyr_sung(const LyRow& R, float x, float ry, float LH, float fx, float a) {
    if (fx <= 0 || a < 0.004f) return;
    u32 c0, c1; lyr_grad_cols(&c0, &c1);
    Rect gr = { x, ry, Max(40.f, R.w), LH };
    bool full = fx >= R.w - 0.5f;
    push_alpha(a);
    ID2D1Brush* b = safe_gradient_brush(gr, c0, c1, 1);
    if (full) lyr_text(R.s, x, ry, b);
    else {
        push_clip({ x - 40, ry - LH * 0.3f, fx + 40, LH * 1.6f }); lyr_text(R.s, x, ry, b); pop_clip();
        static const float st[3] = { 0.55f, 0.28f, 0.10f };
        for (int k = 0; k < 3; k++) {
            push_alpha(st[k]); b = safe_gradient_brush(gr, c0, c1, 1);
            push_clip({ x + fx + k * 4.f, ry - LH * 0.3f, 4.f, LH * 1.6f }); lyr_text(R.s, x, ry, b); pop_clip();
            pop_alpha();
        }
    }
    pop_alpha();
}
static void lyr_gap(Rect r, float k /*0 idle .. 1 active*/, float prog, float a) {
    float cy = r.cy(), x0 = r.x + 14;
    float breath = (g_anim_min || k < 0.5f) ? 0.f : 0.10f * sinf((float)fmod(ui.t, 2400.0) * (2 * PI_F / 2.2f));
    float out = prog > 0.86f ? 1.f - smooth01((prog - 0.86f) / 0.14f) : 1.f; // hands over to the next line
    u32 c0, c1; lyr_grad_cols(&c0, &c1);
    for (int i = 0; i < 3; i++) {
        float lit = k * sat(prog * 3.f - i), rad = lerpf(4.2f, 6.2f, k) * (1 + breath) * lerpf(1.f, out, k);
        u32 c = mix_col(cur_skin().light ? C_TXT : 0xFFF3F1F8u, i == 0 ? c0 : i == 1 ? mix_col(c0, c1, 0.5f) : c1, lit);
        fill_circle(x0 + i * 22.f, cy, rad, with_a(c, a * lerpf(0.30f, 1.f, Max(lit, 0.35f * k))));
    }
}
static double lyr_time(const EngState& es) {
    double raw = Max(0.0, es.pos - viz_latency_sec());
    if (es.paused || es.loading || es.buffering || es.track != g_lyr.ttrack) { g_lyr.tpos = raw; g_lyr.ttrack = es.track; return raw; }
    double pred = g_lyr.tpos + ui.rdt;
    if (fabs(raw - pred) > 0.25) pred = raw; else pred += (raw - pred) * 0.2;
    g_lyr.tpos = pred; return pred;
}
static void lyr_lines(Lyrics* L, Rect view, const EngState& es, float ca) {
    float W = view.w - 24, x0 = view.x + 12;
    if (g_lyr.lay_L != L || fabsf(g_lyr.lay_w - W) > 0.5f || g_lyr.lay_font != g_lyr.font || g_lyr.lay_tr != S.lyr_trans) lyr_layout(L, W);
    bool synced = L->kind >= LY_LINE, words = L->kind == LY_WORD;
    bool live = es.track && !es.paused && !strcmp(es.track->id, L->id);
    float tnow = synced && es.track && !strcmp(es.track->id, L->id) ? (float)lyr_time(es) : -1.f;
    int n = L->lines.n, act = -1;
    if (synced) for (int i = 0; i < n; i++) { if (L->lines[i].t0 <= tnow + LYR_LEAD) act = i; else break; }
    float LH = g.line_h[g_lyr.font], gapv = LH * 0.50f;
    g_lyr.Y.reserve(n + 1); g_lyr.S.reserve(n + 1); g_lyr.Y.n = g_lyr.S.n = n;
    u64 base = IDi(ID("lyrs"), (i64)fnv64s(L->id));
    auto act_scale = [&](int i) -> float { // as big as LYR_ACTIVE allows without leaving the card
        const LyLay& q = g_lyr.ll[i]; float mw = 1.f;
        for (int r = 0; r < q.nr; r++) mw = Max(mw, g_lyr.rows[q.r0 + r].w);
        return q.nr ? Clamp(W / mw, 1.f, LYR_ACTIVE) : 1.f;
    };
    float y = 0;
    for (int i = 0; i < n; i++) {
        float tg = !synced ? LYR_PLAIN : i == act ? act_scale(i) : LYR_IDLE;
        float s = synced ? anim(IDi(base, i), tg, 0.46f, 0.92f) : tg;
        if (g_lyr.snap) { anim_set(IDi(base, i), tg); s = tg; }
        g_lyr.S[i] = s; g_lyr.Y[i] = y;
        y += g_lyr.ll[i].h * s + gapv * (synced ? lerpf(0.92f, 1.2f, sat((s - LYR_IDLE) / (1 - LYR_IDLE))) : 0.55f);
    }
    float content = y;
    if (L->credits && L->credits[0]) content += 60;
    // scrolling: follows the song, the wheel takes over for a few seconds
    float focus = view.h * LYR_FOCUS;
    int fi = act >= 0 ? act : 0;
    float auto_y = n ? g_lyr.Y[fi] + g_lyr.ll[fi].h * g_lyr.S[fi] * 0.5f - focus : 0;
    float pad = Min(72.f, view.h * 0.12f); // unsynced text starts below the top fade
    float lo = synced ? (n ? g_lyr.ll[0].h * 0.5f - focus : 0) : -pad, hi = synced ? Max(lo, content - focus) : Max(-pad, content - view.h + 48);
    if (mouse_in(view) && ui.wheel != 0 && !ui.consumed_wheel) {
        if (!g_lyr.manual) g_lyr.manual_y = g_lyr.scroll;
        g_lyr.manual_y -= ui.wheel * 0.9f; g_lyr.manual = true; g_lyr.manual_t = ui.t; ui.consumed_wheel = true;
    }
    if (!synced && !g_lyr.manual) { g_lyr.manual = true; g_lyr.manual_y = lo; }
    g_lyr.manual_y = Clamp(g_lyr.manual_y, lo, hi);
    if (synced && g_lyr.manual) { double left = LYR_HOLD - (ui.t - g_lyr.manual_t); if (left <= 0) g_lyr.manual = false; else ui_wake_in(left + 0.01); }
    float target = g_lyr.manual ? g_lyr.manual_y : auto_y;
    float sc = animp(ID("lyrscroll"), target, g_lyr.manual ? 0.26f : 0.62f, 1.f);
    if (g_lyr.snap) { anim_set(ID("lyrscroll"), target); sc = target; g_lyr.snap = false; }
    g_lyr.scroll = sc;
    // pacing: word fill and the breather run at 30 fps (15 in the background); line sync only wakes for the next line
    if (live && synced && !g_anim_min) {
        bool busy = words || (act >= 0 && L->lines[act].gap);
        if (busy) ui_wake_in(ui.win_focused ? 1.0 / 30 : 1.0 / 15);
        else if (act + 1 < n) ui_wake_in(Max(0.005, (double)(L->lines[act + 1].t0 - LYR_LEAD - tnow)));
    } else if (live && synced) { // reduced motion: wake only for the next word or line
        double nx = act + 1 < n ? (double)L->lines[act + 1].t0 - LYR_LEAD : 1e9;
        if (words && act >= 0) {
            const LyLine& al = L->lines[act];
            for (int q = 0; q < al.nseg; q++) { float st = L->segs[al.seg0 + q].t0; if (st > tnow) { nx = Min(nx, (double)st); break; } }
        }
        if (nx < 1e8) ui_wake_in(Max(0.005, nx - tnow));
    }
    // spotlight behind the active line
    if (act >= 0 && synced && !L->lines[act].gap) {
        float ly = view.y + g_lyr.Y[act] - sc, lh = g_lyr.ll[act].h * g_lyr.S[act];
        float k = sat((g_lyr.S[act] - LYR_IDLE) / (1 - LYR_IDLE));
        radial(x0 + Min(W, 520.f) * 0.42f, ly + lh * 0.5f, Min(W, 560.f) * 0.62f, lh * 0.5f + 70, with_a(g_pal[0], 0.10f * k * ca), g_pal[0] & 0xFFFFFFu);
    }
    push_clip({ view.x - 30, view.y - 6, view.w + 60, view.h + 12 });
    for (int i = 0; i < n; i++) {
        LyLine& l = L->lines[i]; LyLay& ly = g_lyr.ll[i];
        float s = g_lyr.S[i], lh = ly.h * s, top = view.y + g_lyr.Y[i] - sc;
        if (top + lh < view.y - 20 || top > view.b() + 20) continue;
        float mid = top + lh * 0.5f;
        float ef = smooth01((mid - view.y + 10) / 80.f) * smooth01((view.b() - mid + 6) / 96.f);
        if (ef < 0.004f) continue;
        float k = synced ? sat((s - LYR_IDLE) / (1 - LYR_IDLE)) : 1.f;
        bool past = synced && act >= 0 && i < act;
        float dim = synced ? (past ? lerpf(0.34f, 0.50f, g_ny) : lerpf(0.46f, 0.64f, g_ny)) : 0.84f; // lighter frosty background: more ink
        float dist = act >= 0 ? fabsf((float)(i - act)) : (float)(i + 1);
        float bl = synced ? LYR_BLUR * sat((dist - 0.6f) / 2.4f) * (1 - k) : 0.f;
        // hover + click-to-seek
        if (synced && g_lyr.open && g_np_open) {
            Rect hit = { view.x - 6, top - gapv * 0.4f, view.w + 12, lh + gapv * 0.8f };
            u64 hid = IDi(ID("lyrl"), i);
            int f = ui_button(hid, hit);
            float h = hover_t(hid, (f & B_HOVER) != 0);
            if (h > 0.01f) fill_rrect(hit, 18, with_a(0x12FFFFFFu, h * ef * ca));
            if (f & B_HOVER) bl *= 1 - h;
            if (f & B_CLICK) { eng_seek(Max(0.0, (double)l.t0 + 0.01)); g_lyr.manual = false; g_lyr.tpos = l.t0; request_redraw(); }
        }
        float a = ef * ca;
        if (l.gap) {
            float prog = act == i ? sat((tnow - l.t0) / Max(0.1f, l.t1 - l.t0)) : 0.f;
            push_xform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(x0, top)));
            lyr_gap({ x0, top, 80, ly.h }, act == i ? k : 0.f, prog, a);
            pop_xform();
            continue;
        }
        if (!l.len) continue;
        push_xform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(x0, top)));
        for (int r = 0; r < ly.nr; r++) {
            LyRow& R = g_lyr.rows[ly.r0 + r];
            float ry = top + r * LH;
            if (!synced) { lyr_text(R.s, x0, ry, brush(C_TXT, dim * a)); continue; }
            bool wl = words && ly.np > 0;
            float base_a = wl ? lerpf(dim, lerpf(0.40f, 0.56f, g_ny), k) : dim * (1 - k);
            lyr_text_soft(R.s, x0, ry, C_TXT, base_a * a, bl);
            if (k > 0.004f) {
                float fx = wl ? lyr_fill(ly, ly.r0 + r, tnow) : R.w;
                lyr_sung(R, x0, ry, LH, fx, k * a);
            }
        }
        if (S.lyr_trans && ly.ntr > 0) {
            float TLH = g.line_h[F_SMALL];
            float tr_a = (synced ? lerpf(dim * 0.78f, 0.88f, k) : 0.68f) * a;
            u32 tr_col = synced && k > 0.25f ? mix_col(C_TXT2, C_LAV2, k * 0.35f) : C_TXT2;
            float ty = top + ly.nr * LH + 2.f;
            for (int r = 0; r < ly.ntr; r++) {
                LyRow& TR = g_lyr.tr_rows[ly.tr0 + r];
                if (!g_dry) {
                    TL* tl = tl_get(F_SMALL, TR.s, g_lyr.lay_w + 240);
                    if (tl->lay) {
                        D2D();
                        tl->lay->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                        g.dc->DrawTextLayout(D2D1::Point2F(x0, ty + r * (TLH + 2.f)), tl->lay, brush(tr_col, tr_a), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
                    }
                }
            }
        }
        pop_xform();
    }
    if (L->credits && L->credits[0]) {
        float cy = view.y + content - 44 - sc;
        if (cy > view.y && cy < view.b()) text(F_SMALL, L->credits, x0, cy, W, 20, with_a(C_TXT3, ca * smooth01((view.b() - cy) / 60.f)));
    }
    pop_clip();
}
// Now Playing, right side: the text in place of the queue. p is the card as it is now (it morphs from the queue card),
// wf the width it settles at: the lines are laid out once for that width and clipped while the card grows.
static void lyr_panel(Rect p, float wf, float a, Track* tr) {
    if (a < 0.004f || !tr) return;
    EngState es = fes();
    lyr_want(tr);
    // the next song's text is fetched ahead, so a track change doesn't show a loader
    if (es.track && es.dur > 0 && (es.pos > es.dur * 0.6 || es.dur - es.pos < 30)) {
        Track* nx = q_peek_next();
        if (nx && nx != es.track && nx->id[0] && !lyr_lru_find(nx->id) && !lyr_inflight(nx->id, 0)) lyr_fetch(nx);
    }
    Lyrics* L = g_lyr.L;
    bool has = L && L->kind != LY_NONE;
    // no caption: the lines use the whole card
    Rect view = { p.x + 10, p.y + 18, wf - 20, p.h - 26 };
    ui_push_clip({ p.x, p.y + 6, p.w, p.h - 12 });
    float fa = anim_from(IDi(ID("lyrfade"), (i64)fnv64s(g_lyr.id) ^ (L ? (i64)(uintptr_t)L : 0)), 0.f, 1.f, 0.42f, 1.f);
    if (has) {
        if (!L->tr_tried) { L->tr_tried = true; L->tr_foreign = ly_is_foreign(L); }
        if (S.lyr_trans && L->tr_foreign && !L->tr_done) lyr_want_trans(L);
        g_lyr.font = view.w - 24 < 440 ? F_LYRS : F_LYR; // narrower card: a size smaller, so lines don't break every two words
        push_alpha(fa);
        lyr_lines(L, view, es, a * fa);
        if (L->tr_foreign) {
            bool busy = lyr_tr_inflight(L->id, 0);
            const wchar_t* tl = busy ? L"Переводим…" : S.lyr_trans ? L"Перевод вкл" : L"Перевод";
            float bw = busy ? 114.f : S.lyr_trans ? 116.f : 94.f;
            Rect br = { p.r() - bw - 14, p.y + 12, bw, 30 };
            u64 bid = ID("lyrtrans_btn");
            int bf = ui_button(bid, br);
            float bh = hover_t(bid, (bf & B_HOVER) != 0);
            fill_rrect(br, 15, with_a(S.lyr_trans ? mix_col(SK(lav, 0x40), SK(lav2, 0x58), bh) : mix_col(0x381C1B24u, 0x582E2D38u, bh), a * fa));
            stroke_rrect(br, 15, with_a(S.lyr_trans ? SK(lav2, 0x60) : 0x26FFFFFFu, a * fa), 1);
            text(F_TINY, tl, br.x, br.y, br.w, br.h, with_a(S.lyr_trans ? C_LAV2 : C_TXT2, a * fa), AL_C);
            if (bf & B_CLICK) {
                S.lyr_trans = !S.lyr_trans;
                settings_changed();
                g_lyr.lay_L = 0;
                if (S.lyr_trans && !L->tr_done) lyr_want_trans(L);
                request_redraw();
            }
        }
        pop_alpha();
    } else if (L || !g_lyr.loading) {
        Rect v = { p.x + 28, view.y, p.w - 56, view.h };
        float cy = v.y + v.h * 0.40f;
        bool instr = L && L->instrumental, net = L && L->neterr;
        const wchar_t* s2 = instr ? L"Похоже, это инструментальная композиция" : net ? L"Нет связи с сервисами текстов — попробуем ещё раз чуть позже" : L"Можно добавить свой .lrc, .ttml или .txt — он появится здесь";
        float sh = text_h(F_WRAP, s2, v.w);
        push_alpha(a * fa);
        icon(I_LYRICS, v.cx(), cy - 58, 44, C_TXT3, false, 1.7f);
        text(F_H2, L"Текст пока недоступен", v.x, cy - 14, v.w, 30, C_TXT, AL_C);
        text(F_WRAP, s2, v.x, cy + 24, v.w, 0, C_TXT2, AL_C);
        if (!instr && !net && pill_btn(ID("lyrdir"), { v.cx() - 98, cy + 24 + sh + 22, 196, 44 }, L"Папка с текстами", I_FOLDER)) lyr_open_dir();
        pop_alpha();
    } else if (ui.t - g_lyr.t_req > 0.25) {
        static const float ws[5] = { 0.66f, 0.48f, 0.80f, 0.56f, 0.38f };
        float y0 = view.y + view.h * 0.30f;
        push_alpha(a);
        for (int i = 0; i < 5; i++) skeleton({ view.x + 12, y0 + i * 52.f, (Min(view.w, p.w - 20) - 24) * ws[i], 24 }, 12);
        pop_alpha();
    } else ui_wake_in(0.26);
    ui_pop_clip();
}
