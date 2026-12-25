// Plavno — GPU rendering: D3D11 swapchain + Direct2D 1.1 + DirectWrite + WIC images
#pragma once
#ifdef __linux__
#include "../plat/d2d.h"
#else
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>
#include <d2d1effects.h>
#include <dwrite.h>
#include <wincodec.h>
#endif

static bool g_dry; // logic-only UI pass: drawing calls are skipped
struct Rect {
    float x, y, w, h;
    bool has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    float r() const { return x + w; }
    float b() const { return y + h; }
    float cx() const { return x + w * 0.5f; }
    float cy() const { return y + h * 0.5f; }
    Rect inset(float d) const { return { x + d, y + d, w - 2 * d, h - 2 * d }; }
    Rect inset(float dx, float dy) const { return { x + dx, y + dy, w - 2 * dx, h - 2 * dy }; }
    D2D1_RECT_F d2() const { return D2D1::RectF(x, y, x + w, y + h); }
};
static Rect rect_isect(Rect a, Rect b) {
    float x0 = Max(a.x, b.x), y0 = Max(a.y, b.y), x1 = Min(a.r(), b.r()), y1 = Min(a.b(), b.b());
    return { x0, y0, Max(0.f, x1 - x0), Max(0.f, y1 - y0) };
}
static Rect rect_lerp(Rect a, Rect b, float t) { return { lerpf(a.x, b.x, t), lerpf(a.y, b.y, t), lerpf(a.w, b.w, t), lerpf(a.h, b.h, t) }; }

// ---- palette: switchable skins (Настройки → Тема). 0 = «Лаванда», the original lavender + graphite ----
// The C_* colours used to be literals; they now read the current skin, so every page follows a switch at once.
// txt2 / txt3 / line carry their own alpha (ny_ink still adds ink for «Новогодний режим»).
struct Skin {
    const wchar_t* name; const wchar_t* sub;
    u32 bg, bg2, bg3, deep;  // graphite base; deep = the darkest shade under the player
    u32 lav, lav2, lavd;     // accent, light accent, deep accent
    u32 txt, txt2, txt3, line, err;
    u32 blobs[4];            // aurora colours when there is no artwork
    bool light;              // light skin: dark ink on a white base (overlays and smoked glass flip)
};
static const Skin g_skins[] = {
    { L"Лаванда", L"Лиловый и графит — как было",
      0xFF232329u, 0xFF2A2A31u, 0xFF33333Bu, 0xFF121117u, 0xFFB8A7F0u, 0xFFCFC3F6u, 0xFF9C89E6u,
      0xFFF3F1F8u, 0xB8F3F1F8u, 0x7AF3F1F8u, 0x1AF3F1F8u, 0xFFF08BA0u, { 0xFF8C7BF2u, 0xFFE58AC4u, 0xFF62A6F4u, 0xFFB8A7F0u } },
    { L"Полночь", L"Глубокий чёрный для OLED-экранов",
      0xFF000000u, 0xFF0B0B11u, 0xFF15151Fu, 0xFF000000u, 0xFF9DB7E8u, 0xFFC8D6F2u, 0xFF6E88C4u,
      0xFFFFFFFFu, 0xB8FFFFFFu, 0x7AFFFFFFu, 0x1AFFFFFFu, 0xFFF08BA0u, { 0xFF3A5FA8u, 0xFF6E88C4u, 0xFF2E4A86u, 0xFF9DB7E8u } },
    { L"Закат", L"Тёплый персик и коралл",
      0xFF2A1E22u, 0xFF33242Au, 0xFF3E2C33u, 0xFF161012u, 0xFFFFB27Au, 0xFFFFD1A8u, 0xFFE0885Au,
      0xFFFBEFEAu, 0xB8FBEFEAu, 0x7AFBEFEAu, 0x1AFBEFEAu, 0xFFF08BA0u, { 0xFFE0885Au, 0xFFC45B7Au, 0xFFF2A765u, 0xFFFFB27Au } },
    { L"Океан", L"Бирюза и морская глубина",
      0xFF15222Bu, 0xFF1B2B36u, 0xFF243845u, 0xFF0B1216u, 0xFF5BD6D0u, 0xFF9EEDE8u, 0xFF2FA6A2u,
      0xFFEAF6F7u, 0xB8EAF6F7u, 0x7AEAF6F7u, 0x1AEAF6F7u, 0xFFF08BA0u, { 0xFF2FA6A2u, 0xFF2E6E9Eu, 0xFF3FC5BEu, 0xFF5BD6D0u } },
    { L"Неон", L"Кислотный розовый и циан",
      0xFF0E0A16u, 0xFF150F22u, 0xFF1E1630u, 0xFF07050Bu, 0xFFFF4FD8u, 0xFFFF9CECu, 0xFFC13BB0u,
      0xFFF2E9FFu, 0xB8F2E9FFu, 0x7AF2E9FFu, 0x1AF2E9FFu, 0xFFF08BA0u, { 0xFFFF4FD8u, 0xFF00E5FFu, 0xFF5A1E8Cu, 0xFFFF9CECu } },
    { L"Сакура", L"Нежный розовый",
      0xFF241A1Eu, 0xFF2E2228u, 0xFF392A32u, 0xFF130E10u, 0xFFF3A9C4u, 0xFFFBD0E0u, 0xFFD77FA0u,
      0xFFF8EEF2u, 0xB8F8EEF2u, 0x7AF8EEF2u, 0x1AF8EEF2u, 0xFFFF9A7Au, { 0xFFD77FA0u, 0xFFB56A9Cu, 0xFFE79CC0u, 0xFFF3A9C4u } },
    { L"Изумруд", L"Сочная зелень",
      0xFF0C1410u, 0xFF121C16u, 0xFF1A281Fu, 0xFF060A08u, 0xFF5CE6A0u, 0xFF9FF2C8u, 0xFF2FB477u,
      0xFFE9F7EFu, 0xB8E9F7EFu, 0x7AE9F7EFu, 0x1AE9F7EFu, 0xFFF08BA0u, { 0xFF2FB477u, 0xFF1E7E6Au, 0xFF3FD08Cu, 0xFF5CE6A0u } },
    { L"Белая", L"Светлая и чистая",
      0xFFF3F3F7u, 0xFFFFFFFFu, 0xFFE8E8EEu, 0xFFDDDDE6u, 0xFF8B74EAu, 0xFF6F57D9u, 0xFF5B44C8u,
      0xFF1B1A22u, 0xC21B1A22u, 0x8A1B1A22u, 0x241B1A22u, 0xFFD9475Eu, { 0xFFC8BCF7u, 0xFFF6C9E2u, 0xFFBEDCF8u, 0xFFDCD2FBu }, true },
};
static const int N_SKINS = (int)(sizeof g_skins / sizeof g_skins[0]);
static int g_skin; // follows S.skin (app.h: settings_load / settings_apply)
static bool g_desktop_mode; // ONLY Settings -> Glass -> Transparent, never a global background switch
static inline const Skin& cur_skin() { return g_skins[(unsigned)g_skin < (unsigned)N_SKINS ? g_skin : 0]; }
#define SK(f, a)  ((cur_skin().f & 0xFFFFFFu) | ((u32)(a) << 24)) // a skin colour with an explicit alpha
#define C_BG      (cur_skin().bg)
#define C_BG2     (cur_skin().bg2)
#define C_BG3     (cur_skin().bg3)
#define C_LAV     ny_acc(cur_skin().lav)
#define C_LAV2    ny_acc(cur_skin().lav2)
#define C_LAVD    ny_acc(cur_skin().lavd)
#define C_TXT     (cur_skin().txt)
#define C_TXT2    ny_ink(cur_skin().txt2, 0xD2u)
#define C_TXT3    ny_ink(cur_skin().txt3, 0xA0u)
#define C_LINE    (cur_skin().line)
#define C_ERR     (cur_skin().err)
static inline u32 with_a(u32 c, float a) { u32 al = (u32)Clamp((float)(c >> 24) * a, 0.f, 255.f); return (c & 0xFFFFFFu) | (al << 24); }
static inline u32 mix_col(u32 a, u32 b, float t) {
    t = sat(t); u32 r = 0;
    for (int s = 0; s < 32; s += 8) { float x = (float)((a >> s) & 255), y = (float)((b >> s) & 255); r |= ((u32)(x + (y - x) * t + 0.5f) & 255) << s; }
    return r;
}
// «Новогодний режим»: the background, the glass and the accents turn whiter and colder (frost); artwork, text and
// icons keep their colours. g_ny follows the setting smoothly (0..1, pages.h: palette_tick). The helpers are noinline:
// the colour macros above expand at hundreds of call sites.
static float g_ny;
static const u32 NY_ICE = 0xFFE6F0FCu;   // the snowy white the tones drift towards
static const u32 NY_BASE = 0xFFA4BCE0u;  // the background base cools towards this
static const u32 NY_GLASS = 0xFF8FA2BFu; // smoked glass turns into this frosted ice
static const float NY_VIGN = 0.25f;      // vignette at full frost (0.4 normally)
static const float NY_PAL_DESAT = 0.55f, NY_PAL_WHITE = 0.66f, NY_BASE_DESAT = 0.70f, NY_BASE_WHITE = 0.38f, NY_GLASS_K = 0.45f, NY_GLASS_A = 0.10f;
static const float NY_FROST = 0.38f, NY_ACC = 0.55f, NY_NP_K = 0.70f; // frost at the edges, accent whitening, player keeps more colour
static inline float col_lum(u32 c) { return (0.2126f * ((c >> 16) & 255) + 0.7152f * ((c >> 8) & 255) + 0.0722f * (c & 255)) / 255.f; }
static __attribute__((noinline)) u32 ny_tone(u32 c, float desat, float white, u32 to = NY_ICE) { // alpha kept
    u32 a = c & 0xFF000000u, l = (u32)(col_lum(c) * 255.f + 0.5f);
    return mix_col(mix_col(c, a | l << 16 | l << 8 | l, desat), a | (to & 0xFFFFFFu), white);
}
static __attribute__((noinline)) u32 ny_ink(u32 c, u32 a_ny) { // secondary text: more ink over the lighter frost
    return g_ny < 0.002f ? c : (c & 0xFFFFFFu) | (u32)((c >> 24) + ((float)a_ny - (c >> 24)) * g_ny + 0.5f) << 24;
}
static __attribute__((noinline)) u32 ny_acc(u32 c) { return g_ny < 0.002f ? c : ny_tone(c, NY_ACC * g_ny, NY_ACC * 0.8f * g_ny); } // lilac accents
// skins: smoked graphite glass takes the skin's own tone (same darkness, the skin's hue); coloured and white glass stay
static __attribute__((noinline)) u32 skin_glass_tint(u32 t) {
    if (cur_skin().light) { if (col_lum(t) > 0.30f) return t; float a = Min(255.f, (float)(t >> 24) * 1.15f + 36.f); return ((u32)a << 24) | 0xFAFAFCu; } // smoked glass → milky white
    if (g_skin <= 0 || g_skin >= N_SKINS) return t;
    float l = col_lum(t);
    if (l > 0.30f) return t;
    u32 ref = cur_skin().bg2, o = t & 0xFF000000u; float k = l / Max(0.02f, col_lum(ref));
    for (int s = 0; s < 24; s += 8) o |= (u32)Clamp(((ref >> s) & 255) * k + 0.5f, 0.f, 255.f) << s;
    return mix_col(t, o, 0.85f);
}
static __attribute__((noinline)) u32 ny_glass_tint(u32 t) { // smoked tints frost over, coloured (accent) tints whiten, white glass stays
    t = skin_glass_tint(t);
    if (g_ny < 0.002f) return t;
    if (col_lum(t) > 0.5f) return ny_acc(t);
    return with_a(mix_col(t | 0xFF000000u, NY_GLASS, NY_GLASS_K * g_ny), ((t >> 24) / 255.f) * (1 - NY_GLASS_A * g_ny));
}

