// Plavno — entry point: window, input, frame scheduling
#include "base.h"
#include "json.h"
#include "desktop_shortcut.h"
#include "net.h"
#include "scnet.h"
#include "crypto.h"
#include "ym.h"
#include "sc.h"
#include "offline.h"
#include "lyrics.h"
#include "aac.h"
#include "audio.h"
#include "gfx.h"
#include "ui.h"
#include "lg.h"
#include "wg.h"
#include "app.h"
#include "desktop_bg.h"
#include "integr.h"
#include "listen_together.h"
#include "activity.h"
#include "snow.h"
#include "pages.h"
#include "sc_import.h"
#include "ext_import.h"
static void widget_apply();
#include "mood_queue.h"
#include "updater.h"
#include "pages2.h"
#include "downloads_ui.h"
#include "eq_ui.h"
#include "lyrics_ui.h"
#include "activity_ui.h"
#include "pages3.h"
#include "desktop_widget.h"

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif
#ifndef WM_NCMOUSELEAVE
#define WM_NCMOUSELEAVE 0x02A2
#endif

static const wchar_t* kClass = L"PlavnoWnd";
static bool g_tracking, g_nc_tracking, g_mouse_moved, g_flush, g_minimized, g_shown, g_win11, g_in_frame;
struct PendIn { bool lpress, lrelease, rpress, dbl, cancelled; float wheel; wchar_t chars[32]; int nchars; int keys[16]; int nkeys; };
static PendIn g_in;
static double g_settings_save_at, g_last_frame_t, g_frame_period = 1.0 / 60;
static u64 g_last_hsig; static int g_hot_rerender;
static LPCWSTR g_cursor_set;
static int g_resize_w, g_resize_h;
#ifndef __linux__
static UINT (WINAPI* pGetDpiForWindow)(HWND);
static int (WINAPI* pGetSystemMetricsForDpi)(int, UINT);

static UINT win_dpi(HWND h) {
    if (pGetDpiForWindow && h) { UINT d = pGetDpiForWindow(h); if (d) return d; }
    HDC dc = GetDC(0); int d = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(0, dc); return d > 0 ? (UINT)d : 96;
}
static void refresh_rate_update() {
    HMONITOR mon = MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW mi; mi.cbSize = sizeof mi;
    double hz = 60;
    if (GetMonitorInfoW(mon, &mi)) {
        DEVMODEW dm; memset(&dm, 0, sizeof dm); dm.dmSize = sizeof dm;
        if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1) hz = dm.dmDisplayFrequency;
    }
    g_frame_period = 1.0 / Clamp(hz, 30.0, 360.0);
}

