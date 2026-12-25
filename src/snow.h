// Plavno — «Новогодний режим»: quiet snowfall behind the interface. Three depths of flakes, a few large soft bokeh
// glints and low snowdrifts along the bottom edge. It is drawn under the glass, so bars and cards frost it, and it is
// kept faint on purpose: atmosphere, not a screensaver. Flake positions are a pure function of the snow clock
// (no per-flake state); the clock only runs while the snow is on screen and motion is allowed.
#pragma once

#define SNOW_FPS      20.0   // redraw rate while the window is focused (10 when it is not)
#define SNOW_DENSITY  8800   // window area (DIP²) per flake
#define SNOW_MAX      220

static struct SnowFx {
    double t, last; u32 frame;  // snow clock, wall time of the last step, frame it stepped in
    float dw, dh; int dpw;      // drift strip size the bitmap was built for (DIP), and its pixel width
} g_snow;

static inline float sn_h(u32 i, u32 salt) { // stable pseudo-random 0..1
    u32 x = i * 0x9E3779B1u ^ (salt * 0x85EBCA77u + 0x27D4EB2Fu);
    x ^= x >> 15; x *= 0x2C1B3C6Du; x ^= x >> 12; x *= 0x297A2D39u; x ^= x >> 15;
    return (x & 0xFFFFFF) / 16777216.f;
}
static inline float sn_wrap(float v, float m) { v = fmodf(v, m); return v < 0 ? v + m : v; }

// premultiplied white sprites: 0 = soft flake (gaussian-ish), 1 = bokeh disc (even body, a hint of a rim, wide soft edge)
static ID2D1Bitmap* snow_sprite(int kind) {
    ID2D1Bitmap** slot = kind ? &g.snow_bokeh : &g.snow_soft;
    if (*slot || g_dry) return *slot;
    const int n = kind ? 128 : 32;
    u32* px = (u32*)xmalloc((size_t)n * n * 4);
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        float qx = (x + 0.5f) / n * 2 - 1, qy = (y + 0.5f) / n * 2 - 1, r = sqrtf(qx * qx + qy * qy);
        float a;
        if (!kind) a = r >= 1 ? 0.f : powf(1 - r * r, 2.2f);
        else {
            float edge = 1 - smooth01((r - 0.58f) / 0.42f);              // wide soft edge: a light, not a bubble
            float rim = 0.90f + 0.10f * smooth01((r - 0.40f) / 0.30f);   // barely brighter towards the rim, like a lens
            a = r >= 1 ? 0.f : edge * rim;
        }
        u32 v = (u32)(sat(a) * 255.f + 0.5f);
        px[y * n + x] = v << 24 | v << 16 | v << 8 | v;
    }
    D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    g.dc->CreateBitmap(D2D1::SizeU(n, n), px, n * 4, &bp, slot);
    free(px);
    return *slot;
}
static void snow_sprite_draw(ID2D1Bitmap* b, float cx, float cy, float rad, float a) {
    if (!b || a < 0.002f) return;
    D2D1_SIZE_F sz = b->GetSize();
    D2D1_RECT_F d = D2D1::RectF(cx - rad, cy - rad, cx + rad, cy + rad), s = D2D1::RectF(0, 0, sz.width, sz.height);
    g.dc->DrawBitmap(b, &d, a * g.alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &s);
}