enum { F_BODY, F_BODYB, F_SMALL, F_SMALLB, F_TINY, F_H3, F_H2, F_TITLE, F_LARGE, F_HUGE, F_CODE, F_NPT, F_WRAP, F_WRAPS, F_LYR, F_LYRS, F_COUNT };
struct FontDef { const wchar_t* fam; float size; DWRITE_FONT_WEIGHT w; bool wrap; bool display; };
static FontDef g_fontdefs[F_COUNT] = {
    { 0, 14, DWRITE_FONT_WEIGHT_NORMAL, false, false },   // F_BODY
    { 0, 14, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, false },// F_BODYB
    { 0, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, false, false },// F_SMALL
    { 0, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, false },
    { 0, 11, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, false },// F_TINY
    { 0, 16, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, true }, // F_H3
    { 0, 20, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, true }, // F_H2
    { 0, 26, DWRITE_FONT_WEIGHT_BOLD, false, true },      // F_TITLE
    { 0, 34, DWRITE_FONT_WEIGHT_BOLD, false, true },      // F_LARGE
    { 0, 46, DWRITE_FONT_WEIGHT_BOLD, false, true },      // F_HUGE
    { 0, 40, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, true }, // F_CODE
    { 0, 24, DWRITE_FONT_WEIGHT_BOLD, false, true },      // F_NPT
    { 0, 14, DWRITE_FONT_WEIGHT_NORMAL, true, false },    // F_WRAP
    { 0, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, true, false }, // F_WRAPS
    { 0, 30, DWRITE_FONT_WEIGHT_BOLD, false, true },      // F_LYR (karaoke lines)
    { 0, 24, DWRITE_FONT_WEIGHT_BOLD, false, true },      // F_LYRS (karaoke lines in a narrower card)
};

struct TL { u64 h; wchar_t* s; int font; float maxw; IDWriteTextLayout* lay; float w, h2; u32 used; TL* next; };
struct Img {
    u64 key; int px; int state; // 0 new, 1 loading, 2 ready, 3 failed
    ID2D1Bitmap* bmp; ID2D1BitmapBrush* brush; int w, h; size_t bytes;
    double t_ready; u32 used; Img* next;
    u32 pal[4]; bool has_pal; // dominant vivid colours (IMG_PAL)
};
struct Gfx {
    HWND hwnd;
    ID3D11Device* d3d; ID3D11DeviceContext* d3dc; IDXGISwapChain1* sc; IDXGIDevice1* dxdev;
    ID2D1Factory1* f; ID2D1Device* d2dev; ID2D1DeviceContext* dc;
    ID2D1Bitmap1* target; ID2D1Bitmap1* scene;
    ID2D1SolidColorBrush* br;
    ID2D1Effect* blur; ID2D1Image* blur_out; ID2D1ImageBrush* blur_brush; bool blur_ok, in_overlay, use_scene;
    ID2D1StrokeStyle* round_stroke;
    IDWriteFactory* dw; IDWriteTextFormat* fmt[F_COUNT]; float line_h[F_COUNT]; IDWriteInlineObject* ellipsis[F_COUNT];
    int pw, ph; float dpi, scale, w, h; float base_dpi; // dpi = base_dpi (Windows) * interface zoom
    bool ok, occluded, flip, composed;
    IDCompositionDevice* dcomp; IDCompositionTarget* dtarget; IDCompositionVisual* dvisual;
    float alpha; float astack[32]; int na;
    D2D1_MATRIX_3X2_F xstack[16]; int nx; D2D1_MATRIX_3X2_F xf;
    u32 frame;
    TL* tl[4096]; int ntl;
    Img* img[2048]; Vec<Img*> imgs; size_t img_bytes;
    // shadows
    struct Sh { int r, b; ID2D1Bitmap* bmp; int n; } sh[16]; int nsh;
    // gradients
    struct Gr { u32 c0, c1; ID2D1GradientStopCollection* g; } gr[24]; int ngr;
    // Compatibility gradients: premultiplied bitmap brushes, not driver-specific gradient effects.
    struct SoftGrad { u32 c0, c1; int kind; ID2D1Bitmap* bmp; ID2D1BitmapBrush* brush; } soft[24]; int nsoft;
    ID2D1LinearGradientBrush* lin; ID2D1RadialGradientBrush* rad;
    ID2D1Bitmap *snow_soft, *snow_bokeh, *snow_drift; // «Новогодний режим» sprites (snow.h)
    double frame_ms, frame_avg; int frames_drawn;
    // clip stack (kept so Direct2D can be suspended for glass shaders and resumed with the same clips)
    struct Cl { int kind; D2D1_RECT_F r; D2D1_MATRIX_3X2_F xf; ID2D1Geometry* geo; } cl[16]; int ncl;
};
static Gfx g;
static bool g_lg3d; // Direct2D is suspended: Direct3D glass passes are running
static void lg_end3d();
#define D2D() do { if (g_lg3d) lg_end3d(); } while (0)
static bool lg_init_device(); static bool lg_init_target(); static void lg_release_target(); static void lg_release_device();
static bool lg_radial(float cx, float cy, float rx, float ry, unsigned c0, unsigned c1);
static bool lg_rrect_grad(Rect r, float rad, u32 c0, u32 c1, bool vertical);
static bool lg_glass_ok(); static void lg_frame_begin();

// light skin: translucent white overlays (hover discs, hairlines, sheens) become translucent ink
static __attribute__((noinline)) u32 light_ink(u32 c) {
    u32 al = c >> 24; if (al == 0xFF) return c;
    if (((c >> 16) & 255) < 0xD0 || ((c >> 8) & 255) < 0xD0 || (c & 255) < 0xD0) return c;
    return ((u32)(al * 0.8f + 0.5f) << 24) | 0x1B1A22u;
}
static inline D2D1_COLOR_F col(u32 c, float a = 1.f) {
    if (cur_skin().light) c = light_ink(c);
    float al = (float)(c >> 24) / 255.f * a * g.alpha;
    return D2D1::ColorF((float)((c >> 16) & 255) / 255.f, (float)((c >> 8) & 255) / 255.f, (float)(c & 255) / 255.f, al);
}
static inline ID2D1SolidColorBrush* brush(u32 c, float a = 1.f) { g.br->SetColor(col(c, a)); return g.br; }

