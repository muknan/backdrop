// Backdrop: the small part that always runs. It holds no video code at all: it knows when the desktop can be seen, starts
// and ends players, and keeps a still picture on the desktop while no player runs. Woken only by Windows, never polling.
//
//   Backdrop.exe [play <video> | choose | pause | resume | toggle | off | on | set <name> <value> | exit]
//
// A second start passes its words to the one already running; without words it opens the menu where the pointer is.
#include "common.h"
#include <shellapi.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <wtsapi32.h>
#include <map>
#include <memory>
#include "resource.h"

namespace {

/* ---------- settings from the environment, used only by the tests ---------- */
std::wstring Env(const wchar_t* n, const wchar_t* d) { wchar_t b[512]; DWORD k = GetEnvironmentVariable(n, b, 512); return k && k < 512 ? b : d; }
const std::wstring kClass = Env(L"BACKDROP_NAME", L"BackdropController"), kDesk = Env(L"BACKDROP_TEST_DESKTOP", L"");
const UINT kPark = (UINT)_wtoi(Env(L"BACKDROP_PARK_MS", L"60000").c_str());        // covered this long: the video process ends
constexpr UINT kSettle = 120, kGiveUp = 10000;
constexpr UINT WM_TRAY = WM_APP + 1, WM_LOOK = WM_APP + 2, WM_ASK = WM_APP + 3;    // WM_ASK: how things stand, for the tests and the window
enum Timer : UINT_PTR { T_LOOK = 1, T_PARK, T_FADE, T_DESK, T_SLOW, T_RETRY, T_SURE };

HWND g_me; HINSTANCE g_inst; HANDLE g_job; UINT g_shellHook, g_taskbarCreated; NOTIFYICONDATA g_tray{};
std::wstring g_dir, g_file; std::map<std::string, std::string> g_set;             // the wallpaper and its settings
bool g_on = true, g_userPaused = false, g_locked = false, g_dark = false, g_saver = false, g_away = false, g_asleep = false, g_restarting = false;
std::wstring g_trouble; int g_crashes = 0; ULONGLONG g_firstCrash = 0;

void Log(const wchar_t* f, ...) {                                                  // kept small: one file, started again at 256 KB
  wchar_t b[1024]; va_list a; va_start(a, f); _vsnwprintf_s(b, _TRUNCATE, f, a); va_end(a);
  SYSTEMTIME t; GetLocalTime(&t); char line[1400]; int n = sprintf_s(line, "%04d-%02d-%02d %02d:%02d:%02d.%03d %s\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, Narrow(b).c_str());
  HANDLE h = CreateFile((g_dir + L"\\log.txt").c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return;
  LARGE_INTEGER s; GetFileSizeEx(h, &s); if (s.QuadPart > 256 * 1024) { SetFilePointer(h, 0, nullptr, FILE_BEGIN); SetEndOfFile(h); } else SetFilePointer(h, 0, nullptr, FILE_END);
  DWORD w; WriteFile(h, line, (DWORD)n, &w, nullptr); CloseHandle(h);
}
void Save() {
  std::string s = "file\t" + Narrow(g_file) + "\non\t" + (g_on ? "1" : "0") + "\n"; for (auto& [k, v] : g_set) s += k + "\t" + v + "\n";
  std::wstring to = g_dir + L"\\state.txt", tmp = to + L".new"; HANDLE h = CreateFile(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return;
  DWORD w; BOOL ok = WriteFile(h, s.data(), (DWORD)s.size(), &w, nullptr); CloseHandle(h); if (ok) MoveFileEx(tmp.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING);
}
void Load() {
  HANDLE h = CreateFile((g_dir + L"\\state.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return;
  std::string s(16384, 0); DWORD n = 0; if (!ReadFile(h, s.data(), 16384, &n, nullptr)) n = 0; s.resize(n); CloseHandle(h);
  for (size_t i = 0; i < s.size();) { size_t e = s.find('\n', i); if (e == std::string::npos) e = s.size(); std::string l = s.substr(i, e - i); i = e + 1; size_t t = l.find('\t'); if (t == std::string::npos) continue;
    std::string k = l.substr(0, t), v = l.substr(t + 1); if (k == "file") g_file = Widen(v); else if (k == "on") g_on = v != "0"; else g_set[k] = v; }
}

/* ---------- the videos Wallpaper Engine has already downloaded: only read, only when the menu opens ---------- */
struct Paper { std::wstring title, file; };
std::string ReadAll(const std::wstring& f, DWORD most) {
  std::string s; HANDLE h = CreateFile(f.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return s;
  LARGE_INTEGER z{}; GetFileSizeEx(h, &z); s.resize((size_t)std::min<LONGLONG>(z.QuadPart, most)); DWORD n = 0; if (!ReadFile(h, s.data(), (DWORD)s.size(), &n, nullptr)) n = 0; s.resize(n); CloseHandle(h); return s;
}
std::string Text(const std::string& s, size_t& i) {                                 // a quoted text; i starts on its first quote and ends after its last
  std::string o; for (i++; i < s.size() && s[i] != '"'; i++) { if (s[i] != '\\' || i + 1 >= s.size()) { o += s[i]; continue; }
    char c = s[++i]; if (c != 'u') { o += c == 'n' || c == 't' || c == 'r' ? ' ' : c; continue; }
    std::wstring w; for (i--; i + 5 < s.size() && s[i] == '\\' && s[i + 1] == 'u'; i += 6) w += (wchar_t)strtoul(s.substr(i + 2, 4).c_str(), nullptr, 16); i--; o += Narrow(w); }
  i++; return o;
}
std::map<std::string, std::string> Top(const std::string& s) {                      // the outermost names of a JSON file that hold a text
  std::map<std::string, std::string> r; int depth = 0; std::string key; bool value = false;
  for (size_t i = 0; i < s.size();) { char c = s[i]; if (c == '"') { std::string t = Text(s, i); if (depth == 1) { if (value) r[key] = t; else key = t; } continue; }
    if (c == '{' || c == '[') depth++; else if (c == '}' || c == ']') depth--; if (depth == 1) { if (c == ':') value = true; else if (c == ',') value = false; } i++; }
  return r;
}
std::vector<Paper> Library() {
  std::vector<Paper> all; if (!kDesk.empty()) return all; wchar_t steam[MAX_PATH]{}; DWORD n = sizeof steam; if (RegGetValue(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, steam, &n)) return all;
  std::string v = ReadAll(std::wstring(steam) + L"\\steamapps\\libraryfolders.vdf", 1 << 20); std::vector<std::wstring> roots; for (size_t i = 0; (i = v.find("\"path\"", i)) != std::string::npos;) { i = v.find('"', i + 6); if (i == std::string::npos) break; roots.push_back(Widen(Text(v, i))); }
  if (roots.empty()) roots.push_back(steam);
  for (auto& r : roots) for (const wchar_t* part : {L"\\steamapps\\workshop\\content\\431960\\", L"\\steamapps\\common\\wallpaper_engine\\projects\\myprojects\\"}) {
    WIN32_FIND_DATA d; HANDLE h = FindFirstFile((r + part + L"*").c_str(), &d); if (h == INVALID_HANDLE_VALUE) continue;
    do { if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || d.cFileName[0] == L'.') continue; std::wstring at = r + part + d.cFileName + L"\\"; auto j = Top(ReadAll(at + L"project.json", 1 << 20)); if (_stricmp(j["type"].c_str(), "video") || j["file"].empty()) continue;
      std::wstring f = at + Widen(j["file"]); std::replace(f.begin(), f.end(), L'/', L'\\'); all.push_back({j["title"].empty() ? Widen(j["file"]) : Widen(j["title"]), f}); } while (FindNextFile(h, &d)); FindClose(h);
  }
  std::sort(all.begin(), all.end(), [](auto& a, auto& b) { return CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS, a.title.c_str(), -1, b.title.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN; }); return all;
}

/* ---------- where wallpapers go: a layer Windows keeps between the desktop picture and the icons ---------- */
HWND Desk() {
  if (!kDesk.empty()) return FindWindow(kDesk.c_str(), nullptr);
  HWND pm = FindWindow(L"Progman", nullptr), w = pm ? FindWindowEx(pm, nullptr, L"WorkerW", nullptr) : nullptr; if (!pm) return nullptr;
  if (!w) { DWORD_PTR r; SendMessageTimeout(pm, 0x052C, 0xD, 1, SMTO_ABORTIFHUNG, 1000, &r); w = FindWindowEx(pm, nullptr, L"WorkerW", nullptr); }
  if (!w) EnumWindows([](HWND h, LPARAM l) -> BOOL { if (FindWindowEx(h, nullptr, L"SHELLDLL_DefView", nullptr)) if (HWND n = FindWindowEx(nullptr, h, L"WorkerW", nullptr)) { *(HWND*)l = n; return FALSE; } return TRUE; }, (LPARAM)&w);       // older Windows 11
  return w;
}
bool IsDesk(HWND h) { wchar_t c[64]; GetClassName(h, c, 64); if (!kDesk.empty()) return kDesk == c; return !wcscmp(c, L"Progman") || (!wcscmp(c, L"WorkerW") && FindWindowEx(h, nullptr, L"SHELLDLL_DefView", nullptr)); }

/* ---------- one player process ---------- */
struct Player {
  WORD id = 0; HANDLE proc = nullptr, pipe = nullptr; HWND wnd = nullptr; bool shown = false, quitting = false, paused = false; ULONGLONG since = GetTickCount64(); std::wstring file;
  ~Player() { if (pipe) CloseHandle(pipe); if (proc) { if (WaitForSingleObject(proc, 0) == WAIT_TIMEOUT) TerminateProcess(proc, 1); CloseHandle(proc); } }
  void Say(const std::string& k, const std::string& v = "") { std::string l = k + "\t" + v + "\n"; DWORD n; if (pipe) WriteFile(pipe, l.data(), (DWORD)l.size(), &n, nullptr); }
  void Quit() { if (quitting) return; quitting = true; since = GetTickCount64(); Say("quit"); SetTimer(g_me, T_SLOW, 2500, nullptr); }
};
struct Screen {
  std::wstring name; RECT rc{}; HWND still = nullptr; HANDLE stillMem = nullptr; std::unique_ptr<Player> now, next; std::vector<std::unique_ptr<Player>> leaving; std::wstring atFile; long long at = 0; bool covered = false; ULONGLONG fadeDone = 0;
};
std::vector<std::unique_ptr<Screen>> g_screens; WORD g_ids = 0;

std::unique_ptr<Player> Start(Screen& s) {
  bool resume = s.atFile == g_file;                                                // the still on the desktop is this video's: carry on from there
  HWND desk = Desk(); if (!desk) { Log(L"no desktop layer"); return nullptr; }
  wchar_t exe[MAX_PATH * 2]; GetModuleFileName(nullptr, exe, _countof(exe)); std::wstring path = exe; path = path.substr(0, path.rfind(L'\\') + 1) + L"Backdrop Player.exe";
  POINT o{s.rc.left, s.rc.top}; ScreenToClient(desk, &o);
  auto p = std::make_unique<Player>(); p->id = ++g_ids; p->file = g_file;
  wchar_t args[1200]; swprintf_s(args, L"\"%s\" %llu %ld,%ld,%ld,%ld %llu %u", path.c_str(), (UINT64)desk, o.x, o.y, s.rc.right - s.rc.left, s.rc.bottom - s.rc.top, (UINT64)g_me, p->id);
  SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; HANDLE rd; if (!CreatePipe(&rd, &p->pipe, &sa, 16384)) return nullptr; SetHandleInformation(p->pipe, HANDLE_FLAG_INHERIT, 0);
  DWORD never = PIPE_NOWAIT; SetNamedPipeHandleState(p->pipe, &never, nullptr, nullptr);          // a stuck player must never hold this process up
  // hand over that one handle and nothing else
  SIZE_T n = 0; InitializeProcThreadAttributeList(nullptr, 1, 0, &n); std::vector<BYTE> mem(n); auto list = (LPPROC_THREAD_ATTRIBUTE_LIST)mem.data(); InitializeProcThreadAttributeList(list, 1, 0, &n); UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &rd, sizeof rd, nullptr, nullptr);
  STARTUPINFOEX si{}; si.StartupInfo.cb = sizeof si; si.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_FORCEOFFFEEDBACK; si.StartupInfo.hStdInput = rd; si.lpAttributeList = list; PROCESS_INFORMATION pi{};
  BOOL ok = CreateProcess(path.c_str(), args, nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED, nullptr, nullptr, &si.StartupInfo, &pi); DWORD err = GetLastError(); DeleteProcThreadAttributeList(list); CloseHandle(rd);
  if (!ok) { Log(L"the player could not start (%lu)", err); return nullptr; }
  AssignProcessToJobObject(g_job, pi.hProcess); ResumeThread(pi.hThread); CloseHandle(pi.hThread); p->proc = pi.hProcess;
  p->Say("open", Narrow(g_file)); for (auto& [k, v] : g_set) if (k != "enter") p->Say(k, v);
  if (resume) p->Say("at", std::to_string(s.at)); p->Say("enter", resume && s.still ? "fade 200" : g_set.count("enter") ? g_set["enter"] : "fade 350"); p->Say("go");
  SetTimer(g_me, T_SLOW, 1000, nullptr); return p;
}

/* ---------- the still picture: Windows keeps it, this process doesn't ---------- */
void DropStill(Screen& s) { if (s.still) { DestroyWindow(s.still); s.still = nullptr; } }
void ShowStill(Screen& s, HWND above) {
  int w = s.rc.right - s.rc.left, h = s.rc.bottom - s.rc.top; HWND desk = Desk(); if (!desk || !s.stillMem) return; DropStill(s);
  POINT at{s.rc.left, s.rc.top}; ScreenToClient(desk, &at);
  s.still = CreateWindowEx(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY, L"BackdropStill", L"", WS_CHILD | WS_DISABLED, at.x, at.y, w, h, desk, nullptr, g_inst, nullptr); if (!s.still) return;
  BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB}; void* bits; HDC dc = CreateCompatibleDC(nullptr);
  if (HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, s.stillMem, 0)) {
    HGDIOBJ old = SelectObject(dc, bmp); SIZE sz{w, h}; POINT zero{}; BLENDFUNCTION b{AC_SRC_OVER, 0, 255, 0};
    if (!UpdateLayeredWindow(s.still, nullptr, &at, &sz, dc, &zero, 0, &b, ULW_OPAQUE)) Log(L"still picture failed (%lu)", GetLastError());
    SelectObject(dc, old); DeleteObject(bmp);
  }
  DeleteDC(dc); SetWindowPos(s.still, above ? above : HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
void Park(Screen& s) {                                                             // ask the player for its picture; it ends once that is safely shown
  if (!s.now || !s.now->shown || s.now->quitting || s.stillMem) return;
  SECURITY_ATTRIBUTES sa{sizeof sa}; DWORD size = (DWORD)((s.rc.right - s.rc.left) * (s.rc.bottom - s.rc.top) * 4); s.stillMem = CreateFileMapping(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, size, nullptr); HANDLE theirs = nullptr;
  if (s.stillMem && DuplicateHandle(GetCurrentProcess(), s.stillMem, s.now->proc, &theirs, 0, FALSE, DUPLICATE_SAME_ACCESS)) s.now->Say("still", std::to_string((UINT64)theirs));
}

/* ---------- can the desktop be seen? ---------- */
struct Seen { HRGN left; RECT area; };
bool Covers(HWND h, RECT& r) {
  if (!IsWindowVisible(h) || IsIconic(h)) return false; DWORD cloaked = 0; if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked) return false;
  LONG_PTR ex = GetWindowLongPtr(h, GWL_EXSTYLE); if (ex & WS_EX_TRANSPARENT) return false;
  if (ex & WS_EX_LAYERED) { BYTE a = 255; DWORD f = 0; COLORREF c; if (!GetLayeredWindowAttributes(h, &c, &a, &f) || (f & LWA_COLORKEY) || ((f & LWA_ALPHA) && a < 250)) return false; }
  if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)) && !GetWindowRect(h, &r)) return false;
  RECT b; int kind = GetWindowRgnBox(h, &b); if (kind == COMPLEXREGION || kind == NULLREGION) return false;
  return r.right > r.left && r.bottom > r.top;
}
bool Covered(const RECT& area) {
  static const bool seen = !Env(L"BACKDROP_TEST_SEEN", L"").empty(); if (seen) return false;
  HRGN left = CreateRectRgnIndirect(&area);
  EnumWindows([](HWND h, LPARAM l) -> BOOL { if (IsDesk(h)) return FALSE; RECT r; if (Covers(h, r)) { HRGN g = CreateRectRgnIndirect(&r); int k = CombineRgn((HRGN)l, (HRGN)l, g, RGN_DIFF); DeleteObject(g); if (k == NULLREGION) return FALSE; } return TRUE; }, (LPARAM)left);        // front to back, stopping at the desktop itself
  BYTE buf[sizeof(RGNDATAHEADER) + 256 * sizeof(RECT)]; DWORD n = GetRegionData(left, sizeof buf, (RGNDATA*)buf); DeleteObject(left); if (!n) return false;       // so many pieces that something shows
  auto d = (RGNDATA*)buf; auto r = (RECT*)d->Buffer; long long sum = 0, all = (long long)(area.right - area.left) * (area.bottom - area.top);
  for (DWORD i = 0; i < d->rdh.nCount; i++) { long w = r[i].right - r[i].left, h = r[i].bottom - r[i].top; if (w >= 16 && h >= 16) sum += (long long)w * h; }              // thin gaps between snapped windows don't count
  return sum * 250 < all;                                                          // under 0.4% of the screen
}

/* ---------- what should be happening, and making it so ---------- */
bool Quiet() { return g_locked || g_dark || g_away || g_asleep; }                  // nobody can see any screen
bool Wanted(const Screen& s) { return g_on && !g_file.empty() && g_trouble.empty() && !g_userPaused && !g_saver && !s.covered && !Quiet(); }
void Tray();
void Settle() {
  bool park = false;
  for (auto& p : g_screens) { Screen& s = *p;
    if (!g_on || g_file.empty()) { for (auto* q : {&s.now, &s.next}) if (*q) { (*q)->Quit(); s.leaving.push_back(std::move(*q)); } DropStill(s); s.atFile.clear(); if (s.stillMem) { CloseHandle(s.stillMem); s.stillMem = nullptr; } continue; }
    bool want = Wanted(s), other = s.now && s.now->file != g_file;
    if (want) {
      if (s.next && s.next->file != g_file && !s.next->shown) { s.next->Quit(); s.leaving.push_back(std::move(s.next)); }   // another one was chosen meanwhile: the last one wins, after any fade already running
      if (!s.next && (!s.now || s.now->quitting || other)) { s.next = Start(s); if (!s.next && !Desk()) SetTimer(g_me, T_DESK, 500, nullptr); }
      if (s.now && !s.now->quitting && s.now->paused) { s.now->Say("play"); s.now->paused = false; }
    } else {
      if (s.now && !s.now->quitting) { if (!s.now->paused) { s.now->Say("pause"); s.now->paused = true; } if (Quiet()) Park(s); else park = true; }
      if (s.next && Quiet() && !s.next->shown) { s.next->Quit(); s.leaving.push_back(std::move(s.next)); }
    }
  }
  if (park) SetTimer(g_me, T_PARK, kPark, nullptr); else KillTimer(g_me, T_PARK);
  if (g_on && !g_file.empty() && !Quiet()) SetCoalescableTimer(g_me, T_SURE, 5000, nullptr, 2500); else KillTimer(g_me, T_SURE);      // should Windows ever miss telling us something, it is put right within seconds
  Tray();
}
HWINEVENTHOOK g_moves; DWORD g_movesThread;
void CALLBACK OnEvent(HWINEVENTHOOK, DWORD ev, HWND h, LONG obj, LONG child, DWORD, DWORD);
void Watch(HWND front) {                                                           // sizes and positions are watched for the front window only: every window's would mean thousands of wake-ups
  DWORD pid = 0, t = front ? GetWindowThreadProcessId(front, &pid) : 0; if (t == g_movesThread) return; if (g_moves) UnhookWinEvent(g_moves); g_movesThread = t;
  g_moves = t && pid != GetCurrentProcessId() ? SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, OnEvent, pid, t, WINEVENT_OUTOFCONTEXT) : nullptr;
}
bool g_looking = false; ULONGLONG g_looks = 0, g_events = 0;
void LookSoon() { g_events++; if (!g_looking) { g_looking = true; SetTimer(g_me, T_LOOK, kSettle, nullptr); } }
void CALLBACK OnEvent(HWINEVENTHOOK, DWORD ev, HWND h, LONG obj, LONG child, DWORD, DWORD) {
  if (obj != OBJID_WINDOW || child != CHILDID_SELF) return;
  if (ev == EVENT_SYSTEM_FOREGROUND) Watch(h); else if (ev == EVENT_OBJECT_LOCATIONCHANGE && GetAncestor(h, GA_ROOT) != h) return;
  LookSoon();
}
void Look() {
  g_looking = false; g_looks++; KillTimer(g_me, T_LOOK); bool changed = false; Watch(GetForegroundWindow());
  std::vector<RECT> bars; RECT b; if (kDesk.empty()) { if (GetWindowRect(FindWindow(L"Shell_TrayWnd", nullptr), &b)) bars.push_back(b); for (HWND t = nullptr; (t = FindWindowEx(nullptr, t, L"Shell_SecondaryTrayWnd", nullptr)) != nullptr;) if (GetWindowRect(t, &b)) bars.push_back(b); }
  for (auto& p : g_screens) { RECT a = p->rc, i; for (auto& t : bars) if (IntersectRect(&i, &a, &t) && t.bottom - t.top < 200) SubtractRect(&a, &a, &t);        // the taskbar isn't desktop
    bool c = Covered(a); if (c != p->covered) { p->covered = c; changed = true; Log(L"desktop %s", c ? L"covered" : L"visible"); } }
  if (changed) Settle();
}