#endif
// ---------------- frames ----------------
static void apply_cursor() {
    if (!ui.mouse_in || ui.active == 0 && GetCapture() && GetCapture() != g_hwnd) return;
    LPCWSTR c = ui.cursor ? ui.cursor : IDC_ARROW;
    if (c != g_cursor_set) { g_cursor_set = c; SetCursor(LoadCursorW(0, c)); }
}
static void ui_pass(bool dry) {
    if (g_in_frame) return;
    g_in_frame = true;
    bool sv_anim = ui.animating; double sv_wake = ui.wake_at;
    if (!dry) {
        double t = now_sec();
        float dt = (float)(t - ui.t);
        ui.dt = sv_anim ? Clamp(dt, 1.f / 480, 1.f / 24) : 1.f / 60;
        ui.rdt = Clamp(dt, 0.f, 0.1f);
        ui.t = t; ui.frame++;
        ui.animating = false; ui.wake_at = 1e300;
        g_need_frame = false;
    }
    g_dry = dry;
    ui.hot_next = 0; ui.hot_scroll_next = 0; ui.cursor = IDC_ARROW; ui.nclip = 0; ui.consumed_wheel = false; ui.hsig = 0;
    bool ok = true;
    if (!dry) { gfx_begin(); g_pointer_glass = false; }
    g_fes_ok = false;
    app_frame();
    g_fes_ok = false;
    ui.rdt = 0; // a later dry pass must not advance time-based effects
    if (!dry) {
        if (!g_win11 && !IsZoomed(g_hwnd)) { gfx_overlay(); stroke_rrect({ 0, 0, g.w, g.h }, 0, 0x30FFFFFFu, 1.f / g.scale); }
        ok = gfx_end();
    }
    g_dry = false;
    u64 prev_hot = ui.hot;
    ui.hot = ui.hot_next; ui.hot_scroll = ui.hot_scroll_next;
    if (dry) { ui.animating = sv_anim; ui.wake_at = sv_wake; }
    else {
        if (ui.lrelease) ui.active = 0;
        ui.lpress = ui.lrelease = ui.rpress = ui.dbl = ui.cancelled = false; ui.wheel = 0; ui.nchars = 0; ui.nkeys = 0;
        g_last_hsig = ui.hsig;
        if (!ok) g_need_frame = true;
        // hover target changed because content moved under a still cursor: one more frame
        if (ui.hot != prev_hot && g_hot_rerender < 2) { g_hot_rerender++; g_need_frame = true; } else if (ui.hot == prev_hot) g_hot_rerender = 0;
    }
    g_in_frame = false;
}
static bool in_pending() { return g_in.cancelled || g_in.lpress || g_in.lrelease || g_in.rpress || g_in.dbl || g_in.wheel != 0 || g_in.nchars || g_in.nkeys; }
static void take_input() {
    ui.cancelled = g_in.cancelled; ui.lpress = g_in.lpress; ui.lrelease = g_in.lrelease; ui.rpress = g_in.rpress; ui.dbl = g_in.dbl; ui.wheel = g_in.wheel;
    memcpy(ui.chars, g_in.chars, sizeof ui.chars); ui.nchars = g_in.nchars;
    memcpy(ui.keys, g_in.keys, sizeof ui.keys); ui.nkeys = g_in.nkeys;
    ui.ctrl = GetKeyState(VK_CONTROL) < 0; ui.shift = GetKeyState(VK_SHIFT) < 0;
    memset(&g_in, 0, sizeof g_in);
}
// one scheduling step: hover probe, input, render if needed. returns true if a frame was drawn
static bool frame_step() {
    if (!g.ok || g_minimized) { memset(&g_in, 0, sizeof g_in); return false; }
    if (g_mouse_moved) {
        g_mouse_moved = false;
        if (ui.active && ui.ldown) g_need_frame = true;
        else {
            u64 oh = ui.hot;
            ui_pass(true);
            if (ui.hot != oh || ui.hsig != g_last_hsig || (g_pointer_glass && !g_anim_min)) g_need_frame = true;
            apply_cursor();
        }
    }
    if (in_pending()) { take_input(); g_need_frame = true; }
    if (now_sec() >= ui.wake_at) g_need_frame = true;
    if (!(g_need_frame || ui.animating)) return false;
#ifndef __linux__
    if (g.occluded) { // covered/locked: probe cheaply instead of drawing
        static double probe; double t = now_sec();
        if (t - probe < 0.25) return false;
        probe = t;
        if (g.sc->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) return false;
        g.occluded = false;
    }
#endif
    if (g_rezoom) { // the zoom setting changed: rebuild the target with the new scale
        g_rezoom = false; gfx_release_target(); gfx_set_dpi(g.base_dpi);
        if (!gfx_create_target()) gfx_release_device_res();
        if (!g.ok) return false;
    }
    double t0 = now_sec();
    ui_pass(false);
    if (g_resize_w) { gfx_resize(g_resize_w, g_resize_h); g_resize_w = g_resize_h = 0; request_redraw(); }
    g.frame_ms = (now_sec() - t0) * 1000.0;
    g.frame_avg = g.frame_avg * 0.95 + g.frame_ms * 0.05;
    g_last_frame_t = t0;
    apply_cursor();
    return true;
}