// ---------------- device ----------------
#ifndef __linux__
static void gfx_release_target() {
    lg_release_target();
    if (g.dc) g.dc->SetTarget(0);
    SAFE_RELEASE(g.target); SAFE_RELEASE(g.scene);
}
static bool gfx_create_target() {
    IDXGISurface* surf = 0;
    if (FAILED(g.sc->GetBuffer(0, __uuidof(IDXGISurface), (void**)&surf))) return false;
    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, g.composed ? D2D1_ALPHA_MODE_PREMULTIPLIED : D2D1_ALPHA_MODE_IGNORE), g.dpi, g.dpi);
    HRESULT hr = g.dc->CreateBitmapFromDxgiSurface(surf, &bp, &g.target);
    surf->Release();
    if (FAILED(hr)) return false;
    g.use_scene = false;
    if (lg_glass_ok()) return lg_init_target() || true; // shader glass samples the target directly
    // A failed / unsupported glass shader uses the final opaque target directly.
    // No self-referential D2D scene/effect graph in the compatibility renderer.
    return true;
}
#else
static cairo_surface_t* g_fb_surf; static u8* g_fb_own; static u8* g_fb_data; static int g_fb_stride;
static void gfx_release_target() {
    lg_release_target();
    if (g.dc) g.dc->SetTarget(0);
    SAFE_RELEASE(g.target); SAFE_RELEASE(g.scene);
    if (g_fb_surf) { cairo_surface_destroy(g_fb_surf); g_fb_surf = 0; }
    free(g_fb_own); g_fb_own = 0; g_fb_data = 0;
}
// back buffer: X shared-memory image (or a private buffer) wrapped as a cairo RGB24 surface
static bool gfx_create_target() {
    int stride = 0;
    u8* mem = (u8*)pl_win_frame_buffer(g.pw, g.ph, &stride);
    if (!mem) {
        stride = cairo_format_stride_for_width(CAIRO_FORMAT_RGB24, g.pw);
        g_fb_own = (u8*)calloc((size_t)stride * g.ph, 1); mem = g_fb_own;
        if (!mem) return false;
    }
    g_fb_data = mem; g_fb_stride = stride;
    g_fb_surf = cairo_image_surface_create_for_data(mem, CAIRO_FORMAT_RGB24, g.pw, g.ph, stride);
    if (cairo_surface_status(g_fb_surf) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(g_fb_surf); g_fb_surf = 0; return false; }
    g.target = pl_bitmap_for_surface(g_fb_surf, g.dpi);
    g.use_scene = false;
    return g.target != 0;
}
#endif
static void gfx_release_device_res();
static bool g_big_ui = true, g_rezoom; // Settings -> «Крупнее на большом экране»
// A maximised window on a big screen shows the same composition as a normal one, only larger,
// instead of a small column in the middle of a stretched background.
static float ui_zoom(float base_dpi) {
    if (!g_big_ui || g.pw <= 0 || g.ph <= 0 || base_dpi <= 0) return 1.f;
    float b = base_dpi / 96.f, z = Min(g.pw / b / 1280.f, g.ph / b / 800.f);
    return floorf(Clamp(z, 1.f, 1.75f) * 20.f + 0.001f) / 20.f;
}
static void gfx_set_dpi(float base_dpi) {
    g.base_dpi = base_dpi;
    float dpi = base_dpi * ui_zoom(base_dpi);
    g.dpi = dpi; g.scale = dpi / 96.f;
    g.w = g.pw / g.scale; g.h = g.ph / g.scale;
    if (g.dc) g.dc->SetDpi(dpi, dpi);
}
#ifndef __linux__
static void gfx_release_composition() {
    SAFE_RELEASE(g.dvisual); SAFE_RELEASE(g.dtarget); SAFE_RELEASE(g.dcomp); g.composed = false;
}
// The window has no redirection surface (WS_EX_NOREDIRECTIONBITMAP): DirectComposition shows the swapchain
// with its alpha channel, so transparent pixels reveal the windows behind.
static bool gfx_create_composed(IDXGIFactory2* df) {
    DXGI_SWAP_CHAIN_DESC1 sd; memset(&sd, 0, sizeof sd);
    sd.Width = Max(1, g.pw); sd.Height = Max(1, g.ph); sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; sd.Scaling = DXGI_SCALING_STRETCH; sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    HRESULT hr = df->CreateSwapChainForComposition(g.d3d, &sd, 0, &g.sc);
    if (SUCCEEDED(hr)) hr = DCompositionCreateDevice(g.dxdev, __uuidof(IDCompositionDevice), (void**)&g.dcomp);
    if (SUCCEEDED(hr)) hr = g.dcomp->CreateTargetForHwnd(g.hwnd, TRUE, &g.dtarget);
    if (SUCCEEDED(hr)) hr = g.dcomp->CreateVisual(&g.dvisual);
    if (SUCCEEDED(hr)) hr = g.dvisual->SetContent(g.sc);
    if (SUCCEEDED(hr)) hr = g.dtarget->SetRoot(g.dvisual);
    if (SUCCEEDED(hr)) hr = g.dcomp->Commit();
    if (FAILED(hr)) { LOG("composition failed %08lx, opaque fallback", hr); gfx_release_composition(); SAFE_RELEASE(g.sc); return false; }
    g.composed = true;
    return true;
}
static bool gfx_create_device() {
    UINT fl = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL lv[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3 };
    HRESULT hr = D3D11CreateDevice(0, D3D_DRIVER_TYPE_HARDWARE, 0, fl, lv, COUNT(lv), D3D11_SDK_VERSION, &g.d3d, 0, &g.d3dc);
    if (hr == E_INVALIDARG) hr = D3D11CreateDevice(0, D3D_DRIVER_TYPE_HARDWARE, 0, fl, lv + 1, COUNT(lv) - 1, D3D11_SDK_VERSION, &g.d3d, 0, &g.d3dc);
    if (FAILED(hr)) hr = D3D11CreateDevice(0, D3D_DRIVER_TYPE_WARP, 0, fl, lv + 1, COUNT(lv) - 1, D3D11_SDK_VERSION, &g.d3d, 0, &g.d3dc);
    if (FAILED(hr)) { LOG("d3d11 failed %08lx", hr); return false; }
    if (FAILED(g.d3d->QueryInterface(__uuidof(IDXGIDevice1), (void**)&g.dxdev))) return false;
    g.dxdev->SetMaximumFrameLatency(1);
    IDXGIAdapter* ad = 0; IDXGIFactory2* df = 0;
    g.dxdev->GetAdapter(&ad);
    if (ad) { ad->GetParent(__uuidof(IDXGIFactory2), (void**)&df); ad->Release(); }
    if (!df) { LOG("no dxgi factory2"); return false; }
    if (gfx_create_composed(df)) g.flip = true;
    else {
        DXGI_SWAP_CHAIN_DESC1 sd; memset(&sd, 0, sizeof sd);
        sd.Width = Max(1, g.pw); sd.Height = Max(1, g.ph); sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; sd.Scaling = DXGI_SCALING_NONE; sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        hr = df->CreateSwapChainForHwnd(g.d3d, g.hwnd, &sd, 0, 0, &g.sc);
        if (FAILED(hr)) { sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; hr = df->CreateSwapChainForHwnd(g.d3d, g.hwnd, &sd, 0, 0, &g.sc); }
        if (FAILED(hr)) { sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; sd.Scaling = DXGI_SCALING_STRETCH; hr = df->CreateSwapChainForHwnd(g.d3d, g.hwnd, &sd, 0, 0, &g.sc); }
        g.flip = SUCCEEDED(hr);
        if (FAILED(hr)) { sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD; sd.BufferCount = 1; sd.Scaling = DXGI_SCALING_STRETCH; hr = df->CreateSwapChainForHwnd(g.d3d, g.hwnd, &sd, 0, 0, &g.sc); }
        if (FAILED(hr)) { df->Release(); LOG("swapchain failed %08lx", hr); return false; }
    }
    df->MakeWindowAssociation(g.hwnd, DXGI_MWA_NO_ALT_ENTER);
    df->Release();
    if (FAILED(g.f->CreateDevice(g.dxdev, &g.d2dev))) return false;
    if (FAILED(g.d2dev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &g.dc))) return false;
    g.dc->SetDpi(g.dpi, g.dpi);
    g.dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    g.dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &g.br);
    // backdrop blur (Liquid-Glass panels); optional
    g.blur_ok = false;
    if (!getenv("PLAVNO_NOBLUR") && SUCCEEDED(g.dc->CreateEffect(CLSID_D2D1GaussianBlur, &g.blur))) {
        float sd2 = 22.f; g.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, D2D1_PROPERTY_TYPE_FLOAT, (const BYTE*)&sd2, sizeof sd2);
        UINT32 opt = 0 /*D2D1_GAUSSIANBLUR_OPTIMIZATION_SPEED*/; g.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_PROPERTY_TYPE_ENUM, (const BYTE*)&opt, sizeof opt);
        UINT32 bm = D2D1_BORDER_MODE_HARD; g.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_PROPERTY_TYPE_ENUM, (const BYTE*)&bm, sizeof bm);
        g.blur->GetOutput(&g.blur_out);
        D2D1_IMAGE_BRUSH_PROPERTIES ibp = D2D1::ImageBrushProperties(D2D1::RectF(0, 0, 1, 1), D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_INTERPOLATION_MODE_LINEAR);
        if (g.blur_out && SUCCEEDED(g.dc->CreateImageBrush(g.blur_out, &ibp, 0, &g.blur_brush))) g.blur_ok = true;
        else { SAFE_RELEASE(g.blur_out); SAFE_RELEASE(g.blur); }
    }
    D2D1_GRADIENT_STOP st[2] = { { 0, D2D1::ColorF(1, 1, 1, 1) }, { 1, D2D1::ColorF(1, 1, 1, 0) } };
    ID2D1GradientStopCollection* gs = 0; g.dc->CreateGradientStopCollection(st, 2, &gs);
    if (gs) {
        g.dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)), gs, &g.lin);
        g.dc->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 0), 1, 1), gs, &g.rad);
        gs->Release();
    }
    lg_init_device();
    if (!gfx_create_target()) return false;
    LOG("gfx ok: flip=%d blur=%d scene=%d %dx%d dpi %.0f", g.flip, g.blur_ok, g.use_scene, g.pw, g.ph, g.dpi);
    g.ok = true;
    return true;
}
#else
static bool gfx_create_device() {
    g.dc = pl_d2d_context();
    if (!g.dc) return false;
    g.dc->SetDpi(g.dpi, g.dpi);
    g.dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    g.dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &g.br);
    g.blur_ok = false; g.flip = true;
    D2D1_GRADIENT_STOP st[2] = { { 0, D2D1::ColorF(1, 1, 1, 1) }, { 1, D2D1::ColorF(1, 1, 1, 0) } };
    ID2D1GradientStopCollection* gs = 0; g.dc->CreateGradientStopCollection(st, 2, &gs);
    if (gs) {
        g.dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)), gs, &g.lin);
        g.dc->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 0), 1, 1), gs, &g.rad);
        gs->Release();
    }
    lg_init_device();
    if (!gfx_create_target()) return false;
    LOG("gfx ok (cairo): %dx%d dpi %.0f", g.pw, g.ph, g.dpi);
    g.ok = true;
    return true;
}
#endif
static void desktop_bg_release();
static void gfx_release_device_res() {
    desktop_bg_release();
    gfx_release_target();
    lg_release_device();
    for (int i = 0; i < g.imgs.n; i++) { Img* m = g.imgs[i]; SAFE_RELEASE(m->brush); SAFE_RELEASE(m->bmp); if (m->state == 2 || m->state == 3) m->state = 0; }
    g.img_bytes = 0;
    for (int i = 0; i < g.nsh; i++) SAFE_RELEASE(g.sh[i].bmp);
    g.nsh = 0;
    for (int i = 0; i < g.ngr; i++) SAFE_RELEASE(g.gr[i].g);
    g.ngr = 0;
    for (int i = 0; i < g.nsoft; i++) { SAFE_RELEASE(g.soft[i].brush); SAFE_RELEASE(g.soft[i].bmp); }
    g.nsoft = 0;
    SAFE_RELEASE(g.lin); SAFE_RELEASE(g.rad);
    SAFE_RELEASE(g.snow_soft); SAFE_RELEASE(g.snow_bokeh); SAFE_RELEASE(g.snow_drift);
    SAFE_RELEASE(g.blur_brush); SAFE_RELEASE(g.blur_out); SAFE_RELEASE(g.blur);
    SAFE_RELEASE(g.br); SAFE_RELEASE(g.dc); SAFE_RELEASE(g.d2dev);
#ifndef __linux__
    gfx_release_composition();
#endif
    SAFE_RELEASE(g.sc);
    SAFE_RELEASE(g.dxdev); SAFE_RELEASE(g.d3dc); SAFE_RELEASE(g.d3d);
    g.ok = false;
}
static bool gfx_font_exists(const wchar_t* fam) {
    IDWriteFontCollection* fc = 0; UINT32 idx; BOOL ex = FALSE;
    if (SUCCEEDED(g.dw->GetSystemFontCollection(&fc, FALSE)) && fc) { fc->FindFamilyName(fam, &idx, &ex); fc->Release(); }
    return ex != 0;
}
static void gfx_init_fonts() {
#ifdef __linux__
    // bundled Roboto (fonts/ next to the binary: metrics close to Segoe UI) or a common desktop UI family
    static const wchar_t* fams[] = { L"Roboto", L"Inter", L"Noto Sans", L"Ubuntu", L"Cantarell", L"Open Sans", L"DejaVu Sans", L"Liberation Sans" };
    const wchar_t* text = L"Sans"; const wchar_t* disp = 0;
    const char* ov = getenv("PLAVNO_FONT");
    static wchar_t ovw[128];
    if (ov && ov[0]) { int k = 0; for (; ov[k] && k < 127; k++) ovw[k] = (wchar_t)(unsigned char)ov[k]; ovw[k] = 0; text = ovw; }
    else for (int i = 0; i < COUNT(fams); i++) if (gfx_font_exists(fams[i])) { text = fams[i]; break; }
    if (!wcscmp(text, L"Inter") && gfx_font_exists(L"Inter Display")) disp = L"Inter Display";
    if (!disp) disp = text;
#else
    const wchar_t* text = L"Segoe UI"; const wchar_t* disp = L"Segoe UI";
    if (gfx_font_exists(L"Segoe UI Variable Text")) { text = L"Segoe UI Variable Text"; disp = L"Segoe UI Variable Display"; if (!gfx_font_exists(disp)) disp = text; }
    else if (!gfx_font_exists(L"Segoe UI")) { text = disp = gfx_font_exists(L"Arial") ? L"Arial" : L"Tahoma"; }
#endif
    for (int i = 0; i < F_COUNT; i++) {
        FontDef* fd = &g_fontdefs[i];
        IDWriteTextFormat* tf = 0;
        g.dw->CreateTextFormat(fd->display ? disp : text, 0, fd->w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, fd->size, L"ru-ru", &tf);
        if (!tf) continue;
        tf->SetWordWrapping(fd->wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        if (!fd->wrap) {
            g.dw->CreateEllipsisTrimmingSign(tf, &g.ellipsis[i]);
            DWRITE_TRIMMING tr = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
            tf->SetTrimming(&tr, g.ellipsis[i]);
        }
        g.fmt[i] = tf;
        IDWriteTextLayout* l = 0; g.dw->CreateTextLayout(L"Ag", 2, tf, 1000, 1000, &l);
        DWRITE_TEXT_METRICS m; memset(&m, 0, sizeof m); if (l) { l->GetMetrics(&m); l->Release(); }
        g.line_h[i] = m.height > 0 ? m.height : fd->size * 1.33f;
    }
}
static bool gfx_init(HWND hwnd, float dpi) {
    g.hwnd = hwnd; g.alpha = 1; g.xf = D2D1::Matrix3x2F::Identity();
    RECT rc; GetClientRect(hwnd, &rc); g.pw = Max<LONG>(1, rc.right - rc.left); g.ph = Max<LONG>(1, rc.bottom - rc.top);
    gfx_set_dpi(dpi);
    D2D1_FACTORY_OPTIONS fo; fo.debugLevel = D2D1_DEBUG_LEVEL_NONE;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &fo, (void**)&g.f))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&g.dw))) return false;
    D2D1_STROKE_STYLE_PROPERTIES1 ssp; memset(&ssp, 0, sizeof ssp); ssp.startCap = ssp.endCap = ssp.dashCap = D2D1_CAP_STYLE_ROUND; ssp.lineJoin = D2D1_LINE_JOIN_ROUND; ssp.miterLimit = 10.f; ssp.dashStyle = D2D1_DASH_STYLE_SOLID; ssp.transformType = D2D1_STROKE_TRANSFORM_TYPE_NORMAL;
    ID2D1StrokeStyle1* ss = 0; g.f->CreateStrokeStyle(&ssp, 0, 0, &ss); g.round_stroke = ss;
    gfx_init_fonts();
    return gfx_create_device();
}
#ifndef __linux__
static void gfx_resize(int pw, int ph) {
    pw = Max(1, pw); ph = Max(1, ph);
    if (!g.ok) { g.pw = pw; g.ph = ph; gfx_set_dpi(g.base_dpi); return; }
    if (pw == g.pw && ph == g.ph) return;
    g.pw = pw; g.ph = ph; gfx_set_dpi(g.base_dpi);
    gfx_release_target();
    HRESULT hr = g.sc->ResizeBuffers(0, pw, ph, DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(hr) || !gfx_create_target()) { LOG("resize failed %08lx", hr); gfx_release_device_res(); }
}
#else
static void gfx_resize(int pw, int ph) {
    pw = Max(1, pw); ph = Max(1, ph);
    if (!g.ok) { g.pw = pw; g.ph = ph; gfx_set_dpi(g.base_dpi); return; }
    if (pw == g.pw && ph == g.ph) return;
    g.pw = pw; g.ph = ph; gfx_set_dpi(g.base_dpi);
    gfx_release_target();
    if (!gfx_create_target()) { LOG("resize failed"); gfx_release_device_res(); }
}
#endif

