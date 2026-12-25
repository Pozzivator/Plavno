// Plavno — Desktop Widget: borderless translucent glass card on top of the wallpaper
// showing real album cover art, track title/artist, live synced lyric line (+ translation),
// crisp vector playback buttons, and a clickable track progress bar.
// Uses UpdateLayeredWindow + Direct2D DC render target: minimal CPU, zero extra swapchain.
#pragma once
#ifndef __linux__

static const wchar_t* kWidgetClass = L"PlavnoDesktopWidget";
static struct DesktopWidget {
    HWND hwnd;
    HDC memdc;
    HBITMAP bmp;
    HBITMAP oldbmp;
    int px_w, px_h;
    float dpi;
    ID2D1DCRenderTarget* rt;
    IDWriteTextFormat* f_title;
    IDWriteTextFormat* f_sub;
    IDWriteTextFormat* f_lyr;
    IDWriteTextFormat* f_tr;
    IDWriteTextFormat* f_time;
    ID2D1Bitmap* cover_bmp;
    char cover_id[48];
    bool hover;
    int hover_btn; // 0 none, 1 prev, 2 play, 3 next
    bool hover_seek;
    bool dragging;
    POINT drag_off;
    bool tracking;
    // dirty tracking
    char last_tid[48];
    wchar_t last_lyr[256];
    wchar_t last_tr[256];
    bool last_paused, last_hover, last_hseek;
    int last_btn, last_prog_px;
    int last_sec;
    bool last_top;
} g_wid;

static const int WID_W = 436;
static const int WID_H = 128;

static D2D1_RECT_F wid_seek_rect() {
    return D2D1::RectF(110.f, 102.f, WID_W - 18.f, 114.f);
}

static RECT wid_btn_rect(int idx) {
    // sleek glass pill controls on the top-right
    int xs[3] = { WID_W - 118, WID_W - 82, WID_W - 44 };
    int ws[3] = { 28, 32, 28 };
    int hs[3] = { 28, 32, 28 };
    int cy = 30;
    RECT r = { xs[idx], cy - hs[idx] / 2, xs[idx] + ws[idx], cy + hs[idx] / 2 };
    return r;
}

static void wid_free_res() {
    SAFE_RELEASE(g_wid.cover_bmp);
    SAFE_RELEASE(g_wid.rt);
    SAFE_RELEASE(g_wid.f_title);
    SAFE_RELEASE(g_wid.f_sub);
    SAFE_RELEASE(g_wid.f_lyr);
    SAFE_RELEASE(g_wid.f_tr);
    SAFE_RELEASE(g_wid.f_time);
    if (g_wid.memdc) {
        if (g_wid.oldbmp) { SelectObject(g_wid.memdc, g_wid.oldbmp); g_wid.oldbmp = 0; }
        DeleteDC(g_wid.memdc); g_wid.memdc = 0;
    }
    if (g_wid.bmp) { DeleteObject(g_wid.bmp); g_wid.bmp = 0; }
    g_wid.cover_id[0] = 0;
}

