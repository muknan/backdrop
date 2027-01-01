// Backdrop window: the library and the settings. A native frame around the pages in the ui folder, drawn by the Edge
// component that is part of Windows. It runs only while it is open and owns no wallpaper: it asks the controller.
//
// The page posts plain text, "number \n word \n rest"; it gets JSON back, always with "t" saying what it is.
#include "common.h"
#include "steam.h"
#include "version.h"
#include "webview2.h"
#include <shellapi.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <dxgi1_6.h>
#include <wincrypt.h>
#include <dpapi.h>
#include <winhttp.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <windowsx.h>
#include <wrl/client.h>
#include <wrl/event.h>
#include <atomic>
#include <map>
#include <set>
#include <thread>
#include "resource.h"
using namespace Microsoft::WRL;

namespace {
constexpr UINT WM_BD_TASK = WM_APP + 20;                                           // something a worker thread wants done here
HINSTANCE g_inst; HWND g_me, g_grip, g_maxb; HANDLE g_job; std::wstring g_exe, g_data, g_ctl, g_steam; ComPtr<ICoreWebView2Controller> g_view; ComPtr<ICoreWebView2> g_web; ComPtr<ICoreWebView2_3> g_web3;
bool g_ready = false, g_test = false; unsigned g_seen = 0; RECT g_maxRect{}; bool g_maxHot = false; int g_failed = 0; std::thread g_reader; std::string g_library; ULONGLONG g_stampLib = 0, g_began = 0;


std::string ReadAll(const std::wstring& f, size_t most = 16 << 20) {
  std::string s; HANDLE h = CreateFile(f.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return s;
  LARGE_INTEGER z{}; GetFileSizeEx(h, &z); s.resize((size_t)std::min<LONGLONG>(z.QuadPart, (LONGLONG)most)); DWORD n = 0; if (!ReadFile(h, s.data(), (DWORD)s.size(), &n, nullptr)) n = 0; s.resize(n); CloseHandle(h); if (s.starts_with("\xEF\xBB\xBF")) s.erase(0, 3); return s;
}
bool WriteAll(const std::wstring& to, const std::string& s) {                      // never half a file, whatever happens
  std::wstring tmp = to + L".new"; HANDLE h = CreateFile(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return false;
  DWORD w; BOOL ok = WriteFile(h, s.data(), (DWORD)s.size(), &w, nullptr) && w == s.size(); CloseHandle(h); if (ok) return MoveFileEx(tmp.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING) != 0; DeleteFile(tmp.c_str()); return false;
}
std::vector<std::wstring> Split(const std::wstring& s, wchar_t by) { std::vector<std::wstring> o; size_t a = 0; for (size_t b; (b = s.find(by, a)) != std::wstring::npos; a = b + 1) o.push_back(s.substr(a, b - a)); o.push_back(s.substr(a)); return o; }
bool Exists(const std::wstring& f) { return GetFileAttributes(f.c_str()) != INVALID_FILE_ATTRIBUTES; }
std::wstring RegText(HKEY root, const wchar_t* key, const wchar_t* name) { wchar_t b[1024]; DWORD n = sizeof b; return RegGetValue(root, key, name, RRF_RT_REG_SZ, nullptr, b, &n) ? L"" : b; }
void Post(const std::string& json) { if (g_web && g_ready) g_web->PostWebMessageAsJson(Widen(json).c_str()); }
void Items();
void Later(std::string json) { PostMessage(g_me, WM_BD_TASK, 0, (LPARAM) new std::string(std::move(json))); }        // from another thread

/* ---------- the controller ---------- */
HWND Controller(bool start = true) {
  HWND h = FindWindow(g_ctl.c_str(), nullptr); if (h || !start) return h; std::wstring a = L"\"" + g_exe + L"Backdrop.exe\" start"; STARTUPINFO si{sizeof si}; PROCESS_INFORMATION pi{};       // it is not running: start it
  if (!CreateProcess((g_exe + L"Backdrop.exe").c_str(), a.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return nullptr; CloseHandle(pi.hThread); CloseHandle(pi.hProcess); for (int i = 0; i < 60 && !(h = FindWindow(g_ctl.c_str(), nullptr)); i++) Sleep(50); return h;
}
bool Order(const std::wstring& s) { HWND h = Controller(); COPYDATASTRUCT c{0x4244, (DWORD)(s.size() + 1) * 2, (void*)s.data()}; DWORD_PTR r = 0; return h && SendMessageTimeout(h, WM_COPYDATA, (WPARAM)g_me, (LPARAM)&c, SMTO_ABORTIFHUNG, 4000, &r) && r; }
void AskState() { if (!Order(L"tell " + std::to_wstring((UINT64)g_me))) Post("{\"t\":\"gone\"}"); }

/* ---------- what is on this PC: only ever read ---------- */
std::vector<std::wstring> SteamFolders() {
  std::wstring s = Env(L"BACKDROP_STEAM", L""); if (s.empty()) s = RegText(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath"); if (s.empty()) return {}; std::replace(s.begin(), s.end(), L'/', L'\\'); std::vector<std::wstring> o{s}; std::string v = ReadAll(s + L"\\steamapps\\libraryfolders.vdf");
  for (size_t p = 0; (p = v.find("\"path\"", p)) != std::string::npos;) { p += 6; size_t a = v.find('"', p), b = a == std::string::npos ? a : v.find('"', a + 1); if (b == std::string::npos) break; std::string x = v.substr(a + 1, b - a - 1); for (size_t k; (k = x.find("\\\\")) != std::string::npos;) x.erase(k, 1); std::wstring f = Widen(x); if (std::none_of(o.begin(), o.end(), [&](auto& q) { return !_wcsicmp(q.c_str(), f.c_str()); })) o.push_back(f); p = b; }
  return o;
}
std::wstring g_engine; std::vector<std::wstring> g_shops, g_steams;                  // Wallpaper Engine's own folder, the folders with Workshop items, and Steam's library folders
ULONGLONG StampOf() { ULONGLONG n = 0; for (auto f : g_shops) { WIN32_FILE_ATTRIBUTE_DATA d; if (GetFileAttributesEx(f.c_str(), GetFileExInfoStandard, &d)) n += ((ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32) + d.ftLastWriteTime.dwLowDateTime; } return n; }
std::string Library() {
  std::string items; for (auto& shop : g_shops) { WIN32_FIND_DATA d; std::set<std::wstring> half; std::wstring under = shop.substr(0, shop.size() - 14) + L"downloads\\431960"; HANDLE h = FindFirstFile((under + L"\\*").c_str(), &d); if (h != INVALID_HANDLE_VALUE) { do half.insert(d.cFileName); while (FindNextFile(h, &d)); FindClose(h); }          // Steam is still bringing these
    h = FindFirstFile((shop + L"\\*").c_str(), &d); if (h == INVALID_HANDLE_VALUE) continue;
    do { if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || d.cFileName[0] == L'.' || half.count(d.cFileName)) continue; std::wstring dir = shop + L"\\" + d.cFileName; std::string p = ReadAll(dir + L"\\project.json", 1 << 20); if (p.empty()) continue;
      ULONGLONG t = (((ULONGLONG)d.ftCreationTime.dwHighDateTime << 32) + d.ftCreationTime.dwLowDateTime) / 10000000 - 11644473600ull; items += (items.empty() ? "" : ",") + ("{\"id\":" + Quoted(std::wstring_view(d.cFileName)) + ",\"dir\":" + Quoted(dir) + ",\"at\":" + std::to_string(t) + ",\"p\":" + Quoted(p) + "}"); } while (FindNextFile(h, &d)); FindClose(h); }
  return "[" + items + "]";
}
// A page only sees addresses that were set before it opened, and files can be added from anywhere later: so each drive gets one. The page
// can show pictures and videos from there and can't read what is in a file. A file elsewhere (on a network) just has no moving preview.
DWORD g_drives = 0;
void MapDrives() { for (wchar_t c = L'A'; c <= L'Z'; c++) { std::wstring root{c, L':', L'\\'}, host = std::wstring(L"drive-") + (wchar_t)(c + 32) + L".backdrop"; UINT k = (GetLogicalDrives() >> (c - L'A')) & 1 ? GetDriveType(root.c_str()) : 0; if ((k == DRIVE_FIXED || k == DRIVE_REMOVABLE || k == DRIVE_RAMDISK) && SUCCEEDED(g_web3->SetVirtualHostNameToFolderMapping(host.c_str(), root.c_str(), 2))) g_drives |= 1u << (c - L'A'); } }
std::string Url(const std::wstring& file) {
  wchar_t c = file.size() > 3 && file[1] == L':' ? (wchar_t)towupper(file[0]) : 0; if (c < L'A' || c > L'Z' || !((g_drives >> (c - L'A')) & 1)) return ""; std::string o = std::string("https://drive-") + (char)(c + 32) + ".backdrop/";
  for (unsigned char b : Narrow(file.substr(3))) if (isalnum(b) || b == '-' || b == '_' || b == '.' || b == '~') o += (char)b; else if (b == '\\') o += '/'; else { char t[4]; sprintf_s(t, "%%%02X", b); o += t; } return o;
}
std::string Facts(const std::vector<std::wstring>& files) {                          // for each file: is it there, how big, its short name, where the page can see it, its library picture and when that was made
  std::string o; for (auto& f : files) { if (f.find(L'\\') == std::wstring::npos) continue; WIN32_FILE_ATTRIBUTE_DATA d, e{}; bool y = GetFileAttributesEx(f.c_str(), GetFileExInfoStandard, &d) && !(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY); if (y && IsLive(f) && GetFileAttributesEx((f.substr(0, f.rfind(L'\\')) + L"\\scene.pkg").c_str(), GetFileExInfoStandard, &e)) { d.nFileSizeHigh = e.nFileSizeHigh; d.nFileSizeLow = e.nFileSizeLow; } std::wstring k = Hash(f), pic = k + L"-" + Stamp(f) + L".jpg"; bool has = Exists(g_data + L"\\Pictures\\" + pic);
    if (!y) { WIN32_FIND_DATA x; HANDLE h = FindFirstFile((g_data + L"\\Pictures\\" + k + L"-*.jpg").c_str(), &x); if (h != INVALID_HANDLE_VALUE) { pic = x.cFileName; has = true; FindClose(h); } }
    o += (o.empty() ? "" : ",") + Quoted(f) + ":{\"ok\":" + (y ? "true" : "false") + ",\"bytes\":" + std::to_string(y ? ((ULONGLONG)d.nFileSizeHigh << 32) + d.nFileSizeLow : 0) + ",\"key\":" + Quoted(k) + ",\"url\":" + Quoted(Url(f)) + ",\"pic\":" + Quoted(pic) + ",\"has\":" + (has ? "true" : "false") + ",\"at\":" + std::to_string(has && GetFileAttributesEx((g_data + L"\\Pictures\\" + pic).c_str(), GetFileExInfoStandard, &e) ? e.ftLastWriteTime.dwLowDateTime : 0) + "}"; }
  return "{" + o + "}";
}

/* ---------- Steam: searching the Workshop with his own key ---------- */
// The key is kept encrypted by Windows for this user, travels only in a header to Steam's own address, and never reaches the page, the log or a report.
std::string g_key; std::atomic<unsigned> g_calls = 0;
std::wstring KeyFile() { return g_data + L"\\steam.key"; }
std::string LoadKey() { std::string s = ReadAll(KeyFile(), 4096), o; if (s.empty()) return o; DATA_BLOB in{(DWORD)s.size(), (BYTE*)s.data()}, out{}; if (CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) { o.assign((char*)out.pbData, out.cbData); SecureZeroMemory(out.pbData, out.cbData); LocalFree(out.pbData); } return o; }
bool KeepKey(const std::string& k) { DATA_BLOB in{(DWORD)k.size(), (BYTE*)k.data()}, out{}; if (!CryptProtectData(&in, L"Backdrop", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false; bool ok = WriteAll(KeyFile(), std::string((char*)out.pbData, out.cbData)); LocalFree(out.pbData); return ok; }
struct Handle { HINTERNET h; ~Handle() { if (h) WinHttpCloseHandle(h); } operator HINTERNET() const { return h; } };
int Fetch(const std::wstring& path, const std::string& key, std::string& body, int* result = nullptr) {     // what Steam answered: 200, 403 ...; 0: it couldn't be reached. result: how it went inside Steam, 1 = well
  std::wstring host = L"api.steampowered.com", to = g_test ? Env(L"BACKDROP_STEAM_API", L"") : L""; INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT; DWORD safe = WINHTTP_FLAG_SECURE; if (size_t c = to.find(L':'); c != std::wstring::npos) { host = to.substr(0, c); port = (INTERNET_PORT)_wtoi(to.c_str() + c + 1); safe = 0; }          // only in the tests: a stand-in on this PC
  Handle s{WinHttpOpen(L"Backdrop/" L"" VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)}; if (!s) return 0; WinHttpSetTimeouts(s, 8000, 8000, 8000, 15000); DWORD zip = WINHTTP_DECOMPRESSION_FLAG_ALL, never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER; WinHttpSetOption(s, WINHTTP_OPTION_DECOMPRESSION, &zip, sizeof zip); WinHttpSetOption(s, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
  Handle c{WinHttpConnect(s, host.c_str(), port, 0)}; if (!c) return 0; Handle r{WinHttpOpenRequest(c, L"GET", path.c_str(), nullptr, nullptr, nullptr, safe)}; if (!r) return 0; std::wstring head = L"x-webapi-key: " + Widen(key); DWORD code = 0, n = sizeof code;
  bool ok = WinHttpSendRequest(r, head.c_str(), (DWORD)-1, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr) && WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr); SecureZeroMemory(head.data(), head.size() * 2); if (!ok) return 0;
  wchar_t e[16]{}; n = sizeof e - 2; if (result && WinHttpQueryHeaders(r, WINHTTP_QUERY_CUSTOM, L"X-eresult", e, &n, WINHTTP_NO_HEADER_INDEX)) *result = _wtoi(e);
  for (char b[16384]; body.size() < (8u << 20);) { n = 0; if (!WinHttpReadData(r, b, sizeof b, &n)) return 0; if (!n) break; body.append(b, n); } return (int)code;
}
std::wstring Escaped(const std::string& s) { std::wstring o; for (unsigned char b : s) if (isalnum(b)) o += (wchar_t)b; else { wchar_t t[4]; swprintf_s(t, L"%%%02X", b); o += t; } return o; }
void Shop(unsigned n, const std::wstring& what, const std::string& with) {          // the three questions the page may ask
  std::wstring path; if (what == L"find") path = L"/IPublishedFileService/QueryFiles/v1/?input_json=" + Escaped(with); else if (what == L"by") path = L"/IPublishedFileService/GetUserFiles/v1/?input_json=" + Escaped(with); else if (what == L"who" && std::all_of(with.begin(), with.end(), [](char c) { return isdigit((unsigned char)c) || c == ','; })) path = L"/ISteamUser/GetPlayerSummaries/v2/?steamids=" + Widen(with);
  auto answer = [n](int code, const std::string& body) { Later("{\"t\":\"shop\",\"n\":" + std::to_string(n) + ",\"code\":" + std::to_string(code) + ",\"body\":" + (code == 200 ? Quoted(body) : "\"\"") + "}"); };
  if (path.empty() || with.size() > 6000 || g_key.empty() || g_calls >= 6) return answer(g_key.empty() ? 403 : 429, ""); g_calls++; std::thread([=, key = g_key] { std::string body; int e = 1, code = Fetch(path, key, body, &e); if (code == 200 && e != 1) code = e == 84 ? 429 : 503; g_calls--; answer(code, body); }).detach();          // too busy, Steam still says 200 and sends a list with nothing in it
}
void TryKey(std::string k) {                                                         // kept only once Steam has accepted it
  std::thread([k = std::move(k)] { std::string body; int code = Fetch(L"/IPublishedFileService/QueryFiles/v1/?input_json=" + Escaped("{\"query_type\":1,\"appid\":431960,\"numperpage\":1,\"cursor\":\"*\"}"), k, body); PostMessage(g_me, WM_BD_TASK, 4, (LPARAM) new std::pair<int, std::string>(code, k)); }).detach();
}
/* what Steam is bringing: looked at once a second, and only while something is on its way */
constexpr UINT_PTR T_WATCH = 7; std::map<std::wstring, int> g_coming;                // 0: nothing yet, 1: downloading, 2: seen complete once
void Watch() {
  bool came = false; for (auto i = g_coming.begin(); i != g_coming.end();) { bool here = false, half = false; for (auto& s : g_steams) { here |= Exists(s + L"\\steamapps\\workshop\\content\\431960\\" + i->first + L"\\project.json"); half |= Exists(s + L"\\steamapps\\workshop\\downloads\\431960\\" + i->first); }
    int now = here && !half ? 2 : half ? 1 : 0; if (now == 2 && i->second == 2) { came = true; i = g_coming.erase(i); continue; } if ((now == 1) != (i->second == 1) && now != 2) Post("{\"t\":\"coming\",\"id\":" + Quoted(i->first) + ",\"down\":" + (now == 1 ? "true" : "false") + "}"); i->second = now; ++i; }
  if (g_coming.empty()) KillTimer(g_me, T_WATCH); if (!came) return; for (auto& s : g_steams) { std::wstring shop = s + L"\\steamapps\\workshop\\content\\431960"; if (Exists(shop) && std::find(g_shops.begin(), g_shops.end(), shop) == g_shops.end()) g_shops.push_back(shop); } g_stampLib = StampOf(); Items();
}

/* ---------- subscribing and removing: done by a second copy of this program, see steam.h ---------- */
struct SteamJob { unsigned long long id; bool add, dropped = false; HANDLE process = nullptr, wait = nullptr; }; std::map<unsigned long long, SteamJob*> g_jobs; std::vector<unsigned long long> g_off;          // g_off: removed on the page, but he can still undo it
HANDLE SteamRun(const std::wstring& todo) {
  std::wstring args = L"\"" + g_exe + L"Backdrop Window.exe\" steam " + std::to_wstring((ULONG_PTR)g_me) + todo; STARTUPINFO si{sizeof si}; si.dwFlags = STARTF_FORCEOFFFEEDBACK; PROCESS_INFORMATION p{}; if (!CreateProcess(nullptr, args.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &p)) return nullptr; CloseHandle(p.hThread); return p.hProcess;
}
void SteamSay(unsigned long long id, bool add, const std::string& more) { Post("{\"t\":\"steam\",\"id\":\"" + std::to_string(id) + "\",\"add\":" + (add ? "true" : "false") + more + "}"); }
void SteamDo(unsigned long long id, bool add) {
  if (auto i = g_jobs.find(id); i != g_jobs.end()) { i->second->dropped = true; TerminateProcess(i->second->process, 0); g_jobs.erase(i); } std::erase(g_off, id); auto* j = new SteamJob{id, add}; j->process = SteamRun((add ? L" +" : L" -") + std::to_wstring(id));
  if (!j->process) { delete j; SteamSay(id, add, ",\"code\":10"); return; } g_jobs[id] = j; RegisterWaitForSingleObject(&j->wait, j->process, [](void* p, BOOLEAN) { PostMessage(g_me, WM_BD_STEAM, SS_ENDED, (LPARAM)p); }, j, INFINITE, WT_EXECUTEONLYONCE);
}
void SteamTold(WPARAM w, LPARAM l) {
  if (LOWORD(w) != SS_ENDED) { auto i = g_jobs.find((unsigned long long)l); if (i != g_jobs.end()) SteamSay(i->first, i->second->add, LOWORD(w) == SS_STARTING ? ",\"starting\":true" : ",\"at\":" + std::to_string(HIWORD(w))); return; }
  auto* j = (SteamJob*)l; DWORD code = 0; GetExitCodeProcess(j->process, &code); UnregisterWait(j->wait); CloseHandle(j->process); if (!j->dropped) { g_jobs.erase(j->id); SteamSay(j->id, j->add, ",\"code\":" + std::to_string(code)); } delete j;
}
void SteamFlush() { std::wstring t; for (auto i : g_off) t += L" -" + std::to_wstring(i); g_off.clear(); if (t.empty()) return; if (HANDLE h = SteamRun(t)) CloseHandle(h); }          // the window goes: what he removed is removed

/* ---------- pictures for the library, made once by the copier ---------- */
void Stills(const std::vector<std::wstring>& rows) {                                // number, video, picture file
  SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; HANDLE rd, wr; if (!CreatePipe(&rd, &wr, &sa, 0)) return; SetHandleInformation(wr, HANDLE_FLAG_INHERIT, 0); CreateDirectory((g_data + L"\\Pictures").c_str(), nullptr);
  std::string all; for (auto& r : rows) { auto c = Split(r, L'\t'); if (c.size() == 3 && c[2].find_first_of(L"\\/:") == std::wstring::npos) all += Narrow(c[0] + L"\t" + c[1] + L"\t" + g_data + L"\\Pictures\\" + c[2]) + "\n"; }
  std::wstring a = L"\"" + g_exe + L"Backdrop Copier.exe\" stills " + std::to_wstring((UINT64)g_me); HANDLE p = Spawn(g_exe + L"Backdrop Copier.exe", a, g_job, rd, BELOW_NORMAL_PRIORITY_CLASS); CloseHandle(rd); if (!p) { CloseHandle(wr); return; } CloseHandle(p);
  std::thread([wr, all] { DWORD n; WriteFile(wr, all.data(), (DWORD)all.size(), &n, nullptr); CloseHandle(wr); }).detach();
}

/* ---------- how Windows looks ---------- */
bool WindowsDark() { DWORD v = 1, n = sizeof v; RegGetValue(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &n); return v == 0; }
std::string Looks() {
  BYTE p[32]{}; DWORD n = sizeof p; bool ok = !RegGetValue(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent", L"AccentPalette", RRF_RT_REG_BINARY, nullptr, p, &n) && n >= 28; char a[2][10]{};
  if (ok) for (int i = 0; i < 2; i++) sprintf_s(a[i], "#%02x%02x%02x", p[(i ? 5 : 1) * 4], p[(i ? 5 : 1) * 4 + 1], p[(i ? 5 : 1) * 4 + 2]);
  return std::string("{\"dark\":") + (WindowsDark() ? "true" : "false") + ",\"onDark\":\"" + a[0] + "\",\"onLight\":\"" + a[1] + "\"}";
}
void Frame(bool dark) { BOOL d = dark; DwmSetWindowAttribute(g_me, DWMWA_USE_IMMERSIVE_DARK_MODE, &d, sizeof d); SetClassLongPtr(g_me, GCLP_HBRBACKGROUND, (LONG_PTR)CreateSolidBrush(dark ? RGB(29, 29, 31) : RGB(244, 244, 246))); ComPtr<ICoreWebView2Controller2> c; if (g_view && SUCCEEDED(g_view.As(&c))) c->put_DefaultBackgroundColor(dark ? COREWEBVIEW2_COLOR{255, 29, 29, 31} : COREWEBVIEW2_COLOR{255, 244, 244, 246}); }

/* ---------- small jobs the page asks for ---------- */
std::string Screens() {
  std::string o; EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM l) -> BOOL { MONITORINFOEX i{}; i.cbSize = sizeof i; GetMonitorInfo(m, &i); DEVMODE d{}; d.dmSize = sizeof d; EnumDisplaySettings(i.szDevice, ENUM_CURRENT_SETTINGS, &d); auto& s = *(std::string*)l; s += (s.empty() ? "" : ",") + ("{\"w\":" + std::to_string(i.rcMonitor.right - i.rcMonitor.left) + ",\"h\":" + std::to_string(i.rcMonitor.bottom - i.rcMonitor.top) + ",\"hz\":" + std::to_string(d.dmDisplayFrequency) + ",\"main\":" + (i.dwFlags & MONITORINFOF_PRIMARY ? "true" : "false") + "}"); return TRUE; }, (LPARAM)&o); return "[" + o + "]";
}
std::vector<std::wstring> Choose(bool program) {
  std::vector<std::wstring> o; ComPtr<IFileOpenDialog> d; if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return o; FILEOPENDIALOGOPTIONS f; d->GetOptions(&f); d->SetOptions(f | FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM | (program ? 0 : FOS_ALLOWMULTISELECT));
  COMDLG_FILTERSPEC media[] = {{L"Videos and pictures", L"*.mp4;*.m4v;*.mov;*.wmv;*.avi;*.mkv;*.webm;*.jpg;*.jpeg;*.png;*.bmp;*.webp;*.jxr;*.tif;*.tiff"}, {L"Videos", L"*.mp4;*.m4v;*.mov;*.wmv;*.avi;*.mkv;*.webm"}, {L"Pictures", L"*.jpg;*.jpeg;*.png;*.bmp;*.webp;*.jxr;*.tif;*.tiff"}}, apps[] = {{L"Apps", L"*.exe"}}; if (program) d->SetFileTypes(1, apps); else d->SetFileTypes(3, media); d->SetTitle(program ? L"Choose an app" : L"Add to your library");
  if (FAILED(d->Show(g_me))) return o; ComPtr<IShellItemArray> r; DWORD n = 0; if (FAILED(d->GetResults(&r)) || FAILED(r->GetCount(&n))) return o; for (DWORD i = 0; i < n; i++) { ComPtr<IShellItem> s; PWSTR p; if (SUCCEEDED(r->GetItemAt(i, &s)) && SUCCEEDED(s->GetDisplayName(SIGDN_FILESYSPATH, &p))) { o.push_back(p); CoTaskMemFree(p); } } return o;
}
std::wstring AppName(const std::wstring& exe) {                                    // as Windows calls it: "Blender", not "blender.exe"
  DWORD z, n = GetFileVersionInfoSize(exe.c_str(), &z); std::wstring base = exe.substr(exe.rfind(L'\\') + 1); if (base.size() > 4) base.resize(base.size() - 4); if (!n) return base; std::vector<BYTE> b(n); struct { WORD l, c; }* t; UINT k; if (!GetFileVersionInfo(exe.c_str(), 0, n, b.data()) || !VerQueryValue(b.data(), L"\\VarFileInfo\\Translation", (void**)&t, &k) || k < 4) return base;
  wchar_t q[80]; swprintf_s(q, L"\\StringFileInfo\\%04x%04x\\FileDescription", t->l, t->c); wchar_t* s; if (!VerQueryValue(b.data(), q, (void**)&s, &k) || k < 2) return base; std::wstring r = s; while (!r.empty() && iswspace(r.back())) r.pop_back(); return r.empty() || r.size() > 60 ? base : r;
}
std::string One(const std::wstring& exe) { return "{\"exe\":" + Quoted(exe.substr(exe.rfind(L'\\') + 1)) + ",\"app\":" + Quoted(AppName(exe)) + "}"; }
std::string Apps() {                                                               // the programs with a window right now
  std::set<std::wstring> seen; EnumWindows([](HWND h, LPARAM l) -> BOOL { DWORD c = 0, pid = 0, n = MAX_PATH; if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER) || !GetWindowTextLength(h) || (GetWindowLongPtr(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) || (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &c, sizeof c)) && c)) return TRUE; GetWindowThreadProcessId(h, &pid); wchar_t b[MAX_PATH]; if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) { if (QueryFullProcessImageName(p, 0, b, &n)) ((std::set<std::wstring>*)l)->insert(b); CloseHandle(p); } return TRUE; }, (LPARAM)&seen);
  std::string o; for (auto& e : seen) { std::wstring n = e.substr(e.rfind(L'\\') + 1); if (n.starts_with(L"Backdrop") || !_wcsicmp(n.c_str(), L"explorer.exe") || !_wcsicmp(n.c_str(), L"ApplicationFrameHost.exe") || !_wcsicmp(n.c_str(), L"TextInputHost.exe")) continue; o += (o.empty() ? "" : ",") + One(e); } return "[" + o + "]";
}
struct Meter { ULONGLONG cpu = 0, at = 0; PDH_HQUERY q = nullptr; std::map<DWORD, PDH_HCOUNTER> video; } g_meter;
std::string Numbers(const std::vector<std::wstring>& pids) {                         // what the wallpaper costs right now: the controller and the players, not this window
  ULONGLONG cpu = 0, mem = 0; double dec = 0; if (!g_meter.q) PdhOpenQuery(nullptr, 0, &g_meter.q); std::map<DWORD, PDH_HCOUNTER> keep;
  for (auto& s : pids) { DWORD pid = wcstoul(s.c_str(), nullptr, 10); if (!pid) continue; if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) { FILETIME a, b, k, u; if (GetProcessTimes(p, &a, &b, &k, &u)) cpu += ((ULONGLONG)k.dwHighDateTime << 32) + k.dwLowDateTime + ((ULONGLONG)u.dwHighDateTime << 32) + u.dwLowDateTime; PROCESS_MEMORY_COUNTERS_EX m{}; if (GetProcessMemoryInfo(p, (PROCESS_MEMORY_COUNTERS*)&m, sizeof m)) mem += m.PrivateUsage; CloseHandle(p); }
    auto i = g_meter.video.find(pid); if (i != g_meter.video.end()) keep[pid] = i->second; else { PDH_HCOUNTER c; if (!PdhAddEnglishCounter(g_meter.q, (L"\\GPU Engine(pid_" + s + L"_*engtype_VideoDecode)\\Utilization Percentage").c_str(), 0, &c)) keep[pid] = c; } }
  for (auto& [pid, c] : g_meter.video) if (!keep.count(pid)) PdhRemoveCounter(c); g_meter.video = keep; PdhCollectQueryData(g_meter.q);
  for (auto& [pid, c] : keep) { DWORD size = 0, n = 0; if (PdhGetFormattedCounterArray(c, PDH_FMT_DOUBLE, &size, &n, nullptr) != (PDH_STATUS)PDH_MORE_DATA) continue; std::vector<BYTE> b(size); auto v = (PDH_FMT_COUNTERVALUE_ITEM*)b.data(); if (!PdhGetFormattedCounterArray(c, PDH_FMT_DOUBLE, &size, &n, v)) for (DWORD i = 0; i < n; i++) dec += v[i].FmtValue.doubleValue; }
  FILETIME f; GetSystemTimeAsFileTime(&f); ULONGLONG now = ((ULONGLONG)f.dwHighDateTime << 32) + f.dwLowDateTime; SYSTEM_INFO si; GetSystemInfo(&si); double c = g_meter.at && cpu >= g_meter.cpu ? 100. * (cpu - g_meter.cpu) / (now - g_meter.at) / si.dwNumberOfProcessors : -1; g_meter.cpu = cpu; g_meter.at = now;
  char b[200]; sprintf_s(b, "{\"t\":\"numbers\",\"cpu\":%.2f,\"dec\":%.1f,\"mb\":%.0f}", c, dec, mem / 1048576.); return b;
}
std::string Report() {                                                             // for a problem report: nothing that says who he is
  std::string o = "Backdrop " VERSION "\r\n"; auto rtl = (LONG(WINAPI*)(OSVERSIONINFOW*))GetProcAddress(GetModuleHandle(L"ntdll.dll"), "RtlGetVersion"); OSVERSIONINFOW v{sizeof v}; if (rtl) rtl(&v); o += "Windows " + std::to_string(v.dwMajorVersion) + "." + std::to_string(v.dwMinorVersion) + "." + std::to_string(v.dwBuildNumber) + "\r\nScreens " + Screens() + "\r\n";
  ComPtr<IDXGIFactory1> f; if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&f)))) { ComPtr<IDXGIAdapter1> a; for (UINT i = 0; f->EnumAdapters1(i, a.ReleaseAndGetAddressOf()) == S_OK; i++) { DXGI_ADAPTER_DESC1 d; a->GetDesc1(&d); LARGE_INTEGER drv{}; a->CheckInterfaceSupport(__uuidof(IDXGIDevice), &drv); o += "Graphics " + Narrow(d.Description) + ", driver " + std::to_string(HIWORD(drv.HighPart)) + "." + std::to_string(LOWORD(drv.HighPart)) + "." + std::to_string(HIWORD(drv.LowPart)) + "." + std::to_string(LOWORD(drv.LowPart)) + "\r\n"; } }
  std::string state = ReadAll(g_data + L"\\state.txt"); o += "\r\nSettings\r\n"; for (size_t a = 0; a < state.size();) { size_t b = state.find('\n', a); if (b == std::string::npos) b = state.size(); std::string l = state.substr(a, b - a); if (l.starts_with("set\t") || l.starts_with("rule\t") || l.starts_with("on\t")) o += l + "\r\n"; a = b + 1; }
  o += "\r\nLog\r\n" + ReadAll(g_data + L"\\log.txt"); std::string home = Narrow(Env(L"USERPROFILE", L"?")), user = Narrow(Env(L"USERNAME", L"?")); for (auto& [x, y] : {std::pair{home, std::string("(profile)")}, {user, std::string("(name)")}}) if (x.size() > 2) for (size_t p = 0; (p = o.find(x, p)) != std::string::npos; p += y.size()) o.replace(p, x.size(), y); return o;
}
void SaveReport() {
  ComPtr<IFileSaveDialog> d; if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return; COMDLG_FILTERSPEC t[] = {{L"Text", L"*.txt"}}; d->SetFileTypes(1, t); d->SetDefaultExtension(L"txt"); d->SetFileName(L"Backdrop report.txt"); d->SetTitle(L"Save a problem report"); if (FAILED(d->Show(g_me))) return;
  ComPtr<IShellItem> s; PWSTR p; if (FAILED(d->GetResult(&s)) || FAILED(s->GetDisplayName(SIGDN_FILESYSPATH, &p))) return; bool ok = WriteAll(p, Report()); Post(std::string("{\"t\":\"report\",\"ok\":") + (ok ? "true" : "false") + "}"); CoTaskMemFree(p);
}
void Go(const std::wstring& to) { if (g_test) { WriteAll(g_data + L"\\opened.txt", ReadAll(g_data + L"\\opened.txt") + Narrow(to) + "\n"); return; } ShellExecute(g_me, L"open", to.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }          // the tests only note it
void Reveal(const std::wstring& f) { std::wstring dir = f.substr(0, f.rfind(L'\\')); if (!Exists(f)) { ShellExecute(g_me, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL); return; } PIDLIST_ABSOLUTE p = ILCreateFromPath(f.c_str()); if (p) { SHOpenFolderAndSelectItems(p, 0, nullptr, 0); ILFree(p); } }
void Maximise() { ShowWindow(g_me, IsZoomed(g_me) ? SW_RESTORE : SW_MAXIMIZE); }
void Items() { Post("{\"t\":\"items\",\"items\":" + Library() + ",\"cache\":" + Quoted(ReadAll(g_engine + L"\\bin\\workshopcache.json")) + "}"); }
std::string List(const std::vector<std::wstring>& v) { std::string o; for (auto& f : v) o += (o.empty() ? "" : ",") + Quoted(f); return "[" + o + "]"; }

void Init() {
  if (g_reader.joinable()) g_reader.join(); else { g_library = Library(); g_coming.clear(); SteamFlush(); }          // a second time: the page crashed and was loaded again
  std::string own = ReadAll(g_data + L"\\library.json"); std::wstring lists = g_data + L"\\lists.txt"; bool made = Exists(lists);          // no playlists file yet: the page brings over the ones from Wallpaper Engine
  std::string c = "{\"t\":\"init\",\"own\":" + (own.empty() ? "null" : Quoted(own)) + ",\"items\":" + g_library + ",\"cache\":" + Quoted(ReadAll(g_engine + L"\\bin\\workshopcache.json")) + ",\"lists\":" + (made ? Quoted(ReadAll(lists)) : "null") + ",\"config\":" + (own.empty() || !made || !Exists(g_data + L"\\options.txt") ? Quoted(ReadAll(g_engine + L"\\config.json")) : "\"\"") + ",\"engine\":" + (g_engine.empty() ? "false" : "true") + ",\"key\":" + (g_key.empty() ? "false" : "true") + ",\"looks\":" + Looks() + ",\"screens\":" + Screens() + ",\"max\":" + (IsZoomed(g_me) ? "true" : "false") + ",\"version\":\"" VERSION "\"}";
  g_library.clear(); Post(c); AskState();
}
void OnPage(const std::wstring& all, ICoreWebView2WebMessageReceivedEventArgs* args) {
  size_t a = all.find(L'\n'), b = all.find(L'\n', a + 1); if (a == std::wstring::npos) return; g_seen = wcstoul(all.c_str(), nullptr, 10); std::wstring w = all.substr(a + 1, b == std::wstring::npos ? b : b - a - 1), rest = b == std::wstring::npos ? L"" : all.substr(b + 1); auto rows = [&] { return Split(rest, L'\n'); };
  if (w == L"ready") { g_ready = true; Init(); }
  else if (w == L"do") { if (!Order(rest)) Post("{\"t\":\"gone\"}"); }
  else if (w == L"tell") AskState();
  else if (w == L"save") WriteAll(g_data + L"\\library.json", Narrow(rest));
  else if (w == L"facts") Post("{\"t\":\"facts\",\"f\":" + Facts(rows()) + "}");
  else if (w == L"stills") Stills(rows());
  else if (w == L"min") ShowWindow(g_me, SW_MINIMIZE);
  else if (w == L"max") Maximise();
  else if (w == L"close") PostMessage(g_me, WM_CLOSE, 0, 0);
  else if (w == L"maxrect") { auto c = Split(rest, L' '); if (c.size() == 4) { g_maxRect = {_wtoi(c[0].c_str()), _wtoi(c[1].c_str()), _wtoi(c[2].c_str()), _wtoi(c[3].c_str())}; SetWindowPos(g_maxb, HWND_TOP, g_maxRect.left, g_maxRect.top, g_maxRect.right, g_maxRect.bottom, SWP_NOACTIVATE | (g_maxRect.right ? SWP_SHOWWINDOW : SWP_HIDEWINDOW)); } }
  else if (w == L"theme") Frame(rest == L"dark" || (rest != L"light" && WindowsDark()));
  else if (w == L"add") { PostMessage(g_me, WM_BD_TASK, 1, 0); }
  else if (w == L"app") { PostMessage(g_me, WM_BD_TASK, 2, 0); }
  else if (w == L"report") { PostMessage(g_me, WM_BD_TASK, 3, 0); }
  else if (w == L"apps") Post("{\"t\":\"apps\",\"apps\":" + Apps() + "}");
  else if (w == L"numbers") Post(Numbers(Split(rest, L' ')));
  else if (w == L"reveal") Reveal(rest);
  else if (w == L"steam") { if (!rest.empty() && rest.size() < 20 && std::all_of(rest.begin(), rest.end(), iswdigit)) Go(L"steam://url/CommunityFilePage/" + rest); }
  else if (w == L"shop") { size_t c = rest.find(L'\n'); if (c != std::wstring::npos) Shop(g_seen, rest.substr(0, c), Narrow(rest.substr(c + 1))); }
  else if (w == L"key") { if (rest.size() == 32 && std::all_of(rest.begin(), rest.end(), iswxdigit)) TryKey(Narrow(rest)); }
  else if (w == L"sub" || w == L"unsub" || w == L"off" || w == L"keep") {          // off: removed once he can't undo it any more (then unsub follows, or the window closes)
    unsigned long long id = _wcstoui64(rest.c_str(), nullptr, 10); if (!id || !std::all_of(rest.begin(), rest.end(), iswdigit)) return; if (w == L"off") { std::erase(g_off, id); g_off.push_back(id); } else if (w == L"keep") std::erase(g_off, id); else SteamDo(id, w == L"sub");
  }
  else if (w == L"items") { g_stampLib = StampOf(); Items(); }
  else if (w == L"keyoff") { g_key.clear(); DeleteFile(KeyFile().c_str()); }
  else if (w == L"keypage") Go(L"https://steamcommunity.com/dev/apikey");
  else if (w == L"coming") { std::map<std::wstring, int> now; for (auto& i : Split(rest, L' ')) if (!i.empty() && i.size() < 20 && std::all_of(i.begin(), i.end(), iswdigit)) now[i] = g_coming.count(i) ? g_coming[i] : 0; g_coming = now; if (now.empty()) KillTimer(g_me, T_WATCH); else SetTimer(g_me, T_WATCH, 1000, nullptr); }
  else if (w == L"stopother") { if (!g_engine.empty()) ShellExecute(g_me, L"open", (g_engine + L"\\wallpaper64.exe").c_str(), L"-control stop", g_engine.c_str(), SW_HIDE); }
  else if (w == L"drop") {
    ComPtr<ICoreWebView2WebMessageReceivedEventArgs2> a2; ComPtr<ICoreWebView2ObjectCollectionView> v; UINT32 n = 0; std::vector<std::wstring> f; if (FAILED(args->QueryInterface(IID_PPV_ARGS(&a2))) || FAILED(a2->get_AdditionalObjects(&v)) || !v || FAILED(v->get_Count(&n))) return;
    for (UINT32 i = 0; i < n; i++) { ComPtr<IUnknown> u; ComPtr<ICoreWebView2File> x; PWSTR p = nullptr; if (SUCCEEDED(v->GetValueAtIndex(i, &u)) && u && SUCCEEDED(u.As(&x)) && SUCCEEDED(x->get_Path(&p)) && p) { f.push_back(p); CoTaskMemFree(p); } } Post("{\"t\":\"picked\",\"files\":" + List(f) + "}");
  }
}

/* ---------- the frame ---------- */
UINT Dpi() { return GetDpiForWindow(g_me); }
int FrameH(UINT d) { return GetSystemMetricsForDpi(SM_CYSIZEFRAME, d) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, d); }
void Layout() { RECT r; GetClientRect(g_me, &r); if (g_view && r.right) g_view->put_Bounds(r); int g = MulDiv(5, Dpi(), 96); SetWindowPos(g_grip, HWND_TOP, 0, 0, r.right, g, SWP_NOACTIVATE | (IsZoomed(g_me) ? SWP_HIDEWINDOW : SWP_SHOWWINDOW)); }
LRESULT CALLBACK GripProc(HWND h, UINT m, WPARAM w, LPARAM l) {                    // the top edge: the pages cover it, so this thin strip does the resizing
  if (m == WM_NCHITTEST) { RECT r; GetWindowRect(h, &r); int x = GET_X_LPARAM(l), c = MulDiv(12, Dpi(), 96); return x < r.left + c ? HTTOPLEFT : x >= r.right - c ? HTTOPRIGHT : HTTOP; } if (m == WM_NCLBUTTONDOWN || m == WM_NCLBUTTONDBLCLK) return SendMessage(g_me, m, w, l); return DefWindowProc(h, m, w, l);
}
void MaxHot(bool on) { if (on != g_maxHot) { g_maxHot = on; Post(std::string("{\"t\":\"maxhot\",\"on\":") + (on ? "true" : "false") + "}"); } }
LRESULT CALLBACK MaxProc(HWND h, UINT m, WPARAM w, LPARAM l) {                     // over the maximise button, so that Windows offers its snap layouts there
  switch (m) { case WM_NCHITTEST: return HTMAXBUTTON; case WM_NCMOUSEMOVE: { MaxHot(true); TRACKMOUSEEVENT t{sizeof t, TME_LEAVE | TME_NONCLIENT, h, 0}; TrackMouseEvent(&t); break; } case WM_NCMOUSELEAVE: MaxHot(false); break; case WM_NCLBUTTONDOWN: case WM_NCLBUTTONDBLCLK: return 0; case WM_NCLBUTTONUP: MaxHot(false); Maximise(); return 0; } return DefWindowProc(h, m, w, l);
}
void SavePlace() { if (g_test) return; WINDOWPLACEMENT p{sizeof p}; if (GetWindowPlacement(g_me, &p)) { char b[120]; sprintf_s(b, "%ld %ld %ld %ld %d", p.rcNormalPosition.left, p.rcNormalPosition.top, p.rcNormalPosition.right, p.rcNormalPosition.bottom, IsZoomed(g_me) || (IsIconic(g_me) && (p.flags & WPF_RESTORETOMAXIMIZED))); WriteAll(g_data + L"\\window.txt", b); } }
LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_NCCALCSIZE: {                                                          // no title bar: the page draws it. The other three edges stay Windows' own
      if (!w) break; auto& r = ((NCCALCSIZE_PARAMS*)l)->rgrc[0]; LONG top = r.top; LRESULT v = DefWindowProc(h, m, w, l); if (v) return v; r.top = top; if (!IsZoomed(h)) return 0; r.top += FrameH(GetDpiForWindow(h));
      HMONITOR mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST); MONITORINFO i{sizeof i}; GetMonitorInfo(mon, &i); for (UINT e : {ABE_BOTTOM, ABE_TOP, ABE_LEFT, ABE_RIGHT}) { APPBARDATA a{sizeof a}; a.uEdge = e; a.rc = i.rcMonitor; if (!SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &a)) continue; if (e == ABE_BOTTOM) r.bottom -= 2; else if (e == ABE_TOP) r.top += 2; else if (e == ABE_LEFT) r.left += 2; else r.right -= 2; }      // a hidden taskbar must still come up at its edge
      return 0; }
    case WM_NCHITTEST: { LRESULT v = DefWindowProc(h, m, w, l); return v; }
    case WM_GETMINMAXINFO: { UINT d = GetDpiForWindow(h); ((MINMAXINFO*)l)->ptMinTrackSize = {MulDiv(480, d, 96), MulDiv(420, d, 96)}; return 0; }
    case WM_SIZE: if (g_view) g_view->put_IsVisible(w != SIZE_MINIMIZED); if (w != SIZE_MINIMIZED) { Layout(); Post(std::string("{\"t\":\"max\",\"on\":") + (w == SIZE_MAXIMIZED ? "true" : "false") + "}"); } return 0;
    case WM_MOVE: if (g_view) g_view->NotifyParentWindowPositionChanged(); return 0;
    case WM_DPICHANGED: { auto r = (RECT*)l; SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_SETFOCUS: if (g_view) g_view->MoveFocus(0); return 0;
    case WM_ACTIVATE: if (LOWORD(w) != WA_INACTIVE && g_ready) { ULONGLONG s = StampOf(); if (s != g_stampLib) { g_stampLib = s; Items(); } AskState(); } break;             // Steam may have brought something new
    case WM_TIMER: if (w == T_WATCH) Watch(); return 0;
    case WM_SETTINGCHANGE: if (l && !wcscmp((PCWSTR)l, L"ImmersiveColorSet")) Post("{\"t\":\"looks\",\"looks\":" + Looks() + "}"); return 0;
    case WM_DISPLAYCHANGE: Post("{\"t\":\"screens\",\"screens\":" + Screens() + "}"); return 0;
    case WM_BD_STEAM: SteamTold(w, l); return 0;
    case WM_BD_CHANGED: AskState(); return 0;
    case WM_BD_SHOW: if (IsIconic(h)) ShowWindow(h, SW_RESTORE); SetForegroundWindow(h); return 0;
    case WM_BD_STILL: Post("{\"t\":\"still\",\"n\":" + std::to_string(w) + ",\"ok\":" + (l ? "true" : "false") + "}"); return 0;
    case WM_BD_TASK: if (w == 0) { auto s = (std::string*)l; Post(*s); delete s; } else if (w == 1) { auto f = Choose(false); if (!f.empty()) Post("{\"t\":\"picked\",\"files\":" + List(f) + "}"); } else if (w == 2) { auto f = Choose(true); Post("{\"t\":\"app\",\"app\":" + (f.empty() ? "null" : One(f[0])) + "}"); }
      else if (w == 4) { auto k = (std::pair<int, std::string>*)l; bool ok = k->first == 200 && KeepKey(k->second); if (ok) g_key = k->second; SecureZeroMemory(k->second.data(), k->second.size()); Post("{\"t\":\"key\",\"ok\":" + std::string(ok ? "true" : "false") + ",\"code\":" + std::to_string(k->first) + "}"); delete k; } else SaveReport(); return 0;
    case WM_COPYDATA: { auto c = (COPYDATASTRUCT*)l; if (c->dwData != 0x4245) return FALSE; Post("{\"t\":\"state\",\"n\":" + std::to_string(g_seen) + ",\"s\":" + std::string((char*)c->lpData, c->cbData) + "}"); return TRUE; }
    case WM_CLOSE: SavePlace(); ShowWindow(h, SW_HIDE); SteamFlush(); if (g_view) g_view->Close(); DestroyWindow(h); return 0;
    case WM_ENDSESSION: if (w) SavePlace(); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
  }
  return DefWindowProc(h, m, w, l);
}