void Screens() {                                                                   // each screen is known by its own identity, so they can't swap places
  std::vector<std::unique_ptr<Screen>> old; old.swap(g_screens); struct Found { std::wstring n; RECT r; }; std::vector<Found> f;
  if (!kDesk.empty()) { if (HWND d = Desk()) { RECT r; GetClientRect(d, &r); MapWindowPoints(d, nullptr, (POINT*)&r, 2); if (Env(L"BACKDROP_TEST_SPLIT", L"").empty()) f.push_back({L"test", r}); else { long m = (r.left + r.right) / 2; f.push_back({L"left", {r.left, r.top, m, r.bottom}}); f.push_back({L"right", {m, r.top, r.right, r.bottom}}); } } }
  else EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM l) -> BOOL { MONITORINFOEX i{}; i.cbSize = sizeof i; GetMonitorInfo(m, &i); DISPLAY_DEVICE d{sizeof d}; std::wstring n = i.szDevice; if (EnumDisplayDevices(i.szDevice, 0, &d, EDD_GET_DEVICE_INTERFACE_NAME)) n = d.DeviceID; ((std::vector<Found>*)l)->push_back({n, i.rcMonitor}); return TRUE; }, (LPARAM)&f);
  for (auto& x : f) {
    auto it = std::find_if(old.begin(), old.end(), [&](auto& o) { return o && o->name == x.n; }); std::unique_ptr<Screen> s = it != old.end() ? std::move(*it) : std::make_unique<Screen>(); s->name = x.n;
    if (!EqualRect(&s->rc, &x.r)) { s->rc = x.r; for (auto* q : {&s->now, &s->next}) if (*q) { (*q)->Quit(); s->leaving.push_back(std::move(*q)); } DropStill(*s); }
    g_screens.push_back(std::move(s));
  }
  for (auto& o : old) if (o) DropStill(*o);
}