static bool wid_ensure_res() {
    if (!g_wid.hwnd || !g.f || !g.dw) return false;
    float dpi = g.base_dpi > 0 ? g.base_dpi : 96.f;
    float s = dpi / 96.f;
    int pw = (int)roundf(WID_W * s), ph = (int)roundf(WID_H * s);
    if (g_wid.rt && g_wid.px_w == pw && g_wid.px_h == ph && fabsf(g_wid.dpi - dpi) < 0.5f) return true;
    wid_free_res();
    g_wid.dpi = dpi; g_wid.px_w = pw; g_wid.px_h = ph;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = pw;
    bi.bmiHeader.biHeight = -ph;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = 0;
    HDC sdc = GetDC(0);
    g_wid.memdc = CreateCompatibleDC(sdc);
    g_wid.bmp = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, 0, 0);
    ReleaseDC(0, sdc);
    if (!g_wid.memdc || !g_wid.bmp) { wid_free_res(); return false; }
    g_wid.oldbmp = (HBITMAP)SelectObject(g_wid.memdc, g_wid.bmp);
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        dpi, dpi, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT);
    if (FAILED(g.f->CreateDCRenderTarget(&props, &g_wid.rt)) || !g_wid.rt) { wid_free_res(); return false; }
    const wchar_t* fn = L"Segoe UI";
    g.dw->CreateTextFormat(fn, 0, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.5f, L"ru-ru", &g_wid.f_title);
    g.dw->CreateTextFormat(fn, 0, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.f, L"ru-ru", &g_wid.f_sub);
    g.dw->CreateTextFormat(fn, 0, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.5f, L"ru-ru", &g_wid.f_lyr);
    g.dw->CreateTextFormat(fn, 0, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 11.f, L"ru-ru", &g_wid.f_tr);
    g.dw->CreateTextFormat(fn, 0, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 10.f, L"ru-ru", &g_wid.f_time);
    IDWriteTextFormat* fmts[5] = { g_wid.f_title, g_wid.f_sub, g_wid.f_lyr, g_wid.f_tr, g_wid.f_time };
    for (int i = 0; i < 5; i++) {
        if (!fmts[i]) continue;
        fmts[i]->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        if (i < 4) {
            DWRITE_TRIMMING tr = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
            IDWriteInlineObject* ell = 0;
            if (SUCCEEDED(g.dw->CreateEllipsisTrimmingSign(fmts[i], &ell))) { fmts[i]->SetTrimming(&tr, ell); ell->Release(); }
        }
    }
    return true;
}

static void wid_sync_cover(Track* t) {
    const char* id = t ? t->id : "";
    if (!strcmp(id, g_wid.cover_id) && (g_wid.cover_bmp || !t || !t->cover)) return;
    SAFE_RELEASE(g_wid.cover_bmp);
    scopy(g_wid.cover_id, sizeof g_wid.cover_id, id);
    if (!t || !t->cover || !g_wid.rt) return;
    // Trigger download/cache via the app's image pipeline so it's always fetched
    img_req(t->cover, 200);
    IWICImagingFactory* wf = wic();
    if (!wf) return;
    u8* data = 0; size_t sz = 0;
    wchar_t local[MAX_PATH];
    if (download_local_cover(t->cover, local)) file_read_all(local, &data, &sz);
    // Look up the exact cached file written by gfx.h: cover_disk_path(uri, sc, path)
    if (!data) {
        static const int try_sz[] = { 200, 300, 400, 100, 600, 1000, 50, 800 };
        for (int i = 0; i < COUNT(try_sz) && !data; i++) {
            wchar_t path[MAX_PATH];
            cover_disk_path(t->cover, try_sz[i], path);
            if (!file_read_all(path, &data, &sz) || sz < 16) { free(data); data = 0; sz = 0; }
        }
    }
    if (!data) {
        // Not downloaded yet: clear cover_id so next tick retries as soon as it finishes caching
        g_wid.cover_id[0] = 0;
        return;
    }
    IWICStream* st = 0; IWICBitmapDecoder* dec = 0; IWICBitmapFrameDecode* fr = 0; IWICFormatConverter* cv = 0;
    if (SUCCEEDED(wf->CreateStream(&st)) && SUCCEEDED(st->InitializeFromMemory(data, (DWORD)sz))) {
        if (SUCCEEDED(wf->CreateDecoderFromStream(st, 0, WICDecodeMetadataCacheOnDemand, &dec)) &&
            SUCCEEDED(dec->GetFrame(0, &fr)) &&
            SUCCEEDED(wf->CreateFormatConverter(&cv)) &&
            SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, 0, 0.f, WICBitmapPaletteTypeCustom))) {
            g_wid.rt->CreateBitmapFromWicBitmap(cv, 0, &g_wid.cover_bmp);
        }
    }
    SAFE_RELEASE(cv); SAFE_RELEASE(fr); SAFE_RELEASE(dec); SAFE_RELEASE(st);
    free(data);
    if (!g_wid.cover_bmp) g_wid.cover_id[0] = 0;
}