// ---------------- frame ----------------
static void gfx_begin() {
    g.frame++; g.alpha = 1; g.na = 0; g.nx = 0; g.xf = D2D1::Matrix3x2F::Identity(); g.in_overlay = false;
    for (int i = 0; i < g.ncl; i++) SAFE_RELEASE(g.cl[i].geo);
    g.ncl = 0; g_lg3d = false; lg_frame_begin();
    g.dc->SetTarget(g.use_scene ? (ID2D1Image*)g.scene : (ID2D1Image*)g.target);
    g.dc->BeginDraw();
    g.dc->SetTransform(g.xf);
    g.dc->Clear(g_desktop_mode && g.composed ? D2D1::ColorF(0, 0, 0, 0) : col(C_BG));
}
// switch from the "scene" (content that glass can blur) to the final target
static void gfx_overlay() {
    if (g_dry || g.in_overlay) return;
    g.in_overlay = true;
    if (!g.use_scene) return;
    g.dc->SetTarget(g.target);
    g.dc->SetTransform(D2D1::Matrix3x2F::Identity());
    g.dc->DrawImage(g.scene, D2D1::Point2F(0, 0), D2D1::RectF(0, 0, g.w, g.h), D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1_COMPOSITE_MODE_SOURCE_COPY);
    g.dc->SetTransform(g.xf);
}
static HRESULT lg_frame_end();
#ifndef __linux__
static bool gfx_end() {
    gfx_overlay();
    HRESULT hr = lg_frame_end();
    if (hr == (HRESULT)D2DERR_RECREATE_TARGET) { gfx_release_device_res(); return false; }
    DXGI_PRESENT_PARAMETERS pp; memset(&pp, 0, sizeof pp);
    hr = g.sc->Present1(1, 0, &pp);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) { LOG("device lost"); gfx_release_device_res(); return false; }
    g.occluded = hr == DXGI_STATUS_OCCLUDED;
    g.frames_drawn++;
    return true;
}
#else
static bool gfx_end() {
    gfx_overlay();
    HRESULT hr = lg_frame_end();
    if (hr == (HRESULT)D2DERR_RECREATE_TARGET) { gfx_release_device_res(); return false; }
    if (g_fb_surf) cairo_surface_flush(g_fb_surf);
    if (!pl_win_present(g_fb_data, g_fb_stride, g.pw, g.ph)) g.occluded = false;
    g.occluded = false;
    g.frames_drawn++;
    return true;
}
#endif

// ---------------- state stacks ----------------
static void push_alpha(float a) { if (g.na < 32) g.astack[g.na++] = g.alpha; g.alpha *= a; }
static void pop_alpha() { if (g.na) g.alpha = g.astack[--g.na]; }
static void push_xform(const D2D1_MATRIX_3X2_F& m) { if (g_dry) return; if (g.nx < 16) g.xstack[g.nx++] = g.xf; g.xf = m * g.xf; g.dc->SetTransform(g.xf); }
static void push_scale(float s, float cx, float cy) { push_xform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(cx, cy))); }
static void push_translate(float x, float y) { push_xform(D2D1::Matrix3x2F::Translation(x, y)); }
static void pop_xform() { if (g_dry) return; if (g.nx) g.xf = g.xstack[--g.nx]; g.dc->SetTransform(g.xf); }
static void push_clip(Rect r) { if (g_dry) return;
    if (g.ncl < 16) { Gfx::Cl& c = g.cl[g.ncl++]; c.kind = 0; c.r = r.d2(); c.xf = g.xf; c.geo = 0; }
    if (!g_lg3d) g.dc->PushAxisAlignedClip(r.d2(), D2D1_ANTIALIAS_MODE_ALIASED);
}
static void pop_clip() { if (g_dry || !g.ncl) return; g.ncl--; if (!g_lg3d) g.dc->PopAxisAlignedClip(); }
static void push_rclip(Rect r, float rad) { if (g_dry) return; // rounded clip via layer
    ID2D1RoundedRectangleGeometry* geo = 0;
    g.f->CreateRoundedRectangleGeometry(D2D1::RoundedRect(r.d2(), rad, rad), &geo);
    if (g.ncl < 16) { Gfx::Cl& c = g.cl[g.ncl++]; c.kind = 1; c.r = r.d2(); c.xf = g.xf; c.geo = geo; }
    if (!g_lg3d) {
        D2D1_LAYER_PARAMETERS1 lp = D2D1::LayerParameters1(r.d2(), geo, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), 1.f, 0, D2D1_LAYER_OPTIONS1_NONE);
        g.dc->PushLayer(&lp, 0);
    }
}
static void pop_rclip() { if (g_dry || !g.ncl) return; Gfx::Cl& c = g.cl[--g.ncl]; if (!g_lg3d) g.dc->PopLayer(); SAFE_RELEASE(c.geo); }

// ---------------- primitives ----------------
static void fill_rect(Rect r, u32 c) { if (g_dry) return; D2D(); g.dc->FillRectangle(r.d2(), brush(c)); }
static void fill_rrect(Rect r, float rad, u32 c) { if (g_dry) return; D2D(); if (rad <= 0.01f) fill_rect(r, c); else g.dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2(), rad, rad), brush(c)); }
static void stroke_rrect(Rect r, float rad, u32 c, float w) { if (g_dry) return; D2D(); g.dc->DrawRoundedRectangle(D2D1::RoundedRect(r.inset(w * 0.5f).d2(), rad, rad), brush(c), w); }
static void fill_circle(float cx, float cy, float rad, u32 c) { if (g_dry) return; D2D(); g.dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), brush(c)); }
static void stroke_circle(float cx, float cy, float rad, u32 c, float w) { if (g_dry) return; D2D(); g.dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), brush(c), w); }
static void line(float x0, float y0, float x1, float y1, u32 c, float w) { if (g_dry) return; D2D(); g.dc->DrawLine(D2D1::Point2F(x0, y0), D2D1::Point2F(x1, y1), brush(c), w, g.round_stroke); }
static Gfx::SoftGrad* safe_gradient(u32 c0, u32 c1, int kind) {
    for (int i = 0; i < g.nsoft; i++) if (g.soft[i].c0 == c0 && g.soft[i].c1 == c1 && g.soft[i].kind == kind) return &g.soft[i];
    if (g.nsoft == COUNT(g.soft)) {
        SAFE_RELEASE(g.soft[0].brush); SAFE_RELEASE(g.soft[0].bmp);
        memmove(g.soft, g.soft+1, sizeof(g.soft[0])*(COUNT(g.soft)-1)); g.nsoft--;
    }
    int w = kind == 0 ? 1 : 128, h = kind == 0 || kind == 2 ? 128 : 1;
    u32* px = (u32*)xmalloc((size_t)w*h*4);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float t = kind == 0 ? y/(float)(h-1) : x/(float)(w-1), mask = 1;
        if (kind == 2) {
            float qx = (x+0.5f-w*0.5f)/(w*0.5f), qy = (y+0.5f-h*0.5f)/(h*0.5f);
            float r = sqrtf(qx*qx+qy*qy); t = smooth01(r); mask = sat((1-r)*w*0.5f+0.5f);
        } else if (kind == 3) mask = smooth01((1-fabsf(t*2-1))/0.34f);
        float a = lerpf((float)(c0>>24), (float)(c1>>24), t)*mask;
        u32 out = (u32)(a+0.5f)<<24;
        for (int c = 0; c < 3; c++) {
            float v = lerpf((float)((c0>>(c*8))&255), (float)((c1>>(c*8))&255), t)*a/255.f;
            out |= (u32)(v+0.5f)<<(c*8);
        }
        px[y*w+x] = out;
    }
    Gfx::SoftGrad* s = &g.soft[g.nsoft++]; memset(s, 0, sizeof *s); s->c0=c0; s->c1=c1; s->kind=kind;
    D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    g.dc->CreateBitmap(D2D1::SizeU(w,h), px, w*4, &bp, &s->bmp); free(px);
    if (s->bmp) ((ID2D1RenderTarget*)g.dc)->CreateBitmapBrush(s->bmp, D2D1::BitmapBrushProperties(), D2D1::BrushProperties(), &s->brush);
    return s;
}
static ID2D1BitmapBrush* safe_gradient_brush(Rect r, u32 c0, u32 c1, int kind) {
    Gfx::SoftGrad* s = safe_gradient(c0, c1, kind);
    if (!s->brush) return 0;
    D2D1_SIZE_F sz = s->bmp->GetSize();
    s->brush->SetTransform(D2D1::Matrix3x2F::Scale(r.w/sz.width, r.h/sz.height)*D2D1::Matrix3x2F::Translation(r.x,r.y));
    s->brush->SetOpacity(g.alpha);
    return s->brush;
}
static ID2D1GradientStopCollection* grad_stops(u32 c0, u32 c1) {
    for (int i = 0; i < g.ngr; i++) if (g.gr[i].c0 == c0 && g.gr[i].c1 == c1) return g.gr[i].g;
    if (g.ngr == COUNT(g.gr)) { SAFE_RELEASE(g.gr[0].g); memmove(g.gr, g.gr + 1, sizeof(g.gr[0]) * (COUNT(g.gr) - 1)); g.ngr--; }
    float s = g.alpha; g.alpha = 1;
    D2D1_GRADIENT_STOP st[2] = { { 0, col(c0) }, { 1, col(c1) } };
    g.alpha = s;
    ID2D1GradientStopCollection* gs = 0; g.dc->CreateGradientStopCollection(st, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &gs);
    g.gr[g.ngr].c0 = c0; g.gr[g.ngr].c1 = c1; g.gr[g.ngr].g = gs; g.ngr++;
    return gs;
}
static void fill_rrect_grad(Rect r, float rad, u32 c0, u32 c1, bool vertical) { if (g_dry) return; if (lg_rrect_grad(r, rad, c0, c1, vertical)) return; D2D();
    ID2D1BitmapBrush* b = safe_gradient_brush(r, c0, c1, vertical ? 0 : 1);
    if (!b) { fill_rrect(r, rad, c0); return; }
    if (rad > 0) g.dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2(), rad, rad), b); else g.dc->FillRectangle(r.d2(), b);
}
static void stroke_rrect_grad(Rect r, float rad, u32 c0, u32 c1, float w) { if (g_dry) return; D2D();
    ID2D1BitmapBrush* b = safe_gradient_brush(r, c0, c1, 0); if (!b) return;
    g.dc->DrawRoundedRectangle(D2D1::RoundedRect(r.inset(w * 0.5f).d2(), rad, rad), b, w);
}
static void radial(float cx, float cy, float rx, float ry, u32 c0, u32 c1) { if (g_dry) return; if (lg_radial(cx, cy, rx, ry, c0, c1)) return; D2D();
    Gfx::SoftGrad* s = safe_gradient(c0,c1,2); if (!s->bmp) return;
    D2D1_RECT_F dst = D2D1::RectF(cx-rx,cy-ry,cx+rx,cy+ry);
    g.dc->DrawBitmap(s->bmp, &dst, g.alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

// 9-slice soft shadow (CPU-generated, cached per radius/blur)
static void box_blur_a(u8* a, int w, int h, int r) {
    if (r < 1) return;
    u8* tmp = (u8*)xmalloc((size_t)w * h);
    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < h; y++) { // horizontal
            u8* row = a + y * w; int acc = 0; int n = 2 * r + 1;
            for (int x = -r; x <= r; x++) acc += row[Clamp(x, 0, w - 1)];
            for (int x = 0; x < w; x++) { tmp[y * w + x] = (u8)(acc / n); acc += row[Clamp(x + r + 1, 0, w - 1)] - row[Clamp(x - r, 0, w - 1)]; }
        }
        for (int x = 0; x < w; x++) { // vertical
            int acc = 0; int n = 2 * r + 1;
            for (int y = -r; y <= r; y++) acc += tmp[Clamp(y, 0, h - 1) * w + x];
            for (int y = 0; y < h; y++) { a[y * w + x] = (u8)(acc / n); acc += tmp[Clamp(y + r + 1, 0, h - 1) * w + x] - tmp[Clamp(y - r, 0, h - 1) * w + x]; }
        }
    }
    free(tmp);
}
static Gfx::Sh* shadow_get(int r, int b) {
    for (int i = 0; i < g.nsh; i++) if (g.sh[i].r == r && g.sh[i].b == b) return &g.sh[i];
    if (g.nsh == COUNT(g.sh)) { SAFE_RELEASE(g.sh[0].bmp); memmove(g.sh, g.sh + 1, sizeof(g.sh[0]) * (COUNT(g.sh) - 1)); g.nsh--; }
    int pad = b * 2, n = 2 * (r + pad) + 4;
    u8* a = (u8*)xcalloc((size_t)n * n);
    // rounded rect from pad..n-pad
    for (int y = pad; y < n - pad; y++) for (int x = pad; x < n - pad; x++) {
        float dx = 0, dy = 0;
        if (x < pad + r) dx = (float)(pad + r - x - 0.5f); else if (x >= n - pad - r) dx = (float)(x - (n - pad - r) + 0.5f);
        if (y < pad + r) dy = (float)(pad + r - y - 0.5f); else if (y >= n - pad - r) dy = (float)(y - (n - pad - r) + 0.5f);
        float d = sqrtf(dx * dx + dy * dy);
        a[y * n + x] = (dx > 0 && dy > 0) ? (u8)(sat((float)r - d + 0.5f) * 255) : 255;
    }
    box_blur_a(a, n, n, Max(1, b / 2));
    u32* px = (u32*)xmalloc((size_t)n * n * 4);
    for (int i = 0; i < n * n; i++) px[i] = (u32)a[i] << 24;
    free(a);
    Gfx::Sh* s = &g.sh[g.nsh++]; s->r = r; s->b = b; s->n = n; s->bmp = 0;
    D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    g.dc->CreateBitmap(D2D1::SizeU(n, n), px, n * 4, &bp, &s->bmp);
    free(px);
    return s;
}
static void shadow(Rect r, float rad, float blur, float alpha, float dy = 0) { if (g_dry) return; D2D();
    if (alpha * g.alpha < 0.01f) return;
    int rp = Max(1, (int)(rad * g.scale + 0.5f)), bp = Max(2, (int)(blur * g.scale + 0.5f));
    Gfx::Sh* s = shadow_get(rp, bp); if (!s || !s->bmp) return;
    float S = g.scale; float edge = (float)(rp + bp * 2 + 2) / S; // dip size of corner slice
    float pad = (float)(bp * 2) / S;
    Rect o = { r.x - pad, r.y - pad + dy, r.w + 2 * pad, r.h + 2 * pad };
    float ce = Min(edge, Min(o.w, o.h) * 0.5f);
    float n = (float)s->n, cs = ce * S; // corner size in source px
    float xs[4] = { o.x, o.x + ce, o.r() - ce, o.r() }, ys[4] = { o.y, o.y + ce, o.b() - ce, o.b() };
    float us[4] = { 0, cs, n - cs, n }, vs[4] = { 0, cs, n - cs, n };
    float op = alpha * g.alpha;
    for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) {
        if (xs[i + 1] <= xs[i] || ys[j + 1] <= ys[j]) continue;
        D2D1_RECT_F d = D2D1::RectF(xs[i], ys[j], xs[i + 1], ys[j + 1]);
        D2D1_RECT_F sr = D2D1::RectF(us[i], vs[j], us[i + 1], vs[j + 1]);
        if (i == 1) { sr.left = n * 0.5f - 0.5f; sr.right = n * 0.5f + 0.5f; }
        if (j == 1) { sr.top = n * 0.5f - 0.5f; sr.bottom = n * 0.5f + 0.5f; }
        g.dc->DrawBitmap(s->bmp, &d, op, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &sr);
    }
}

