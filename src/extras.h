// What else of the desktop can follow the wallpaper: the icons, Windows' colour and the lock screen. All of it is off until he switches it on. Part of backdrop.cpp.

/* ---------- desktop icons: there, hidden, or fading away while the mouse rests ---------- */
// Showing and hiding is Windows' own switch (right-click the desktop, View), so there is nothing to put back. Fading only changes how solid Windows draws the layer they are on.
constexpr int kFaint = 1;                        // at 0 clicks would fall through to what is behind
constexpr int kComing = 180, kGoing = 500;       // ms
constexpr int kKnock = 4;                        // a mouse that only trembles where it lies hasn't moved
struct { bool on = false, stir = false, over = false, front = false; int full = 255, goal = 255; POINT at{}; ULONGLONG moved = 0; } g_icons;
// The fade has a thread of its own that keeps the screen's rhythm: a timer ticks 64 times a second at best, and whatever else is going on here would show as a hitch.
struct { SRWLOCK lock = SRWLOCK_INIT; HANDLE go = nullptr; HWND v = nullptr; int at = 255, from = 255, goal = 255; double since = 0, ms = 0; } g_glide;
HWND IconLayer() {
  HWND v = FindWindowEx(FindWindow(kDesk.empty() ? L"Progman" : kDesk.c_str(), nullptr), nullptr, L"SHELLDLL_DefView", nullptr);
  if (!v && kDesk.empty()) EnumWindows([](HWND h, LPARAM l) -> BOOL { return !(*(HWND*)l = FindWindowEx(h, nullptr, L"SHELLDLL_DefView", nullptr)); }, (LPARAM)&v); return v;
}
bool NoIcons() {                                                                   // Windows' own switch. Not whether they can be seen: other programs hide the list itself, and pressing the switch then would do the opposite
  if (!kDesk.empty()) { HWND v = IconLayer(); return v && GetProp(v, L"HideIcons"); } DWORD off = 0, n = sizeof off; return !RegGetValue(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"HideIcons", RRF_RT_REG_DWORD, nullptr, &off, &n) && off;
}
bool Elsewhere() { HWND v = IconLayer(), l = v ? FindWindowEx(v, nullptr, L"SysListView32", nullptr) : nullptr; return l && !(GetWindowLongPtr(l, GWL_STYLE) & WS_VISIBLE) && !NoIcons(); }       // hidden, but not by Windows
bool CanFade() { HWND v = IconLayer(); return v && GetWindowLongPtr(v, GWL_EXSTYLE) & WS_EX_LAYERED; }
std::string IconsNow() { return NoIcons() ? "hide" : Get("icons") == "idle" && CanFade() ? "idle" : "show"; }
void ShowIcons(bool on) { if (NoIcons() == on) if (HWND v = IconLayer()) { DWORD_PTR r; SendMessageTimeout(v, WM_COMMAND, 0x7402, 0, SMTO_ABORTIFHUNG, 1000, &r); for (int i = 0; i < 15 && NoIcons() == on; i++) Sleep(20); } }        // what "Show desktop icons" in its menu sends
double Exactly() { static const double f = [] { LARGE_INTEGER q; QueryPerformanceFrequency(&q); return 1000. / (double)q.QuadPart; }(); LARGE_INTEGER t; QueryPerformanceCounter(&t); return (double)t.QuadPart * f; }
DWORD WINAPI Gliding(void*) {
  auto& g = g_glide; SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
  for (;;) {
    WaitForSingleObject(g.go, INFINITE);
    for (bool more = true; more;) {
      if (FAILED(DwmFlush())) Sleep(8); AcquireSRWLockExclusive(&g.lock); double t = g.ms > 0 ? std::min(1., (Exactly() - g.since) / g.ms) : 1, e = g.goal > g.from ? 1 - (1 - t) * (1 - t) * (1 - t) : t * t * (3 - 2 * t); int a = t < 1 ? g.from + (int)std::lround((g.goal - g.from) * e) : g.goal;
      if (a != g.at) SetLayeredWindowAttributes(g.v, 0, (BYTE)a, LWA_ALPHA); g.at = a; more = a != g.goal; ReleaseSRWLockExclusive(&g.lock);
    }
  }
}
void Glide(int goal, int ms) {                                                     // from wherever they are now; 0 ms: at once
  auto& g = g_glide; if (goal == g_icons.goal && ms) return; g_icons.goal = goal; HWND v = IconLayer(); if (!v) return; BOOL calm = TRUE; SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &calm, 0);
  AcquireSRWLockExclusive(&g.lock); g.v = v; g.from = g.at; g.goal = goal; g.since = Exactly(); g.ms = calm ? ms * std::max(.3, abs(goal - g.at) / 254.) : 0; bool now = g.ms <= 0; if (now && g.at != goal) SetLayeredWindowAttributes(v, 0, (BYTE)goal, LWA_ALPHA); if (now) g.at = goal; ReleaseSRWLockExclusive(&g.lock); if (now) return;
  if (!g.go) { g.go = CreateEvent(nullptr, FALSE, FALSE, nullptr); if (HANDLE t = CreateThread(nullptr, 65536, Gliding, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr)) CloseHandle(t); } SetEvent(g.go);
}
void IconsAnew() { AcquireSRWLockExclusive(&g_glide.lock); g_glide.v = nullptr; g_glide.at = g_glide.from = g_glide.goal = 255; ReleaseSRWLockExclusive(&g_glide.lock); g_icons = {}; }        // Explorer started again, and its icons with it
void IconsBack() { if (g_glide.v) Glide(g_icons.full, 0); }
void Listen();                                                                     // in pointer.h
struct { POINT at{}; bool arrow = false, tap = false; int held = 0; } g_fake;                   // tests: the mouse and the keys of the pretend desktop
bool Held(int button) { if (!kDesk.empty()) return g_fake.held == button; bool other = GetSystemMetrics(SM_SWAPBUTTON) != 0; return GetAsyncKeyState(button == 2 ? VK_MBUTTON : (button == 1) != other ? VK_LBUTTON : VK_RBUTTON) < 0; }       // 1 left, 2 middle, 3 right
bool ByClick() { return Get("iconsback") != "move"; }
bool Wants(int button) { std::string b = Get("iconsback"); return b == "any" || b == (button == 1 ? "left" : button == 2 ? "middle" : "right"); }
bool IconsWait() { return g_icons.on && g_icons.over && g_icons.goal != g_icons.full; }                                            // gone or going, and the mouse is where it could bring them back
bool OverDesk(POINT p) { if (!kDesk.empty()) return true; HWND r = GetAncestor(WindowFromPoint(p), GA_ROOT); return r && IsDesk(r); }
bool Where(POINT* p) { if (kDesk.empty()) return GetCursorPos(p); *p = g_fake.at; return true; }
bool DeskInFront() { if (!kDesk.empty()) return true; HWND f = GetForegroundWindow(); return f && IsDesk(f); }
bool Pressed(int from, int to) { bool y = false; for (int k = from; k <= to; k++) y |= GetAsyncKeyState(k) != 0; return y; }            // now, or since it was last asked
bool Arrows() {                                                                    // with the Windows key they move windows instead
  if (!kDesk.empty()) return std::exchange(g_fake.arrow, false); bool win = Pressed(VK_LWIN, VK_RWIN), y = Pressed(VK_LEFT, VK_DOWN); return y && !win;
}
bool Busy() { if (!kDesk.empty()) return std::exchange(g_fake.tap, false); bool click = Pressed(VK_LBUTTON, VK_RBUTTON) | Pressed(VK_MBUTTON, VK_MBUTTON); return Pressed(VK_RETURN, VK_RETURN) | Pressed(VK_SPACE, VK_DELETE) | Pressed('0', 'Z') | Pressed(VK_F2, VK_F5) | click; }        // a click, or a key that does something with icons
bool MovesWindow() { GUITHREADINFO g{sizeof g}; return kDesk.empty() && GetGUIThreadInfo(0, &g) && g.flags & GUI_INMOVESIZE; }
bool Naming() { HWND v = IconLayer(), l = v ? FindWindowEx(v, nullptr, L"SysListView32", nullptr) : nullptr, e = l ? FindWindowEx(l, nullptr, L"Edit", nullptr) : nullptr; return e && IsWindowVisible(e); }        // a name is being typed under an icon
bool InUse() {                                                                     // that, or a menu of the desktop is open: taking the icons away now would be rude
  struct Menu { DWORD pid = 0; bool open = false; } m; if (Naming()) return true; GetWindowThreadProcessId(IconLayer(), &m.pid);
  EnumWindows([](HWND h, LPARAM l) -> BOOL { auto& m = *(Menu*)l; DWORD p = 0; wchar_t c[64]; RECT r; if (!IsWindowVisible(h) || !GetWindowThreadProcessId(h, &p) || p != m.pid || !GetClassName(h, c, 64) || (wcscmp(c, L"#32768") && !wcsstr(c, L"PopupWindowSiteBridge") && !wcsstr(c, L"Xaml_WindowedPopup"))) return TRUE;
    DWORD gone = 0; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &gone, sizeof gone); m.open = !gone && GetWindowRect(h, &r) && r.right - r.left > 40 && r.bottom - r.top > 20; return !m.open; }, (LPARAM)&m); return m.open;
}
ULONGLONG IconsStay() { return std::max(1, atoi(Get("iconsafter").c_str())) * 1000ULL; }
void FadeIcons() {                                                                 // whenever something changed: should they be fading at all? That has nothing to do with whether a wallpaper plays
  auto& i = g_icons; ULONGLONG t = GetTickCount64(); bool seen = !Quiet() && std::any_of(g_screens.begin(), g_screens.end(), [](auto& s) { return !s->covered; }), none = NoIcons(), want = Get("icons") == "idle" && !none && CanFade(), on = want && seen, gone = i.goal != i.full;
  if (!want) { i.moved = 0; if (gone) Glide(i.full, seen && !none ? kComing : 0); }
  if (on != i.on) { i.on = on; i.over = false; if (!want) KillTimer(g_me, T_ICONS);
    else if (!on) SetTimer(g_me, T_ICONS, ByClick() ? (UINT)std::max<LONGLONG>(50, (LONGLONG)(i.moved + IconsStay()) - (LONGLONG)t) : 400, nullptr);              // nobody sees them now, but the window that covers them may still be growing. Only a click brings them back? Then uncovering the desktop doesn't, and their time runs on behind the window
    else { BYTE a = 255; DWORD f = 0; COLORREF c; AcquireSRWLockExclusive(&g_glide.lock); bool still = g_glide.at == g_glide.goal; if (still && !gone && GetLayeredWindowAttributes(IconLayer(), &c, &a, &f) && f & LWA_ALPHA) { g_glide.at = g_glide.from = a; if (a > kFaint) i.full = i.goal = g_glide.goal = a; else i.goal = kFaint; } ReleaseSRWLockExclusive(&g_glide.lock); if (!gone) Glide(i.full, kComing);        // should an earlier Backdrop have ended badly, they are back now
      Where(&i.at); Arrows(); Busy(); i.front = DeskInFront(); i.moved = !ByClick() ? t : gone ? 0 : i.moved ? i.moved : t; SetTimer(g_me, T_ICONS, 50, nullptr); } }
  Listen();
}
void IconsTick() {
  auto& i = g_icons; ULONGLONG t = GetTickCount64(); bool click = ByClick(), gone = i.goal != i.full, stir = std::exchange(i.stir, false), arrow = Arrows(); if (!i.on) { KillTimer(g_me, T_ICONS); if (!click) Glide(i.full, 0); else if (i.moved && !gone) Glide(kFaint, kGoing); return; }
  POINT p{}; bool here = Where(&p), moved = here && (abs(p.x - i.at.x) >= kKnock || abs(p.y - i.at.y) >= kKnock), front = DeskInFront(); if (moved) i.at = p; if (here && (moved || gone)) i.over = OverDesk(p);
  stir |= (moved && i.over && !(gone && click)) || (arrow && front && i.front) || (gone && front && Naming()); if (front) { bool b = Busy(); stir |= b && !gone && i.front; } i.front = front;                                    // whoever waits for a click gets one, or an arrow key
  for (int b = 1; b <= 3; b++) if (Held(b)) stir |= gone ? i.over && (!click || Wants(b)) && !MovesWindow() : i.over || front;                                    // holding on to an icon, drawing a box around some, or bringing a file
  if (stir) i.moved = t; LONGLONG left = (LONGLONG)(i.moved + IconsStay()) - (LONGLONG)t; if (left <= 0 && !gone && left > -60000 && InUse()) left = 250;
  Glide(left > 0 ? i.full : kFaint, left > 0 ? kComing : kGoing); SetTimer(g_me, T_ICONS, left > 0 ? (UINT)std::clamp<LONGLONG>(left, 10, 250) : 50, nullptr); Listen();
}
void Touched(int button) {                                                         // they are gone and the mouse is over the desktop: at once, not at the next look. 0: it only moved
  if (!IconsWait()) return; if (!button) { if (!ByClick()) IconsTick(); return; } POINT p; if ((!ByClick() || Wants(button)) && Where(&p) && OverDesk(p)) { g_icons.stir = true; IconsTick(); }
}