static void wid_get_lyric(Track* t, double pos, wchar_t* out_lyr, int lcap, wchar_t* out_tr, int tcap) {
    out_lyr[0] = 0; out_tr[0] = 0;
    if (!t || !g_lyr.L || strcmp(g_lyr.L->id, t->id) || g_lyr.L->kind < LY_LINE) return;
    Lyrics* L = g_lyr.L;
    int act = -1;
    for (int i = 0; i < L->lines.n; i++) {
        if (L->lines[i].t0 <= (float)pos + LYR_LEAD) act = i;
        else break;
    }
    if (act >= 0 && act < L->lines.n) {
        const LyLine& ln = L->lines[act];
        if (!ln.gap && ln.s && ln.len > 0) wcopy(out_lyr, lcap, ln.s);
        if (S.lyr_trans && ln.tr && ln.tr_len > 0) wcopy(out_tr, tcap, ln.tr);
    }
}

static D2D1_COLOR_F wid_col(u32 argb, float a = 1.f) {
    return D2D1::ColorF(((argb >> 16) & 0xFF) / 255.f, ((argb >> 8) & 0xFF) / 255.f, (argb & 0xFF) / 255.f, ((argb >> 24) & 0xFF) / 255.f * a);
}

static void wid_draw_tri(ID2D1Brush* br, float x0, float y0, float x1, float y1, float x2, float y2) {
    ID2D1PathGeometry* geo = 0;
    if (FAILED(g.f->CreatePathGeometry(&geo)) || !geo) return;
    ID2D1GeometrySink* sk = 0;
    if (SUCCEEDED(geo->Open(&sk)) && sk) {
        sk->BeginFigure(D2D1::Point2F(x0, y0), D2D1_FIGURE_BEGIN_FILLED);
        sk->AddLine(D2D1::Point2F(x1, y1));
        sk->AddLine(D2D1::Point2F(x2, y2));
        sk->EndFigure(D2D1_FIGURE_END_CLOSED);
        sk->Close(); sk->Release();
        g_wid.rt->FillGeometry(geo, br);
    }
    geo->Release();
}

static void wid_draw_icon(ID2D1SolidColorBrush* br, int kind, float cx, float cy, bool paused, u32 col) {
    br->SetColor(wid_col(col));
    if (kind == 0) {
        // Prev: bar + left triangle
        g_wid.rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 5.5f, cy - 5.f, cx - 3.6f, cy + 5.f), 0.9f, 0.9f), br);
        wid_draw_tri(br, cx - 2.6f, cy, cx + 5.2f, cy - 5.f, cx + 5.2f, cy + 5.f);
    } else if (kind == 2) {
        // Next: right triangle + bar
        wid_draw_tri(br, cx + 2.6f, cy, cx - 5.2f, cy - 5.f, cx - 5.2f, cy + 5.f);
        g_wid.rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx + 3.6f, cy - 5.f, cx + 5.5f, cy + 5.f), 0.9f, 0.9f), br);
    } else if (paused) {
        // Play triangle
        wid_draw_tri(br, cx - 4.2f, cy - 6.2f, cx + 6.4f, cy, cx - 4.2f, cy + 6.2f);
    } else {
        // Pause bars
        g_wid.rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 4.8f, cy - 5.8f, cx - 1.4f, cy + 5.8f), 1.2f, 1.2f), br);
        g_wid.rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx + 1.4f, cy - 5.8f, cx + 4.8f, cy + 5.8f), 1.2f, 1.2f), br);
    }
}

