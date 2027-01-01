// The mouse pointer: gone while it rests or while he types, back with the first movement or click. Off until he switches it on. Part of backdrop.cpp.
// Windows tells about the mouse only while something is hidden, and about keys only while the pointer can be seen: nothing runs while nothing changes. A key is looked at once, for whether it writes something, and never kept.
struct { bool on = false, hidden = false, refused = false, mouse = false, keys = false; POINT at{}; ULONGLONG moved = 0, last = 0; LONG far_ = 0; } g_pointer;
BOOL(WINAPI* g_showPointer)(BOOL) = nullptr;                                       // Windows' own way to hide it everywhere, whatever it looks like at the moment; part of its magnifier
constexpr LONG kBump = 6;                                                          // a knock against the table isn't a movement

int Rests() { return atoi(Get("pointer").c_str()); }
bool Typing() { return Get("typing") == "1"; }
bool AnyHeld() { return Held(1) || Held(2) || Held(3); }
bool InputHere() {                                                                 // not while Windows asks for permission or a password on a desktop of its own: nobody tells us about the mouse there
  if (!kDesk.empty()) return true; HDESK d = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS); if (!d) return false; wchar_t n[64]{}; DWORD x = 0; GetUserObjectInformation(d, UOI_NAME, n, sizeof n, &x); CloseDesktop(d); return !_wcsicmp(n, L"Default");
}
void Listen() {
  auto want = [](bool& is, bool on, USHORT what) { if (is == on) return; RAWINPUTDEVICE d{1, what, (DWORD)(on ? RIDEV_INPUTSINK : RIDEV_REMOVE), on ? g_me : nullptr}; if (!kDesk.empty() || RegisterRawInputDevices(&d, 1, sizeof d)) is = on; };
  auto& p = g_pointer; want(p.mouse, p.hidden || IconsWait(), 2); want(p.keys, p.on && !p.hidden && Typing(), 6);
}
void PointerSoon(LONGLONG ms) { SetCoalescableTimer(g_me, T_POINTER, (UINT)std::clamp<LONGLONG>(ms, 50, 1000), nullptr, ms > 500 ? 500 : 50); }
void ShowPointer(bool on) {
  auto& p = g_pointer; if (p.hidden != on) return;
  if (!kDesk.empty()) SetProp(FindWindow(kDesk.c_str(), nullptr), L"NoPointer", (HANDLE)(INT_PTR)!on); else if (!g_showPointer || (!g_showPointer(on) && !on)) { p.refused = true; p.on = false; Log(L"the pointer: Windows refused (%lu)", GetLastError()); Listen(); Changed(); return; }
  p.hidden = !on; p.moved = p.last = GetTickCount64(); p.far_ = 0; GetCursorPos(&p.at); Listen(); PointerSoon(on ? 400 : 1000);
}
void Pointer() {                                                                   // whenever something changed: should it be looked after at all? Not in games and other full screen apps, they do that themselves
  auto& p = g_pointer; bool on = (Rests() > 0 || Typing()) && !Quiet() && !g_game && !p.refused;
  if (on && !g_showPointer && kDesk.empty()) {
    HMODULE m = LoadLibraryEx(L"Magnification.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); auto init = m ? (BOOL(WINAPI*)())GetProcAddress(m, "MagInitialize") : nullptr; if (init && init()) g_showPointer = (BOOL(WINAPI*)(BOOL))GetProcAddress(m, "MagShowSystemCursor");
    if (g_showPointer) g_showPointer(TRUE); else { p.refused = true; on = false; Log(L"the pointer: not possible here"); }            // and should an earlier Backdrop have ended badly, it is back now
  }
  if (!on) ShowPointer(true); if (on != p.on) { p.on = on; p.moved = GetTickCount64(); GetCursorPos(&p.at); } Listen(); if (on) PointerSoon(100); else KillTimer(g_me, T_POINTER);
}
void PointerTick() {
  auto& p = g_pointer; ULONGLONG t = GetTickCount64(); POINT c{}; if (!p.on) { KillTimer(g_me, T_POINTER); return; } LONG far_ = kDesk.empty() && GetCursorPos(&c) ? abs(c.x - p.at.x) + abs(c.y - p.at.y) : 0;
  if (p.hidden) { if (far_ >= kBump || !InputHere()) ShowPointer(true); else PointerSoon(1000); return; }                                // should Windows ever miss telling us, it is back within a second
  if (far_ || AnyHeld()) { if (far_) p.at = c; p.moved = t; } int s = Rests(); if (!s) { KillTimer(g_me, T_POINTER); return; }
  LONGLONG left = (LONGLONG)(p.moved + s * 1000ULL) - (LONGLONG)t; if (left > 0) return PointerSoon(std::min(left, 400LL)); if (InputHere()) ShowPointer(false); else { p.moved = t; PointerSoon(400); }
}
void Typed() {
  auto& p = g_pointer; if (!p.on || p.hidden || !Typing()) return; POINT c; if (kDesk.empty() && GetCursorPos(&c) && (c.x != p.at.x || c.y != p.at.y)) { p.at = c; p.moved = GetTickCount64(); return; }        // one hand still on the mouse: not yet
  if (!AnyHeld() && InputHere()) ShowPointer(false);
}
void Moused(LONG far_, int button) {                                               // button: 0 none, 1 left, 2 middle, 3 right
  auto& p = g_pointer; ULONGLONG t = GetTickCount64(); g_icons.mouse = true; if (p.hidden) { if (t - p.last > 400) p.far_ = 0; p.last = t; p.far_ += far_; if (button || p.far_ >= kBump) ShowPointer(true); } if (button) Clicked(button);
}
void OnInput(HRAWINPUT h) {
  RAWINPUT r; UINT n = sizeof r; if (GetRawInputData(h, RID_INPUT, &r, &n, sizeof(RAWINPUTHEADER)) == (UINT)-1) return;
  if (r.header.dwType == RIM_TYPEKEYBOARD) {
    USHORT k = r.data.keyboard.VKey; bool writes = k == VK_BACK || k == VK_RETURN || (k >= VK_SPACE && k <= VK_DOWN) || k == VK_DELETE || (k >= '0' && k <= 'Z') || (k >= VK_NUMPAD0 && k <= VK_DIVIDE) || (k >= VK_OEM_1 && k <= VK_PACKET); auto down = [](int v) { return GetAsyncKeyState(v) < 0; };
    if (writes && !(r.data.keyboard.Flags & RI_KEY_BREAK) && (down(VK_RMENU) || !(down(VK_CONTROL) || down(VK_MENU) || down(VK_LWIN) || down(VK_RWIN)))) Typed();       // shortcuts aren't typing; the right Alt key writes signs such as the euro
  } else if (r.header.dwType == RIM_TYPEMOUSE) {
    auto& m = r.data.mouse; USHORT f = m.usButtonFlags; bool other = GetSystemMetrics(SM_SWAPBUTTON) != 0; int b = f & RI_MOUSE_LEFT_BUTTON_DOWN ? (other ? 3 : 1) : f & RI_MOUSE_RIGHT_BUTTON_DOWN ? (other ? 1 : 3) : f & RI_MOUSE_MIDDLE_BUTTON_DOWN ? 2 : 0;       // the wheel doesn't bring it back: reading goes on
    Moused(m.usFlags & MOUSE_MOVE_ABSOLUTE ? (f ? 0 : kBump) : abs(m.lLastX) + abs(m.lLastY), b);
  }
}
LONG WINAPI BeforeCrash(EXCEPTION_POINTERS*) { if (g_pointer.hidden && g_showPointer) g_showPointer(TRUE); return EXCEPTION_CONTINUE_SEARCH; }
void CALLBACK OnDesktopSwitch(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) { ShowPointer(true); g_pointer.moved = GetTickCount64(); }