/* ---------- Windows' colour and the lock screen ---------- */
// The player hands over the picture exactly as it is on the desktop; a small program that ends again does the rest (paint.h). What was there before comes back when he switches it off, turns Backdrop off or quits it.
struct { HANDLE proc = nullptr, mem = nullptr; ULONGLONG since = 0; std::string what, key, asked, refused; } g_paint;       // what, key: done so far, and for which picture
std::string PaintNote() { return g_paint.what.empty() ? "" : "painted\t" + g_paint.what + "\t" + g_paint.key + "\n"; }
void PaintWas(const std::string& what, const std::string& key) { g_paint.what = what; g_paint.key = key; }
std::string PaintWanted() { static const bool real = kDesk.empty() || !Env(L"BACKDROP_TEST_PAINT", L"").empty(); std::string s; if (real && g_on && !g_now.file.empty()) { if (Get("accent") == "1") s += 'c'; if (Get("lock") == "1") s += 'l'; } return s; }
std::string PaintKey() { Settings d = Dressed(false); for (auto* k : {"vol", "quiet", "speed"}) d.erase(k); return Narrow(Hash(g_now.file + L"|" + Widen(Pairs(d)))); }
std::wstring CopierExe() { return Ours(L"Backdrop Copier.exe"); }
void PaintSoon(UINT ms) { if (!PaintWanted().empty() || !g_paint.what.empty()) SetTimer(g_me, T_PAINT, ms, nullptr); }
void Unpaint(std::string gone) {                                                   // not part of our group of programs: it must be able to finish when this one is ending
  std::string left; for (char c : g_paint.what) if (gone.find(c) == gone.npos) left += c; g_paint.what = left; if (left.empty()) g_paint.key.clear(); SaveSoon(); std::wstring f = CopierExe(); if (HANDLE p = Spawn(f, L"\"" + f + L"\" unpaint " + Widen(gone) + L" \"" + g_dir + L"\"", nullptr, nullptr, BELOW_NORMAL_PRIORITY_CLASS)) { if (g_paint.proc) CloseHandle(p); else { g_paint.proc = p; g_paint.asked.clear(); } }
}
void Paint() {
  KillTimer(g_me, T_PAINT); if (g_paint.mem && GetTickCount64() - g_paint.since > 3000) { CloseHandle(g_paint.mem); g_paint.mem = nullptr; } if (g_paint.proc || g_paint.mem) return PaintSoon(400); std::string want = PaintWanted(), gone; for (char c : g_paint.what) if (want.find(c) == want.npos) gone += c;
  if (!gone.empty()) { Unpaint(gone); return PaintSoon(200); } if (want.empty() || g_screens.empty() || (g_paint.key == PaintKey() && g_paint.what == want)) { g_paintWant = false; return; }
  Screen& s = *g_screens[0]; if (s.next || s.stillMem) return PaintSoon(400);
  if (!s.now || !s.now->shown || s.now->quitting || s.now->of.file != g_now.file) { if (!g_paintWant && !Source().empty() && g_trouble.empty()) { g_paintWant = true; if (Resting(s)) s.atFile.clear(); Settle(); } return; }        // nothing is running there: it comes back for a moment, and then this is asked again
  SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; HANDLE theirs = nullptr; g_paint.mem = CreateFileMapping(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, (DWORD)((s.rc.right - s.rc.left) * (s.rc.bottom - s.rc.top) * 4), nullptr); g_paint.asked = want + PaintKey(); g_paint.since = GetTickCount64();
  if (g_paint.mem && DuplicateHandle(GetCurrentProcess(), g_paint.mem, s.now->proc, &theirs, 0, FALSE, DUPLICATE_SAME_ACCESS)) s.now->Say("shot", std::to_string((UINT64)theirs));
}
void PaintNow(const Screen& s) {                                                   // the picture is there
  if (!g_paint.mem) return; std::wstring f = CopierExe(); size_t n = g_paint.asked.size() - 16; wchar_t a[1200]; swprintf_s(a, L"\"%s\" paint %ld %ld %s \"%s\"", f.c_str(), s.rc.right - s.rc.left, s.rc.bottom - s.rc.top, Widen(g_paint.asked.substr(0, n)).c_str(), g_dir.c_str());
  g_paint.proc = Spawn(f, a, g_job, g_paint.mem, BELOW_NORMAL_PRIORITY_CLASS); CloseHandle(g_paint.mem); g_paint.mem = nullptr; g_paint.what = g_paint.asked.substr(0, n); g_paint.key = g_paint.asked.substr(n); SaveSoon(); if (g_paintWant) { g_paintWant = false; Settle(); }
}
void Painted() {
  if (!g_paint.proc || WaitForSingleObject(g_paint.proc, 0) != WAIT_OBJECT_0) return; DWORD code = 0; GetExitCodeProcess(g_paint.proc, &code); CloseHandle(g_paint.proc); g_paint.proc = nullptr; std::string no; if (code & 64) no += 'c'; if (code & 128) no += 'l';
  if (code) Log(L"Windows' colour or lock screen: refused (%lu)", code); if (!g_paint.asked.empty() && no != g_paint.refused) { g_paint.refused = no; Changed(); }
}
