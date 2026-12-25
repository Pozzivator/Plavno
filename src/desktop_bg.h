// «Прозрачное»: the window itself is see-through. DWM composes whatever really is behind Plavno
// (other applications, the desktop, a live wallpaper); nothing is captured or copied.
#pragma once
#ifndef __linux__
// Opacity of the tint over the windows behind (0 = fully clear, 1 = opaque). Raise for better text contrast.
static const float CLEAR_TINT_DARK = 0.70f, CLEAR_TINT_LIGHT = 0.80f;
static ID2D1Bitmap* desktop_eraser;
static void desktop_bg_release() { SAFE_RELEASE(desktop_eraser); }
// destination *= (1 - a): lets an overlay (Now Playing fading in) remove the page under it, not just tint it
static void desktop_erase(float a) {
    u32 px = (u32)(Clamp(a, 0.f, 1.f) * 255.f + .5f) << 24;
    if (!desktop_eraser) {
        D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        g.dc->CreateBitmap(D2D1::SizeU(1, 1), &px, 4, bp, &desktop_eraser);
    } else desktop_eraser->CopyFromMemory(0, &px, 4);
    if (!desktop_eraser) return;
    g.dc->SetTransform(D2D1::Matrix3x2F::Scale(g.w, g.h));
    g.dc->DrawImage(desktop_eraser, D2D1::Point2F(0, 0), D2D1::RectF(0, 0, 1, 1), D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1_COMPOSITE_MODE_DESTINATION_OUT);
    g.dc->SetTransform(g.xf);
}
static bool desktop_background(float alpha) {
    if (!g_desktop_mode) return false;
    if (g_dry) return true;
    D2D();
    float a = alpha * g.alpha;
    desktop_erase(a);
    fill_rect({0,0,g.w,g.h}, with_a(C_BG, alpha * (cur_skin().light ? CLEAR_TINT_LIGHT : CLEAR_TINT_DARK)));
    return true;
}
#else
static void desktop_bg_release() {}
static bool desktop_background(float) { return false; }
#endif