// Liquid-glass panel: blurred backdrop + tint + specular rim
static void glass(Rect r, float rad, float strength = 1.f, u32 tint = 0xB82A2A32u, bool blur = true) { if (g_dry) return; D2D();
    if (r.w <= 0 || r.h <= 0) return;
    bool blurred = false;
    if (blur && g.in_overlay && g.use_scene && g.blur_brush && strength > 0.01f) {
        D2D1_RECT_F srr = D2D1::RectF(r.x - 2, r.y - 2, r.r() + 2, r.b() + 2); g.blur_brush->SetSourceRectangle(&srr);
        g.blur_brush->SetOpacity(g.alpha * sat(strength));
        // the brush is in target space: neutralize the current transform
        D2D1_MATRIX_3X2_F inv = g.xf; if (D2D1InvertMatrix(&inv)) g.blur_brush->SetTransform(inv);
        g.dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2(), rad, rad), g.blur_brush);
        blurred = true;
    }
    float ta = blurred ? 1.f : 1.25f;
    fill_rrect(r, rad, with_a(tint, Min(1.f, ta * strength)));
    // soft top sheen
    fill_rrect_grad({ r.x, r.y, r.w, Min(r.h, 46.f) }, rad, with_a(0xFFFFFFFFu, 0.07f * strength), 0x00FFFFFFu, true);
    // rim light (brighter top-left, fading)
    stroke_rrect_grad(r, rad, with_a(0xFFFFFFFFu, 0.20f * strength), with_a(0xFFFFFFFFu, 0.05f * strength), 1.f);
}