static void wid_render(bool force = false) {
    if (!g_wid.hwnd || !S.widget_on) return;
    if (!wid_ensure_res()) return;
    EngState es = eng_state();
    Track* t = es.track ? es.track : q_cur();
    if (t) lyr_want(t);
    wid_sync_cover(t);
    wchar_t cur_lyr[256], cur_tr[256];
    wid_get_lyric(t, es.pos, cur_lyr, 256, cur_tr, 256);
    const char* tid = t ? t->id : "";
    bool paused = es.paused || !es.track;
    double dur = es.dur > 0 ? es.dur : (t && t->dur_ms > 0 ? t->dur_ms / 1000.0 : 0.0);
    double pos = Clamp(es.pos, 0.0, Max(0.0, dur));
    D2D1_RECT_F sr = wid_seek_rect();
    float frac = dur > 0.1 ? (float)Clamp(pos / dur, 0.0, 1.0) : 0.f;
    int prog_px = (int)roundf(frac * (sr.right - sr.left));
    int cur_sec = (int)pos;
    if (!force && !strcmp(tid, g_wid.last_tid) && !wcscmp(cur_lyr, g_wid.last_lyr) && !wcscmp(cur_tr, g_wid.last_tr) &&
        paused == g_wid.last_paused && g_wid.hover == g_wid.last_hover && g_wid.hover_btn == g_wid.last_btn &&
        g_wid.hover_seek == g_wid.last_hseek && prog_px == g_wid.last_prog_px && cur_sec == g_wid.last_sec) return;
    scopy(g_wid.last_tid, sizeof g_wid.last_tid, tid);
    wcopy(g_wid.last_lyr, 256, cur_lyr);
    wcopy(g_wid.last_tr, 256, cur_tr);
    g_wid.last_paused = paused;
    g_wid.last_hover = g_wid.hover;
    g_wid.last_btn = g_wid.hover_btn;
    g_wid.last_hseek = g_wid.hover_seek;
    g_wid.last_prog_px = prog_px;
    g_wid.last_sec = cur_sec;

    RECT rc = { 0, 0, g_wid.px_w, g_wid.px_h };
    if (FAILED(g_wid.rt->BindDC(g_wid.memdc, &rc))) return;
    g_wid.rt->BeginDraw();
    g_wid.rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    ID2D1SolidColorBrush* br = 0;
    g_wid.rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &br);
    if (br) {
        D2D1_ROUNDED_RECT bg = D2D1::RoundedRect(D2D1::RectF(2.f, 2.f, WID_W - 2.f, WID_H - 2.f), 22.f, 22.f);
        // translucent glass card tinted by the cover palette
        br->SetColor(wid_col(0xCC13121Au));
        g_wid.rt->FillRoundedRectangle(bg, br);
        br->SetColor(wid_col(g_pal[0], 0.16f));
        g_wid.rt->FillRoundedRectangle(bg, br);
        // crisp liquid-glass border
        br->SetColor(wid_col(0x3CFFFFFFu));
        g_wid.rt->DrawRoundedRectangle(bg, br, 1.f);

        // album cover art (84x84 rounded)
        D2D1_ROUNDED_RECT cv = D2D1::RoundedRect(D2D1::RectF(14.f, 20.f, 98.f, 104.f), 14.f, 14.f);
        if (g_wid.cover_bmp) {
            ID2D1RoundedRectangleGeometry* geo = 0;
            if (SUCCEEDED(g.f->CreateRoundedRectangleGeometry(cv, &geo)) && geo) {
                g_wid.rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), geo), 0);
                g_wid.rt->DrawBitmap(g_wid.cover_bmp, cv.rect, 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                g_wid.rt->PopLayer();
                geo->Release();
            }
        } else {
            br->SetColor(wid_col(0xFF282634u));
            g_wid.rt->FillRoundedRectangle(cv, br);
            if (g_wid.f_title) {
                br->SetColor(wid_col(0xFFA79EE6u));
                g_wid.f_title->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                g_wid.rt->DrawText(L"♪", 1, g_wid.f_title, D2D1::RectF(14, 50, 98, 78), br);
                g_wid.f_title->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            }
        }
        br->SetColor(wid_col(0x2EFFFFFFu));
        g_wid.rt->DrawRoundedRectangle(cv, br, 0.8f);

        // title + artist
        float tx = 110.f, tw = g_wid.hover ? (WID_W - 110.f - 126.f) : (WID_W - 110.f - 18.f);
        const wchar_t* title = (t && t->title) ? t->title : L"Плавно";
        const wchar_t* artist = (t && t->artists) ? t->artists : L"Ничего не играет";
        if (g_wid.f_title) {
            br->SetColor(wid_col(0xF8FFFFFFu));
            g_wid.rt->DrawText(title, (UINT32)wcslen(title), g_wid.f_title, D2D1::RectF(tx, 16.f, tx + tw, 36.f), br);
        }
        if (g_wid.f_sub) {
            br->SetColor(wid_col(0xB4FFFFFFu));
            g_wid.rt->DrawText(artist, (UINT32)wcslen(artist), g_wid.f_sub, D2D1::RectF(tx, 35.f, tx + tw, 52.f), br);
        }

        // live lyric line (+ translation underneath)
        float ltw = WID_W - 110.f - 18.f;
        if (cur_lyr[0] && g_wid.f_lyr) {
            br->SetColor(wid_col(0xFFFFFFFFu));
            g_wid.rt->DrawText(cur_lyr, (UINT32)wcslen(cur_lyr), g_wid.f_lyr, D2D1::RectF(tx, 56.f, tx + ltw, 74.f), br);
            if (cur_tr[0] && g_wid.f_tr) {
                br->SetColor(wid_col(g_pal[1], 0.90f));
                g_wid.rt->DrawText(cur_tr, (UINT32)wcslen(cur_tr), g_wid.f_tr, D2D1::RectF(tx, 74.f, tx + ltw, 90.f), br);
            }
        }

        // progress bar + timestamps
        float bw = sr.right - sr.left;
        float bar_h = g_wid.hover_seek ? 5.f : 3.5f;
        float by = 104.f;
        D2D1_ROUNDED_RECT track_r = D2D1::RoundedRect(D2D1::RectF(sr.left, by, sr.right, by + bar_h), bar_h * 0.5f, bar_h * 0.5f);
        br->SetColor(wid_col(0x32FFFFFFu));
        g_wid.rt->FillRoundedRectangle(track_r, br);
        if (frac > 0.002f) {
            float fw = Max(bar_h, bw * frac);
            D2D1_ROUNDED_RECT fill_r = D2D1::RoundedRect(D2D1::RectF(sr.left, by, sr.left + fw, by + bar_h), bar_h * 0.5f, bar_h * 0.5f);
            ID2D1LinearGradientBrush* gb = 0;
            D2D1_GRADIENT_STOP st[2] = { { 0.f, wid_col(g_pal[0], 0.95f) }, { 1.f, wid_col(g_pal[1], 0.95f) } };
            ID2D1GradientStopCollection* gsc = 0;
            if (SUCCEEDED(g_wid.rt->CreateGradientStopCollection(st, 2, &gsc)) && gsc) {
                g_wid.rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(sr.left, by), D2D1::Point2F(sr.right, by)), gsc, &gb);
                gsc->Release();
            }
            if (gb) { g_wid.rt->FillRoundedRectangle(fill_r, gb); gb->Release(); }
            else { br->SetColor(wid_col(g_pal[0], 0.95f)); g_wid.rt->FillRoundedRectangle(fill_r, br); }
            if (g_wid.hover_seek) {
                br->SetColor(wid_col(0xFFFFFFFFu));
                g_wid.rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(sr.left + fw, by + bar_h * 0.5f), 4.5f, 4.5f), br);
            }
        }
        if (dur > 0.5 && g_wid.f_time) {
            wchar_t ta[16], tb[16]; fmt_time(ta, 16, pos); fmt_time(tb, 16, dur);
            br->SetColor(wid_col(0x88FFFFFFu));
            g_wid.f_time->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            g_wid.rt->DrawText(ta, (UINT32)wcslen(ta), g_wid.f_time, D2D1::RectF(sr.left, by - 14.f, sr.left + 44.f, by), br);
            g_wid.f_time->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            g_wid.rt->DrawText(tb, (UINT32)wcslen(tb), g_wid.f_time, D2D1::RectF(sr.right - 44.f, by - 14.f, sr.right, by), br);
            g_wid.f_time->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        }

        // crisp vector hover playback controls
        if (g_wid.hover) {
            for (int i = 0; i < 3; i++) {
                RECT rr = wid_btn_rect(i);
                float cx = (rr.left + rr.right) * 0.5f, cy = (rr.top + rr.bottom) * 0.5f;
                float rad = (rr.right - rr.left) * 0.5f;
                bool active = (g_wid.hover_btn == i + 1);
                D2D1_ROUNDED_RECT b = D2D1::RoundedRect(D2D1::RectF((float)rr.left, (float)rr.top, (float)rr.right, (float)rr.bottom), rad, rad);
                if (i == 1) {
                    br->SetColor(wid_col(active ? g_pal[1] : g_pal[0], active ? 0.96f : 0.86f));
                    g_wid.rt->FillRoundedRectangle(b, br);
                    wid_draw_icon(br, i, cx, cy, paused, 0xFF151320u);
                } else {
                    br->SetColor(wid_col(active ? 0x3AFFFFFFu : 0x1AFFFFFFu));
                    g_wid.rt->FillRoundedRectangle(b, br);
                    br->SetColor(wid_col(0x28FFFFFFu));
                    g_wid.rt->DrawRoundedRectangle(b, br, 0.8f);
                    wid_draw_icon(br, i, cx, cy, paused, active ? 0xFFFFFFFFu : 0xD8FFFFFFu);
                }
            }
        }
        br->Release();
    }
    if (FAILED(g_wid.rt->EndDraw())) { wid_free_res(); return; }
    POINT src = { 0, 0 };
    SIZE sz = { g_wid.px_w, g_wid.px_h };
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(g_wid.hwnd, 0, 0, &sz, g_wid.memdc, &src, 0, &bf, ULW_ALPHA);
}

