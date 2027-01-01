// What else of the desktop can follow the wallpaper: the icons, Windows' colour and the lock screen. All of it is off until he switches it on. Part of backdrop.cpp.

/* ---------- desktop icons: there, hidden, or fading away while the mouse rests ---------- */
// Showing and hiding is Windows' own switch (right-click the desktop, View), so there is nothing to put back. Fading only changes how solid Windows draws the layer they are on.
constexpr int kFaint = 1;                        // at 0 clicks would fall through to what is behind
struct { bool on = false, stir = false, over = false; int solid = 255, full = 255; POINT at{}; DWORD input = 0; ULONGLONG moved = 0, last = 0; } g_icons;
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
void Solid(int a) { if (HWND v = IconLayer()) SetLayeredWindowAttributes(v, 0, (BYTE)a, LWA_ALPHA); g_icons.solid = a; }
void Listen();                                                                     // in pointer.h
bool Held(int button) { if (!kDesk.empty()) return false; bool other = GetSystemMetrics(SM_SWAPBUTTON) != 0; return GetAsyncKeyState(button == 2 ? VK_MBUTTON : (button == 1) != other ? VK_LBUTTON : VK_RBUTTON) < 0; }       // 1 left, 2 middle, 3 right
bool ByClick() { return Get("iconsback") != "move"; }
bool Wants(int button) { std::string b = Get("iconsback"); return b == "any" || b == (button == 1 ? "left" : button == 2 ? "middle" : "right"); }
bool IconsWait() { return g_icons.on && g_icons.over && g_icons.solid != g_icons.full && ByClick(); }                               // gone or going, and a click on the desktop would bring them back
bool OverDesk(POINT p) { if (!kDesk.empty()) return true; HWND r = GetAncestor(WindowFromPoint(p), GA_ROOT); return r && IsDesk(r); }
struct { POINT at{}; DWORD input = 0; bool arrow = false; } g_fake;                 // tests: the mouse and the keys of the pretend desktop
bool Where(POINT* p) { if (kDesk.empty()) return GetCursorPos(p); *p = g_fake.at; return true; }
DWORD LastInput() { if (!kDesk.empty()) return g_fake.input; LASTINPUTINFO in{sizeof in}; return GetLastInputInfo(&in) ? in.dwTime : 0; }
bool DeskInFront() { if (!kDesk.empty()) return true; HWND f = GetForegroundWindow(); return f && IsDesk(f); }
bool Arrows() { if (!kDesk.empty()) return std::exchange(g_fake.arrow, false); bool y = false; for (int k = VK_LEFT; k <= VK_DOWN; k++) y |= GetAsyncKeyState(k) != 0; return y; }        // pressed now, or since it was last asked
ULONGLONG IconsStay() { return std::max(1, atoi(Get("iconsafter").c_str())) * 1000ULL; }
void FadeIcons() {                                                                 // whenever something changed: should they be fading at all? That has nothing to do with whether a wallpaper plays
  auto& i = g_icons; ULONGLONG t = GetTickCount64(); bool want = Get("icons") == "idle" && !NoIcons() && CanFade(), on = want && !Quiet() && std::any_of(g_screens.begin(), g_screens.end(), [](auto& s) { return !s->covered; }), stay = want && ByClick() && i.solid != i.full;
  if (!want) i.moved = 0; if (on != i.on) { i.on = on; i.over = false;
    if (on) { BYTE a = 255; DWORD f = 0; COLORREF c; if (!stay && GetLayeredWindowAttributes(IconLayer(), &c, &a, &f) && (f & LWA_ALPHA) && a > kFaint) i.full = i.solid = a; Where(&i.at); i.input = LastInput(); Arrows(); i.last = t; i.moved = stay ? 0 : ByClick() && i.moved ? i.moved : t; SetTimer(g_me, T_ICONS, 100, nullptr); }
    else { KillTimer(g_me, T_ICONS); if (stay) Solid(kFaint); else if (want && ByClick() && i.moved) SetTimer(g_me, T_ICONS, (UINT)std::max<LONGLONG>(50, (LONGLONG)(i.moved + IconsStay()) - (LONGLONG)t), nullptr); } }        // only a click brings them back, uncovering the desktop doesn't: their time runs on behind the window
  if (!on && !stay && i.solid != i.full) Solid(i.full); Listen();                  // nobody sees it, or nobody wants it: back to how they were
}
void IconsTick() {
  auto& i = g_icons; ULONGLONG t = GetTickCount64(); POINT p{}; bool stir = std::exchange(i.stir, false), arrow = Arrows(); if (!i.on) { KillTimer(g_me, T_ICONS); if (i.moved && ByClick() && i.solid == i.full) Solid(kFaint); return; }
  bool wait = ByClick() && i.solid != i.full, moved = Where(&p) && (p.x != i.at.x || p.y != i.at.y); if (moved) i.at = p; if (moved || wait) i.over = OverDesk(i.at); stir |= moved && i.over && !wait;
  DWORD in = LastInput(); if ((std::exchange(i.input, in) != in && !wait) || arrow) stir |= DeskInFront();                     // whoever waits for a click gets one, or an arrow key. Any other input could be the mouse: Windows may tell of it before the pointer has moved
  if (wait && i.over) for (int b = 1; b <= 3; b++) stir |= Wants(b) && Held(b);
  if (stir) i.moved = t; int goal = t - i.moved < IconsStay() ? i.full : kFaint; BOOL calm = TRUE; SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &calm, 0);
  if (i.solid != goal) { double step = 255. * (double)std::min<ULONGLONG>(t - i.last, 60) / (goal > i.solid ? 160 : 700); Solid(!calm ? goal : goal > i.solid ? std::min(goal, i.solid + std::max(1, (int)step)) : std::max(goal, i.solid - std::max(1, (int)step))); }
  i.last = t; SetTimer(g_me, T_ICONS, i.solid != goal ? 15 : goal == kFaint ? 100 : 250, nullptr); Listen();
}
void Clicked(int button) { if (IconsWait() && Wants(button) && OverDesk(g_icons.at)) { g_icons.stir = true; IconsTick(); } }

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
