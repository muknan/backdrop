// Backdrop panel: what opens when the icon beside the clock is clicked. It only runs while it can be seen, draws without the graphics chip, and
// knows nothing itself: the controller tells it what to show, and its buttons are orders to the controller.
//
//   "Backdrop Panel.exe" <x> <y> [keys]        where the icon is; keys: opened with the keyboard, so show where the focus is
#include "common.h"
#include "look.h"
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <wrl/client.h>
#include "resource.h"
using Microsoft::WRL::ComPtr;

namespace {

constexpr float kWide = 320, kPad = 12, kIn = kWide - 2 * kPad, kTall = kIn / 2;
constexpr UINT_PTR T_SETTING = 1, T_AGAIN = 2, T_AWAY = 3;
const bool g_test = !Env(L"BACKDROP_TEST_DESKTOP", L"").empty(); const std::wstring kCtl = Env(L"BACKDROP_NAME", L"BackdropController");
HWND g_me; RECT g_at{}; UINT g_dpi = 96; bool g_closing = false, g_moving = false; double g_since = 0;
ComPtr<ID2D1Factory> g_d2d; ComPtr<IDWriteFactory> g_write; ComPtr<IWICImagingFactory> g_wic; ComPtr<ID2D1DCRenderTarget> g_rt; ComPtr<ID2D1SolidColorBrush> g_ink; ComPtr<ID2D1Bitmap> g_pic;
ComPtr<IDWriteTextFormat> g_bold, g_small, g_text, g_icon; ComPtr<IDWriteTextLayout> g_title, g_said;

struct Show { std::wstring title, said, file; std::string look, theme; bool on = false, run = false, has = false, step = false, still = false, flip = false; float zoom = 1, x = .5f, y = .5f; std::string fit; } g_show; std::string g_heard; std::wstring g_next;
struct Ink { UINT rgb; float a; }; struct Colours { Ink panel, t1, t2, t3, soft, hover, press, line, base; } g_c;
struct Button { HWND h; const wchar_t* order; bool hot; } g_b[5]{{nullptr, L"prev"}, {nullptr, L"toggle"}, {nullptr, L"next"}, {nullptr, L"open"}, {nullptr, L"off"}};
enum { PREV, PLAY, NEXT, OPEN, OFF };

double Exactly() { static const double f = [] { LARGE_INTEGER q; QueryPerformanceFrequency(&q); return 1000. / (double)q.QuadPart; }(); LARGE_INTEGER t; QueryPerformanceCounter(&t); return (double)t.QuadPart * f; }        // ms. GetTickCount stands still for 16 of them at a time, and that shows
int Px(float v) { return (int)std::lround(v * (float)g_dpi / 96); }
HWND Controller() { return FindWindow(kCtl.c_str(), nullptr); }
bool Ask(const std::wstring& s) {
  HWND h = Controller(); if (!h) return false; DWORD pid; GetWindowThreadProcessId(h, &pid); AllowSetForegroundWindow(pid); COPYDATASTRUCT c{0x4244, (DWORD)(s.size() + 1) * 2, (void*)s.data()}; DWORD_PTR r = 0; return SendMessageTimeout(h, WM_COPYDATA, (WPARAM)g_me, (LPARAM)&c, SMTO_ABORTIFHUNG, 3000, &r) && r;
}
void Close() { if (g_closing) return; g_closing = true; g_moving = true; g_since = Exactly(); }
void Hear() { if (!Ask(L"panel " + std::to_wstring((UINT64)g_me))) Close(); }

/* ---------- colours: the same as the window's ---------- */
void Paint() {
  DWORD light = 1, n = sizeof light; RegGetValue(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &n); bool dark = g_show.theme == "dark" || (g_show.theme != "light" && !light);
  g_c = dark ? Colours{{0x2b2b2e, 1}, {0xffffff, 1}, {0xffffff, .74f}, {0xffffff, .6f}, {0xffffff, .09f}, {0xffffff, .154f}, {0xffffff, .04f}, {0xffffff, .09f}, {0x1d1d1f, 1}} : Colours{{0xfbfbfc, 1}, {0x1a1a1c, 1}, {0, .74f}, {0, .62f}, {0, .055f}, {0, .121f}, {0, .09f}, {0, .09f}, {0xf4f4f6, 1}};
  HIGHCONTRAST hc{sizeof hc}; if (SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON)) { auto sys = [](int i) { DWORD c = GetSysColor(i); return Ink{(c & 255) << 16 | (c & 0xff00) | (c >> 16 & 255), 1}; }; Ink back = sys(COLOR_WINDOW), text = sys(COLOR_WINDOWTEXT), on = sys(COLOR_HIGHLIGHT); g_c = {back, text, text, text, back, on, on, text, back}; }
  UINT b = 0; for (int s : {0, 8, 16}) { float u = (float)(g_c.panel.rgb >> s & 255), v = (float)(g_c.line.rgb >> s & 255); b |= (UINT)std::lround(u + (v - u) * g_c.line.a) << (16 - s); } COLORREF edge = b; DwmSetWindowAttribute(g_me, DWMWA_BORDER_COLOR, &edge, sizeof edge);
}
ID2D1Brush* Brush(Ink c, float a = 1) { g_ink->SetColor(D2D1::ColorF(c.rgb, c.a * a)); return g_ink.Get(); }

