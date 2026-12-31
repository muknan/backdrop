// Tests the two real programs against a pretend desktop that sits off screen, so nothing shows on the PC being used.
//
//   enginetest.exe <video a> <video b> [names of tests, with commas] [lane]
//
// Any two short videos will do. Runs with different lane numbers can go side by side. Locking, sleeping, a second screen and an Explorer restart are imitated here; the real
// ones still need trying by hand.
#include "common.h"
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
enum Q { STATE, COVERED, PID, STILL, AT, NEXT, LEAVING, TROUBLE, EVENTS, LOOKS, NEXT_PID, OBJECTS };
enum { GONE, PLAYING, PAUSED };
std::wstring g_deskName, g_ctlName; const wchar_t *kDesk, *kName; int g_x = -6000;
std::wstring g_exe, g_data, g_a, g_b, g_bad; HWND g_desk; HANDLE g_job, g_ctl; int g_failed = 0, g_passed = 0; std::string g_now;

void Pump() { MSG m; while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessage(&m); }
void Rest(int ms) { ULONGLONG t = GetTickCount64() + ms; for (;;) { Pump(); LONGLONG l = (LONGLONG)(t - GetTickCount64()); if (l <= 0) return; MsgWaitForMultipleObjects(0, nullptr, FALSE, (DWORD)std::min<LONGLONG>(l, 10), QS_ALLINPUT); } }
int Until(const std::function<bool()>& yes, int most) { ULONGLONG t = GetTickCount64(); while (!yes()) { if (GetTickCount64() - t > (ULONGLONG)most) return -1; Rest(5); } return (int)(GetTickCount64() - t); }
void Check(bool ok, const char* what, double n = -1) { (ok ? g_passed : g_failed)++; if (n >= 0) printf("  %s %s (%.4g)\n", ok ? "ok  " : "FAIL", what, n); else printf("  %s %s\n", ok ? "ok  " : "FAIL", what); fflush(stdout); }
void Within(int ms, int most, const char* what) { Check(ms >= 0 && ms <= most, what, ms < 0 ? 99999 : ms); }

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

void Begin(const std::wstring& words) {                                            // a fresh controller with no memory of earlier tests
  DeleteFile((g_data + L"\\state.txt").c_str()); if (!g_desk) Open(); g_ctl = Launch(g_exe + L"Backdrop.exe", words); Until([] { return Ctl() != nullptr; }, 3000);
}
void End() { if (g_ctl) { if (Ctl()) PostMessage(Ctl(), WM_CLOSE, 0, 0); if (Until([] { return WaitForSingleObject(g_ctl, 0) == WAIT_OBJECT_0; }, 4000) < 0) { Check(false, "the controller ends when asked"); TerminateProcess(g_ctl, 1); } CloseHandle(g_ctl); g_ctl = nullptr; } if (g_desk) { DestroyWindow(g_desk); g_desk = nullptr; } Pump(); }
bool Is(int state, int s = 0) { return Ask(STATE, s) == state && Ask(NEXT, s) == 0; }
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
  Within(Until([] { return Is(PLAYING) && Players() == 1; }, 6000), 3500, "nine quick choices end with one video process, ms"); std::string s; { HANDLE f = CreateFile((g_data + L"\\state.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); char b[2048]; DWORD n = 0; if (f != INVALID_HANDLE_VALUE) { (void)ReadFile(f, b, 2048, &n, nullptr); CloseHandle(f); } s.assign(b, n); } Check(s.find(Narrow(g_a)) != std::string::npos, "and it is the last one chosen");
}
void Failing() {
  Begin(Play(g_a)); Playing(); DWORD old = (DWORD)Ask(PID); Tell(Play(g_bad)); Rest(1200); Check(Is(PLAYING) && Ask(PID) == old && !Ask(TROUBLE), "a broken file: the wallpaper that was on stays"); Tell(Play(g_data + L"\\not there.mp4")); Rest(1000); Check(Is(PLAYING) && Ask(PID) == old, "a missing file: the same"); End();
  Begin(Play(g_bad)); Within(Until([] { return Ask(TROUBLE) == 1; }, 4000), 2500, "a broken file with nothing on: said once, ms"); Rest(500); Check(Players() == 0, "and not tried again"); Tell(Play(g_a)); Within(Playing(), 1500, "a good one then plays, ms");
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
  SetEnvironmentVariable(L"BACKDROP_TEST_DESKTOP", kDesk); SetEnvironmentVariable(L"BACKDROP_NAME", kName); SetEnvironmentVariable(L"BACKDROP_DATA", g_data.c_str()); SetEnvironmentVariable(L"BACKDROP_PARK_MS", L"1500");
  g_job = CreateJobObject(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION j{}; j.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE; SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &j, sizeof j);
  WNDCLASS wc{}; wc.lpfnWndProc = DefWindowProc; wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH); for (const wchar_t* c : {kDesk, L"BackdropTestCover"}) { wc.lpszClassName = c; RegisterClass(&wc); }
  const std::pair<const char*, void (*)()> all[] = {{"plays", Plays}, {"covering", Covering}, {"parking", Parking}, {"switching", Switching}, {"failing", Failing}, {"crashing", Crashing}, {"explorer", Explorer}, {"locking", Locking}, {"two screens", TwoScreens}, {"ending", Ending}, {"sounding", Sounding}, {"lasting", Lasting}, {"colours", Colours}};
  for (auto& [name, run] : all) { if (only != ",all," && only.find("," + std::string(name) + ",") == std::string::npos) continue; ULONGLONG t = GetTickCount64(); printf("%s\n", name); run(); End(); printf("  %.1f s\n", (GetTickCount64() - t) / 1000.); }
  printf("%d passed, %d failed\n", g_passed, g_failed); return g_failed ? 1 : 0;
}