// snowdrifts: two soft ridges, the front one lit from the upper left
static float snow_ridge(float x, int layer, float dh) {
    float k = 6.2831853f;
    if (!layer) return dh * (0.34f - 0.15f * (0.55f * sinf(x * k / 760 + 1.3f) + 0.30f * sinf(x * k / 330 + 4.1f) + 0.15f * sinf(x * k / 150 + 0.7f)));
    return dh * (0.58f - 0.20f * (0.55f * sinf(x * k / 540 + 2.6f) + 0.30f * sinf(x * k / 250 + 0.4f) + 0.15f * sinf(x * k / 120 + 5.2f)));
}
static ID2D1Bitmap* snow_drift(float W, float H) {
    int pw = Max(1, (int)ceilf(W * g.scale)), ph = Max(1, (int)ceilf(H * g.scale));
    if (g.snow_drift && g_snow.dpw == pw && fabsf(g_snow.dh - H) < 0.5f) return g.snow_drift;
    if (g_dry) return g.snow_drift;
    SAFE_RELEASE(g.snow_drift);
    g_snow.dw = W; g_snow.dh = H; g_snow.dpw = pw;
    u32* px = (u32*)xcalloc((size_t)pw * ph * 4);
    float inv = 1.f / g.scale;
    for (int x = 0; x < pw; x++) {
        float X = (x + 0.5f) * inv;
        float t0 = snow_ridge(X, 0, H), t1 = snow_ridge(X, 1, H);
        float slope = (snow_ridge(X + 2, 1, H) - snow_ridge(X - 2, 1, H)) * 0.25f; // >0: surface goes down to the right
        float lit = Clamp(0.86f - slope * 0.9f, 0.62f, 1.f);
        for (int y = 0; y < ph; y++) {
            float Y = (y + 0.5f) * inv;
            float ab = 0.42f * smooth01((Y - t0 + 1.5f) / 9.f);                         // back ridge, dimmer
            float af = smooth01((Y - t1 + 1.f) / 6.f) * (0.60f + 0.22f * sat((Y - t1) / (H - t1 + 1)));
            af += 0.40f * expf(-Max(0.f, Y - t1) / 4.f) * smooth01((Y - t1 + 1.f) / 2.5f); // the crest catches the light
            af = sat(af);
            float cf = lit * (1 - 0.10f * sat((Y - t1) / 26.f));                         // the crest is the brightest part
            float a = af + ab * (1 - af), c = af * cf + ab * 0.80f * (1 - af);        // premultiplied "over"
            u32 A = (u32)(sat(a) * 255 + 0.5f), C = (u32)(sat(Min(c, a)) * 255 + 0.5f);
            px[(size_t)y * pw + x] = A << 24 | C << 16 | C << 8 | C;
        }
    }
    D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    g.dc->CreateBitmap(D2D1::SizeU(pw, ph), px, pw * 4, &bp, &g.snow_drift);
    free(px);
    return g.snow_drift;
}

static bool snow_moving() { return S.snow && !g_anim_min; }
// advance the clock once per frame and ask for the next one
static void snow_step() {
    if (g_dry || g_snow.frame == ui.frame) return;
    g_snow.frame = ui.frame;
    double dt = g_snow.last > 0 ? Clamp(ui.t - g_snow.last, 0.0, 0.1) : 0.0;
    g_snow.last = ui.t;
    if (!snow_moving()) return;
    g_snow.t += dt;
#ifdef __linux__
    ui_wake_in(ui.win_focused ? 1.0 / 20 : 1.0 / 8); // CPU renderer: a gentler pace
#else
    ui_wake_in(ui.win_focused ? 1.0 / SNOW_FPS : 1.0 / 10);
#endif
}