static LRESULT CALLBACK wid_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_MOUSEMOVE: {
        POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
        if (g_wid.dragging) {
            POINT scr = pt; ClientToScreen(h, &scr);
            int nx = scr.x - g_wid.drag_off.x, ny = scr.y - g_wid.drag_off.y;
            SetWindowPos(h, 0, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            S.widget_x = nx; S.widget_y = ny; g_settings_dirty = true;
            return 0;
        }
        if (!g_wid.tracking) {
            TRACKMOUSEEVENT tme = { sizeof tme, TME_LEAVE, h, 0 };
            TrackMouseEvent(&tme); g_wid.tracking = true;
        }
        float s = g_wid.dpi > 0 ? g_wid.dpi / 96.f : 1.f;
        float lx = pt.x / s, ly = pt.y / s;
        int hb = 0;
        for (int i = 0; i < 3; i++) { RECT r = wid_btn_rect(i); if (lx >= r.left && lx <= r.right && ly >= r.top && ly <= r.bottom) { hb = i + 1; break; } }
        D2D1_RECT_F sr = wid_seek_rect();
        bool hs = (lx >= sr.left && lx <= sr.right && ly >= sr.top - 4.f && ly <= sr.bottom + 4.f);
        bool ch = !g_wid.hover || g_wid.hover_btn != hb || g_wid.hover_seek != hs;
        g_wid.hover = true; g_wid.hover_btn = hb; g_wid.hover_seek = hs;
        if (ch) wid_render(true);
        return 0;
    }
    case WM_MOUSELEAVE:
        g_wid.tracking = false; g_wid.hover = false; g_wid.hover_btn = 0; g_wid.hover_seek = false;
        wid_render(true);
        return 0;
    case WM_LBUTTONDOWN: {
        POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
        float s = g_wid.dpi > 0 ? g_wid.dpi / 96.f : 1.f;
        float lx = pt.x / s, ly = pt.y / s;
        for (int i = 0; i < 3; i++) {
            RECT r = wid_btn_rect(i);
            if (lx >= r.left && lx <= r.right && ly >= r.top && ly <= r.bottom) {
                if (i == 0) q_prev();
                else if (i == 1) play_pause();
                else q_next(true);
                wid_render(true);
                return 0;
            }
        }
        D2D1_RECT_F sr = wid_seek_rect();
        if (lx >= sr.left && lx <= sr.right && ly >= sr.top - 4.f && ly <= sr.bottom + 4.f) {
            EngState es = eng_state();
            if (es.track && es.dur > 0.5 && !room_follow) {
                float f = Clamp((lx - sr.left) / (sr.right - sr.left), 0.f, 1.f);
                eng_seek(f * es.dur);
                wid_render(true);
            }
            return 0;
        }
        g_wid.dragging = true;
        g_wid.drag_off = pt;
        SetCapture(h);
        return 0;
    }
    case WM_LBUTTONUP:
        if (g_wid.dragging) { g_wid.dragging = false; ReleaseCapture(); }
        return 0;
    case WM_LBUTTONDBLCLK:
        window_show();
        return 0;
    case WM_RBUTTONUP: {
        POINT pt; GetCursorPos(&pt);
        HMENU mn = CreatePopupMenu();
        AppendMenuW(mn, MF_STRING | (S.widget_top ? MF_CHECKED : 0), 1, L"Поверх всех окон");
        AppendMenuW(mn, MF_STRING, 2, L"Открыть Плавно");
        AppendMenuW(mn, MF_SEPARATOR, 0, 0);
        AppendMenuW(mn, MF_STRING, 3, L"Скрыть виджет");
        int cmd = TrackPopupMenu(mn, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, h, 0);
        DestroyMenu(mn);
        if (cmd == 1) { S.widget_top = !S.widget_top; settings_changed(); SetWindowPos(h, S.widget_top ? HWND_TOPMOST : HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); }
        else if (cmd == 2) window_show();
        else if (cmd == 3) { S.widget_on = false; settings_changed(); ShowWindow(h, SW_HIDE); }
        return 0;
    }
    case WM_WINDOWPOSCHANGING:
        if (!S.widget_top) {
            WINDOWPOS* wp2 = (WINDOWPOS*)lp;
            wp2->hwndInsertAfter = HWND_BOTTOM;
        }
        break;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static void widget_apply() {
    if (!S.widget_on) {
        if (g_wid.hwnd) ShowWindow(g_wid.hwnd, SW_HIDE);
        return;
    }
    if (!g_wid.hwnd) {
        static bool reg;
        if (!reg) {
            reg = true;
            WNDCLASSEXW wc = {}; wc.cbSize = sizeof wc;
            wc.style = CS_DBLCLKS; wc.lpfnWndProc = wid_proc;
            wc.hInstance = GetModuleHandleW(0);
            wc.hCursor = LoadCursorW(0, IDC_ARROW);
            wc.lpszClassName = kWidgetClass;
            RegisterClassExW(&wc);
        }
        float dpi = g.base_dpi > 0 ? g.base_dpi : 96.f;
        float s = dpi / 96.f;
        int pw = (int)roundf(WID_W * s), ph = (int)roundf(WID_H * s);
        int x = S.widget_x, y = S.widget_y;
        if (x == (int)CW_USEDEFAULT || y == (int)CW_USEDEFAULT) {
            MONITORINFO mi = { sizeof mi };
            GetMonitorInfoW(MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), &mi);
            x = mi.rcWork.left + 28;
            y = mi.rcWork.bottom - ph - 28;
            S.widget_x = x; S.widget_y = y;
        }
        g_wid.hwnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            kWidgetClass, L"Plavno Widget", WS_POPUP,
            x, y, pw, ph, 0, 0, GetModuleHandleW(0), 0);
    }
    if (g_wid.hwnd) {
        SetWindowPos(g_wid.hwnd, S.widget_top ? HWND_TOPMOST : HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        g_wid.last_top = S.widget_top;
        wid_render(true);
    }
}

static void widget_tick() {
    if (!S.widget_on) { if (g_wid.hwnd && IsWindowVisible(g_wid.hwnd)) ShowWindow(g_wid.hwnd, SW_HIDE); return; }
    if (!g_wid.hwnd || !IsWindowVisible(g_wid.hwnd) || g_wid.last_top != S.widget_top) widget_apply();
    wid_render(false);
}

static void widget_shutdown() {
    wid_free_res();
    if (g_wid.hwnd) { DestroyWindow(g_wid.hwnd); g_wid.hwnd = 0; }
}
#else
static void widget_apply() {}
static void widget_tick() {}
static void widget_shutdown() {}
#endif