// ---------------- window ----------------
#ifndef __linux__
static void save_placement() {
    WINDOWPLACEMENT wp; memset(&wp, 0, sizeof wp); wp.length = sizeof wp;
    if (!GetWindowPlacement(g_hwnd, &wp)) return;
    RECT r = wp.rcNormalPosition;
    S.wx = r.left; S.wy = r.top; S.ww = r.right - r.left; S.wh = r.bottom - r.top;
    S.wmax = wp.showCmd == SW_SHOWMAXIMIZED || (wp.showCmd == SW_SHOWMINIMIZED && (wp.flags & WPF_RESTORETOMAXIMIZED));
}
static void set_dark_frame(HWND h) {
    BOOL dark = TRUE; DwmSetWindowAttribute(h, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof dark);
    int corner = 2 /*DWMWCP_ROUND*/; DwmSetWindowAttribute(h, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof corner);
    COLORREF border = RGB(0x3C, 0x38, 0x4C); DwmSetWindowAttribute(h, 34 /*DWMWA_BORDER_COLOR*/, &border, sizeof border);
    MARGINS m = { 0, 0, 1, 0 }; DwmExtendFrameIntoClientArea(h, &m);
}
static bool autohide_edge(UINT edge, HMONITOR mon) {
    APPBARDATA ab; memset(&ab, 0, sizeof ab); ab.cbSize = sizeof ab; ab.uEdge = edge;
    MONITORINFO mi; mi.cbSize = sizeof mi; GetMonitorInfoW(mon, &mi); ab.rc = mi.rcMonitor;
    return SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &ab) != 0;
}
#endif
static void media_cmd(int c) {
    if (g_state != ST_READY) return;
    if (c == 1) play_pause(); else if (c == 2) q_next(true); else if (c == 3) q_prev(); else if (c == 4) eng_pause(true);
    else if (c == 5) { EngState es = eng_state(); if (es.track && es.paused) play_pause(); }
    else if (c == 6) { EngState es = eng_state(); if (es.track && !es.paused) eng_pause(true); }
    request_redraw();
}
static void remote_cmd(int c, int v) { // from the phone page (remote.h)
    if (g_state != ST_READY || !S.remote) return;
    EngState es = eng_state();
    if (c == RC_TOGGLE) media_cmd(1);
    else if (c == RC_NEXT) media_cmd(2);
    else if (c == RC_PREV) media_cmd(3);
    else if (c == RC_VOLUME) { S.volume = Clamp(v / 100.f, 0.f, 1.f); eng_volume(S.volume); g_settings_dirty = true; }
    else if (c == RC_SEEK && es.track && !room_follow) eng_seek(v);
    else if (c == RC_LIKE && es.track) toggle_like(es.track);
    request_redraw(); integr_tick();
}
static void push_key(int vk) { if (g_in.nkeys < 16) g_in.keys[g_in.nkeys++] = vk; }
#ifndef __linux__
static void mouse_pos(LPARAM lp) { ui.mx = GET_X_LPARAM(lp) / g.scale; ui.my = GET_Y_LPARAM(lp) / g.scale; }