// a: overall opacity (1 on the pages, follows the Now Playing fade-in there)
static void snow_draw(float a) {
    if (!S.snow || a < 0.01f || g_dry) return;
    snow_step();
    D2D();
    float W = g.w, H = g.h, t = (float)fmod(g_snow.t, 100000.0);
    float sc = Clamp(Min(W, H) / 820.f, 0.85f, 1.35f);
    push_alpha(a);
    // bokeh: large, faint, slowly breathing discs, mostly in the upper part of the window
    if (ID2D1Bitmap* bk = snow_sprite(1)) {
        int nb = Clamp((int)(W * H / 110000.f), 6, 11);
        for (int i = 0; i < nb; i++) {
            float r = (30 + 52 * sn_h(i, 11)) * sc;
            float x = sn_wrap(sn_h(i, 12) * (W + 2 * r) + (sn_h(i, 13) - 0.5f) * 7.f * t, W + 2 * r) - r;
            float y = sn_wrap(sn_h(i, 14) * 0.74f * (H + 2 * r) + (1.2f + 2.4f * sn_h(i, 15)) * t, H + 2 * r) - r;
            float pulse = 0.62f + 0.38f * (0.5f + 0.5f * sinf(t * 6.2831853f / (13 + 15 * sn_h(i, 16)) + 6.28f * sn_h(i, 17)));
            float low = 1 - 0.55f * smooth01((y - H * 0.55f) / (H * 0.35f));            // fade towards the drifts
            snow_sprite_draw(bk, x, y, r, (0.030f + 0.042f * sn_h(i, 18)) * pulse * low);
        }
    }
    // flakes: far (tiny, slow) and middle layers as dots, the near ones as soft sprites in front of the drifts
    int n = Clamp((int)(W * H / SNOW_DENSITY), 50, SNOW_MAX);
    float gust = 5.f * sinf(t * 0.071f) + 3.f * sinf(t * 0.173f + 1.f);
    ID2D1Bitmap* soft = snow_sprite(0);
    float dh = Clamp(H * 0.12f, 64.f, 112.f);
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) { // the drifts, between the middle and the near flakes
            if (ID2D1Bitmap* d = snow_drift(W, dh)) {
                D2D1_SIZE_F sz = d->GetSize();
                D2D1_RECT_F dr = D2D1::RectF(0, H - dh, W, H), sr = D2D1::RectF(0, 0, sz.width, sz.height);
                g.dc->DrawBitmap(d, &dr, lerpf(0.10f, 0.16f, g_ny) * g.alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &sr);
            }
            // a few glints twinkling on the crest
            int ng = Clamp((int)(W / 70), 8, 26);
            for (int i = 0; i < ng; i++) {
                float x = sn_h(i, 31) * W, y = H - dh + snow_ridge(x, 1, dh) + 3 + 10 * sn_h(i, 32);
                float ph = t / (2.6f + 3.4f * sn_h(i, 33)) + sn_h(i, 34);
                float tw = powf(Max(0.f, sinf(ph * 6.2831853f)), 10.f);
                if (!snow_moving()) tw = 0.35f * sn_h(i, 35);
                if (tw > 0.02f) fill_circle(x, y, 0.8f + 0.7f * sn_h(i, 36), with_a(0xFFFFFFFFu, 0.55f * tw));
            }
        }
        for (int i = 0; i < n; i++) {
            float l = sn_h(i, 1);
            int layer = l < 0.56f ? 0 : l < 0.89f ? 1 : 2;
            if ((layer == 2) != (pass == 1)) continue;
            float u = sn_h(i, 2);
            float rad = layer == 0 ? 0.65f + 0.6f * u : layer == 1 ? 1.25f + 0.95f * u : (2.8f + 2.0f * u) * sc;
            float vy = layer == 0 ? 13 + 10 * u : layer == 1 ? 25 + 16 * u : 46 + 24 * u;
            float wind = (layer == 0 ? 0.5f : layer == 1 ? 0.8f : 1.2f) * (4.f + gust);
            float sw = (layer == 0 ? 6 : layer == 1 ? 11 : 18) * (0.6f + 0.8f * sn_h(i, 3));
            float sf = 0.10f + 0.22f * sn_h(i, 4);
            float x = sn_wrap(sn_h(i, 5) * (W + 40) + wind * t + sw * sinf(t * sf * 6.2831853f + 6.28f * sn_h(i, 6)), W + 40) - 20;
            float y = sn_wrap(sn_h(i, 7) * (H + 40) + vy * t, H + 40) - 20;
            float al = layer == 0 ? 0.20f + 0.14f * sn_h(i, 8) : layer == 1 ? 0.40f + 0.20f * sn_h(i, 8) : 0.22f + 0.14f * sn_h(i, 8);
            al *= (1 - 0.5f * smooth01((y - (H - dh * 0.5f)) / (dh * 0.5f))) * (1 + 0.3f * g_ny); // melt into the drifts; brighter over the frost
            if (layer == 0) fill_circle(x, y, rad, with_a(0xFFFFFFFFu, al)); // far: tiny crisp dots
            else snow_sprite_draw(soft, x, y, rad * (layer == 1 ? 2.1f : 1.7f), al); // nearer: soft flakes
        }
    }
    pop_alpha();
}