std::wstring NameOf(const std::wstring& file);
void Say(const std::wstring& title, const std::wstring& text) { if (!g_tray.cbSize) return; auto n = g_tray; n.uFlags = NIF_INFO; n.dwInfoFlags = NIIF_NONE | NIIF_RESPECT_QUIET_TIME; wcsncpy_s(n.szInfoTitle, title.c_str(), _TRUNCATE); wcsncpy_s(n.szInfo, text.c_str(), _TRUNCATE); Shell_NotifyIcon(NIM_MODIFY, &n); }
void Fail(Screen& s, const std::wstring& why) {                                    // the one that was playing stays; nothing is tried over and over
  Log(L"can't play: %s", why.c_str()); bool kept = s.now && !s.now->quitting; if (g_trouble.empty()) Say(L"Can't play " + NameOf(g_file), L"Windows can't open this video." + std::wstring(kept ? L" Your last wallpaper is still on." : L"")); if (s.next) { s.next->Quit(); s.leaving.push_back(std::move(s.next)); }
  if (kept) { g_file = s.now->file; Save(); } else g_trouble = why; Tray();
}
void OnPlayer(WPARAM w, LPARAM v) {
  WORD ev = LOWORD(w), id = HIWORD(w);
  for (auto& p : g_screens) { Screen& s = *p; Player* q = s.now && s.now->id == id ? s.now.get() : s.next && s.next->id == id ? s.next.get() : nullptr; if (!q || q->quitting) continue;
    if (ev == PE_WINDOW) q->wnd = (HWND)v;
    else if (ev == PE_FAILED) { wchar_t b[80]; swprintf_s(b, L"this video can't be played (%08X)", (unsigned)v); if (q == s.now.get()) { s.now->quitting = true; s.leaving.push_back(std::move(s.now)); g_trouble = b; Log(L"stopped: %s", b); Tray(); } else Fail(s, b); }
    else if (ev == PE_SHOWN) { q->shown = true; s.fadeDone = GetTickCount64() + v + 120; SetTimer(g_me, T_FADE, (UINT)v + 130, nullptr); Log(L"playing %s after %llu ms", q->file.substr(q->file.rfind(L'\\') + 1).c_str(), GetTickCount64() - q->since); }
    else if (ev == PE_STILL && q == s.now.get()) {
      s.at = v; s.atFile = q->file; if (!Wanted(s) && g_on) { ShowStill(s, q->wnd); s.now->Quit(); s.leaving.push_back(std::move(s.now)); Log(L"video process ended, still picture at %lld ms", s.at); }
      if (s.stillMem) { CloseHandle(s.stillMem); s.stillMem = nullptr; }
    } }
}
void Faded() {                                                                     // the new picture is fully there: what was under it can go
  KillTimer(g_me, T_FADE); ULONGLONG t = GetTickCount64();
  for (auto& p : g_screens) { Screen& s = *p; if (!s.next || !s.next->shown) continue; if (t < s.fadeDone) { SetTimer(g_me, T_FADE, (UINT)(s.fadeDone - t) + 10, nullptr); continue; }
    if (s.now) { s.now->Quit(); s.leaving.push_back(std::move(s.now)); } s.now = std::move(s.next); DropStill(s); }
  Settle();
}
void Gone() {                                                                      // some player process has ended
  bool again = false; MSG m; while (PeekMessage(&m, g_me, WM_BD_PLAYER, WM_BD_PLAYER, PM_REMOVE)) OnPlayer(m.wParam, m.lParam);             // its last words first
  for (auto& p : g_screens) { Screen& s = *p;
    std::erase_if(s.leaving, [](auto& q) { return WaitForSingleObject(q->proc, 0) == WAIT_OBJECT_0; });
    for (auto* q : {&s.now, &s.next}) if (*q && WaitForSingleObject((*q)->proc, 0) == WAIT_OBJECT_0) {
      DWORD code = 0; GetExitCodeProcess((*q)->proc, &code); bool quitting = (*q)->quitting; q->reset(); if (s.stillMem) { CloseHandle(s.stillMem); s.stillMem = nullptr; } if (quitting || code == PX_BAD_FILE) continue;
      if (code == PX_NO_WINDOW) { Log(L"the desktop layer went away"); DropStill(s); again = true; continue; }
      ULONGLONG t = GetTickCount64(); if (t - g_firstCrash > 60000) { g_firstCrash = t; g_crashes = 0; } g_crashes++; Log(L"the player ended by itself (%lu), time %d", code, g_crashes);
      if (g_crashes > 3) { g_trouble = L"the player keeps stopping"; Log(L"gave up"); Tray(); } else again = true;
    } }
  if (again) SetTimer(g_me, T_RETRY, 150 * std::max(1, g_crashes), nullptr);
  bool idle = std::all_of(g_screens.begin(), g_screens.end(), [](auto& s) { return !s->now && !s->next && s->leaving.empty(); }); if (idle) SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);        // nothing to do for a while: Windows can have the memory
}
void Slow() {                                                                      // a player that doesn't answer is ended by force
  Gone(); bool more = false; ULONGLONG t = GetTickCount64();
  for (auto& p : g_screens) { Screen& s = *p; for (auto& q : s.leaving) { if (t - q->since > 2000) TerminateProcess(q->proc, 1); more = true; }
    if (s.next && !s.next->shown) { if (t - s.next->since > kGiveUp) Fail(s, L"it took too long to start"); else more = true; } }
  if (!more) KillTimer(g_me, T_SLOW);
}

