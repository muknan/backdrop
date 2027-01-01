// Tests the two real programs against a pretend desktop that sits off screen, so nothing shows on the PC being used.
//
//   enginetest.exe <video a> <video b> [names of tests, with commas] [lane]
//
// Any two short videos will do. Runs with different lane numbers can go side by side. Locking, sleeping, a second screen and an Explorer restart are imitated here; the real
// ones still need trying by hand.
#include "common.h"
#include <thread>
#include <shellapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <wtsapi32.h>
#include <wrl/client.h>
#include <functional>
#include <map>
#include <stdio.h>
using Microsoft::WRL::ComPtr;

namespace {
constexpr UINT WM_ASK = WM_APP + 3;
enum Q { STATE, COVERED, PID, STILL, AT, NEXT, LEAVING, TROUBLE, EVENTS, LOOKS, NEXT_PID, OBJECTS, LIGHT, COPYING };
enum { GONE, PLAYING, PAUSED };
std::wstring g_deskName, g_ctlName; const wchar_t *kDesk, *kName; int g_x = -6000;
std::wstring g_exe, g_data, g_a, g_b, g_bad; HWND g_desk; HANDLE g_job, g_ctl; int g_failed = 0, g_passed = 0; std::string g_now;

void Pump() { MSG m; while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessage(&m); }
void Rest(int ms) { ULONGLONG t = GetTickCount64() + ms; for (;;) { Pump(); LONGLONG l = (LONGLONG)(t - GetTickCount64()); if (l <= 0) return; MsgWaitForMultipleObjects(0, nullptr, FALSE, (DWORD)std::min<LONGLONG>(l, 10), QS_ALLINPUT); } }
int Until(const std::function<bool()>& yes, int most) { ULONGLONG t = GetTickCount64(); while (!yes()) { if (GetTickCount64() - t > (ULONGLONG)most) return -1; Rest(5); } return (int)(GetTickCount64() - t); }
void Check(bool ok, const char* what, double n = -1) { (ok ? g_passed : g_failed)++; if (n >= 0) printf("  %s %s (%.4g)\n", ok ? "ok  " : "FAIL", what, n); else printf("  %s %s\n", ok ? "ok  " : "FAIL", what); fflush(stdout); }
void Within(int ms, int most, const char* what) { static const int times = [] { wchar_t v[8]; return GetEnvironmentVariable(L"BACKDROP_TEST_SLOWER", v, 8) ? _wtoi(v) : 1; }(); Check(ms >= 0 && ms <= most * times, what, ms < 0 ? 99999 : ms); }          // times: for a run that is kept to the slow cores

HWND Ctl() { return FindWindow(kName, nullptr); }
LONGLONG Ask(Q q, int screen = 0) { DWORD_PTR r = 0; HWND h = Ctl(); if (!h || !SendMessageTimeout(h, WM_ASK, q, screen, SMTO_NORMAL, 2000, &r)) return -1; return (LONGLONG)r; }
HANDLE Launch(const std::wstring& exe, const std::wstring& args, HANDLE in = nullptr) {
  std::wstring c = L"\"" + exe + L"\" " + args; STARTUPINFO si{sizeof si}; PROCESS_INFORMATION pi{}; if (in) { si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = in; si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE); }
  if (!CreateProcess(exe.c_str(), c.data(), nullptr, nullptr, in != nullptr, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) return nullptr; AssignProcessToJobObject(g_job, pi.hProcess); ResumeThread(pi.hThread); CloseHandle(pi.hThread); return pi.hProcess;
}
void Tell(const std::wstring& words) { HANDLE p = Launch(g_exe + L"Backdrop.exe", words); if (p) { Until([&] { return WaitForSingleObject(p, 0) == WAIT_OBJECT_0; }, 5000); CloseHandle(p); } }
void Open(int w = 800, int h = 500) { g_desk = CreateWindowEx(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kDesk, L"", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, g_x, -6000, w, h, nullptr, nullptr, nullptr, nullptr); Pump(); }
HWND Cover(int x, int y, int w, int h, int alpha = 255) {                          // like any app's window (it gets a taskbar button), but it never takes the focus
  HWND c = CreateWindowEx(WS_EX_APPWINDOW | WS_EX_TOPMOST | (alpha < 255 ? WS_EX_LAYERED : 0), L"BackdropTestCover", L"Backdrop test", WS_POPUP | WS_MINIMIZEBOX, g_x + x, -6000 + y, w, h, nullptr, nullptr, nullptr, nullptr); if (alpha < 255) SetLayeredWindowAttributes(c, 0, (BYTE)alpha, LWA_ALPHA); ShowWindow(c, SW_SHOWNA); Pump(); return c;
}
int Players() { int n = 0; HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); PROCESSENTRY32 e{sizeof e}; DWORD me = g_ctl ? GetProcessId(g_ctl) : 0; for (BOOL b = Process32First(s, &e); b; b = Process32Next(s, &e)) if (e.th32ParentProcessID == me && !_wcsicmp(e.szExeFile, L"Backdrop Player.exe")) n++; CloseHandle(s); return n; }
double Cpu(DWORD pid) { HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); FILETIME a, b, k, u; double r = 0; if (p && GetProcessTimes(p, &a, &b, &k, &u)) r = ((((ULONGLONG)k.dwHighDateTime + u.dwHighDateTime) << 32) + k.dwLowDateTime + u.dwLowDateTime) / 1e4; if (p) CloseHandle(p); return r; }
double PrivateMb(HANDLE p) { PROCESS_MEMORY_COUNTERS_EX m{}; GetProcessMemoryInfo(p, (PROCESS_MEMORY_COUNTERS*)&m, sizeof m); return m.PrivateUsage / 1048576.; }

struct Pic { int w = 0, h = 0; std::vector<BYTE> p; };
Pic Shot() {
  RECT r; GetClientRect(g_desk, &r); Pic o; o.w = r.right; o.h = r.bottom; BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), o.w, -o.h, 1, 32, BI_RGB}; void* bits; HDC dc = CreateCompatibleDC(nullptr); HBITMAP b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); HGDIOBJ old = SelectObject(dc, b);
  PrintWindow(g_desk, dc, PW_CLIENTONLY | 2); GdiFlush(); o.p.assign((BYTE*)bits, (BYTE*)bits + (size_t)o.w * o.h * 4); SelectObject(dc, old); DeleteObject(b); DeleteDC(dc); return o;
}
double Bright(const Pic& a) { double s = 0; for (size_t i = 0; i < a.p.size(); i += 4) s += a.p[i] + a.p[i + 1] + a.p[i + 2]; return a.p.empty() ? 0 : s / (a.p.size() / 4 * 3); }
double Apart(const Pic& a, const Pic& b) { if (a.p.size() != b.p.size() || a.p.empty()) return 999; double s = 0; for (size_t i = 0; i < a.p.size(); i++) if (i % 4 != 3) s += abs(a.p[i] - b.p[i]); return s / (a.p.size() / 4 * 3); }