/* ---------- the picture, cut and coloured the way he set that wallpaper ---------- */
void Load() {
  g_pic.Reset(); if (!g_show.on || g_show.file.empty()) return; UINT w = (UINT)Px(kIn), h = (UINT)Px(kTall), sw = 0, sh = 0; ComPtr<IWICBitmapDecoder> d; ComPtr<IWICBitmapFrameDecode> f; if (FAILED(g_wic->CreateDecoderFromFilename(g_show.file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) || FAILED(d->GetFrame(0, &f)) || FAILED(f->GetSize(&sw, &sh)) || !sw || !sh) return;
  double cw = sw, ch = sh; UINT tw = w, th = h; if (g_show.fit == "all") { double k = std::min((double)w / sw, (double)h / sh); tw = std::max(1u, (UINT)(sw * k)); th = std::max(1u, (UINT)(sh * k)); } else if (g_show.fit != "stretch") { if ((double)sw / sh > (double)w / h) cw = sh * (double)w / h; else ch = sw * (double)h / w; }
  double z = std::max(1.f, g_show.zoom), cx = (sw - cw) * g_show.x + cw * g_show.x * (1 - 1 / z), cy = (sh - ch) * g_show.y + ch * g_show.y * (1 - 1 / z); cw /= z; ch /= z; WICRect cut{(INT)cx, (INT)cy, (INT)std::clamp(cw, 1., (double)sw - (INT)cx), (INT)std::clamp(ch, 1., (double)sh - (INT)cy)};
  ComPtr<IWICBitmapClipper> c; ComPtr<IWICBitmapScaler> s; ComPtr<IWICFormatConverter> t; std::vector<BYTE> little(tw * th * 4), all(w * h * 4);
  if (FAILED(g_wic->CreateFormatConverter(&t)) || FAILED(t->Initialize(f.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) || FAILED(g_wic->CreateBitmapClipper(&c)) || FAILED(c->Initialize(t.Get(), &cut)) || FAILED(g_wic->CreateBitmapScaler(&s)) || FAILED(s->Initialize(c.Get(), tw, th, WICBitmapInterpolationModeFant)) || FAILED(s->CopyPixels(nullptr, tw * 4, (UINT)little.size(), little.data()))) return;
  auto steps = ParseLook(g_show.look); for (size_t i = 0; !steps.empty() && i < little.size(); i += 4) { float p[3]{little[i + 2] / 255.f, little[i + 1] / 255.f, little[i] / 255.f}; for (auto& q : steps) { float o[3]; for (int k = 0; k < 3; k++) o[k] = std::clamp(q.m[k * 4] * p[0] + q.m[k * 4 + 1] * p[1] + q.m[k * 4 + 2] * p[2] + q.m[k * 4 + 3], 0.f, 1.f); std::copy(o, o + 3, p); } for (int k = 0; k < 3; k++) little[i + 2 - k] = (BYTE)std::lround(p[k] * 255); }
  UINT ox = (UINT)((w - tw) * g_show.x), oy = (UINT)((h - th) * g_show.y); for (size_t i = 3; i < all.size(); i += 4) all[i] = 255; for (UINT y = 0; y < th; y++) for (UINT x = 0; x < tw; x++) { UINT to = ox + x; if (g_show.flip) to = w - 1 - to; memcpy(&all[((oy + y) * (size_t)w + to) * 4], &little[(y * (size_t)tw + x) * 4], 3); }
  D2D1_BITMAP_PROPERTIES bp{{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, (float)g_dpi, (float)g_dpi}; g_rt->CreateBitmap({w, h}, all.data(), w * 4, bp, &g_pic);
}

/* ---------- where things are ---------- */
float High(IDWriteTextLayout* l) { DWRITE_TEXT_METRICS m{}; if (l) l->GetMetrics(&m); return std::min(m.height, l ? l->GetMaxHeight() : 0.f); }
ComPtr<IDWriteTextLayout> Lines(const std::wstring& s, IDWriteTextFormat* f, float most) {         // two lines at most, then an ellipsis
  ComPtr<IDWriteTextLayout> l; if (FAILED(g_write->CreateTextLayout(s.c_str(), (UINT32)s.size(), f, kIn, most, &l))) return l; l->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK); ComPtr<IDWriteInlineObject> dots; g_write->CreateEllipsisTrimmingSign(f, &dots); DWRITE_TRIMMING t{DWRITE_TRIMMING_GRANULARITY_CHARACTER}; l->SetTrimming(&t, dots.Get()); return l;
}
void Layout() {                                                                    // it grows upwards, so the buttons stay under the mouse
  g_title = Lines(g_show.title, g_bold.Get(), 40); g_said = Lines(g_show.said, g_small.Get(), 32); float y = kPad + kTall + 10 + High(g_title.Get()) + High(g_said.Get()) + 8; HDWP p = BeginDeferWindowPos(5);
  auto put = [&](int i, float x, float w, float h) { p = DeferWindowPos(p, g_b[i].h, nullptr, Px(x), Px(y), Px(x + w) - Px(x), Px(h), SWP_NOZORDER | SWP_NOACTIVATE); }; for (int i : {PREV, PLAY, NEXT}) put(i, kWide / 2 - 66 + 46 * (float)i, 40, 40); y += 61; for (int i : {OPEN, OFF}) put(i, kPad + (i == OFF ? kIn / 2 + 4 : 0), kIn / 2 - 4, 34); EndDeferWindowPos(p);
  int high = Px(y + 34 + kPad); if (high != g_at.bottom - g_at.top) { g_at.top = g_at.bottom - high; if (!g_moving) SetWindowPos(g_me, nullptr, g_at.left, g_at.top, g_at.right - g_at.left, high, SWP_NOZORDER | SWP_NOACTIVATE); } InvalidateRect(g_me, nullptr, FALSE);
}

/* ---------- what the controller says ---------- */
void Heard(const std::string& s) {
  if (s == g_heard) return; g_heard = s; std::vector<std::string> l; for (size_t a = 0;;) { size_t b = s.find('\n', a); l.push_back(s.substr(a, b == s.npos ? b : b - a)); if (b == s.npos) break; a = b + 1; } if (l.size() < 6) return; Show n; n.title = Widen(l[0]); n.said = Widen(l[1]); n.file = Widen(l[2]); n.look = l[3]; n.theme = l[5];
  int f[6]{}; char fit[16]{}; sscanf_s(l[4].c_str(), "%d %d %d %d %d %d %f %f %f %15s", f, f + 1, f + 2, f + 3, f + 4, f + 5, &n.zoom, &n.x, &n.y, fit, (unsigned)sizeof fit); n.on = f[0]; n.run = f[1]; n.has = f[2]; n.step = f[3]; n.still = f[4]; n.flip = f[5]; n.fit = fit; for (float* v : {&n.zoom, &n.x, &n.y}) *v /= 100;
  KillTimer(g_me, T_SETTING); if (n.said == L"Setting…" && !g_show.said.empty()) { g_next = n.said; n.said = g_show.said; SetTimer(g_me, T_SETTING, 500, nullptr); }          // usually there before anyone could read it
  auto cut = [](const Show& a) { return a.look + a.fit + (a.on ? "1" : "0") + (a.flip ? "1 " : "0 ") + std::to_string(a.zoom) + std::to_string(a.x) + std::to_string(a.y) + Narrow(a.file); }; bool pic = cut(n) != cut(g_show); g_show = n; Paint(); if (pic) Load();
  SetWindowText(g_b[PLAY].h, n.run ? L"Pause" : L"Play"); SetWindowText(g_b[OFF].h, n.on ? L"Turn off" : L"Turn on"); g_b[OFF].order = n.on ? L"off" : L"on"; SetWindowText(g_me, (L"Backdrop: " + n.title + L", " + n.said).c_str());
  HWND at = GetFocus(); EnableWindow(g_b[PREV].h, n.step); EnableWindow(g_b[NEXT].h, n.step); EnableWindow(g_b[PLAY].h, n.has && !(n.on && n.still && n.run)); EnableWindow(g_b[OFF].h, n.has); if (at && !IsWindowEnabled(at)) SetFocus(g_b[OPEN].h);
  Layout(); for (auto& b : g_b) InvalidateRect(b.h, nullptr, FALSE);
}

/* ---------- drawing ---------- */
template <class F> void Draw(HDC dc, const RECT& r, F f) { if (FAILED(g_rt->BindDC(dc, &r))) return; g_rt->BeginDraw(); g_rt->SetTransform(D2D1::Matrix3x2F::Identity()); g_rt->Clear(D2D1::ColorF(g_c.panel.rgb)); f(); g_rt->EndDraw(); }
void DrawPanel(HDC dc) {
  RECT r; GetClientRect(g_me, &r); Draw(dc, r, [&] {
    D2D1_ROUNDED_RECT box{{kPad, kPad, kPad + kIn, kPad + kTall}, 6, 6}; if (g_pic) { ComPtr<ID2D1BitmapBrush> b; g_rt->CreateBitmapBrush(g_pic.Get(), &b); b->SetTransform(D2D1::Matrix3x2F::Translation(kPad, kPad)); g_rt->FillRoundedRectangle(box, b.Get()); }
    else { D2D1_GRADIENT_STOP s[2]{{0, D2D1::ColorF(0x22384d)}, {1, D2D1::ColorF(0x0b151e)}}; ComPtr<ID2D1GradientStopCollection> c; ComPtr<ID2D1LinearGradientBrush> b; g_rt->CreateGradientStopCollection(s, 2, &c); g_rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({kPad + 110, kPad}, {kPad + 185, kPad + kTall}), c.Get(), &b); g_rt->FillRoundedRectangle(box, b.Get()); }
    float y = kPad + kTall + 10; if (g_title) { g_rt->DrawTextLayout({kPad, y}, g_title.Get(), Brush(g_c.t1), D2D1_DRAW_TEXT_OPTIONS_CLIP | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT); y += High(g_title.Get()); } if (g_said) { g_rt->DrawTextLayout({kPad, y}, g_said.Get(), Brush(g_c.t3), D2D1_DRAW_TEXT_OPTIONS_CLIP); y += High(g_said.Get()); }
    y = std::round((y + 58) * g_dpi / 96) * 96 / g_dpi; g_rt->FillRectangle({kPad, y, kPad + kIn, y + 1}, Brush(g_c.line)); });
}
void DrawButton(const DRAWITEMSTRUCT& d) {
  int i = (int)d.CtlID - 100; if (i < 0 || i > OFF) return; bool down = d.itemState & ODS_SELECTED, dead = d.itemState & ODS_DISABLED, hot = g_b[i].hot && !dead, ring = (d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT); float w = (float)(d.rcItem.right - d.rcItem.left) * 96 / g_dpi, h = (float)(d.rcItem.bottom - d.rcItem.top) * 96 / g_dpi, a = dead ? .4f : 1;
  Draw(d.hDC, d.rcItem, [&] {
    wchar_t t[40]; GetWindowText(d.hwndItem, t, 40); if (i <= NEXT) { D2D1_ELLIPSE e{{w / 2, h / 2}, w / 2, h / 2}; const wchar_t* sign = i == PREV ? L"\uE892" : i == NEXT ? L"\uE893" : g_show.run ? L"\uF8AE" : L"\uF5B0"; if (i == PLAY) g_rt->FillEllipse(e, Brush(down || hot ? g_c.t2 : g_c.t1, a)); else if (down || hot) g_rt->FillEllipse(e, Brush(down ? g_c.press : g_c.soft)); g_rt->DrawText(sign, 1, g_icon.Get(), {0, 0, w, h}, Brush(i == PLAY ? g_c.base : down ? g_c.t2 : g_c.t1, i == PLAY ? 1 : a)); if (ring) { e.radiusX = e.radiusY = w / 2 - 1; if (i == PLAY) { g_rt->DrawEllipse(e, Brush(g_c.t1), 2); e.radiusX = e.radiusY = w / 2 - 3; g_rt->DrawEllipse(e, Brush(g_c.panel), 2); } else g_rt->DrawEllipse(e, Brush(g_c.t1), 2); } }
    else { D2D1_ROUNDED_RECT b{{.5f, .5f, w - .5f, h - .5f}, 5, 5}; g_rt->FillRoundedRectangle(b, Brush(down ? g_c.press : hot ? g_c.hover : g_c.soft, a)); g_rt->DrawRoundedRectangle(b, Brush(g_c.line, a), 1); g_rt->DrawText(t, (UINT32)wcslen(t), g_text.Get(), {0, 0, w, h}, Brush(down ? g_c.t2 : g_c.t1, a)); if (ring) { b.rect = {1, 1, w - 1, h - 1}; g_rt->DrawRoundedRectangle(b, Brush(g_c.t1), 2); } } });
}

/* ---------- the window ---------- */
float Ease(float t) { float lo = 0, hi = 1, u = t; for (int i = 0; i < 20; i++) { u = (lo + hi) / 2; float x = 3 * (1 - u) * (1 - u) * u * .2f + 3 * (1 - u) * u * u * .2f + u * u * u; (x < t ? lo : hi) = u; } return 3 * (1 - u) * (1 - u) * u * .8f + 3 * (1 - u) * u * u + u * u * u; }
void Slide() {                                                                     // sliding up as it opens, and a little down as it goes
  BOOL calm = TRUE; SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &calm, 0); float most = g_closing ? 150.f : 180.f, t = calm ? std::min(1.f, (float)(Exactly() - g_since) / most) : 1, e = Ease(t); if (t >= 1) { g_moving = false; if (g_closing) { DestroyWindow(g_me); return; } }
  SetLayeredWindowAttributes(g_me, 0, (BYTE)std::lround(255 * (g_closing ? 1 - t : e)), LWA_ALPHA); SetWindowPos(g_me, nullptr, g_at.left, g_at.top + Px(g_closing ? 10 * e : 14 * (1 - e)), g_at.right - g_at.left, g_at.bottom - g_at.top, SWP_NOZORDER | SWP_NOACTIVATE);
}
LRESULT CALLBACK ButtonProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  auto& b = g_b[GetDlgCtrlID(h) - 100]; static const WNDPROC was = (WNDPROC)GetClassLongPtr(h, GCLP_WNDPROC);
  switch (m) {
    case WM_MOUSEMOVE: if (!b.hot) { b.hot = true; TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); InvalidateRect(h, nullptr, FALSE); } break; case WM_MOUSELEAVE: b.hot = false; InvalidateRect(h, nullptr, FALSE); break; case WM_ERASEBKGND: return 1;
    case WM_LBUTTONDBLCLK: m = WM_LBUTTONDOWN; break;                              // Next, Next, Next: each press counts
    case WM_GETDLGCODE: return CallWindowProc(was, h, m, w, l) | (l && ((MSG*)l)->message == WM_KEYDOWN && ((MSG*)l)->wParam == VK_RETURN ? DLGC_WANTMESSAGE : 0); case WM_KEYDOWN: if (w == VK_RETURN) { if (!(l & 1 << 30)) SendMessage(h, BM_CLICK, 0, 0); return 0; } break;
  } return CallWindowProc(was, h, m, w, l);
}
LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_BD_CHANGED: Hear(); return 0;
    case WM_COPYDATA: { auto c = (COPYDATASTRUCT*)l; if (c->dwData != 0x4246) return FALSE; Heard(std::string((char*)c->lpData, c->cbData)); return TRUE; }
    case WM_PAINT: { PAINTSTRUCT p; HDC dc = BeginPaint(h, &p); DrawPanel(dc); EndPaint(h, &p); return 0; } case WM_PRINTCLIENT: DrawPanel((HDC)w); return 0; case WM_ERASEBKGND: return 1;
    case WM_DRAWITEM: DrawButton(*(DRAWITEMSTRUCT*)l); return TRUE;
    case WM_TIMER: if (w == T_AWAY) { POINT c; GetCursorPos(&c); if (GetForegroundWindow() == h) KillTimer(h, w); else if ((GetAsyncKeyState(VK_LBUTTON) < 0 || GetAsyncKeyState(VK_RBUTTON) < 0) && !PtInRect(&g_at, c)) Close(); } else if (w == T_SETTING) { KillTimer(h, w); g_show.said = g_next; Layout(); } else { if (!g_test && GetForegroundWindow() != h) Close(); else Hear(); } return 0;        // "next in 12 min" counts on
    case WM_COMMAND: if (LOWORD(w) == IDCANCEL) Close(); else if (HIWORD(w) == BN_CLICKED && LOWORD(w) >= 100 && LOWORD(w) <= 100 + OFF && !g_closing) { int i = LOWORD(w) - 100; if (!Ask(g_b[i].order) || i == OPEN) Close(); } return 0;
    case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE) Close(); return 0;        // the focus is set once, below: moving it here would swallow the press that woke the panel
    case WM_SETTINGCHANGE: if (l && !wcscmp((PCWSTR)l, L"ImmersiveColorSet")) { Paint(); InvalidateRect(h, nullptr, FALSE); for (auto& b : g_b) InvalidateRect(b.h, nullptr, FALSE); } return 0;
    case WM_DISPLAYCHANGE: case WM_DPICHANGED: case WM_CLOSE: Close(); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
  }
  return DefWindowProc(h, m, w, l);
}
void Place(POINT at) {                                                             // in the corner above the taskbar, even one that hides itself
  HMONITOR m = MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST); MONITORINFO i{sizeof i}; GetMonitorInfo(m, &i); RECT r = i.rcWork; APPBARDATA a{sizeof a};
  if (SHAppBarMessage(ABM_GETTASKBARPOS, &a) && MonitorFromRect(&a.rc, MONITOR_DEFAULTTONULL) == m) { if (a.uEdge == ABE_BOTTOM) r.bottom = std::min(r.bottom, a.rc.top); else if (a.uEdge == ABE_TOP) r.top = std::max(r.top, a.rc.bottom); else if (a.uEdge == ABE_RIGHT) r.right = std::min(r.right, a.rc.left); else r.left = std::max(r.left, a.rc.right); }
  if (g_test) r = {-20000, -8000, -18000, -7000}; else SetWindowPos(g_me, nullptr, r.right - 10, r.bottom - 10, 5, 5, SWP_NOZORDER | SWP_NOACTIVATE); g_dpi = GetDpiForWindow(g_me); int edge = Px(12), w = Px(kWide); g_at = {r.right - edge - w, r.bottom - edge, r.right - edge, r.bottom - edge}; if (a.uEdge == ABE_LEFT && a.cbSize && a.rc.right > a.rc.left && a.rc.bottom - a.rc.top > a.rc.right - a.rc.left) OffsetRect(&g_at, r.left + edge - g_at.left, 0);
}
bool Tools() {
  if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, g_d2d.GetAddressOf())) || FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)g_write.GetAddressOf())) || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_wic)))) return false;
  D2D1_RENDER_TARGET_PROPERTIES p{D2D1_RENDER_TARGET_TYPE_SOFTWARE, {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE}, (float)g_dpi, (float)g_dpi}; if (FAILED(g_d2d->CreateDCRenderTarget(&p, &g_rt)) || FAILED(g_rt->CreateSolidColorBrush(D2D1::ColorF(0), &g_ink))) return false; g_rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
  auto font = [&](const wchar_t* name, float size, float line, DWRITE_FONT_WEIGHT w, bool mid, ComPtr<IDWriteTextFormat>& o) { if (FAILED(g_write->CreateTextFormat(name, nullptr, w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &o))) return; if (line) o->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, line, line * .76f); if (mid) { o->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER); o->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER); o->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP); } };
  const wchar_t* f = L"Segoe UI Variable Text"; font(f, 14, 20, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, g_bold); font(f, 12, 16, DWRITE_FONT_WEIGHT_NORMAL, false, g_small); font(f, 14, 0, DWRITE_FONT_WEIGHT_NORMAL, true, g_text); font(L"Segoe Fluent Icons", 16, 0, DWRITE_FONT_WEIGHT_NORMAL, true, g_icon); return g_bold && g_small && g_text && g_icon;
}
}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR words, int) {
  SetErrorMode(SEM_FAILCRITICALERRORS); CreateMutex(nullptr, TRUE, (L"Local\\" + kCtl + L"Panel").c_str()); if (GetLastError() == ERROR_ALREADY_EXISTS || !Controller()) return 0; POINT at{}; int x = 0, y = 0; if (swscanf_s(words, L"%d %d", &x, &y) == 2) at = {x, y}; bool keys = wcsstr(words, L"keys") != nullptr; if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return 1;
  WNDCLASSEX wc{sizeof wc}; wc.lpfnWndProc = Proc; wc.hInstance = inst; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hIcon = LoadIcon(inst, MAKEINTRESOURCE(IDI_BACKDROP)); std::wstring cls = kCtl + L"Panel"; wc.lpszClassName = cls.c_str(); RegisterClassEx(&wc);
  g_me = CreateWindowEx(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_CONTROLPARENT | (g_test ? WS_EX_NOACTIVATE : 0), wc.lpszClassName, L"Backdrop", WS_POPUP | WS_CLIPCHILDREN, at.x, at.y, 0, 0, nullptr, nullptr, inst, nullptr); if (!g_me) return 1; SetLayeredWindowAttributes(g_me, 0, 0, LWA_ALPHA); Place(at); if (!Tools()) return 1;
  int round = 2; BOOL no = TRUE; DwmSetWindowAttribute(g_me, DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof round); DwmSetWindowAttribute(g_me, DWMWA_TRANSITIONS_FORCEDISABLED, &no, sizeof no);
  const wchar_t* names[]{L"Previous wallpaper", L"Pause", L"Next wallpaper", L"Open Backdrop", L"Turn off"}; for (int i = 0; i <= OFF; i++) { g_b[i].h = CreateWindowEx(0, L"BUTTON", names[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | (i == 0 ? WS_GROUP : 0), 0, 0, 0, 0, g_me, (HMENU)(INT_PTR)(100 + i), inst, nullptr); SetWindowLongPtr(g_b[i].h, GWLP_WNDPROC, (LONG_PTR)ButtonProc); }
  SendMessage(g_me, WM_CHANGEUISTATE, MAKEWPARAM(keys ? UIS_CLEAR : UIS_SET, UISF_HIDEFOCUS), 0); g_moving = true; g_since = Exactly(); Hear(); if (g_heard.empty()) return 1;
  const wchar_t* d = wcsstr(words, L"due "); for (ULONGLONG due = d ? std::min(_wcstoui64(d + 4, nullptr, 10), GetTickCount64() + 1000) : 0, t; !g_closing && (t = GetTickCount64()) < due;) { MsgWaitForMultipleObjects(0, nullptr, FALSE, (DWORD)(due - t), QS_ALLINPUT); for (MSG m; PeekMessage(&m, nullptr, 0, 0, PM_REMOVE);) { if (m.message == WM_QUIT) return 0; DispatchMessage(&m); } } if (g_closing) return 0;        // ready, but a second click may still come
  g_since = Exactly(); Slide(); ShowWindow(g_me, g_test ? SW_SHOWNOACTIVATE : SW_SHOW); if (!g_test) { SetForegroundWindow(g_me); SetFocus(g_b[g_show.has && IsWindowEnabled(g_b[PLAY].h) ? PLAY : OPEN].h); } UpdateWindow(g_me); g_since = Exactly(); SetTimer(g_me, T_AGAIN, 15000, nullptr); if (!g_test && GetForegroundWindow() != g_me) SetTimer(g_me, T_AWAY, 60, nullptr);        // without the focus nobody tells it about a click elsewhere
  for (MSG m;;) {
    while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) return 0; if (!IsDialogMessage(g_me, &m)) { TranslateMessage(&m); DispatchMessage(&m); } }
    if (g_moving) { Slide(); if (FAILED(DwmFlush())) Sleep(8); } else WaitMessage();
  }
}