template <class I, class F> ComPtr<I> On(F f) { return Callback<I>(f); }
void Failed(const wchar_t* why) {
  if (g_test) { wprintf(L"%s\n", why); PostQuitMessage(1); return; } if (MessageBox(g_me, (std::wstring(why) + L"\n\nYour wallpaper isn't affected. This window needs Microsoft Edge WebView2, which is normally part of Windows 11. Open Microsoft's page to install it?").c_str(), L"Backdrop", MB_YESNO | MB_ICONWARNING) == IDYES) ShellExecute(g_me, L"open", L"https://developer.microsoft.com/microsoft-edge/webview2/", nullptr, nullptr, SW_SHOWNORMAL); PostQuitMessage(1);
}
void MakeView(ICoreWebView2Environment* env) {
  HRESULT hr = env->CreateCoreWebView2Controller(g_me, On<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>([](HRESULT hr, ICoreWebView2Controller* c) -> HRESULT {
    if (FAILED(hr) || !c) { Failed(L"The window could not be drawn."); return S_OK; } g_view = c; if (FAILED(c->get_CoreWebView2(&g_web)) || FAILED(g_web.As(&g_web3))) { Failed(L"The Edge component on this PC is too old."); return S_OK; }
    ComPtr<ICoreWebView2Settings> s; g_web->get_Settings(&s); s->put_IsStatusBarEnabled(FALSE); s->put_AreHostObjectsAllowed(FALSE); s->put_IsZoomControlEnabled(FALSE); s->put_IsBuiltInErrorPageEnabled(FALSE); s->put_AreDefaultScriptDialogsEnabled(FALSE); s->put_AreDevToolsEnabled(g_test); ComPtr<ICoreWebView2Settings3> s3; ComPtr<ICoreWebView2Settings4> s4; ComPtr<ICoreWebView2Settings5> s5; ComPtr<ICoreWebView2Settings6> s6; ComPtr<ICoreWebView2Settings8> s8; ComPtr<ICoreWebView2Settings9> s9;
    if (SUCCEEDED(s.As(&s3))) s3->put_AreBrowserAcceleratorKeysEnabled(FALSE); if (SUCCEEDED(s.As(&s4))) { s4->put_IsPasswordAutosaveEnabled(FALSE); s4->put_IsGeneralAutofillEnabled(FALSE); } if (SUCCEEDED(s.As(&s5))) s5->put_IsPinchZoomEnabled(FALSE); if (SUCCEEDED(s.As(&s6))) s6->put_IsSwipeNavigationEnabled(FALSE); if (SUCCEEDED(s.As(&s8))) s8->put_IsReputationCheckingRequired(FALSE); if (SUCCEEDED(s.As(&s9))) s9->put_IsNonClientRegionSupportEnabled(TRUE);
    CreateDirectory((g_data + L"\\Pictures").c_str(), nullptr); CreateDirectory((g_data + L"\\Copies").c_str(), nullptr); g_web3->SetVirtualHostNameToFolderMapping(L"ui.backdrop", (g_exe + L"ui").c_str(), 2); g_web3->SetVirtualHostNameToFolderMapping(L"pics.backdrop", (g_data + L"\\Pictures").c_str(), 2); g_web3->SetVirtualHostNameToFolderMapping(L"copies.backdrop", (g_data + L"\\Copies").c_str(), 2); MapDrives();
    EventRegistrationToken t; g_web->add_WebMessageReceived(On<ICoreWebView2WebMessageReceivedEventHandler>([](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* a) -> HRESULT { PWSTR from = nullptr, p = nullptr; a->get_Source(&from); bool ours = from && !wcsncmp(from, L"https://ui.backdrop/", 20); CoTaskMemFree(from); if (ours && SUCCEEDED(a->TryGetWebMessageAsString(&p)) && p) { std::wstring s = p; CoTaskMemFree(p); OnPage(s, a); } return S_OK; }).Get(), &t);
    g_web->add_NavigationStarting(On<ICoreWebView2NavigationStartingEventHandler>([](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* a) -> HRESULT { PWSTR p = nullptr; a->get_uri(&p); if (!p || wcsncmp(p, L"https://ui.backdrop/", 20)) a->put_Cancel(TRUE); CoTaskMemFree(p); return S_OK; }).Get(), &t);      // this window shows our own pages and nothing else
    g_web->add_NewWindowRequested(On<ICoreWebView2NewWindowRequestedEventHandler>([](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT { a->put_Handled(TRUE); return S_OK; }).Get(), &t);
    g_web->add_ProcessFailed(On<ICoreWebView2ProcessFailedEventHandler>([](ICoreWebView2* w, ICoreWebView2ProcessFailedEventArgs* a) -> HRESULT { int k = 0; a->get_ProcessFailedKind(&k); if (k == 1 && ++g_failed < 4) { g_ready = false; w->Reload(); } else if (k == 0) PostMessage(g_me, WM_CLOSE, 0, 0); return S_OK; }).Get(), &t);      // the page crashed: load it again
    Frame(WindowsDark()); Layout(); SetWindowPos(g_maxb, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); g_web->Navigate(L"https://ui.backdrop/index.html"); if (GetForegroundWindow() == g_me) c->MoveFocus(0); return S_OK; }).Get());
  if (FAILED(hr)) Failed(L"The window could not be drawn.");
}
void Place() {                                                                     // where it was, if that is still on a screen
  std::wstring t = Env(L"BACKDROP_WINDOW", L""); int v[5]{}; if (g_test) { if (swscanf_s(t.c_str(), L"%d,%d,%d,%d", v, v + 1, v + 2, v + 3) == 4) SetWindowPos(g_me, nullptr, v[0], v[1], v[2], v[3], SWP_NOZORDER | SWP_NOACTIVATE); ShowWindow(g_me, SW_SHOWNOACTIVATE); return; }
  std::string s = ReadAll(g_data + L"\\window.txt"); bool known = sscanf_s(s.c_str(), "%d %d %d %d %d", v, v + 1, v + 2, v + 3, v + 4) == 5; RECT r{v[0], v[1], v[2], v[3]}; HMONITOR m = known ? MonitorFromRect(&r, MONITOR_DEFAULTTONULL) : nullptr; int show = known && v[4] ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
  if (!m) { POINT p; GetCursorPos(&p); m = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST); MONITORINFO i{sizeof i}; GetMonitorInfo(m, &i); SetWindowPos(g_me, nullptr, i.rcWork.left, i.rcWork.top, 100, 100, SWP_NOZORDER | SWP_NOACTIVATE); UINT d = Dpi(); long ww = i.rcWork.right - i.rcWork.left, wh = i.rcWork.bottom - i.rcWork.top, w = std::min<long>(MulDiv(1240, d, 96), ww * 94 / 100), h = std::min<long>(MulDiv(820, d, 96), wh * 92 / 100); r = {i.rcWork.left + (ww - w) / 2, i.rcWork.top + (wh - h) / 2, 0, 0}; r.right = r.left + w; r.bottom = r.top + h; }
  WINDOWPLACEMENT p{sizeof p}; p.showCmd = show; p.rcNormalPosition = r; SetWindowPlacement(g_me, &p); SetForegroundWindow(g_me);
}
}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
  g_began = GetTickCount64(); g_inst = inst; SetErrorMode(SEM_FAILCRITICALERRORS); wchar_t b[MAX_PATH * 2]; GetModuleFileName(nullptr, b, _countof(b)); g_exe = b; g_exe.resize(g_exe.rfind(L'\\') + 1); g_ctl = Env(L"BACKDROP_NAME", L"BackdropController"); g_test = !Env(L"BACKDROP_WINDOW", L"").empty(); g_data = Env(L"BACKDROP_DATA", L""); if (g_data.empty()) g_data = Env(L"LOCALAPPDATA", L".") + L"\\Backdrop"; CreateDirectory(g_data.c_str(), nullptr);
  auto engine = [] { g_steams = SteamFolders(); for (auto& s : g_steams) { std::wstring we = s + L"\\steamapps\\common\\wallpaper_engine"; if (g_engine.empty() && Exists(we + L"\\wallpaper64.exe")) g_engine = we; } };
  int n = 0; if (auto a = CommandLineToArgvW(GetCommandLine(), &n); a && n > 2 && !wcscmp(a[1], L"steam")) { BeGentle(); engine(); return SteamWork(g_engine, g_steams.empty() ? L"" : g_steams[0], {a + 2, a + n}); }
  std::wstring cls = g_ctl + L"Window"; HANDLE one = CreateMutex(nullptr, TRUE, (L"Local\\" + cls).c_str()); if (GetLastError() == ERROR_ALREADY_EXISTS) { if (HWND h = FindWindow(cls.c_str(), nullptr)) { DWORD pid; GetWindowThreadProcessId(h, &pid); AllowSetForegroundWindow(pid); PostMessage(h, WM_BD_SHOW, 0, 0); } return 0; }
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return 1; g_job = CreateJobObject(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION j{}; j.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE; SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &j, sizeof j);
  g_reader = std::thread([engine] { g_key = LoadKey(); engine(); for (auto& s : g_steams) { std::wstring shop = s + L"\\steamapps\\workshop\\content\\431960"; if (Exists(shop)) g_shops.push_back(shop); } g_library = Library(); g_stampLib = StampOf(); });        // read while the browser part starts

  bool dark = WindowsDark(); WNDCLASSEX wc{sizeof wc}; wc.lpfnWndProc = Proc; wc.hInstance = inst; wc.lpszClassName = cls.c_str(); wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hbrBackground = CreateSolidBrush(dark ? RGB(29, 29, 31) : RGB(244, 244, 246)); LoadIconMetric(inst, MAKEINTRESOURCE(IDI_BACKDROP), LIM_LARGE, &wc.hIcon); LoadIconMetric(inst, MAKEINTRESOURCE(IDI_BACKDROP), LIM_SMALL, &wc.hIconSm); RegisterClassEx(&wc);
  wc.hbrBackground = nullptr; wc.lpfnWndProc = GripProc; wc.lpszClassName = L"BackdropGrip"; RegisterClassEx(&wc); wc.lpfnWndProc = MaxProc; wc.lpszClassName = L"BackdropMax"; RegisterClassEx(&wc);
  g_me = CreateWindowEx(g_test ? WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW : 0, cls.c_str(), L"Backdrop", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, 0, 800, 600, nullptr, nullptr, inst, nullptr); if (!g_me) return 1;
  for (auto [h, c] : {std::pair{&g_grip, L"BackdropGrip"}, {&g_maxb, L"BackdropMax"}}) { *h = CreateWindowEx(WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP, c, L"", WS_CHILD, 0, 0, 0, 0, g_me, nullptr, inst, nullptr); SetLayeredWindowAttributes(*h, 0, 255, LWA_ALPHA); }
  Frame(dark); Place(); UpdateWindow(g_me);

  std::wstring extra = Env(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", L""); SetEnvironmentVariable(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", (extra + L" --disable-features=msSmartScreenProtection,msEdgeSidebarV2,Translate,OptimizationHints,MediaRouter" + (g_test ? L",CalculateNativeWinOcclusion" : L"") + L" --disable-background-networking --disable-component-update --autoplay-policy=no-user-gesture-required").c_str());
  HMODULE dll = LoadLibraryEx((g_exe + L"WebView2Loader.dll").c_str(), nullptr, 0); auto make = dll ? (CreateWebView2)GetProcAddress(dll, "CreateCoreWebView2EnvironmentWithOptions") : nullptr;
  if (!make || FAILED(make(nullptr, (g_data + L"\\Window").c_str(), nullptr, On<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT { if (FAILED(hr) || !env) Failed(L"The window could not be opened."); else MakeView(env); return S_OK; }).Get()))) Failed(L"The window could not be opened.");
  MSG m; while (GetMessage(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessage(&m); }
  if (g_reader.joinable()) g_reader.join(); g_web3.Reset(); g_web.Reset(); g_view.Reset(); CloseHandle(one); TerminateProcess(GetCurrentProcess(), 0); return 0;
}