static void quit_app() { g_quitting = true; PostMessageW(g_hwnd, WM_CLOSE, 0, 0); }
static void tray_menu() {
    HMENU m = CreatePopupMenu(); if (!m) return;
    EngState es = eng_state();
    AppendMenuW(m, MF_STRING, 10, L"Открыть Плавно");
    AppendMenuW(m, MF_SEPARATOR, 0, 0);
    AppendMenuW(m, MF_STRING, 1, es.track && !es.paused ? L"Пауза" : L"Играть");
    AppendMenuW(m, MF_STRING, 2, L"Следующий трек");
    AppendMenuW(m, MF_STRING, 3, L"Предыдущий трек");
    AppendMenuW(m, MF_SEPARATOR, 0, 0);
    AppendMenuW(m, MF_STRING, 11, L"Выход");
    SetMenuDefaultItem(m, 10, FALSE);
    POINT p; GetCursorPos(&p); SetForegroundWindow(g_hwnd);
    int c = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, g_hwnd, 0);
    PostMessageW(g_hwnd, WM_NULL, 0, 0); DestroyMenu(m);
    if (c == 10) window_show(); else if (c == 11) quit_app(); else if (c) media_cmd(c);
}
static LRESULT CALLBACK wnd_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (g_msg_taskbar && m == g_msg_taskbar) { g_tray_on = false; return 0; } // Explorer restarted: the tick adds the icon again
    if (g_msg_button && m == g_msg_button) { EngState es = eng_state(); thumb_add(es.track && !es.paused); return 0; }
    switch (m) {
    case WM_APP_TRAY:
        if (LOWORD(lp) == WM_LBUTTONUP) window_show(); else if (LOWORD(lp) == WM_RBUTTONUP) tray_menu();
        return 0;
    case WM_APP_SMTC: media_cmd((int)wp); return 0;
    case WM_APP_SHOW: window_show(); return 0;
    case WM_APP_REMOTE: remote_cmd((int)wp, (int)lp); return 0;
    case WM_SHOWWINDOW:
        if (wp && g_minimized && !IsIconic(h)) { g_minimized = false; request_redraw(); }
        break;
    case WM_COMMAND:
        if (HIWORD(wp) == 0x1800 /*THBN_CLICKED*/) { int b = LOWORD(wp); media_cmd(b == 1 ? 3 : b == 2 ? 1 : 2); return 0; }
        break;
    case WM_ENDSESSION: if (wp) { if (!g_hidden) save_placement(); settings_save(); } return 0;
    case WM_APP_JOB: { Job* j = (Job*)lp; if (j->done) j->done(j); free(j); return 0; }
    case WM_APP_DOWNLOAD: request_redraw(); return 0;
    case WM_APP_ENGINE: on_engine_event((int)wp, (Track*)lp); return 0;
    case WM_NCCALCSIZE:
        if (wp) {
            NCCALCSIZE_PARAMS* p = (NCCALCSIZE_PARAMS*)lp;
            if (IsZoomed(h)) {
                HMONITOR mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi; mi.cbSize = sizeof mi;
                if (GetMonitorInfoW(mon, &mi)) {
                    RECT w = mi.rcWork;
                    if (EqualRect(&mi.rcWork, &mi.rcMonitor)) { // auto-hidden taskbar must stay reachable
                        if (autohide_edge(ABE_BOTTOM, mon)) w.bottom--; else if (autohide_edge(ABE_TOP, mon)) w.top++;
                        else if (autohide_edge(ABE_LEFT, mon)) w.left++; else if (autohide_edge(ABE_RIGHT, mon)) w.right--;
                    }
                    p->rgrc[0] = w;
                }
            }
            return 0;
        }
        break;
    case WM_NCACTIVATE: return DefWindowProcW(h, m, wp, -1); // no classic frame repaint
    case WM_NCHITTEST: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; ScreenToClient(h, &pt);
        RECT rc; GetClientRect(h, &rc);
        UINT dpi = (UINT)g.base_dpi;
        if (!IsZoomed(h)) {
            int b = MulDiv(6, dpi, 96), c = MulDiv(18, dpi, 96);
            bool L = pt.x < b, R = pt.x >= rc.right - b, T = pt.y < b, B = pt.y >= rc.bottom - b;
            bool Lc = pt.x < c, Rc = pt.x >= rc.right - c, Tc = pt.y < c, Bc = pt.y >= rc.bottom - c;
            if ((T && Lc) || (L && Tc)) return HTTOPLEFT;
            if ((T && Rc) || (R && Tc)) return HTTOPRIGHT;
            if ((B && Lc) || (L && Bc)) return HTBOTTOMLEFT;
            if ((B && Rc) || (R && Bc)) return HTBOTTOMRIGHT;
            if (L) return HTLEFT; if (R) return HTRIGHT; if (T) return HTTOP; if (B) return HTBOTTOM;
        }
        float x = pt.x / g.scale, y = pt.y / g.scale;
        if (g_menu.open || g_eq_open || g_sci.open || ui.active) return HTCLIENT;
        if (g_maxbtn.w > 0 && g_maxbtn.has(x, y)) return HTMAXBUTTON;
        for (int i = 0; i < g_nnodrag; i++) if (g_nodrag[i].w > 0 && g_nodrag[i].has(x, y)) return HTCLIENT;
        if (y < BAR_Y + BAR_H + 8) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_NCMOUSEMOVE:
        ptr_moved(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (wp == HTMAXBUTTON) {
            if (!g_max_hover) { g_max_hover = true; request_redraw(); }
            if (!g_nc_tracking) { TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE | TME_NONCLIENT, h, 0 }; TrackMouseEvent(&t); g_nc_tracking = true; }
        } else if (g_max_hover) { g_max_hover = false; g_max_down = false; request_redraw(); }
        break;
    case WM_NCMOUSELEAVE: g_nc_tracking = false; if (g_max_hover || g_max_down) { g_max_hover = g_max_down = false; request_redraw(); } break;
    case WM_NCLBUTTONDOWN: ptr_poke(); if (wp == HTMAXBUTTON) { g_max_down = true; return 0; } break;
    case WM_NCLBUTTONDBLCLK: if (wp == HTMAXBUTTON) return 0; break;
    case WM_NCLBUTTONUP:
        if (wp == HTMAXBUTTON) { if (g_max_down) ShowWindow(h, IsZoomed(h) ? SW_RESTORE : SW_MAXIMIZE); g_max_down = false; return 0; }
        break;
    case WM_MOUSEMOVE: {
        POINT sp = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; ClientToScreen(h, &sp); ptr_moved(sp.x, sp.y);
        mouse_pos(lp); ui.mouse_in = true; g_mouse_moved = true;
        if (g_max_hover) { g_max_hover = false; request_redraw(); }
        if (!g_tracking) { TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t); g_tracking = true; }
        return 0;
    }
    case WM_MOUSELEAVE: g_tracking = false; if (!ui.ldown) { ui.mouse_in = false; g_mouse_moved = true; } return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        ptr_poke(); mouse_pos(lp); ui.mouse_in = true; g_mouse_moved = true;
        SetCapture(h); ui.ldown = true; g_in.lpress = true; if (m == WM_LBUTTONDBLCLK) g_in.dbl = true;
        g_flush = true; return 0;
    case WM_LBUTTONUP:
        mouse_pos(lp); g_mouse_moved = true;
        if (ui.ldown) { ui.ldown = false; g_in.lrelease = true; }
        if (GetCapture() == h) ReleaseCapture();
        g_flush = true; return 0;
    case WM_CAPTURECHANGED:
        if (ui.ldown && (HWND)lp != h) { ui.ldown = false; g_in.lrelease = true; g_in.cancelled = true; g_flush = true; }
        return 0;
    case WM_RBUTTONDOWN: ptr_poke(); mouse_pos(lp); ui.mouse_in = true; g_mouse_moved = true; g_in.rpress = true; g_flush = true; return 0;
    case WM_RBUTTONUP: return 0;
    case WM_XBUTTONDOWN: if (GET_XBUTTON_WPARAM(wp) == XBUTTON1 && g_state == ST_READY) ui_back(); return TRUE;
    case WM_MOUSEWHEEL: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; ScreenToClient(h, &pt);
        ui.mx = pt.x / g.scale; ui.my = pt.y / g.scale; ui.mouse_in = true;
        g_in.wheel += (float)GET_WHEEL_DELTA_WPARAM(wp); g_mouse_moved = true;
        return 0;
    }
    case WM_KEYDOWN: push_key((int)wp); return 0;
    case WM_SYSKEYDOWN: if (wp == VK_LEFT && g_state == ST_READY) { nav_back(); return 0; } break;
    case WM_CHAR: if (g_in.nchars < 32 && wp >= 32) g_in.chars[g_in.nchars++] = (wchar_t)wp; return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) { g_cursor_set = ui.cursor ? ui.cursor : IDC_ARROW; SetCursor(LoadCursorW(0, g_cursor_set)); return TRUE; }
        g_cursor_set = 0;
        break;
    case WM_HOTKEY: media_cmd((int)wp); return 0;
    case WM_APPCOMMAND: {
        int c = GET_APPCOMMAND_LPARAM(lp);
        if (c == APPCOMMAND_MEDIA_PLAY_PAUSE) media_cmd(1); else if (c == APPCOMMAND_MEDIA_NEXTTRACK) media_cmd(2);
        else if (c == APPCOMMAND_MEDIA_PREVIOUSTRACK) media_cmd(3); else if (c == APPCOMMAND_MEDIA_STOP) media_cmd(4);
        else if (c == APPCOMMAND_MEDIA_PLAY) media_cmd(5); else if (c == APPCOMMAND_MEDIA_PAUSE) media_cmd(6);
        else if (c == APPCOMMAND_BROWSER_BACKWARD) { if (g_state == ST_READY) nav_back(); }
        else break;
        return TRUE;
    }
    case WM_ACTIVATE: ui.win_focused = LOWORD(wp) != WA_INACTIVE; request_redraw(); break;
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) {
            g_minimized = true;
            SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1); // hand unused pages back to the OS
        } else {
            g_minimized = false;
            if (g_in_frame) { g_resize_w = LOWORD(lp); g_resize_h = HIWORD(lp); } // applied after the frame
            else gfx_resize(LOWORD(lp), HIWORD(lp));
            request_redraw();
            if (g.ok && g_shown) frame_step(); // keep live resize smooth (modal size loop)
        }
        return 0;
    case WM_ENTERSIZEMOVE: SetTimer(h, 1, 15, 0); return 0;
    case WM_EXITSIZEMOVE: KillTimer(h, 1); refresh_rate_update(); return 0;
    case WM_TIMER: if (wp == 1) { app_tick(); integr_tick(); frame_step(); } return 0;
    case WM_DPICHANGED: {
        float dpi = (float)HIWORD(wp);
        gfx_set_dpi(dpi);
        if (g.ok && !g_in_frame) { gfx_release_target(); if (!gfx_create_target()) gfx_release_device_res(); }
        RECT* r = (RECT*)lp;
        SetWindowPos(h, 0, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        request_redraw();
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mm = (MINMAXINFO*)lp; float s = g.base_dpi > 0 ? g.base_dpi / 96.f : win_dpi(h) / 96.f;
        mm->ptMinTrackSize.x = (LONG)(880 * s); mm->ptMinTrackSize.y = (LONG)(580 * s);
        return 0;
    }
    case WM_MOVE: request_redraw(); break;
    case WM_DISPLAYCHANGE: refresh_rate_update(); request_redraw(); break;
    case WM_SETTINGCHANGE:
        request_redraw(); // Windows "Animation effects" toggled: reduced motion follows it live
        if (wp == SPI_SETCLIENTAREAANIMATION || wp == 0) { bool was = g_anim_min; motion_apply(); if (was != g_anim_min) request_redraw(); }
        break;
    case WM_ERASEBKGND: {
        if (g_shown && g.ok) return 1;
        RECT rc; GetClientRect(h, &rc); HBRUSH b = CreateSolidBrush(RGB(0x23, 0x23, 0x29)); FillRect((HDC)wp, &rc, b); DeleteObject(b);
        return 1;
    }
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps); request_redraw(); if (g_shown) frame_step(); return 0; }
    case WM_CLOSE:
        if (S.close_tray && !g_quitting) {
            tray_set(true, L"Плавно");
            if (g_tray_on) { // without an icon there would be no way back: then closing really closes
                save_placement();
                if (!S.tray_hinted) { tray_hint(); S.tray_hinted = true; }
                settings_save();
                ShowWindow(h, SW_HIDE); g_hidden = true; g_minimized = true;
                return 0;
            }
        }
        activity_shutdown();
        if (!g_hidden) save_placement(); settings_save();
        tray_set(false, L"");
        ShowWindow(h, SW_HIDE);
        DestroyWindow(h);
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