// ---------------- text ----------------
static TL* tl_get(int font, const wchar_t* s, float maxw) {
    if (!s) s = L"";
    u64 h = hmix(fnv64w(s), ((u64)font << 40) ^ (u64)(i64)(maxw * 4));
    int slot = (int)(h & 4095);
    for (TL* t = g.tl[slot]; t; t = t->next) if (t->h == h && t->font == font && t->maxw == maxw && !wcscmp(t->s, s)) { t->used = g.frame; return t; }
    TL* t = (TL*)xcalloc(sizeof(TL));
    t->h = h; t->font = font; t->maxw = maxw; t->s = xwcsdup(s); t->used = g.frame;
    g.dw->CreateTextLayout(s, (UINT32)wcslen(s), g.fmt[font], maxw > 0 ? maxw : 100000.f, 10000.f, &t->lay);
    if (t->lay) {
        DWRITE_TEXT_METRICS m; t->lay->GetMetrics(&m);
        t->w = m.widthIncludingTrailingWhitespace; t->h2 = m.height;
    }
    t->next = g.tl[slot]; g.tl[slot] = t; g.ntl++;
    return t;
}
static void tl_gc() { // drop layouts unused for a while
    if (g.ntl < 1500) return;
    for (int i = 0; i < 4096; i++) {
        TL** pp = &g.tl[i];
        while (*pp) { TL* t = *pp; if (g.frame - t->used > 240) { *pp = t->next; SAFE_RELEASE(t->lay); free(t->s); free(t); g.ntl--; } else pp = &t->next; }
    }
}
static float text_w(int font, const wchar_t* s) { TL* t = tl_get(font, s, 0); return t->w; }
static float text_h(int font, const wchar_t* s, float w) { TL* t = tl_get(font, s, w); return t->h2; }
enum { AL_L = 0, AL_C = 1, AL_R = 2 };
// draws text vertically centred in [y, y+h] (h<=0: top aligned at y)
static void text(int font, const wchar_t* s, float x, float y, float w, float h, u32 c, int align = AL_L) {
    if (!s || !s[0] || w <= 1 || g_dry) return;
    D2D();
    TL* t = tl_get(font, s, w);
    if (!t->lay) return;
    DWRITE_TEXT_ALIGNMENT ta = align == AL_C ? DWRITE_TEXT_ALIGNMENT_CENTER : align == AL_R ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING;
    t->lay->SetTextAlignment(ta);
    float lh = g_fontdefs[font].wrap ? t->h2 : g.line_h[font];
    float yy = h > 0 ? y + (h - lh) * 0.5f : y;
    g.dc->DrawTextLayout(D2D1::Point2F(x, yy), t->lay, brush(c), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}
static void text_free_all() {
    for (int i = 0; i < 4096; i++) { TL* t = g.tl[i]; while (t) { TL* n = t->next; SAFE_RELEASE(t->lay); free(t->s); free(t); t = n; } g.tl[i] = 0; }
    g.ntl = 0;
}

// ---------------- images (covers) ----------------
enum { IMG_BLUR = 1, IMG_ROUND = 2, IMG_PAL = 4, IMG_SOFT = 8 }; // IMG_SOFT: light blur (cover inside the wave glass)
static const int g_cover_sizes[] = { 50, 100, 200, 300, 400, 600, 800, 1000 };
struct ImgJob : Job { u64 key; int px, flags; char uri[512]; u32* pix; int w, h; u32 pal[4]; bool has_pal; };
#ifndef __linux__
static thread_local IWICImagingFactory* t_wic;
static IWICImagingFactory* wic() {
    if (!t_wic) CoCreateInstance(CLSID_WICImagingFactory, 0, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&t_wic));
    return t_wic;
}
// decode + cover-crop + scale to px*px premultiplied BGRA
static u32* wic_decode(const u8* data, size_t n, int px, int* ow, int* oh) {
    IWICImagingFactory* f = wic(); if (!f) return 0;
    IWICStream* st = 0; IWICBitmapDecoder* dec = 0; IWICBitmapFrameDecode* fr = 0; IWICBitmapScaler* sc = 0;
    IWICBitmapClipper* cl = 0; IWICFormatConverter* cv = 0; u32* out = 0;
    if (FAILED(f->CreateStream(&st)) || FAILED(st->InitializeFromMemory((BYTE*)data, (DWORD)n))) goto done;
    if (FAILED(f->CreateDecoderFromStream(st, 0, WICDecodeMetadataCacheOnDemand, &dec))) goto done;
    if (FAILED(dec->GetFrame(0, &fr))) goto done;
    {
        UINT w = 0, h = 0; fr->GetSize(&w, &h); if (!w || !h) goto done;
        float k = (float)px / (float)Min(w, h);
        UINT sw = Max(1u, (UINT)(w * k + 0.5f)), sh = Max(1u, (UINT)(h * k + 0.5f));
        if (FAILED(f->CreateBitmapScaler(&sc))) goto done;
        if (FAILED(sc->Initialize(fr, sw, sh, (WICBitmapInterpolationMode)4 /*HighQualityCubic*/)) && FAILED(sc->Initialize(fr, sw, sh, WICBitmapInterpolationModeFant))) goto done;
        IWICBitmapSource* src = sc;
        if (sw != (UINT)px || sh != (UINT)px) {
            if (FAILED(f->CreateBitmapClipper(&cl))) goto done;
            WICRect r = { (INT)(sw - Min(sw, (UINT)px)) / 2, (INT)(sh - Min(sh, (UINT)px)) / 2, (INT)Min(sw, (UINT)px), (INT)Min(sh, (UINT)px) };
            if (FAILED(cl->Initialize(sc, &r))) goto done;
            src = cl;
        }
        if (FAILED(f->CreateFormatConverter(&cv)) || FAILED(cv->Initialize(src, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, 0, 0, WICBitmapPaletteTypeCustom))) goto done;
        UINT cw, ch; cv->GetSize(&cw, &ch);
        out = (u32*)xmalloc((size_t)cw * ch * 4);
        if (FAILED(cv->CopyPixels(0, cw * 4, cw * ch * 4, (BYTE*)out))) { free(out); out = 0; goto done; }
        *ow = (int)cw; *oh = (int)ch;
    }
done:
    SAFE_RELEASE(cv); SAFE_RELEASE(cl); SAFE_RELEASE(sc); SAFE_RELEASE(fr); SAFE_RELEASE(dec); SAFE_RELEASE(st);
    return out;
}
#else
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_NO_FAILURE_STRINGS
#include "../third_party/stb_image.h"
// optional WebP through the system libwebp (dlopen: no build or runtime dependency)
static u8* webp_decode(const u8* data, size_t n, int* w, int* h) {
    typedef int (*GetInfo)(const u8*, size_t, int*, int*);
    typedef u8* (*DecodeRGBA)(const u8*, size_t, int*, int*);
    typedef void (*FreeFn)(void*);
    static GetInfo gi; static DecodeRGBA dec; static FreeFn fr; static int tried;
    if (n < 12 || memcmp(data, "RIFF", 4) || memcmp(data + 8, "WEBP", 4)) return 0;
    if (!__atomic_load_n(&tried, __ATOMIC_ACQUIRE)) {
        void* l = dlopen("libwebp.so.7", RTLD_NOW | RTLD_LOCAL); if (!l) l = dlopen("libwebp.so.6", RTLD_NOW | RTLD_LOCAL);
        if (l) { gi = (GetInfo)dlsym(l, "WebPGetInfo"); dec = (DecodeRGBA)dlsym(l, "WebPDecodeRGBA"); fr = (FreeFn)dlsym(l, "WebPFree"); }
        __atomic_store_n(&tried, 1, __ATOMIC_RELEASE);
    }
    if (!gi || !dec || !gi(data, n, w, h)) return 0;
    u8* p = dec(data, n, w, h); if (!p) return 0;
    u8* r = (u8*)malloc((size_t)*w * *h * 4); if (r) memcpy(r, p, (size_t)*w * *h * 4);
    if (fr) fr(p); else free(p);
    return r;
}
// decode + cover-crop + scale to px*px premultiplied BGRA
static u32* wic_decode(const u8* data, size_t n, int px, int* ow, int* oh) {
    int w = 0, h = 0, comp = 0;
    u8* rgba = stbi_load_from_memory(data, (int)n, &w, &h, &comp, 4);
    bool stb = rgba != 0;
    if (!rgba) rgba = webp_decode(data, n, &w, &h);
    if (!rgba || w <= 0 || h <= 0 || px <= 0) { if (stb) stbi_image_free(rgba); else free(rgba); return 0; }
    // RGBA (straight) -> premultiplied BGRA in place
    u32* src = (u32*)rgba;
    for (size_t i = 0, m = (size_t)w * h; i < m; i++) {
        u8* q = rgba + i * 4; u32 a = q[3];
        u32 r = q[0] * a / 255, gg = q[1] * a / 255, b = q[2] * a / 255;
        src[i] = (a << 24) | (r << 16) | (gg << 8) | b;
    }
    float k = (float)px / (float)Min(w, h);
    int sw = Max(1, (int)(w * k + 0.5f)), sh = Max(1, (int)(h * k + 0.5f));
    int cw = Min(sw, px), ch = Min(sh, px), ox = (sw - cw) / 2, oy = (sh - ch) / 2;
    u32* out = (u32*)xmalloc((size_t)cw * ch * 4);
    cairo_surface_t* ss = cairo_image_surface_create_for_data(rgba, CAIRO_FORMAT_ARGB32, w, h, w * 4);
    cairo_surface_t* ds = cairo_image_surface_create_for_data((unsigned char*)out, CAIRO_FORMAT_ARGB32, cw, ch, cw * 4);
    bool ok = cairo_surface_status(ss) == CAIRO_STATUS_SUCCESS && cairo_surface_status(ds) == CAIRO_STATUS_SUCCESS;
    if (ok) {
        cairo_t* cr = cairo_create(ds);
        cairo_translate(cr, -ox, -oy); cairo_scale(cr, (double)sw / w, (double)sh / h);
        cairo_set_source_surface(cr, ss, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_paint(cr);
        ok = cairo_status(cr) == CAIRO_STATUS_SUCCESS;
        cairo_destroy(cr);
        cairo_surface_flush(ds);
    }
    cairo_surface_destroy(ds); cairo_surface_destroy(ss);
    if (stb) stbi_image_free(rgba); else free(rgba);
    if (!ok) { free(out); return 0; }
    *ow = cw; *oh = ch;
    return out;
}
#endif
// light blur of a premultiplied BGRA image (3 box passes ~ gaussian): the cover inside the wave glass
static void soft_process(u32* px, int w, int h, int r) {
    if (r < 1 || w < 4 || h < 4) return;
    float* f = (float*)xmalloc(sizeof(float) * 4 * w * h); float* t = (float*)xmalloc(sizeof(float) * 4 * w * h);
    for (int i = 0; i < w * h; i++) { u32 c = px[i]; for (int k = 0; k < 4; k++) f[i * 4 + k] = (float)((c >> (k * 8)) & 255); }
    float inv = 1.f / (2 * r + 1);
    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < h; y++) for (int k = 0; k < 4; k++) {
            float acc = 0; for (int i = -r; i <= r; i++) acc += f[(y * w + Clamp(i, 0, w - 1)) * 4 + k];
            for (int x = 0; x < w; x++) {
                t[(y * w + x) * 4 + k] = acc * inv;
                acc += f[(y * w + Min(x + r + 1, w - 1)) * 4 + k] - f[(y * w + Max(x - r, 0)) * 4 + k];
            }
        }
        for (int x = 0; x < w; x++) for (int k = 0; k < 4; k++) {
            float acc = 0; for (int i = -r; i <= r; i++) acc += t[(Clamp(i, 0, h - 1) * w + x) * 4 + k];
            for (int y = 0; y < h; y++) {
                f[(y * w + x) * 4 + k] = acc * inv;
                acc += t[(Min(y + r + 1, h - 1) * w + x) * 4 + k] - t[(Max(y - r, 0) * w + x) * 4 + k];
            }
        }
    }
    for (int i = 0; i < w * h; i++) { u32 c = 0; for (int k = 0; k < 4; k++) c |= (u32)Clamp(f[i * 4 + k] + 0.5f, 0.f, 255.f) << (k * 8); px[i] = c; }
    free(f); free(t);
}
// heavy blur + saturation for ambient backgrounds (small image, upscaled on GPU)
static void ambient_process(u32* px, int w, int h) {
    float* f = (float*)xmalloc(sizeof(float) * 3 * w * h);
    for (int i = 0; i < w * h; i++) { u32 c = px[i]; f[i * 3] = (float)((c >> 16) & 255); f[i * 3 + 1] = (float)((c >> 8) & 255); f[i * 3 + 2] = (float)(c & 255); }
    float* t = (float*)xmalloc(sizeof(float) * 3 * w * h);
    int r = Max(2, w / 9);
    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) for (int c = 0; c < 3; c++) {
            float acc = 0; for (int k = -r; k <= r; k++) acc += f[(y * w + Clamp(x + k, 0, w - 1)) * 3 + c];
            t[(y * w + x) * 3 + c] = acc / (2 * r + 1);
        }
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) for (int c = 0; c < 3; c++) {
            float acc = 0; for (int k = -r; k <= r; k++) acc += t[(Clamp(y + k, 0, h - 1) * w + x) * 3 + c];
            f[(y * w + x) * 3 + c] = acc / (2 * r + 1);
        }
    }
    for (int i = 0; i < w * h; i++) {
        float R = f[i * 3], G = f[i * 3 + 1], B = f[i * 3 + 2];
        float l = 0.299f * R + 0.587f * G + 0.114f * B;
        R = l + (R - l) * 1.45f; G = l + (G - l) * 1.45f; B = l + (B - l) * 1.45f;  // saturate
        float k = 0.62f; R *= k; G *= k; B *= k;                                    // keep it dark (graphite UI)
        // gentle lavender grade
        R = R * 0.9f + 0x23 * 0.1f + 6; G = G * 0.9f + 0x23 * 0.1f; B = B * 0.9f + 0x29 * 0.1f + 12;
        u32 rr = (u32)Clamp(R, 0.f, 255.f), gg = (u32)Clamp(G, 0.f, 255.f), bb = (u32)Clamp(B, 0.f, 255.f);
        px[i] = 0xFF000000u | rr << 16 | gg << 8 | bb;
    }
    free(f); free(t);
}
// ---- palette: a few dominant, vivid colours of a cover (k-means on a 40x40 thumbnail) ----
static void rgb_hsl(float r, float g_, float b, float* h, float* s, float* l) {
    float mx = Max(r, Max(g_, b)), mn = Min(r, Min(g_, b)); *l = (mx + mn) * 0.5f;
    if (mx - mn < 1e-4f) { *h = 0; *s = 0; return; }
    float d = mx - mn; *s = *l > 0.5f ? d / (2 - mx - mn) : d / (mx + mn);
    if (mx == r) *h = (g_ - b) / d + (g_ < b ? 6 : 0); else if (mx == g_) *h = (b - r) / d + 2; else *h = (r - g_) / d + 4;
    *h /= 6;
}
static float hue2c(float p, float q, float t) { if (t < 0) t += 1; if (t > 1) t -= 1; if (t < 1.f / 6) return p + (q - p) * 6 * t; if (t < 0.5f) return q; if (t < 2.f / 3) return p + (q - p) * (2.f / 3 - t) * 6; return p; }
static u32 hsl_rgb(float h, float s, float l) {
    float r, g_, b;
    if (s <= 0) r = g_ = b = l;
    else { float q = l < 0.5f ? l * (1 + s) : l + s - l * s, p = 2 * l - q; r = hue2c(p, q, h + 1.f / 3); g_ = hue2c(p, q, h); b = hue2c(p, q, h - 1.f / 3); }
    return 0xFF000000u | (u32)Clamp(r * 255.f + 0.5f, 0.f, 255.f) << 16 | (u32)Clamp(g_ * 255.f + 0.5f, 0.f, 255.f) << 8 | (u32)Clamp(b * 255.f + 0.5f, 0.f, 255.f);
}
static void palette_extract(const u32* px, int n, u32* out) {
    const int K = 6; float c[K][3], acc[K][4]; int cnt[K];
    for (int k = 0; k < K; k++) { u32 p = px[(int)((k + 0.5f) * n / K)]; c[k][0] = ((p >> 16) & 255) / 255.f; c[k][1] = ((p >> 8) & 255) / 255.f; c[k][2] = (p & 255) / 255.f; }
    for (int it = 0; it < 8; it++) {
        memset(acc, 0, sizeof acc); memset(cnt, 0, sizeof cnt);
        for (int i = 0; i < n; i += 2) {
            u32 p = px[i]; float r = ((p >> 16) & 255) / 255.f, g_ = ((p >> 8) & 255) / 255.f, b = (p & 255) / 255.f;
            int best = 0; float bd = 1e9f;
            for (int k = 0; k < K; k++) { float dr = r - c[k][0], dg = g_ - c[k][1], db = b - c[k][2]; float d = dr * dr * 0.8f + dg * dg + db * db * 0.7f; if (d < bd) { bd = d; best = k; } }
            acc[best][0] += r; acc[best][1] += g_; acc[best][2] += b; cnt[best]++;
        }
        for (int k = 0; k < K; k++) if (cnt[k]) { c[k][0] = acc[k][0] / cnt[k]; c[k][1] = acc[k][1] / cnt[k]; c[k][2] = acc[k][2] / cnt[k]; }
    }
    // score: population x vividness, then pick diverse hues
    float sc[K], H[K], Sa[K], L[K];
    for (int k = 0; k < K; k++) {
        rgb_hsl(c[k][0], c[k][1], c[k][2], &H[k], &Sa[k], &L[k]);
        float mid = 1.f - fabsf(L[k] - 0.5f) * 1.6f;
        sc[k] = cnt[k] * (0.15f + Sa[k]) * (0.3f + Max(0.f, mid));
    }
    int pick[4], np = 0; bool used[K] = {};
    for (int r = 0; r < 4; r++) {
        int best = -1; float bs = -1;
        for (int k = 0; k < K; k++) {
            if (used[k] || !cnt[k]) continue;
            float s = sc[k];
            for (int j = 0; j < np; j++) { float dh = fabsf(H[k] - H[pick[j]]); dh = Min(dh, 1 - dh); if (dh < 0.06f && Sa[k] > 0.12f) s *= 0.35f; }
            if (s > bs) { bs = s; best = k; }
        }
        if (best < 0) break;
        used[best] = true; pick[np++] = best;
    }
    float h0 = np ? H[pick[0]] : 0.7f; bool grey = !np || Sa[pick[0]] < 0.1f;
    static const float k_off[4] = { 0.f, 0.075f, -0.085f, 0.15f }, k_dl[4] = { 0.f, 0.05f, -0.05f, 0.08f };
    float hh[4];
    for (int r = 0; r < 4; r++) {
        float h, s, l;
        if (r < np && !grey) { int k = pick[r]; h = H[k]; s = Sa[k]; l = L[k]; if (s < 0.1f) { h = fmodf(h0 + 0.08f * r, 1.f); s = 0.25f; } }
        else { h = fmodf(0.70f + 0.07f * r, 1.f); s = 0.5f; l = np ? L[pick[Min(r, np - 1)]] : 0.5f; } // greyscale cover: lavender family
        // monochrome covers: spread into an analogous palette so the glass has colours to split
        float dmin = 1.f;
        for (int j = 0; j < r; j++) { float dh = fabsf(h - hh[j]); dh = Min(dh, 1 - dh); dmin = Min(dmin, dh); }
        if (r && dmin < 0.045f) { h = fmodf(h + k_off[r] + 1.f, 1.f); l += k_dl[r]; }
        hh[r] = h;
        s = Clamp(s * 1.25f + 0.08f, 0.32f, 0.88f); l = Clamp(l, 0.40f, 0.66f);
        out[r] = hsl_rgb(h, s, l);
    }
}
static void cover_disk_path(const char* uri, int sc, wchar_t* out) {
    u64 h = hmix(fnv64s(uri), (u64)sc);
    swprintf(out, MAX_PATH, L"%s\\%016llx.img", g_dir_cache, (unsigned long long)h);
}
static void img_job_run(Job* jb) {
    ImgJob* j = (ImgJob*)jb;
    int want = (j->flags & (IMG_BLUR | IMG_PAL)) ? 100 : j->px;
    int sc = 1000; for (int i = 0; i < COUNT(g_cover_sizes); i++) if (g_cover_sizes[i] >= want) { sc = g_cover_sizes[i]; break; }
    wchar_t path[MAX_PATH]; cover_disk_path(j->uri, sc, path);
    u8* data = 0; size_t n = 0;
    wchar_t local[MAX_PATH];
    if (download_local_cover(j->uri,local)) file_read_all(local,&data,&n);
    if (!data && !file_read_all(path, &data, &n)) {
        char url[1024];
        if (strstr(j->uri, "://") && !strstr(j->uri, "%%")) scopy(url, sizeof url, j->uri); else cover_url(j->uri, sc, url, sizeof url);
        HttpRes r;
        if (http_do("GET", url, 0, 0, 0, &r) && r.status == 200 && r.len > 64) {
            file_write_all(path, r.body, r.len);
            data = (u8*)r.body; n = r.len; r.body = 0;
        }
        http_free(&r);
    } else {
        // touch for LRU pruning
        HANDLE fh = CreateFileW(path, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0, OPEN_EXISTING, 0, 0);
        if (fh != INVALID_HANDLE_VALUE) { FILETIME ft; GetSystemTimeAsFileTime(&ft); SetFileTime(fh, 0, &ft, 0); CloseHandle(fh); }
    }
    if (!data) return;
    int px = (j->flags & (IMG_BLUR | IMG_PAL)) ? 40 : j->px;
    j->pix = wic_decode(data, n, px, &j->w, &j->h);
    free(data);
    if (j->pix && (j->flags & IMG_PAL)) { palette_extract(j->pix, j->w * j->h, j->pal); j->has_pal = true; }
    if (j->pix && (j->flags & IMG_BLUR)) ambient_process(j->pix, j->w, j->h);
    if (j->pix && (j->flags & IMG_SOFT)) soft_process(j->pix, j->w, j->h, Max(1, j->px / 48));
}
static void request_redraw();
static Img* img_find(u64 key) { for (Img* m = g.img[key & 2047]; m; m = m->next) if (m->key == key) return m; return 0; }
static void img_job_done(Job* jb) {
    ImgJob* j = (ImgJob*)jb;
    Img* m = img_find(j->key);
    if (m && m->state == 1) {
        if (j->pix && g.ok) {
            D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
            if (SUCCEEDED(g.dc->CreateBitmap(D2D1::SizeU(j->w, j->h), j->pix, j->w * 4, &bp, &m->bmp))) {
                m->w = j->w; m->h = j->h; m->bytes = (size_t)j->w * j->h * 4; g.img_bytes += m->bytes;
                D2D1_BITMAP_BRUSH_PROPERTIES bbp = D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                D2D1_BRUSH_PROPERTIES brp = D2D1::BrushProperties(); g.dc->CreateBitmapBrush(m->bmp, &bbp, &brp, &m->brush);
                m->state = 2; m->t_ready = now_sec();
                if (j->has_pal) { memcpy(m->pal, j->pal, sizeof m->pal); m->has_pal = true; }
            } else m->state = 3;
        } else m->state = j->pix ? 0 : 3;
        request_redraw();
    }
    free(j->pix);
}
static Img* img_req(const char* uri, float dip, int flags = 0) {
    if (!uri || !uri[0]) return 0;
    int px = (flags & (IMG_BLUR | IMG_PAL)) ? 40 : Max(16, ((int)(dip * g.scale + 0.5f) + 7) & ~7);
    u64 key = hmix(fnv64s(uri), (u64)px | ((u64)flags << 20));
    Img* m = img_find(key);
    if (!m) {
        m = (Img*)xcalloc(sizeof(Img)); m->key = key; m->px = px;
        m->next = g.img[key & 2047]; g.img[key & 2047] = m; g.imgs.push(m);
    }
    m->used = g.frame;
    if (m->state == 0) {
        m->state = 1;
        ImgJob* j = job_new<ImgJob>(img_job_run, img_job_done);
        j->key = key; j->px = px; j->flags = flags; scopy(j->uri, sizeof j->uri, uri);
        job_submit(j, &g_pool_img);
    }
    return m;
}
static float img_fade(Img* m) { if (!m || m->state != 2) return 0; double t = now_sec() - m->t_ready; return t >= 0.28 ? 1.f : smooth01((float)(t / 0.28)); }
static bool img_animating(Img* m) { return m && m->state == 2 && now_sec() - m->t_ready < 0.3; }
static void img_gc(size_t budget) {
    if (g.img_bytes <= budget && g.imgs.n < 1800) return;
    // evict least recently used, not used in the last frames
    for (int pass = 0; pass < 2 && (g.img_bytes > budget * 3 / 4 || g.imgs.n > 1500); pass++) {
        u32 limit = g.frame - (pass == 0 ? 600 : 3);
        for (int i = 0; i < g.imgs.n && (g.img_bytes > budget * 3 / 4 || g.imgs.n > 1500); i++) {
            Img* m = g.imgs[i];
            if (m->state == 1 || (i32)(m->used - limit) > 0) continue;
            Img** pp = &g.img[m->key & 2047]; while (*pp && *pp != m) pp = &(*pp)->next; if (*pp) *pp = m->next;
            SAFE_RELEASE(m->brush); SAFE_RELEASE(m->bmp); g.img_bytes -= m->bytes;
            free(m); g.imgs.remove(i); i--;
        }
    }
}
// draw image cover-fitted into r with rounded corners (rad<0 => circle)
static void draw_img(Img* m, Rect r, float rad, float a = 1.f) { if (g_dry) return; D2D();
    float f = img_fade(m) * a;
    if (f < 1.f) { // placeholder
        u32 pc = 0xFF34343Du;
        if (rad < 0) fill_circle(r.cx(), r.cy(), r.w * 0.5f, with_a(pc, a)); else fill_rrect(r, rad, with_a(pc, a));
    }
    if (f <= 0.001f || !m->brush) return;
    D2D1_MATRIX_3X2_F mt = D2D1::Matrix3x2F::Scale(r.w / m->w, r.h / m->h) * D2D1::Matrix3x2F::Translation(r.x, r.y);
    m->brush->SetTransform(mt);
    m->brush->SetOpacity(f * g.alpha);
    if (rad < 0) g.dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.cx(), r.cy()), r.w * 0.5f, r.h * 0.5f), m->brush);
    else if (rad > 0) g.dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2(), rad, rad), m->brush);
    else g.dc->FillRectangle(r.d2(), m->brush);
}
static void draw_bitmap_stretch(Img* m, Rect r, float a) { if (g_dry) return; D2D();
    if (!m || m->state != 2 || !m->bmp) return;
    g.dc->DrawBitmap(m->bmp, r.d2(), a * g.alpha * img_fade(m), D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, 0, 0);
}
// prune disk cache (background)
static void cache_prune_run(Job*) {
    struct F { FILETIME t; u64 sz; wchar_t name[64]; };
    Vec<F> fs = {}; u64 total = 0;
    wchar_t pat[MAX_PATH]; swprintf(pat, MAX_PATH, L"%s\\*.img", g_dir_cache);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do { F f; f.t = fd.ftLastWriteTime; f.sz = ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow; wcopy(f.name, 64, fd.cFileName); fs.push(f); total += f.sz; } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    const u64 limit = 250ull << 20;
    if (total > limit) {
        for (int i = 1; i < fs.n; i++) { F v = fs[i]; int k = i - 1; while (k >= 0 && CompareFileTime(&fs[k].t, &v.t) > 0) { fs[k + 1] = fs[k]; k--; } fs[k + 1] = v; }
        for (int i = 0; i < fs.n && total > limit * 7 / 10; i++) { wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%s\\%s", g_dir_cache, fs[i].name); if (DeleteFileW(p)) total -= fs[i].sz; }
    }
    fs.free_();
}
static u64 cache_size_bytes() {
    u64 total = 0; wchar_t pat[MAX_PATH]; swprintf(pat, MAX_PATH, L"%s\\*.img", g_dir_cache);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) { do total += ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow; while (FindNextFileW(h, &fd)); FindClose(h); }
    return total;
}
static void cache_clear_run(Job*) {
    wchar_t pat[MAX_PATH]; swprintf(pat, MAX_PATH, L"%s\\*.img", g_dir_cache);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) { do { wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%s\\%s", g_dir_cache, fd.cFileName); DeleteFileW(p); } while (FindNextFileW(h, &fd)); FindClose(h); }
}

// ---------------- icons (24x24 path language: SVG subset + O circle + R rounded rect) ----------------
enum { I_PLAY, I_PAUSE, I_NEXT, I_PREV, I_HEART, I_SEARCH, I_SHUFFLE, I_REPEAT, I_VOL, I_VOL1, I_MUTE, I_LIST, I_LEFT, I_RIGHT, I_DOWN, I_X,
       I_MIN, I_MAX, I_RESTORE, I_COPY, I_EXT, I_LOGOUT, I_MUSIC, I_DISC, I_USER, I_SLIDERS, I_MORE, I_PLUS, I_CHECK, I_WAVE, I_LIB,
       I_DISLIKE, I_REFRESH, I_CLOCK, I_TRASH, I_MIX, I_ZAP, I_SPARK, I_GRID, I_KEY, I_DOWNLOAD, I_FOLDER, I_SHIELD, I_CLOUD, I_LYRICS, I_SNOW, I_COUNT };
static const char* g_icon_src[I_COUNT] = {
    "M7 4.6 C7 3.8 7.9 3.3 8.6 3.7 L19.5 11.1 C20.1 11.5 20.1 12.5 19.5 12.9 L8.6 20.3 C7.9 20.7 7 20.2 7 19.4 Z",
    "R6 4 4.4 16 1.6 R13.6 4 4.4 16 1.6",
    "M3.5 5.7 C3.5 4.9 4.4 4.4 5.1 4.9 L14.3 11.2 C14.9 11.6 14.9 12.4 14.3 12.8 L5.1 19.1 C4.4 19.6 3.5 19.1 3.5 18.3 Z R16.8 4.6 3.2 14.8 1.6",
    "M20.5 5.7 C20.5 4.9 19.6 4.4 18.9 4.9 L9.7 11.2 C9.1 11.6 9.1 12.4 9.7 12.8 L18.9 19.1 C19.6 19.6 20.5 19.1 20.5 18.3 Z R4 4.6 3.2 14.8 1.6",
    "M20.84 4.61 A5.5 5.5 0 0 0 13.06 4.61 L12 5.67 L10.94 4.61 A5.5 5.5 0 0 0 3.16 12.39 L4.22 13.45 L12 21.23 L19.78 13.45 L20.84 12.39 A5.5 5.5 0 0 0 20.84 4.61 Z",
    "O11 11 7.5 M20.5 20.5 L16.4 16.4",
    "M16 3 L21 3 L21 8 M4 20 L21 3 M21 16 L21 21 L16 21 M15 15 L21 21 M4 4 L9 9",
    "M17 1 L21 5 L17 9 M3 11 V9 A4 4 0 0 1 7 5 H21 M7 23 L3 19 L7 15 M21 13 V15 A4 4 0 0 1 17 19 H3",
    "M11 5 L6 9 H2 V15 H6 L11 19 Z M15.54 8.46 A5 5 0 0 1 15.54 15.54 M19.07 4.93 A10 10 0 0 1 19.07 19.07",
    "M11 5 L6 9 H2 V15 H6 L11 19 Z M15.54 8.46 A5 5 0 0 1 15.54 15.54",
    "M11 5 L6 9 H2 V15 H6 L11 19 Z M23 9 L17 15 M17 9 L23 15",
    "M8 6 H21 M8 12 H21 M8 18 H21 M3 6 H3.01 M3 12 H3.01 M3 18 H3.01",
    "M15 18 L9 12 L15 6",
    "M9 18 L15 12 L9 6",
    "M6 9 L12 15 L18 9",
    "M18 6 L6 18 M6 6 L18 18",
    "M5 12 H19",
    "R4.5 4.5 15 15 2",
    "R4 8 12 12 2 M8 8 V6 A2 2 0 0 1 10 4 H18 A2 2 0 0 1 20 6 V14 A2 2 0 0 1 18 16 H16",
    "R9 9 13 13 2 M5 15 H4 A2 2 0 0 1 2 13 V4 A2 2 0 0 1 4 2 H13 A2 2 0 0 1 15 4 V5",
    "M18 13 V19 A2 2 0 0 1 16 21 H5 A2 2 0 0 1 3 19 V8 A2 2 0 0 1 5 6 H11 M15 3 H21 V9 M10 14 L21 3",
    "M9 21 H5 A2 2 0 0 1 3 19 V5 A2 2 0 0 1 5 3 H9 M16 17 L21 12 L16 7 M21 12 H9",
    "M9 18 V5 L21 3 V16 O6 18 3 O18 16 3",
    "O12 12 10 O12 12 3",
    "M20 21 V19 A4 4 0 0 0 16 15 H8 A4 4 0 0 0 4 19 V21 O12 7 4",
    "M4 21 V14 M4 10 V3 M12 21 V12 M12 8 V3 M20 21 V16 M20 12 V3 M1 14 H7 M9 8 H15 M17 16 H23",
    "O5 12 1.7 O12 12 1.7 O19 12 1.7",
    "M12 5 V19 M5 12 H19",
    "M20 6 L9 17 L4 12",
    "M2 12 C4 6.5 6.5 6.5 8.5 12 C10.5 17.5 13.5 17.5 15.5 12 C17.5 6.5 20 6.5 22 12",
    "M21 15 V6 O18.5 15.5 2.5 M12 12 H3 M16 6 H3 M12 18 H3",
    "M10 15 V19 A3 3 0 0 0 13 22 L17 13 V2 H5.72 A2 2 0 0 0 3.72 3.7 L2.34 12.7 A2 2 0 0 0 4.34 15 Z M17 2 H19.67 A2.31 2.31 0 0 1 22 4 V11 A2.31 2.31 0 0 1 19.67 13 H17",
    "M23 4 V10 H17 M20.49 15 A9 9 0 1 1 18.37 5.64 L23 10",
    "O12 12 10 M12 6 V12 L16 14",
    "M3 6 H21 M19 6 V20 A2 2 0 0 1 17 22 H7 A2 2 0 0 1 5 20 V6 M8 6 V4 A2 2 0 0 1 10 2 H14 A2 2 0 0 1 16 4 V6",
    "M3 7 C9 7 15 17 21 17 M3 17 C9 17 15 7 21 7",
    "M13 2 L3 14 H12 L11 22 L21 10 H12 Z",
    "M12 2.5 L13.9 10.1 L21.5 12 L13.9 13.9 L12 21.5 L10.1 13.9 L2.5 12 L10.1 10.1 Z",
    "R3 3 7.5 7.5 2 R13.5 3 7.5 7.5 2 R13.5 13.5 7.5 7.5 2 R3 13.5 7.5 7.5 2",
    "O7.5 16.5 4.5 M10.7 13.3 L20 4 M16 8 L19 11 M18.5 5.5 L21.5 8.5",
    "M12 3 V15 M7 10 L12 15 L17 10 M4 15 V20 H20 V15",
    "M20 20 H4 A2 2 0 0 1 2 18 V6 A2 2 0 0 1 4 4 H9 L11 6 H20 A2 2 0 0 1 22 8 V18 A2 2 0 0 1 20 20 Z",
    "M12 21.5 C12 21.5 19.5 17.8 19.5 12 V5.4 L12 2.5 L4.5 5.4 V12 C4.5 17.8 12 21.5 12 21.5 Z M8.8 11.8 L11 14 L15.4 9.6",
    "M17.5 19 H7 A5 5 0 0 1 6.2 9.06 A6.5 6.5 0 0 1 18.4 9.1 A5 5 0 0 1 17.5 19 Z",
    "M21 15 A2 2 0 0 1 19 17 H7 L3 21 V5 A2 2 0 0 1 5 3 H19 A2 2 0 0 1 21 5 Z M7.5 8 H16.5 M7.5 12 H13", // I_LYRICS (speech bubble with lines of text)
    "M12 2 V22 M3.34 7 L20.66 17 M3.34 17 L20.66 7 M9.5 3.5 L12 6 L14.5 3.5 M18.11 5.59 L17.2 9 L20.61 9.92 M20.61 14.08 L17.2 15 L18.11 18.41 M14.5 20.5 L12 18 L9.5 20.5 M5.89 18.41 L6.8 15 L3.39 14.08 M3.39 9.92 L6.8 9 L5.89 5.59", // I_SNOW
};
static ID2D1PathGeometry* g_icons[I_COUNT];
struct PathB {
    ID2D1GeometrySink* s; bool open; float cx, cy, sx, sy, lcx, lcy; char last;
    void begin(float x, float y) { if (open) s->EndFigure(D2D1_FIGURE_END_OPEN); s->BeginFigure(D2D1::Point2F(x, y), D2D1_FIGURE_BEGIN_FILLED); open = true; cx = sx = x; cy = sy = y; }
    void lineto(float x, float y) { if (!open) begin(cx, cy); s->AddLine(D2D1::Point2F(x, y)); cx = x; cy = y; }
    void close() { if (open) { s->EndFigure(D2D1_FIGURE_END_CLOSED); open = false; cx = sx; cy = sy; } }
};
static const char* pnum(const char* p, float* v) {
    while (*p == ' ' || *p == ',') p++;
    char* e; *v = strtof(p, &e); return e;
}
static ID2D1PathGeometry* path_build(const char* src) {
    ID2D1PathGeometry* geo = 0; if (FAILED(g.f->CreatePathGeometry(&geo))) return 0;
    PathB b; memset(&b, 0, sizeof b);
    if (FAILED(geo->Open(&b.s))) { geo->Release(); return 0; }
    b.s->SetFillMode(D2D1_FILL_MODE_WINDING);
    const char* p = src; char cmd = 0;
    while (*p) {
        while (*p == ' ' || *p == ',') p++;
        if (!*p) break;
        if (isalpha((u8)*p)) cmd = *p++;
        bool rel = cmd >= 'a' && cmd <= 'z' && cmd != 'z'; char C = (char)toupper(cmd);
        float ox = rel ? b.cx : 0, oy = rel ? b.cy : 0;
        float a[7];
        switch (C) {
            case 'M': p = pnum(p, &a[0]); p = pnum(p, &a[1]); b.begin(a[0] + ox, a[1] + oy); cmd = rel ? 'l' : 'L'; break;
            case 'L': p = pnum(p, &a[0]); p = pnum(p, &a[1]); b.lineto(a[0] + ox, a[1] + oy); break;
            case 'H': p = pnum(p, &a[0]); b.lineto(a[0] + ox, b.cy); break;
            case 'V': p = pnum(p, &a[0]); b.lineto(b.cx, a[0] + oy); break;
            case 'C': case 'S': {
                if (C == 'C') { for (int i = 0; i < 6; i++) p = pnum(p, &a[i]); }
                else { for (int i = 2; i < 6; i++) p = pnum(p, &a[i]); a[0] = 2 * b.cx - b.lcx - ox; a[1] = 2 * b.cy - b.lcy - oy; if (b.last != 'C' && b.last != 'S') { a[0] = b.cx - ox; a[1] = b.cy - oy; } }
                if (!b.open) b.begin(b.cx, b.cy);
                b.s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(a[0] + ox, a[1] + oy), D2D1::Point2F(a[2] + ox, a[3] + oy), D2D1::Point2F(a[4] + ox, a[5] + oy)));
                b.lcx = a[2] + ox; b.lcy = a[3] + oy; b.cx = a[4] + ox; b.cy = a[5] + oy; break;
            }
            case 'A': {
                for (int i = 0; i < 7; i++) p = pnum(p, &a[i]);
                if (!b.open) b.begin(b.cx, b.cy);
                D2D1_ARC_SEGMENT as = { D2D1::Point2F(a[5] + ox, a[6] + oy), D2D1::SizeF(a[0], a[1]), a[2], a[4] != 0 ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, a[3] != 0 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL };
                b.s->AddArc(&as); b.cx = a[5] + ox; b.cy = a[6] + oy; break;
            }
            case 'Z': b.close(); break;
            case 'O': {
                for (int i = 0; i < 3; i++) p = pnum(p, &a[i]);
                b.begin(a[0] - a[2], a[1]);
                D2D1_ARC_SEGMENT s1 = { D2D1::Point2F(a[0] + a[2], a[1]), D2D1::SizeF(a[2], a[2]), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL };
                D2D1_ARC_SEGMENT s2 = { D2D1::Point2F(a[0] - a[2], a[1]), D2D1::SizeF(a[2], a[2]), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL };
                b.s->AddArc(&s1); b.s->AddArc(&s2); b.close(); break;
            }
            case 'R': {
                for (int i = 0; i < 5; i++) p = pnum(p, &a[i]);
                float x = a[0], y = a[1], w = a[2], h = a[3], r = a[4];
                b.begin(x + r, y); b.lineto(x + w - r, y);
                D2D1_ARC_SEGMENT q = { D2D1::Point2F(x + w, y + r), D2D1::SizeF(r, r), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL };
                b.s->AddArc(&q); b.s->AddLine(D2D1::Point2F(x + w, y + h - r));
                q.point = D2D1::Point2F(x + w - r, y + h); b.s->AddArc(&q); b.s->AddLine(D2D1::Point2F(x + r, y + h));
                q.point = D2D1::Point2F(x, y + h - r); b.s->AddArc(&q); b.s->AddLine(D2D1::Point2F(x, y + r));
                q.point = D2D1::Point2F(x + r, y); b.s->AddArc(&q);
                b.close(); break;
            }
            default: p++; break;
        }
        b.last = C;
    }
    if (b.open) b.s->EndFigure(D2D1_FIGURE_END_OPEN);
    b.s->Close(); b.s->Release();
    return geo;
}
static void icons_init() { for (int i = 0; i < I_COUNT; i++) g_icons[i] = path_build(g_icon_src[i]); }
static bool icon_filled(int id) { return id == I_PLAY || id == I_PAUSE || id == I_NEXT || id == I_PREV || id == I_MORE; }
// draw icon centred at (cx,cy) with box size `size`
static void icon(int id, float cx, float cy, float size, u32 c, bool fill = false, float stroke = 2.f) { if (g_dry) return; D2D();
    if (id < 0 || id >= I_COUNT || !g_icons[id]) return;
    float k = size / 24.f;
    push_xform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(cx - size * 0.5f, cy - size * 0.5f));
    if (fill || icon_filled(id)) g.dc->FillGeometry(g_icons[id], brush(c));
    else g.dc->DrawGeometry(g_icons[id], brush(c), stroke, g.round_stroke);
    pop_xform();
}