std::string FileText(const std::wstring& f) { std::string s; HANDLE h = CreateFile(f.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return s; s.resize(GetFileSize(h, nullptr)); DWORD n = 0; (void)ReadFile(h, s.data(), (DWORD)s.size(), &n, nullptr); s.resize(n); CloseHandle(h); return s; }
void Put(const std::wstring& f, const std::string& s) { HANDLE h = CreateFile(f.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); DWORD n; WriteFile(h, s.data(), (DWORD)s.size(), &n, nullptr); CloseHandle(h); }
int Files(const std::wstring& pattern, bool remove = false) { int n = 0; WIN32_FIND_DATA d; HANDLE h = FindFirstFile((g_data + L"\\Copies\\" + pattern).c_str(), &d); if (h == INVALID_HANDLE_VALUE) return 0; do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { n++; if (remove) DeleteFile((g_data + L"\\Copies\\" + d.cFileName).c_str()); } while (FindNextFile(h, &d)); FindClose(h); return n; }
bool Say(const std::wstring& w) { COPYDATASTRUCT c{0x4244, (DWORD)(w.size() + 1) * 2, (void*)w.data()}; DWORD_PTR r = 0; SendMessageTimeout(Ctl(), WM_COPYDATA, 0, (LPARAM)&c, SMTO_NORMAL, 3000, &r); return r != 0; }          // as the window does
std::string g_answer; int g_changed = 0; HWND g_listener;
LRESULT CALLBACK Listen(HWND h, UINT m, WPARAM w, LPARAM l) { if (m == WM_COPYDATA) { auto c = (COPYDATASTRUCT*)l; g_answer.assign((char*)c->lpData, c->cbData); return TRUE; } if (m == WM_CLOSE) return 0; if (m == WM_BD_CHANGED) g_changed++; return DefWindowProc(h, m, w, l); }
std::string All() { g_answer.clear(); Say(L"tell " + std::to_wstring((UINT64)g_listener)); return g_answer; }
bool Has(const std::string& what) { return All().find(what) != std::string::npos; }
std::wstring Paper(const wchar_t* id, const std::wstring& f, const wchar_t* title = L"A title") { return L"show\t" + std::wstring(id) + L"\t" + f + L"\t" + title; }
bool Is(int state, int s = 0) { return Ask(STATE, s) == state && Ask(NEXT, s) == 0; }
bool Shows(const char* id) { return Has("\"now\":{\"id\":\"" + std::string(id) + "\"") && Is(PLAYING); }

void Begin(const std::wstring& words) {                                            // a fresh controller with no memory of earlier tests
  DeleteFile((g_data + L"\\state.txt").c_str()); DeleteFile((g_data + L"\\order.txt").c_str()); DeleteFile((g_data + L"\\lists.txt").c_str()); if (!g_desk) Open(); g_ctl = Launch(g_exe + L"Backdrop.exe", words); Until([] { return Ctl() != nullptr; }, 3000);
}
void End() { if (g_ctl) { if (Ctl()) PostMessage(Ctl(), WM_CLOSE, 0, 0); if (Until([] { return WaitForSingleObject(g_ctl, 0) == WAIT_OBJECT_0; }, 4000) < 0) { Check(false, "the controller ends when asked"); TerminateProcess(g_ctl, 1); } CloseHandle(g_ctl); g_ctl = nullptr; } if (g_desk) { DestroyWindow(g_desk); g_desk = nullptr; } Pump(); }
int Playing(int most = 5000) { return Until([] { return Is(PLAYING); }, most); }
std::wstring Play(const std::wstring& f) { return L"play \"" + f + L"\""; }

void Plays() {
  Begin(Play(g_a)); Within(Playing(), 1500, "playing, ms after the start"); Rest(200); Pic a = Shot(); Check(Bright(a) > 5, "a picture is on the desktop, brightness", Bright(a)); Rest(400); double d = Apart(a, Shot()); Check(d > .05, "and it moves, difference", d);
  Tell(L"pause"); Within(Until([] { return Is(PAUSED); }, 2000), 500, "pause"); Rest(150); a = Shot(); Rest(400); Check(Apart(a, Shot()) < .01, "the picture stands still"); Tell(L"resume"); Within(Playing(), 500, "play again");
  Tell(L"off"); Within(Until([] { return Players() == 0; }, 3000), 1500, "turned off: no video process left, ms"); Check(Ask(STILL) == 0, "and no still picture"); Tell(L"on"); Within(Playing(), 1500, "turned on again, ms");
}
void Covering() {
  Begin(Play(g_a)); Playing(); Rest(300); HWND half = Cover(0, 0, 500, 500); Rest(500); Check(Is(PLAYING), "half covered: keeps playing"); HWND glass = Cover(0, 0, 800, 500, 128); Rest(500); Check(Is(PLAYING), "see-through window: keeps playing"); DestroyWindow(glass);
  HWND rest = Cover(500, 0, 300, 500); Within(Until([] { return Is(PAUSED); }, 3000), 500, "covered by two windows side by side: paused after ms"); DWORD pid = (DWORD)Ask(PID); Rest(200); double c = Cpu(pid); Rest(600); c = Cpu(pid) - c; Check(c < 1, "a paused video uses no processor time, ms", c);
  DestroyWindow(rest); Within(Playing(), 500, "uncovered: moving after ms"); Rest(200); ShowWindow(half, SW_HIDE); SetWindowPos(half, HWND_TOPMOST, g_x, -6000, 800, 500, SWP_SHOWWINDOW | SWP_NOACTIVATE); Within(Until([] { return Is(PAUSED); }, 3000), 500, "covered by one window: paused after ms");
  ShowWindow(half, SW_SHOWMINNOACTIVE); Within(Playing(), 500, "minimised: moving after ms"); DestroyWindow(half);
}
void Parking() {
  Begin(Play(g_a)); Playing(); Rest(1500); HWND c = Cover(0, 0, 800, 500); Until([] { return Is(PAUSED); }, 2000); Rest(150); Pic before = Shot(); int ms = Until([] { return Players() == 0; }, 6000);
  Within(ms, 4000, "covered for long: the video process ends, ms"); Check(Ask(STILL) == 1, "a still picture stays"); Pic still = Shot(); Check(Bright(still) > 5 && Apart(before, still) < 1.5, "it is the picture that was showing, difference", Apart(before, still)); double mb = PrivateMb(g_ctl); Check(mb < 12, "the controller's own memory, MB", mb);
  double darkest = 999; DestroyWindow(c); ms = Until([&] { darkest = std::min(darkest, Bright(Shot())); return Is(PLAYING); }, 5000); Within(ms, 1200, "seen again: playing after ms"); Rest(250); Check(Ask(STILL) == 0, "the still picture is gone"); Check(darkest > Bright(still) * .8, "it never went dark in between, darkest", darkest);
  Pic after = Shot(); Check(Apart(before, after) < 25, "it carried on from the same place, difference", Apart(before, after));
}
void Switching() {
  Begin(Play(g_a)); Playing(); Rest(300); double darkest = 999; DWORD old = (DWORD)Ask(PID); double low = Bright(Shot()); Tell(Play(g_b)); int ms = Until([&] { darkest = std::min(darkest, Bright(Shot())); return Is(PLAYING) && Ask(PID) != old; }, 5000); Within(ms, 1500, "the next wallpaper is fully there after ms");
  low = std::min(low, Bright(Shot())); Check(darkest > low * .7, "the fade never goes dark, darkest", darkest); Within(Until([] { return Players() == 1; }, 3000), 1500, "the old video process ended");
  HWND h = Ctl(); for (int i = 0; i < 9; i++) { std::wstring w = L"play " + (i % 2 ? g_b : g_a); COPYDATASTRUCT c{0x4244, (DWORD)(w.size() + 1) * 2, w.data()}; SendMessage(h, WM_COPYDATA, 0, (LPARAM)&c); Rest(60); }
  Within(Until([] { return Is(PLAYING) && Players() == 1; }, 6000), 3500, "nine quick choices end with one video process, ms"); std::string s = All(); s = s.substr(0, s.find("\"busy\"")); std::string name = Narrow(g_a.substr(g_a.rfind(L'\\') + 1)); Check(s.find(name) != std::string::npos, "and it is the last one chosen");
}
void Failing() {
  Begin(Play(g_a)); Playing(); DWORD old = (DWORD)Ask(PID); Tell(Play(g_bad)); Rest(1200); Check(Is(PLAYING) && Ask(PID) == old && !Ask(TROUBLE), "a broken file: the wallpaper that was on stays"); Tell(Play(g_data + L"\\not there.mp4")); Rest(1000); Check(Is(PLAYING) && Ask(PID) == old, "a missing file: the same"); End();
  Begin(Play(g_bad)); Within(Until([] { return Ask(TROUBLE) == 1; }, 4000), 2500, "a broken file with nothing on: said once, ms"); Rest(500); Check(Players() == 0, "and not tried again"); Tell(Play(g_a)); Within(Playing(), 1500, "a good one then plays, ms");
}
void Hanging() {                                                                   // a start that hangs (a busy PC, a stuck graphics driver) gets a second chance
  SetEnvironmentVariable(L"BACKDROP_GIVEUP_MS", L"1500"); Begin(Paper(L"1", g_a)); Playing(); DWORD old = (DWORD)Ask(PID), hung = 0; Say(Paper(L"2", g_b));
  Until([&] { HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); PROCESSENTRY32 e{sizeof e}; for (BOOL y = Process32First(s, &e); y; y = Process32Next(s, &e)) if (e.th32ParentProcessID == GetProcessId(g_ctl) && e.th32ProcessID != old) hung = e.th32ProcessID; CloseHandle(s); return hung != 0; }, 2000);
  HANDLE p = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, hung); ((LONG(NTAPI*)(HANDLE))GetProcAddress(GetModuleHandle(L"ntdll.dll"), "NtSuspendProcess"))(p); CloseHandle(p); Rest(400); Check(Ask(PID) == old, "a start that hangs: the last one plays on");
  Within(Until([] { return Shows("2"); }, 6000), 3500, "it is tried once more and plays, ms"); Check(Has("\"fails\":0"), "and nobody is told it can't be played"); SetEnvironmentVariable(L"BACKDROP_GIVEUP_MS", nullptr);
}
void Crashing() {
  Begin(Play(g_a)); Playing(); for (int i = 1; i <= 3; i++) { DWORD pid = (DWORD)Ask(PID); HANDLE p = OpenProcess(PROCESS_TERMINATE, FALSE, pid); TerminateProcess(p, 9); CloseHandle(p); Within(Until([&] { return Is(PLAYING) && Ask(PID) != pid; }, 5000), 2000, "crashed: playing again after ms"); }
  HANDLE p = OpenProcess(PROCESS_TERMINATE, FALSE, (DWORD)Ask(PID)); TerminateProcess(p, 9); CloseHandle(p); Within(Until([] { return Ask(TROUBLE) == 1; }, 3000), 1000, "the fourth time in a minute: it stops trying"); Tell(L"toggle"); Within(Playing(), 1500, "Play in the menu starts it again, ms");
}
void Explorer() {
  Begin(Play(g_a)); Playing(); DestroyWindow(g_desk); g_desk = nullptr; Rest(700); Check(Ctl() != nullptr, "the controller outlives the desktop"); Open(); Within(Playing(), 2500, "a new desktop: playing again after ms"); Check(Players() == 1, "with one video process");
  HWND c = Cover(0, 0, 800, 500); Until([] { return Players() == 0; }, 6000); DestroyWindow(g_desk); Open(); PostMessage(Ctl(), RegisterWindowMessage(L"TaskbarCreated"), 0, 0); Rest(500); SetWindowPos(c, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); Rest(200); DestroyWindow(c); Within(Playing(), 1500, "the same while only a still picture was up, ms");
}
void Locking() {
  Begin(Play(g_a)); Playing(); Rest(300); PostMessage(Ctl(), WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK, 0); Within(Until([] { return Players() == 0; }, 5000), 1500, "locked: no video process, ms"); PostMessage(Ctl(), WM_WTSSESSION_CHANGE, WTS_SESSION_UNLOCK, 0); Within(Playing(), 1500, "unlocked: playing after ms");
  PostMessage(Ctl(), WM_POWERBROADCAST, PBT_APMSUSPEND, 0); Within(Until([] { return Players() == 0; }, 5000), 1500, "going to sleep: no video process, ms"); PostMessage(Ctl(), WM_POWERBROADCAST, PBT_APMRESUMEAUTOMATIC, 0); Within(Playing(), 1500, "awake: playing after ms");
  PostMessage(Ctl(), WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK, 0); PostMessage(Ctl(), WM_WTSSESSION_CHANGE, WTS_SESSION_UNLOCK, 0); Rest(600); Check(Is(PLAYING) && Players() == 1, "locked and unlocked at once: still playing");
  SetWindowPos(g_desk, nullptr, 0, 0, 640, 400, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); PostMessage(Ctl(), WM_DISPLAYCHANGE, 32, 0); Rest(500); Within(Playing(), 2000, "another resolution: playing after ms"); Rest(300); Pic p = Shot(); double corner = 0; for (int y = p.h - 20; y < p.h; y++) for (int x = p.w - 20; x < p.w; x++) corner += p.p[(size_t)(y * p.w + x) * 4 + 1]; Check(p.w == 640 && corner / 400 > 1, "it fills the new size", corner / 400);
}
void TwoScreens() {
  SetEnvironmentVariable(L"BACKDROP_TEST_SPLIT", L"1"); Begin(Play(g_a)); Within(Until([] { return Is(PLAYING, 0) && Is(PLAYING, 1); }, 5000), 2000, "both screens playing, ms"); Check(Players() == 2, "one video process each"); HWND c = Cover(0, 0, 400, 500);
  Within(Until([] { return Is(PAUSED, 0); }, 3000), 500, "the left one covered: paused after ms"); Check(Is(PLAYING, 1), "the right one keeps playing"); Until([] { return Players() == 1; }, 5000); Check(Ask(STILL, 0) == 1 && Is(PLAYING, 1), "the left one's process ends, the right one plays on"); DestroyWindow(c); Within(Until([] { return Is(PLAYING, 0); }, 3000), 1200, "seen again: playing after ms"); End(); SetEnvironmentVariable(L"BACKDROP_TEST_SPLIT", nullptr);
}
void Ending() {
  Begin(Play(g_a)); Playing(); Tell(L"set look \"grayscale(1) contrast(1.1)\""); Rest(300); Pic p = Shot(); int off = 0; for (size_t i = 0; i < p.p.size(); i += 4) off = std::max({off, abs(p.p[i] - p.p[i + 1]), abs(p.p[i + 1] - p.p[i + 2])}); Check(off <= 2, "a look applies at once (no colour left)", off);
  Tell(L"exit"); Within(Until([] { return WaitForSingleObject(g_ctl, 0) == WAIT_OBJECT_0; }, 4000), 2000, "exit, ms"); Check(Players() == 0, "takes the video process with it"); CloseHandle(g_ctl); g_ctl = Launch(g_exe + L"Backdrop.exe", L""); Until([] { return Ctl() != nullptr; }, 3000); Within(Playing(), 1500, "started again: the same wallpaper, ms"); Rest(300); p = Shot(); off = 0; for (size_t i = 0; i < p.p.size(); i += 4) off = std::max(off, abs(p.p[i] - p.p[i + 2])); Check(off <= 2, "with its look", off);
  HANDLE player = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)Ask(PID)); TerminateProcess(g_ctl, 9); Within(Until([&] { return WaitForSingleObject(player, 0) == WAIT_OBJECT_0; }, 3000), 1000, "controller killed: the video process ends too, ms"); CloseHandle(player); CloseHandle(g_ctl); g_ctl = nullptr;
}
bool HasSound(const std::wstring& f) { MFStartup(MF_VERSION); bool y = false; { ComPtr<IMFSourceReader> r; ComPtr<IMFMediaType> t; y = SUCCEEDED(MFCreateSourceReaderFromURL(f.c_str(), nullptr, &r)) && SUCCEEDED(r->GetNativeMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &t)); } MFShutdown(); return y; }
void Sounding() {                                                                  // as quiet as it goes
  if (!HasSound(g_b)) { puts("  left out: video b has no sound"); return; } Begin(Play(g_b)); Playing(); DWORD pid = (DWORD)Ask(PID); Tell(L"set vol 1"); Rest(900); Check(Is(PLAYING) && Ask(PID) == pid, "sound on: still the same video process"); Tell(L"pause"); Tell(L"resume"); Tell(L"set speed 150"); Rest(300); Tell(L"set speed 100"); Tell(L"set vol 0"); Rest(300); Check(Is(PLAYING) && Ask(PID) == pid, "paused, resumed, faster, off: the same");
}
void Copying() {                                                                   // the original plays until its lighter copy is ready, then the copy takes over where it was
  Files(L"*", true); SetEnvironmentVariable(L"BACKDROP_COPY_MS", L"400"); Begin(Paper(L"1", g_a)); Playing(); DWORD old = (DWORD)Ask(PID); Check(Ask(LIGHT) == 0, "the original starts at once"); Within(Until([] { return Ask(COPYING) == 1; }, 4000), 1500, "a lighter copy is begun, ms"); Check(Has("\"copy\":{\"id\":\"1\""), "and the window is told");
  int ms = Until([] { return Ask(COPYING) == 0; }, 20000); Within(ms, 15000, "made in ms"); Check(Files(L"*.mp4") == 1, "one finished file, no leftovers", Files(L"*.mp4")); Rest(150); double darkest = 999, first = Bright(Shot()); ms = Until([&] { darkest = std::min(darkest, Bright(Shot())); return Ask(LIGHT) == 1 && Is(PLAYING) && Ask(PID) != old; }, 5000);
  Within(ms, 2500, "the copy has taken over after ms"); Check(darkest > first * .7, "without going dark, darkest", darkest); Within(Until([] { return Players() == 1; }, 3000), 1500, "one video process again, ms"); Rest(300); Check(Is(PLAYING) && Ask(LIGHT) == 1 && !Ask(COPYING), "and it stays that way"); End();
  Begin(Paper(L"1", g_a)); Playing(); Check(Ask(LIGHT) == 1, "the next time the copy plays from the start"); End();
  { WIN32_FIND_DATA d; HANDLE h = FindFirstFile((g_data + L"\\Copies\\*.mp4").c_str(), &d); FindClose(h); Put(g_data + L"\\Copies\\" + d.cFileName, "damaged"); } Begin(Paper(L"1", g_a)); Within(Playing(), 2500, "a damaged copy: the original plays instead, ms"); Check(!Ask(TROUBLE) && Has("\"fails\":0"), "without a word about it"); Until([] { return Ask(COPYING) == 1; }, 3000); Check(Until([] { return Ask(LIGHT) == 1 && Is(PLAYING); }, 20000) >= 0, "and it is made again"); End();
  std::wstring gone = g_data + L"\\gone.mp4"; CopyFile(g_a.c_str(), gone.c_str(), FALSE); Begin(Paper(L"2", gone)); Playing(); Until([] { return Ask(LIGHT) == 1 && Is(PLAYING); }, 20000); End(); DeleteFile(gone.c_str()); Begin(Paper(L"2", gone)); Within(Playing(), 2000, "the original was deleted: its copy still plays, ms"); End();
  Begin(Paper(L"1", g_a)); Playing(); Check(Ask(LIGHT) == 1, "light again"); Say(L"papers\n1\tzoom=170"); Within(Until([] { return Ask(LIGHT) == 0 && Is(PLAYING); }, 5000), 3500, "zoomed in close: the sharper original, ms"); Say(L"clear"); Rest(300); Check(Files(L"*.mp4") == 0, "clearing removes every copy, left", Files(L"*.mp4")); Check(Is(PLAYING), "and the wallpaper plays on"); End(); SetEnvironmentVariable(L"BACKDROP_COPY_MS", L"0"); Files(L"*", true);
}
void Choosing() {                                                                  // what the window asks for: showing, going back, next, and how each one looks
  Begin(L"start"); Say(Paper(L"1", g_a, L"Quote \" and \\ back")); Check(Until([] { return Shows("1"); }, 5000) >= 0, "the first one"); Check(Has("Quote \\\" and \\\\ back"), "its title comes through whole"); Say(L"order\n1\t" + g_a + L"\tOne\n3\t" + g_bad + L"\tBroken\n2\t" + g_b + L"\tTwo\n4\t" + g_a + L"\tFour"); int told = g_changed;
  Say(L"next"); Rest(1600); Say(L"next"); Check(Until([] { return Shows("2"); }, 6000) >= 0, "next passes the one that can't play"); Check(g_changed > told, "the window was told about it"); Say(Paper(L"4", g_a)); Check(Until([] { return Shows("4"); }, 5000) >= 0, "chosen by hand"); Say(L"prev"); Check(Until([] { return Shows("2"); }, 5000) >= 0, "previous: what was there before"); Say(L"prev"); Check(Until([] { return Shows("1"); }, 5000) >= 0, "and the one before that");
  Say(L"papers\n1\tlook=grayscale(1)\n2\tflip=1"); Rest(300); Pic p = Shot(); int off = 0; for (size_t i = 0; i < p.p.size(); i += 4) off = std::max({off, abs(p.p[i] - p.p[i + 1]), abs(p.p[i + 1] - p.p[i + 2])}); Check(off <= 2, "a look for this one", off); Say(Paper(L"2", g_b)); Until([] { return Shows("2"); }, 5000); Rest(300); p = Shot(); off = 0; for (size_t i = 0; i < p.p.size(); i += 4) off = std::max({off, abs(p.p[i] - p.p[i + 1]), abs(p.p[i + 1] - p.p[i + 2])}); Check(off > 8, "the other one keeps its colours", off);
  Say(L"sets\nvolume\t55\nfps\t60"); Check(Has("\"volume\":\"55\"") && Has("\"used\":{\"1\":2,\"2\":3"), "settings and how often each was used"); End(); Open(); g_ctl = Launch(g_exe + L"Backdrop.exe", L"start"); Until([] { return Ctl() != nullptr; }, 3000); Check(Until([] { return Shows("2"); }, 5000) >= 0 && Has("\"volume\":\"55\"") && Has("\"1\":{\"look\":\"grayscale(1)\"}"), "all still there after a restart"); Say(L"prev"); Check(Until([] { return Shows("1"); }, 5000) >= 0, "also what came before"); Say(L"next"); Say(L"next"); Until([] { return Shows("2"); }, 5000); Say(L"prev"); Check(Until([] { return Shows("1"); }, 5000) >= 0 && Has("\"fails\":0"), "one passed before it could be seen is not gone back to");
}
std::wstring Half(const wchar_t* name) {                                          // a picture, red on the left and blue on the right
  std::wstring f = g_data + name; { BITMAPFILEHEADER h{}; BITMAPINFOHEADER i{sizeof i, 1600, 1000, 1, 24, BI_RGB}; h.bfType = 0x4d42; h.bfOffBits = sizeof h + sizeof i; h.bfSize = h.bfOffBits + 4800 * 1000; std::string s((char*)&h, sizeof h); s.append((char*)&i, sizeof i); std::string row(4800, 0); for (int x = 0; x < 800; x++) row[(size_t)x * 3 + 2] = '\xC8'; for (int x = 800; x < 1600; x++) row[(size_t)x * 3] = (char)120; for (int y = 0; y < 1000; y++) s += row; Put(f, s); } return f;
}
void Pictures() {                                                                  // a still picture: shown once, then nothing runs for it
  std::wstring f = Half(L"\\half.bmp");
  auto at = [](const Pic& p, int x, int y, int c) { return (int)p.p[(size_t)(y * p.w + x) * 4 + c]; };
  Begin(Paper(L"p", f)); Within(Until([] { return Ask(STILL) == 1 && Players() == 0; }, 6000), 4000, "a picture: no process left after ms"); Pic p = Shot(); Check(abs(at(p, 100, 250, 2) - 200) < 4 && abs(at(p, 700, 250, 0) - 120) < 4, "and it is on the desktop, red", at(p, 100, 250, 2)); Rest(3000); Check(Players() == 0, "nothing starts by itself");
  Say(L"set flip 1"); Until([] { return Ask(STILL) == 0; }, 3000); Within(Until([] { return Ask(STILL) == 1 && Players() == 0; }, 6000), 4500, "flipped: drawn again and at rest, ms"); p = Shot(); Check(abs(at(p, 700, 250, 2) - 200) < 4, "the other way round, red", at(p, 700, 250, 2)); Say(Paper(L"1", g_a)); Check(Until([] { return Shows("1"); }, 5000) >= 0 && !Ask(STILL), "a video after it"); Say(L"prev"); Check(Until([] { return Ask(STILL) == 1 && Players() == 0; }, 6000) >= 0, "and back"); DeleteFile(f.c_str());
}
void Recording() {                                                                 // scenes and web wallpapers: a stand-in does the filming here, in about two seconds
  auto live = [](const wchar_t* n) { std::wstring d = g_data + L"\\live" + n; CreateDirectory(d.c_str(), nullptr); Put(d + L"\\project.json", "{\"type\":\"scene\"}"); return d + L"\\project.json"; }; const std::wstring a = live(L"1"), b = live(L"2"), c = live(L"3"), still = Half(L"\\half.jpg");
  auto how = [&](const wchar_t* wait, const wchar_t* code) { End(); SetEnvironmentVariable(L"BACKDROP_TEST_WAIT", wait); SetEnvironmentVariable(L"BACKDROP_TEST_CODE", code); Begin(Paper(L"1", g_a)); Playing(); }; auto red = [] { Pic p = Shot(); return p.p.size() > 800 * 250 * 4 && abs(p.p[((size_t)250 * p.w + 100) * 4 + 2] - 200) < 5 && abs(p.p[((size_t)250 * p.w + 700) * 4] - 120) < 5; };
  SetEnvironmentVariable(L"BACKDROP_TEST_TAKE", g_b.c_str()); SetEnvironmentVariable(L"BACKDROP_TEST_STILL", still.c_str()); SetEnvironmentVariable(L"BACKDROP_COPY_MS", L"60000"); Files(L"*", true); DeleteFile((g_data + L"\\options.txt").c_str()); auto recorded = [] { return Until([] { return Ask(LIGHT) == 1 && Is(PLAYING) && !Ask(COPYING); }, 12000); };
  std::wstring keep = g_data + L"\\keep", room = g_data + L"\\Recorder"; CreateDirectory(keep.c_str(), nullptr); CreateDirectory(room.c_str(), nullptr); CreateDirectory((g_data + L"\\Copies").c_str(), nullptr); Put(keep + L"\\his.txt", "his"); Put(g_data + L"\\Copies\\x.mp4.take.part.mp4", "half"); _wsystem((L"mklink /J \"" + room + L"\\link\" \"" + keep + L"\" >nul").c_str()); Check(FileText(room + L"\\link\\his.txt") == "his", "a recording was broken off");
  how(L"2700", L"0"); Check(GetFileAttributes((room + L"\\link").c_str()) == INVALID_FILE_ATTRIBUTES && FileText(keep + L"\\his.txt") == "his", "the link into his folder is gone, his file is not"); Check(Files(L"*.part.mp4") == 0, "nor is a half-made film left", Files(L"*.part.mp4"));
  DWORD old = (DWORD)Ask(PID); Say(Paper(L"s", a, L"A scene")); Until([] { return Ask(COPYING) == 1; }, 3000); Check(Is(PLAYING) && (DWORD)Ask(PID) == old && Has("\"now\":{\"id\":\"s\"") && Has("\"live\":true"), "a scene: what was there plays on while it is being recorded");
  Within(Until(red, 6000), 3500, "then its first picture is there, ms"); Check(Ask(COPYING) == 1, "long before the recording is done"); Within(recorded(), 5000, "then it moves, ms"); Rest(400); Check(!red() && Files(L"*.mp4") == 1 && Files(L"*.jpg") == 0 && Has("\"fails\":0"), "one recording, no leftovers"); WIN32_FIND_DATA d; HANDLE h = FindFirstFile((g_data + L"\\Pictures\\*.jpg").c_str(), &d); Check(h != INVALID_HANDLE_VALUE, "and a picture for the library"); if (h != INVALID_HANDLE_VALUE) FindClose(h);
  old = (DWORD)Ask(PID); Say(L"options\ns\t{\"a\":true}"); Say(L"record\ts\t" + a + L"\tA scene"); Until([] { return Ask(COPYING) == 1; }, 3000); Rest(1500); Check(Is(PLAYING) && (DWORD)Ask(PID) == old && Ask(COPYING) == 1, "other options: the last recording plays until the new one is ready"); Check(FileText(g_data + L"\\recording.txt") == "{\"a\":true}", "and the recorder gets them");
  Within(Until([&] { return (DWORD)Ask(PID) != old && Ask(LIGHT) == 1 && Is(PLAYING) && !Ask(COPYING); }, 9000), 6000, "then that one, ms"); Check(Files(L"*.mp4") == 2, "both are kept"); old = (DWORD)Ask(PID); Say(L"options\n"); Within(Until([&] { return (DWORD)Ask(PID) != old && Is(PLAYING); }, 5000), 2500, "options back as they were: the first one again, without recording, ms"); Check(!Ask(COPYING) && Files(L"*.mp4") == 2, "nothing was recorded");
  Say(Paper(L"t", b)); Until([] { return Ask(COPYING) == 1; }, 3000); Rest(200); Say(Paper(L"u", c)); Check(Until([&] { return Has("\"now\":{\"id\":\"u\"") && Ask(LIGHT) == 1 && !Ask(COPYING) && Files(L"*.mp4") == 3; }, 12000) >= 0 && Has("\"fails\":0"), "another scene chosen meanwhile: that one is recorded instead"); Until([] { return Shows("u"); }, 4000); Say(L"record\tt\t" + b + L"\tT"); Until([] { return Ask(COPYING) == 1; }, 3000); Check(Has("\"again\":[\"t\"]") && Shows("u"), "one that isn't on the desktop can be recorded too"); Check(Until([] { return !Ask(COPYING) && Files(L"*.mp4") == 4; }, 9000) >= 0 && Has("\"again\":[]") && Shows("u"), "without showing it");
  how(L"300", L"7"); Files(L"*", true); Say(Paper(L"s", a, L"A scene")); Check(Until([] { return Has("\"how\":\"open\""); }, 5000) >= 0 && Has("\"fails\":1") && Shows("1"), "Wallpaper Engine is open: the last wallpaper stays, and the window knows why"); Say(Paper(L"s", a, L"A scene")); Check(Until([] { return Has("\"fails\":2"); }, 5000) >= 0 && Shows("1"), "and it can be tried again");
  how(L"300", L"3"); Say(Paper(L"s", a, L"A scene")); Check(Until([] { return Has("\"how\":\"record\""); }, 9000) >= 0 && Has("\"fails\":1") && Has("\"now\":{\"id\":\"s\"") && red() && Files(L"*.part.mp4") == 0, "it couldn't be recorded, twice: its first picture stays, and the window knows why");
  Files(L"*", true); how(L"300", L"6"); Say(Paper(L"s", a, L"A scene")); Check(Until([&] { return !Ask(COPYING) && Ask(STILL) == 1 && Players() == 0 && red(); }, 9000) >= 0 && Has("\"fails\":0"), "nothing moves in it: it stays as a picture, and nothing runs for it"); End(); Open(); g_ctl = Launch(g_exe + L"Backdrop.exe", L"start"); Check(Until([&] { return Ask(STILL) == 1 && red(); }, 6000) >= 0 && !Ask(COPYING), "after a restart too, at once");
  End(); for (auto* v : {L"BACKDROP_TEST_TAKE", L"BACKDROP_TEST_STILL", L"BACKDROP_TEST_WAIT", L"BACKDROP_TEST_CODE"}) SetEnvironmentVariable(v, nullptr); SetEnvironmentVariable(L"BACKDROP_COPY_MS", L"0"); Files(L"*", true); DeleteFile((g_data + L"\\options.txt").c_str());
}
std::string NowId() { std::string s = All(), k = "\"now\":{\"id\":\""; size_t a = s.find(k); return a == std::string::npos ? "" : s.substr(a + k.size(), s.find('"', a + k.size()) - a - k.size()); }
std::map<char, std::wstring> g_f;
void Lists(int minute) { SetEnvironmentVariable(L"BACKDROP_MINUTE_MS", std::to_wstring(minute).c_str()); SetEnvironmentVariable(L"BACKDROP_TEST_SIGNIN", L"1"); for (char c : {'1', '2', '3', '4'}) { g_f[c] = g_data + L"\\list" + (wchar_t)c + L".mp4"; CopyFile((c % 2 ? g_a : g_b).c_str(), g_f[c].c_str(), FALSE); } g_f['5'] = g_bad; }
void NoLists() { End(); SetEnvironmentVariable(L"BACKDROP_MINUTE_MS", nullptr); SetEnvironmentVariable(L"BACKDROP_TEST_SIGNIN", nullptr); }
std::wstring ListRows(const char* id, const char* items, int every, bool mix, int from = -1, int until = -1) { std::wstring s = L"list\t" + Widen(id) + L"\tList " + Widen(id) + L"\t" + std::to_wstring(every) + (mix ? L"\t1\t" : L"\t0\t") + std::to_wstring(from) + L"\t" + std::to_wstring(until) + L"\n"; for (const char* c = items; *c; c++) s += std::wstring(L"item\t") + (wchar_t)*c + L"\t" + g_f[*c] + L"\tTitle\n"; return s; }
bool InList(const char* id) { return Has("\"list\":\"" + std::string(id) + "\",\"due\""); }
int UntilId(const char* id, int most) { return Until([&] { return NowId() == id; }, most); }
void Listing() {                                                                   // playlists: a minute lasts 1.6 seconds here
  Lists(1600);
  Begin(L"start"); Say(L"lists\n" + ListRows("p", "1234", 1, false)); Say(L"playlist\tp"); Check(Until([] { return Shows("1"); }, 5000) >= 0 && InList("p"), "a playlist starts with its first one"); int a = UntilId("2", 3000), b = UntilId("3", 3000), c = UntilId("4", 3000), d = UntilId("1", 3000); Check(a >= 0 && b > 900 && b < 2700 && c > 900 && c < 2700 && d > 900 && d < 2700, "and changes by itself, in order and round again, ms each", c);
  Until([] { return Is(PLAYING); }, 3000); Say(L"next"); Check(NowId() == "2" && InList("p"), "next goes on in the playlist"); Until([] { return Shows("2"); }, 3000); Say(L"lists\n" + ListRows("p", "1234", 1440, false)); Say(L"prev"); Check(NowId() == "1" && InList("p"), "previous goes back, playlist included"); Until([] { return Shows("1"); }, 3000);
  Say(L"lists\n" + ListRows("p", "1234", 1, false)); Say(L"pause"); Rest(2100); Check(NowId() == "1", "paused: it stays"); Say(L"resume"); Rest(900); Check(NowId() == "1", "and doesn't vanish the moment it moves again"); Check(UntilId("2", 2500) >= 0, "but later it goes on"); Say(L"lists\n" + ListRows("p", "1234", 3, false)); Until([] { return Shows("2"); }, 3000);
  HWND w = Cover(0, 0, 800, 500); Until([] { return Is(PAUSED); }, 2000); LONGLONG looks = Ask(LOOKS) - Ask(EVENTS); Rest(4900); looks = Ask(LOOKS) - Ask(EVENTS) - looks; Check(NowId() == "2", "covered: nothing changes"); Check(looks < 3, "and it doesn't wake up by itself, looks", (double)looks); DestroyWindow(w); Within(Until([] { return NowId() == "3"; }, 3000), 600, "seen again: the next one comes at once, ms"); Until([] { return Shows("3"); }, 3000);
  Say(Paper(L"1", g_f['1'])); Check(InList(""), "chosen by hand: the playlist is over"); Until([] { return Shows("1"); }, 3000); Rest(2500); Check(NowId() == "1", "and stays over"); Say(L"prev"); Check(NowId() == "3" && InList("p"), "previous brings the playlist back"); Until([] { return Shows("3"); }, 3000);
  Say(L"lists\n" + ListRows("p", "124", 1440, false)); Check(NowId() == "3" && InList("p"), "taken out while it is on: it stays"); Say(L"next"); Check(NowId() == "4", "and next goes on after its old place"); Say(L"lists"); Check(NowId() == "4" && InList(""), "playlist deleted: the wallpaper stays");
  NoLists();
}
void Hours() {                                                                     // shuffling, broken ones, hours of the day, signing in
  Lists(1600); Begin(L"start");
  Say(L"lists\n" + ListRows("m", "1234", 0, true)); Say(L"playlist\tm"); std::string seq = NowId(); for (int i = 0; i < 15; i++) { Say(L"next"); seq += NowId(); } bool all = seq.size() == 16, twice = false; for (size_t i = 0; i + 4 <= seq.size(); i += 4) { std::string r = seq.substr(i, 4); std::sort(r.begin(), r.end()); all &= r == "1234"; } for (size_t i = 1; i < seq.size(); i++) twice |= seq[i] == seq[i - 1]; Check(all && !twice, "shuffled: everything once before anything again, never the same twice running"); if (!all || twice) printf("       %s\n", seq.c_str());
  Say(Paper(L"9", g_a)); Until([] { return Shows("9"); }, 4000); Say(L"lists\n" + ListRows("p", "152", 1, false)); int fails = 0; Say(L"playlist\tp"); Until([] { return Shows("1"); }, 4000); fails = UntilId("2", 6000); Check(fails >= 0 && Has("\"fails\":1,"), "one that can't be played is passed, and said once");
  Say(L"hour 12"); Say(Paper(L"9", g_a)); Until([] { return Shows("9"); }, 4000); Say(L"lists\n" + ListRows("n", "12", 1440, false, 19, 7) + ListRows("d", "34", 1440, false, 7, 9)); Rest(200); Check(NowId() == "9", "outside its hours it waits"); Say(L"hour 19"); Check(NowId() == "1" && InList("n"), "its hours begin: it takes over"); Until([] { return Shows("1"); }, 4000);
  Say(L"hour 7"); Check(NowId() == "3" && InList("d"), "the one that follows takes over from it"); Until([] { return Shows("3"); }, 4000); Say(L"hour 9"); Check(NowId() == "9" && InList(""), "after them, what was on before comes back"); Until([] { return Shows("9"); }, 4000); Say(L"hour 23"); Check(NowId() == "2", "at night it goes on with its next one"); Until([] { return Shows("2"); }, 4000); Say(Paper(L"4", g_f['4'])); Until([] { return Shows("4"); }, 4000); Say(L"hour 10"); Check(NowId() == "4", "something chosen by hand meanwhile stays");
  Say(L"lists\n" + ListRows("s", "123", -1, false)); Say(L"playlist\ts"); Until([] { return Shows("1"); }, 4000); auto again = [] { End(); Open(); g_ctl = Launch(g_exe + L"Backdrop.exe", L"start"); Until([] { return Ctl() != nullptr; }, 3000); Rest(300); }; again(); Check(NowId() == "1" && InList("s"), "started again in the same Windows session: the same one, still in its playlist"); SetEnvironmentVariable(L"BACKDROP_TEST_SIGNIN", L"2"); again(); Check(NowId() == "2" && InList("s"), "signed in again: the next one");
  NoLists();
}
void Ruling() {                                                                    // app rules, battery, keep or pause while another app is used
  wchar_t me[MAX_PATH]; GetModuleFileName(nullptr, me, MAX_PATH); std::wstring exe = me; exe = exe.substr(exe.rfind(L'\\') + 1); Begin(Paper(L"1", g_a)); Playing(); for (auto& c : exe) c = (wchar_t)towupper(c); Say(L"rules\n" + exe + L"\tTest program\topen\tstop"); Rest(300); Check(Is(PLAYING), "a rule for a program that isn't open: playing");
  HWND w = Cover(0, 0, 100, 100); Within(Until([] { return Is(PAUSED); }, 7000), 6000, "it opens: stopped after ms"); Check(Has("\"why\":\"rule\",\"rule\":\"Test program\""), "and the window can say why"); Pic was = Shot(); Say(Paper(L"2", g_b)); Check(Until([&] { return Has("\"now\":{\"id\":\"2\"") && Is(PAUSED) && Apart(was, Shot()) > 5; }, 6000) >= 0, "another one chosen meanwhile comes all the same, and then stands still"); DestroyWindow(w); Within(Until([] { return Is(PLAYING); }, 7000), 6000, "it closes: playing after ms"); Say(L"rules"); Check(Has("\"rules\":[]"), "the rule is gone");
  Say(L"sets\naway\tpause"); Rest(200); Check(Has("\"away\":\"pause\""), "pausing while another app is used is remembered"); Say(L"set away play"); Within(Until([] { return Is(PLAYING); }, 3000), 1000, "and off again, ms");
}
void Lasting() {                                                                   // nothing may pile up in the part that always runs
  Begin(Play(g_a)); Playing(); auto round = [] { for (auto* f : {&g_b, &g_a}) { DWORD old = (DWORD)Ask(PID); std::wstring w = L"play " + *f; COPYDATASTRUCT c{0x4244, (DWORD)(w.size() + 1) * 2, w.data()}; SendMessage(Ctl(), WM_COPYDATA, 0, (LPARAM)&c); Until([&] { return Is(PLAYING) && Ask(PID) != old; }, 5000); }
    HWND c = Cover(0, 0, 800, 500); PostMessage(Ctl(), WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK, 0); Until([] { return Players() == 0; }, 4000); PostMessage(Ctl(), WM_WTSSESSION_CHANGE, WTS_SESSION_UNLOCK, 0); DestroyWindow(c); Playing(); Until([] { return Players() == 1 && Ask(LEAVING) == 0; }, 3000); };
  round(); round(); LONGLONG n = Ask(OBJECTS); double mb = PrivateMb(g_ctl); for (int i = 0; i < 6; i++) round(); LONGLONG n2 = Ask(OBJECTS); double mb2 = PrivateMb(g_ctl); Check(n2 - n <= 4, "12 switches and 6 stills later: handles and window objects added", (double)std::max<LONGLONG>(0, n2 - n)); Check(mb2 - mb < 1, "memory added, MB", std::max(0., mb2 - mb));
}
void Colours() {                                                                   // the same first picture, once by Backdrop and once by Windows' own converter
  Open(1280, 720); SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; HANDLE in, out; CreatePipe(&in, &out, &sa, 0); SetHandleInformation(out, HANDLE_FLAG_INHERIT, 0); HANDLE p = Launch(g_exe + L"Backdrop Player.exe", std::to_wstring((UINT64)g_desk) + L" 0,0,1280,720 0 1", in); CloseHandle(in);
  std::string s = "open\t" + Narrow(g_a) + "\nfit\tstretch\nenter\tnone\npause\t\ngo\t\n"; DWORD n; WriteFile(out, s.data(), (DWORD)s.size(), &n, nullptr); Rest(1200); Pic ours = Shot(), theirs; s = "quit\t\n"; WriteFile(out, s.data(), (DWORD)s.size(), &n, nullptr); CloseHandle(out); Until([&] { return WaitForSingleObject(p, 0) == WAIT_OBJECT_0; }, 3000); CloseHandle(p);
  MFStartup(MF_VERSION); { ComPtr<IMFAttributes> a; MFCreateAttributes(&a, 1); a->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE); ComPtr<IMFSourceReader> r; HRESULT hr = MFCreateSourceReaderFromURL(g_a.c_str(), a.Get(), &r); ComPtr<IMFMediaType> t; MFCreateMediaType(&t); t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32); MFSetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, 1280, 720);
    if (SUCCEEDED(hr)) hr = r->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, t.Get()); ComPtr<IMFSample> f; DWORD fl; LONGLONG ts; for (int i = 0; SUCCEEDED(hr) && !f && i < 50; i++) hr = r->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &fl, &ts, &f); ComPtr<IMFMediaBuffer> b; BYTE* d; DWORD len = 0; if (f && SUCCEEDED(f->ConvertToContiguousBuffer(&b)) && SUCCEEDED(b->Lock(&d, nullptr, &len))) { theirs.w = 1280; theirs.h = 720; theirs.p.assign(d, d + std::min<size_t>(len, 1280 * 720 * 4)); b->Unlock(); } } MFShutdown();
  double d = Apart(ours, theirs); Check(Bright(ours) > 5 && d < 2.5, "difference from Windows' own colours, of 255", d);
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc < 3) { puts("enginetest <video a> <video b> [part of a test's name]"); return 2; }
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED); g_a = argv[1]; g_b = argv[2]; std::string only = argc > 3 ? "," + Narrow(argv[3]) + "," : ",all,"; std::wstring lane = argc > 4 ? argv[4] : L"";
  g_deskName = L"BackdropTestDesktop" + lane; g_ctlName = L"BackdropTestController" + lane; kDesk = g_deskName.c_str(); kName = g_ctlName.c_str(); g_x -= 2000 * _wtoi(lane.c_str());
  wchar_t b[MAX_PATH]; GetModuleFileName(nullptr, b, MAX_PATH); g_exe = b; g_exe.resize(g_exe.rfind(L'\\') + 1); g_data = g_exe + L"testdata" + lane; CreateDirectory(g_data.c_str(), nullptr); g_bad = g_data + L"\\broken.mp4"; HANDLE h = CreateFile(g_bad.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); DWORD n; WriteFile(h, "this is not a video", 19, &n, nullptr); CloseHandle(h);
  SetEnvironmentVariable(L"BACKDROP_TEST_DESKTOP", kDesk); SetEnvironmentVariable(L"BACKDROP_NAME", kName); SetEnvironmentVariable(L"BACKDROP_DATA", g_data.c_str()); SetEnvironmentVariable(L"BACKDROP_PARK_MS", L"1500"); SetEnvironmentVariable(L"BACKDROP_COPY_MS", L"0");
  g_job = CreateJobObject(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION j{}; j.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE; SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &j, sizeof j);
  WNDCLASS wc{}; wc.lpfnWndProc = DefWindowProc; wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH); for (const wchar_t* c : {kDesk, L"BackdropTestCover"}) { wc.lpszClassName = c; RegisterClass(&wc); } wc.lpfnWndProc = Listen; wc.lpszClassName = L"BackdropTestListener"; RegisterClass(&wc); g_listener = CreateWindowEx(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
  if (!GetShellWindow()) std::thread([] {                                          // on a second, invisible desktop there is no taskbar, and without one Windows tells nobody about windows: this stands in for it
    auto taskman = (BOOL(WINAPI*)(HWND))GetProcAddress(GetModuleHandle(L"user32.dll"), "SetTaskmanWindow"); HWND t = CreateWindowEx(0, L"BackdropTestCover", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr); auto who = (HWND(WINAPI*)())GetProcAddress(GetModuleHandle(L"user32.dll"), "GetTaskmanWindow"); SetTimer(t, 1, 100, nullptr);
    MSG m; while (taskman && who && GetMessage(&m, nullptr, 0, 0) > 0) { if (m.message == WM_TIMER && !who()) taskman(t); DispatchMessage(&m); }          // one for the whole desktop: when the run that has it ends, the next one takes over
  }).detach();
  const std::pair<const char*, void (*)()> all[] = {{"plays", Plays}, {"covering", Covering}, {"parking", Parking}, {"switching", Switching}, {"failing", Failing}, {"hanging", Hanging}, {"crashing", Crashing}, {"explorer", Explorer}, {"locking", Locking}, {"two screens", TwoScreens}, {"ending", Ending}, {"sounding", Sounding}, {"copying", Copying}, {"choosing", Choosing}, {"pictures", Pictures}, {"recording", Recording}, {"listing", Listing}, {"hours", Hours}, {"ruling", Ruling}, {"lasting", Lasting}, {"colours", Colours}};
  for (auto& [name, run] : all) { if (only != ",all," && only.find("," + std::string(name) + ",") == std::string::npos) continue; ULONGLONG t = GetTickCount64(); printf("%s\n", name); run(); End(); printf("  %.1f s\n", (GetTickCount64() - t) / 1000.); }
  printf("%d passed, %d failed\n", g_passed, g_failed); return g_failed ? 1 : 0;
}