#endif
static double next_deadline() {
    double t = Min(ui.wake_at,activity_deadline());
    if (Q.next_due > 0) t = Min(t, Q.next_due);
    if (Q.wave_retry > 0) t = Min(t, Q.wave_retry);
    if (g_state == ST_LOGIN && L_.step == 1) t = Min(t, L_.next_poll);
    if (g_settings_save_at > 0) t = Min(t, g_settings_save_at);
    return t;
}

#ifndef __linux__
int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int) {
    time_init();
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    typedef BOOL (WINAPI* SetCtx)(HANDLE);
    SetCtx setctx = (SetCtx)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
    if (!setctx || !setctx((HANDLE)-4 /*PER_MONITOR_AWARE_V2*/)) SetProcessDPIAware();
    pGetDpiForWindow = (UINT (WINAPI*)(HWND))GetProcAddress(u32, "GetDpiForWindow");
    pGetSystemMetricsForDpi = (int (WINAPI*)(int, UINT))GetProcAddress(u32, "GetSystemMetricsForDpi");
    {
        typedef LONG (WINAPI* RGV)(RTL_OSVERSIONINFOW*);
        RGV rgv = (RGV)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
        RTL_OSVERSIONINFOW vi; memset(&vi, 0, sizeof vi); vi.dwOSVersionInfoSize = sizeof vi;
        if (rgv && rgv(&vi) == 0) g_win11 = vi.dwMajorVersion >= 10 && vi.dwBuildNumber >= 22000;
    }
    // single instance: bring the existing window forward
    HANDLE mtx = CreateMutexW(0, TRUE, L"Local\\PlavnoMusicSingleInstance");
    if (mtx && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND o = FindWindowW(kClass, 0);
        if (o) {
            DWORD pid = 0; GetWindowThreadProcessId(o, &pid); AllowSetForegroundWindow(pid);
            PostMessageW(o, WM_APP_SHOW, 0, 0);
        }
        return 0;
    }
    CoInitializeEx(0, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    paths_init();
    plavno_desktop_shortcut();
    lg_start_compile(); // shader compile runs while the window is being created
    {
        wchar_t lp[MAX_PATH]; swprintf(lp, MAX_PATH, L"%s\\..\\plavno.log", g_dir_cache);
        g_log = _wfopen(lp, L"w");
    }
    LOG("Plavno start");
    const char* api = getenv("PLAVNO_API"); if (api && api[0]) scopy(g_api, sizeof g_api, api);
    const char* oa = getenv("PLAVNO_OAUTH"); if (oa && oa[0]) scopy(g_oauth, sizeof g_oauth, oa);
    settings_load();
    sc_fav_load();
    scs_load();
    net_init();
    scnet_ensure();
    activity_load();
    pool_init(&g_pool_api, 3, false);
    pool_init(&g_pool_img, 3, true);
    pool_init(&g_pool_download, 1, false);

    WNDCLASSEXW wc; memset(&wc, 0, sizeof wc); wc.cbSize = sizeof wc;
    wc.style = CS_DBLCLKS; wc.lpfnWndProc = wnd_proc; wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wc.hCursor = 0; wc.hbrBackground = 0; wc.lpszClassName = kClass;
    RegisterClassExW(&wc);

    // initial geometry: saved placement or a centred default
    POINT origin = { 0, 0 }; HMONITOR pm = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi; mi.cbSize = sizeof mi; GetMonitorInfoW(pm, &mi);
    UINT sdpi = win_dpi(0);
    int ww = MulDiv(1280, sdpi, 96), wh = MulDiv(820, sdpi, 96);
    int aw = mi.rcWork.right - mi.rcWork.left, ah = mi.rcWork.bottom - mi.rcWork.top;
    ww = Min(ww, aw * 92 / 100); wh = Min(wh, ah * 92 / 100);
    int wx = mi.rcWork.left + (aw - ww) / 2, wy = mi.rcWork.top + (ah - wh) / 2;
    HWND h = CreateWindowExW(WS_EX_APPWINDOW | 0x00200000L /*WS_EX_NOREDIRECTIONBITMAP*/, kClass, L"Плавно", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, wx, wy, ww, wh, 0, 0, inst, 0);
    if (!h) return 1;
    g_hwnd = h;
    set_dark_frame(h);
    if (S.ww > 300 && S.wh > 200) {
        RECT r = { S.wx, S.wy, S.wx + S.ww, S.wy + S.wh };
        if (MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) {
            WINDOWPLACEMENT wpl; memset(&wpl, 0, sizeof wpl); wpl.length = sizeof wpl;
            wpl.showCmd = SW_HIDE; wpl.rcNormalPosition = r;
            SetWindowPlacement(h, &wpl);
        }
    }
    SetWindowPos(h, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED | SWP_NOACTIVATE);
    float dpi = (float)win_dpi(h);
    if (!gfx_init(h, dpi)) {
        MessageBoxW(0, L"Не удалось инициализировать графику (Direct3D 11 / Direct2D).", L"Плавно", MB_ICONERROR);
        return 2;
    }
    icons_init();
    integr_init();
    refresh_rate_update();
    eng_init();
    eng_volume(S.volume);
    if (auth_load()) { if(g_uid[0]) download_use_account(g_uid); g_state = ST_CHECKING; AuthJob* j = job_new<AuthJob>(auth_run, auth_done); j->kind = 3; job_submit(j); }
    else g_state = ST_LOGIN;
    { Job* j = job_new<Job>(cache_prune_run, 0); job_submit(j, &g_pool_img); }
    RegisterHotKey(h, 1, MOD_NOREPEAT, VK_MEDIA_PLAY_PAUSE);
    RegisterHotKey(h, 2, MOD_NOREPEAT, VK_MEDIA_NEXT_TRACK);
    RegisterHotKey(h, 3, MOD_NOREPEAT, VK_MEDIA_PREV_TRACK);
    RegisterHotKey(h, 4, MOD_NOREPEAT, VK_MEDIA_STOP);

    ui.t = now_sec(); ui.wake_at = 1e300; ui.win_focused = true;
    g_nav[0].page = P_WAVE; g_nav_t = ui.t;
    // draw the first frame before the window appears (no white flash)
    request_redraw(); frame_step();
    ShowWindow(h, S.wmax ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
    g_shown = true;
    request_redraw(); frame_step();
    SetForegroundWindow(h);

    const bool dbg = getenv("PLAVNO_DEBUG") != 0;
    double dbg_t = now_sec(); int dbg_frames = 0;
    MSG msg;
    for (;;) {
        while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) goto quit;
            TranslateMessage(&msg); DispatchMessageW(&msg);
            if (g_flush) break;
        }
        g_flush = false;
        app_tick();
        integr_tick();
        widget_tick();
        upd_auto_tick();
        login_poll_tick();
        double now = now_sec();
        if (g_settings_dirty && g_settings_save_at == 0) g_settings_save_at = now + 2.0;
        if (g_settings_save_at > 0 && now >= g_settings_save_at) { g_settings_save_at = 0; if (g_settings_dirty) settings_save(); }
        if (!g.ok && !g_minimized) {
            static double retry; if (now - retry > 0.5) { retry = now; LOG("recreating device"); if (gfx_create_device()) request_redraw(); }
        }
        bool drew = frame_step();
        if (drew) dbg_frames++;
        if (dbg && now - dbg_t >= 5) { LOG("fps %.1f  frame %.2f ms  imgs %d (%u KB)  layouts %d  glass %d/%d", dbg_frames / (now - dbg_t), g.frame_avg, g.imgs.n, (unsigned)(g.img_bytes >> 10), g.ntl, lg.n_glass, lg.n_switch); dbg_t = now; dbg_frames = 0; }
        if (drew) { img_gc(96u << 20); tl_gc(); }
        // wait for input / jobs / the next timed event
        DWORD timeout;
        if (g.ok && !g_minimized && (ui.animating || g_need_frame) && !g.occluded) {
            double left = g_last_frame_t + g_frame_period * 0.92 - now_sec(); // frame limiter if Present does not block
            timeout = left > 0.001 ? (DWORD)(left * 1000) : 0;
        } else {
            double dl = next_deadline() - now_sec();
            if (g_minimized) dl = Min(Q.next_due > 0 ? Q.next_due - now_sec() : 5.0, 5.0);
            timeout = dl >= 5.0 ? 5000 : dl <= 0 ? 0 : (DWORD)(dl * 1000.0 + 1);
            if (g.occluded) timeout = Min<DWORD>(timeout, 250);
        }
        if(room_follow || room_thread) timeout=Min<DWORD>(timeout,100);
        { EngState es = eng_state(); if (es.track && !es.paused) timeout = Min<DWORD>(timeout, S.widget_on ? 250 : 1000); } // history, system controls, Discord, widget lyrics
        if (timeout && !(g_need.n && !g_need_busy)) MsgWaitForMultipleObjectsEx(0, 0, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
quit:
    widget_shutdown();
    integr_quit();
    remote_stop();
    tray_set(false, L"");
    discord_set("", 0);
    room_stop();
    download_suspend();
    if (g_settings_dirty) settings_save();
    eng_stop();
    Sleep(120);
    eng_shutdown();
    LOG("bye");
    if (g_log) fclose(g_log);
    ExitProcess(0);
    return 0;
}
#else
#include "main_linux.h"
#endif