/* ---------- tray ---------- */
std::wstring NameOf(const std::wstring& f) { for (auto& w : Library()) if (!_wcsicmp(w.file.c_str(), f.c_str())) return w.title; size_t a = f.rfind(L'\\') + 1; return f.substr(a, f.rfind(L'.') - a); }
std::wstring Title() { static std::wstring of, name; if (g_file.empty()) return L"No wallpaper chosen"; if (of != g_file) { of = g_file; name = NameOf(g_file); } return name; }
void Tray() {
  if (!g_tray.cbSize) return; std::wstring t = !g_on ? L"Backdrop is off" : !g_trouble.empty() ? L"Backdrop: " + g_trouble : Title() + (g_userPaused ? L"\nPaused" : g_saver ? L"\nPaused in battery saver" : L"");
  if (t.size() > 120) t = t.substr(0, 119) + L"…"; if (t == g_tray.szTip) return; wcscpy_s(g_tray.szTip, t.c_str()); g_tray.uFlags = NIF_TIP | NIF_SHOWTIP; Shell_NotifyIcon(NIM_MODIFY, &g_tray);
}
void AddTray() {
  if (!kDesk.empty()) return; g_tray = {sizeof g_tray}; g_tray.hWnd = g_me; g_tray.uID = 1; g_tray.uFlags = NIF_ICON | NIF_MESSAGE; g_tray.uCallbackMessage = WM_TRAY;
  LoadIconMetric(g_inst, MAKEINTRESOURCE(IDI_BACKDROP), LIM_SMALL, &g_tray.hIcon); Shell_NotifyIcon(NIM_ADD, &g_tray); g_tray.uVersion = NOTIFYICON_VERSION_4; Shell_NotifyIcon(NIM_SETVERSION, &g_tray); Tray();
}
void Play(const std::wstring& f) { g_file = f; g_on = true; g_userPaused = false; g_trouble.clear(); g_crashes = 0; Save(); Settle(); }
void Toggle() { if (!g_on || !g_trouble.empty()) { g_on = true; g_userPaused = false; g_trouble.clear(); g_crashes = 0; Save(); } else g_userPaused = !g_userPaused; Settle(); }
void Turn(bool on) { g_on = on; if (on) { g_userPaused = false; g_trouble.clear(); } Save(); Settle(); }
void Launch(const wchar_t* word) {                                                 // the file window runs in a process of its own: it would leave 20 MB behind in this one
  wchar_t exe[MAX_PATH * 2]; GetModuleFileName(nullptr, exe, _countof(exe)); ShellExecute(nullptr, nullptr, exe, word, nullptr, SW_SHOWNORMAL);
}
std::wstring Choose() {
  HANDLE one = CreateMutex(nullptr, TRUE, (L"Local\\" + kClass + L"Choose").c_str()); if (GetLastError() == ERROR_ALREADY_EXISTS) { if (HWND h = FindWindow(L"#32770", L"Choose a video")) SetForegroundWindow(h); return L""; }
  wchar_t f[1024]{}; OPENFILENAME o{sizeof o}; o.lpstrFilter = L"Videos\0*.mp4;*.webm;*.mkv;*.mov;*.m4v;*.wmv;*.avi\0"; o.lpstrFile = f; o.nMaxFile = _countof(f); o.lpstrTitle = L"Choose a video"; PWSTR videos = nullptr; if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &videos))) o.lpstrInitialDir = videos; o.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
  std::wstring r = GetOpenFileName(&o) ? f : L""; CoTaskMemFree(videos); CloseHandle(one); return r;
}
bool OtherEngine() { HWND d = Desk(); for (HWND h = d ? GetWindow(d, GW_CHILD) : nullptr; h; h = GetWindow(h, GW_HWNDNEXT)) { wchar_t c[64]; if (GetClassName(h, c, 64) && !wcsncmp(c, L"WPE", 3)) return true; } return false; }        // its window has another name for each kind of wallpaper
void Menu(POINT at) {
  HMENU m = CreatePopupMenu(); auto item = [&](UINT id, const std::wstring& t, bool dead = false) { std::wstring s; for (wchar_t c : t) { s += c; if (c == L'&') s += c; } AppendMenu(m, dead ? MF_GRAYED : 0, id, s.c_str()); };
  item(1, Title().substr(0, 60), true); if (!g_trouble.empty()) item(1, g_trouble, true); if (OtherEngine()) item(1, L"Wallpaper Engine is running too", true); AppendMenu(m, MF_SEPARATOR, 0, nullptr);
  if (g_on && !g_file.empty()) item(2, g_userPaused || !g_trouble.empty() ? L"Play" : L"Pause");
  auto all = Library(); if (!all.empty()) { HMENU main = m, list = m = CreatePopupMenu(); for (UINT i = 0; i < all.size() && i < 500; i++) { item(100 + i, all[i].title.size() > 60 ? all[i].title.substr(0, 59) + L"…" : all[i].title); if (!_wcsicmp(all[i].file.c_str(), g_file.c_str())) CheckMenuRadioItem(list, 100 + i, 100 + i, 100 + i, MF_BYCOMMAND); } m = main; AppendMenu(m, MF_POPUP, (UINT_PTR)list, L"Wallpapers"); }
  item(3, L"Choose a video…"); if (!g_file.empty()) item(4, g_on ? L"Turn off" : L"Turn on"); AppendMenu(m, MF_SEPARATOR, 0, nullptr); item(5, L"Exit");
  SetForegroundWindow(g_me); UINT c = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, at.x, at.y, g_me, nullptr); PostMessage(g_me, WM_NULL, 0, 0); DestroyMenu(m);
  if (c >= 100) Play(all[c - 100].file); else if (c == 2) Toggle(); else if (c == 3) Launch(L"choose"); else if (c == 4) Turn(!g_on); else if (c == 5) DestroyWindow(g_me);
}
void Order(const std::wstring& line) {                                             // "play C:\...", "set look warm"
  size_t a = line.find(L' '); std::wstring w = line.substr(0, a), r = a == std::wstring::npos ? L"" : line.substr(a + 1); Log(L"asked: %s", w.c_str());
  if (w == L"menu") PostMessage(g_me, WM_LOOK, 0, 0); else if (w == L"play" && !r.empty()) Play(r); else if (w == L"pause") { g_userPaused = true; Settle(); } else if (w == L"resume") { g_userPaused = false; Settle(); } else if (w == L"toggle") Toggle();
  else if (w == L"off") Turn(false); else if (w == L"on") Turn(true); else if (w == L"exit") DestroyWindow(g_me);
  else if (w == L"set") { size_t b = r.find(L' '); std::string k = Narrow(r.substr(0, b)), v = b == std::wstring::npos ? "" : Narrow(r.substr(b + 1)); static const char* known[] = {"fit", "zoom", "x", "y", "flip", "look", "speed", "vol", "enter"};
    if (std::find(std::begin(known), std::end(known), k) == std::end(known)) return; g_set[k] = v; Save(); if (k != "enter") for (auto& s : g_screens) for (auto* q : {&s->now, &s->next}) if (*q) (*q)->Say(k, v); }
}

LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == g_shellHook && g_shellHook) { UINT c = (UINT)w & 0x7fff; if (c == HSHELL_WINDOWCREATED || c == HSHELL_WINDOWDESTROYED || c == HSHELL_WINDOWACTIVATED || c == HSHELL_GETMINRECT || c == 16) LookSoon(); return 0; }
  if (m == g_taskbarCreated && g_taskbarCreated) { Log(L"Explorer restarted"); AddTray(); for (auto& s : g_screens) s->still = nullptr; SetTimer(h, T_DESK, 200, nullptr); return 0; }
  switch (m) {
    case WM_BD_PLAYER: OnPlayer(w, l); return 0;
    case WM_LOOK: { POINT p; GetCursorPos(&p); Menu(p); return 0; }
    case WM_TIMER:
      switch (w) { case T_LOOK: Look(); break; case T_PARK: KillTimer(h, T_PARK); for (auto& s : g_screens) if (!Wanted(*s)) Park(*s); break; case T_FADE: Faded(); break; case T_SLOW: Slow(); break; case T_SURE: Look(); break;
        case T_RETRY: KillTimer(h, T_RETRY); if (!Desk()) SetTimer(h, T_DESK, 500, nullptr); else Settle(); break;
        case T_DESK: if (Desk()) { KillTimer(h, T_DESK); Screens(); Look(); Settle(); } break; } return 0;
    case WM_COPYDATA: { auto c = (COPYDATASTRUCT*)l; if (c->dwData != 0x4244 || !c->cbData || c->cbData > 8192 || c->cbData % 2) return FALSE; std::wstring s((wchar_t*)c->lpData, c->cbData / 2); while (!s.empty() && !s.back()) s.pop_back(); Order(s); return TRUE; }
    case WM_TRAY: if (LOWORD(l) == WM_CONTEXTMENU || LOWORD(l) == NIN_SELECT || LOWORD(l) == NIN_KEYSELECT) Menu({(short)LOWORD(w), (short)HIWORD(w)}); return 0;
    case WM_ASK: { if ((size_t)l >= g_screens.size()) return -1; Screen& s = *g_screens[l]; switch (w) { case 0: return s.now && !s.now->quitting ? s.now->paused ? 2 : 1 : 0; case 1: return s.covered; case 2: return s.now ? GetProcessId(s.now->proc) : 0; case 3: return s.still != nullptr; case 4: return (LRESULT)s.at; case 5: return s.next != nullptr; case 6: return (LRESULT)s.leaving.size(); case 7: return !g_trouble.empty(); case 8: return (LRESULT)g_events; case 9: return (LRESULT)g_looks; case 10: return s.next ? GetProcessId(s.next->proc) : 0; case 11: { DWORD n = 0; GetProcessHandleCount(GetCurrentProcess(), &n); return n + GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) + GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS); } } return 0; }
    case WM_WTSSESSION_CHANGE:
      if (w == WTS_SESSION_LOCK) g_locked = true; else if (w == WTS_SESSION_UNLOCK || w == WTS_SESSION_LOGON) g_locked = false; else if (w == WTS_REMOTE_CONNECT || w == WTS_CONSOLE_DISCONNECT) g_away = true; else if (w == WTS_CONSOLE_CONNECT || w == WTS_REMOTE_DISCONNECT) g_away = false; else return 0;
      Log(L"session change %u", (unsigned)w); Look(); Settle(); return 0;
    case WM_POWERBROADCAST:
      if (w == PBT_APMSUSPEND) { g_asleep = true; Settle(); } else if (w == PBT_APMRESUMEAUTOMATIC || w == PBT_APMRESUMESUSPEND) { g_asleep = false; Look(); Settle(); }
      else if (w == PBT_POWERSETTINGCHANGE) { auto p = (POWERBROADCAST_SETTING*)l; if (p->PowerSetting == GUID_CONSOLE_DISPLAY_STATE) { bool d = p->Data[0] == 0; if (d != g_dark) { g_dark = d; Log(L"screen %s", d ? L"off" : L"on"); Look(); Settle(); } } else if (p->PowerSetting == GUID_POWER_SAVING_STATUS) { bool d = p->Data[0] != 0; if (d != g_saver) { g_saver = d; Log(L"battery saver %s", d ? L"on" : L"off"); Settle(); } } }
      return TRUE;
    case WM_DISPLAYCHANGE: Log(L"screens changed"); SetTimer(h, T_DESK, 400, nullptr); return 0;
    case WM_ENDSESSION: if (w) Save(); return 0;
    case WM_DESTROY: if (g_tray.cbSize) Shell_NotifyIcon(NIM_DELETE, &g_tray); for (auto& s : g_screens) { for (auto* q : {&s->now, &s->next}) if (*q) (*q)->Quit(); DropStill(*s); } PostQuitMessage(0); return 0;
  }
  return DefWindowProc(h, m, w, l);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR words, int) {
  std::wstring line = words; while (!line.empty() && line.front() == L' ') line.erase(0, 1); std::erase(line, L'"');
  HANDLE one = CreateMutex(nullptr, TRUE, (L"Local\\" + kClass).c_str());
  if (GetLastError() == ERROR_ALREADY_EXISTS) {                                    // already running: pass the words on
    HWND h = nullptr; for (int i = 0; i < 40 && !(h = FindWindow(kClass.c_str(), nullptr)); i++) Sleep(50); if (!h) return 1; AllowSetForegroundWindow(ASFW_ANY);
    if (line == L"choose") { std::wstring f = Choose(); if (f.empty()) return 0; line = L"play " + f; } else if (line.empty()) line = L"menu";
    COPYDATASTRUCT c{0x4244, (DWORD)(line.size() + 1) * 2, line.data()}; DWORD_PTR r = 0; SendMessageTimeout(h, WM_COPYDATA, 0, (LPARAM)&c, SMTO_ABORTIFHUNG, 5000, &r); return r ? 0 : 1;
  }
  if (line == L"exit") return 0;
  g_inst = inst; BeGentle(); SetErrorMode(SEM_FAILCRITICALERRORS); g_dir = Env(L"BACKDROP_DATA", L""); if (g_dir.empty()) g_dir = Env(L"LOCALAPPDATA", L".") + L"\\Backdrop"; CreateDirectory(g_dir.c_str(), nullptr); Load();
  g_job = CreateJobObject(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION j{}; j.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE; SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &j, sizeof j);        // players can never outlive this process

  WNDCLASS wc{}; wc.lpfnWndProc = Proc; wc.hInstance = inst; wc.lpszClassName = kClass.c_str(); RegisterClass(&wc); wc.lpfnWndProc = DefWindowProc; wc.lpszClassName = L"BackdropStill"; RegisterClass(&wc);
  g_me = CreateWindowEx(WS_EX_TOOLWINDOW, kClass.c_str(), L"Backdrop", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr); if (!g_me) return 1;
  if (HMODULE ux = LoadLibraryEx(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) if (auto dark = (int(WINAPI*)(int))GetProcAddress(ux, MAKEINTRESOURCEA(135))) dark(1);        // the menu follows Windows' light or dark setting
  g_taskbarCreated = RegisterWindowMessage(L"TaskbarCreated"); g_shellHook = RegisterWindowMessage(L"SHELLHOOK"); RegisterShellHookWindow(g_me);
  for (DWORD e : {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED}) SetWinEventHook(e, e, nullptr, OnEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
  WTSRegisterSessionNotification(g_me, NOTIFY_FOR_THIS_SESSION); RegisterPowerSettingNotification(g_me, &GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE); RegisterPowerSettingNotification(g_me, &GUID_POWER_SAVING_STATUS, DEVICE_NOTIFY_WINDOW_HANDLE);
  g_away = GetSystemMetrics(SM_REMOTESESSION) != 0; Log(L"started"); AddTray(); Screens(); if (line.empty()) { Look(); Settle(); if (g_file.empty() && kDesk.empty()) PostMessage(g_me, WM_LOOK, 0, 0); } else { Look(); if (line == L"choose") Launch(L"choose"); else Order(line); }

  for (;;) {                                                                       // sleeps until Windows says something or a player ends
    std::vector<HANDLE> h; for (auto& s : g_screens) { for (auto* q : {&s->now, &s->next}) if (*q) h.push_back((*q)->proc); for (auto& q : s->leaving) h.push_back(q->proc); } if (h.size() > 60) h.resize(60);
    DWORD r = MsgWaitForMultipleObjectsEx((DWORD)h.size(), h.data(), INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE); if (r < WAIT_OBJECT_0 + h.size()) { Gone(); continue; }
    MSG m; while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) goto out; TranslateMessage(&m); DispatchMessage(&m); }
  }
out:
  { ULONGLONG t = GetTickCount64(); for (auto& s : g_screens) { for (auto* q : {&s->now, &s->next}) if (*q) s->leaving.push_back(std::move(*q)); for (auto& q : s->leaving) WaitForSingleObject(q->proc, (DWORD)std::max<LONGLONG>(0, 1500 - (LONGLONG)(GetTickCount64() - t))); } }
  Log(L"ended"); g_screens.clear(); CloseHandle(one); return 0;
}
