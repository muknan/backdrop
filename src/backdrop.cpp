// Backdrop: the small part that always runs. It holds no video code at all: it knows when the desktop can be seen, starts
// and ends players, keeps a still picture on the desktop while no player runs, remembers what plays and how it looks, and
// has lighter copies made. Woken only by Windows, never polling.
//
//   Backdrop.exe [start | play <file> | playlist <name> | next | prev | pause | resume | toggle | off | on | set <name> <value> | exit]
//
// Without words it opens the window; "start" doesn't. A second start passes its words to the one already running.
#include "common.h"
#include <shellapi.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <wtsapi32.h>
#include <ntsecapi.h>
#include <map>
#include <random>
#include <set>
#include <memory>
#include <atomic>
#include <thread>
#include "resource.h"

namespace {

/* ---------- settings from the environment, used only by the tests ---------- */

const std::wstring kClass = Env(L"BACKDROP_NAME", L"BackdropController"), kDesk = Env(L"BACKDROP_TEST_DESKTOP", L"");
const UINT kPark = (UINT)_wtoi(Env(L"BACKDROP_PARK_MS", L"60000").c_str());        // covered this long: the video process ends
const UINT kCopy = (UINT)_wtoi(Env(L"BACKDROP_COPY_MS", L"3000").c_str());         // on the desktop this long: a lighter copy is made. 0 = never
const UINT kMinute = (UINT)_wtoi(Env(L"BACKDROP_MINUTE_MS", L"60000").c_str());    // how long a playlist's minute lasts
constexpr UINT kSettle = 120, kRest = 1500; const UINT kGiveUp = (UINT)_wtoi(Env(L"BACKDROP_GIVEUP_MS", L"15000").c_str());          // no picture by then: once more, and then it is given up
constexpr UINT WM_TRAY = WM_APP + 1, WM_ASK = WM_APP + 3;                           // WM_ASK: how things stand, for the tests
enum Timer : UINT_PTR { T_LOOK = 1, T_PARK, T_FADE, T_DESK, T_SLOW, T_RETRY, T_SURE, T_SAVE, T_COPY, T_REST, T_SWAP, T_ROUND, T_ICONS, T_PAINT, T_POINTER };

struct Paper { std::wstring id, title, file, list; };                               // list: the playlist it was shown by, if any
using Settings = std::map<std::string, std::string>;
struct Rule { std::wstring exe, name; bool front = false, mute = false; std::wstring list; };          // while this program is open (or in front): stop, only be quiet, or play that playlist

HWND g_me, g_window, g_panel; HINSTANCE g_inst; HANDLE g_job; UINT g_shellHook, g_taskbarCreated; NOTIFYICONDATA g_tray{}; bool g_told = false;
std::wstring g_dir; Paper g_now; std::vector<Paper> g_past;                         // what plays, and what this desktop showed before
Settings g_set; std::map<std::string, Settings> g_papers; std::map<std::string, int> g_used; std::vector<Rule> g_rules;
bool g_on = true, g_userPaused = false, g_locked = false, g_dark = false, g_saver = false, g_battery = false, g_away = false, g_asleep = false, g_otherApp = false, g_mute = false, g_game = false; std::wstring g_stopFor, g_listFor;
std::wstring g_trouble; int g_crashes = 0; ULONGLONG g_firstCrash = 0; std::set<std::wstring> g_bad; Paper g_failed; const char* g_failedHow = ""; std::wstring g_slow; int g_fails = 0;

/* ---------- the app's settings and how they start out ---------- */
const Settings kDefault{{"theme", "windows"}, {"fps", "30"}, {"change", "fade"}, {"away", "play"}, {"battery", "saver"}, {"sound", "0"}, {"volume", "40"}, {"quiet", "1"}, {"limit", "10"}, {"mature", "0"}, {"icons", "show"}, {"iconsafter", "5"}, {"iconsback", "move"}, {"pointer", "0"}, {"typing", "0"}, {"accent", "0"}, {"lock", "0"},
  {"key.next", "Ctrl + Alt + Right"}, {"key.prev", "Ctrl + Alt + Left"}, {"key.pause", "Ctrl + Alt + Space"}, {"key.open", "Ctrl + Alt + B"}, {"key.mute", ""}, {"key.icons", ""}, {"key.onoff", ""}};
std::string Get(const std::string& k) { auto i = g_set.find(k); if (i != g_set.end()) return i->second; auto d = kDefault.find(k); return d == kDefault.end() ? "" : d->second; }
const Settings& Own(const std::wstring& id) { static const Settings none; auto i = g_papers.find(Narrow(id)); return i == g_papers.end() ? none : i->second; }
double Num(const Settings& s, const char* k, double d) { auto i = s.find(k); return i == s.end() ? d : atof(i->second.c_str()); }

void Log(const wchar_t* f, ...) {                                                  // kept small: one file, started again at 256 KB
  wchar_t b[1024]; va_list a; va_start(a, f); _vsnwprintf_s(b, _TRUNCATE, f, a); va_end(a);
  SYSTEMTIME t; GetLocalTime(&t); char line[1400]; int n = sprintf_s(line, "%04d-%02d-%02d %02d:%02d:%02d.%03d %s\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, Narrow(b).c_str());
  HANDLE h = CreateFile((g_dir + L"\\log.txt").c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return;
  LARGE_INTEGER s; GetFileSizeEx(h, &s); if (s.QuadPart > 256 * 1024) { SetFilePointer(h, 0, nullptr, FILE_BEGIN); SetEndOfFile(h); } else SetFilePointer(h, 0, nullptr, FILE_END);
  DWORD w; WriteFile(h, line, (DWORD)n, &w, nullptr); CloseHandle(h);
}
bool Exists(const std::wstring& f) { DWORD a = GetFileAttributes(f.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
std::string ReadAll(const std::wstring& f) {
  std::string s; HANDLE h = CreateFile(f.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return s;
  LARGE_INTEGER z{}; GetFileSizeEx(h, &z); s.resize((size_t)std::min<LONGLONG>(z.QuadPart, 4 << 20)); DWORD n = 0; if (!ReadFile(h, s.data(), (DWORD)s.size(), &n, nullptr)) n = 0; s.resize(n); CloseHandle(h); return s;
}
void WriteAll(const std::wstring& to, const std::string& s) {                      // never half a file, whatever happens
  std::wstring tmp = to + L".new"; HANDLE h = CreateFile(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return;
  DWORD w; BOOL ok = WriteFile(h, s.data(), (DWORD)s.size(), &w, nullptr) && w == s.size(); CloseHandle(h); if (ok) MoveFileEx(tmp.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING); else DeleteFile(tmp.c_str());
}
std::vector<std::string> Split(const std::string& s, char by) { std::vector<std::string> o; size_t a = 0; for (size_t b; (b = s.find(by, a)) != std::string::npos; a = b + 1) o.push_back(s.substr(a, b - a)); o.push_back(s.substr(a)); return o; }
std::string Line(const Paper& p) { return Narrow(p.id) + "\t" + Narrow(p.file) + "\t" + Narrow(p.title) + (p.list.empty() ? "" : "\t" + Narrow(p.list)); }
Paper Unline(const std::vector<std::string>& c, size_t i) { return c.size() > i + 2 ? Paper{Widen(c[i]), Widen(c[i + 2]), Widen(c[i + 1]), c.size() > i + 3 ? Widen(c[i + 3]) : L""} : Paper{}; }
std::string Pairs(const Settings& s) { std::string o; for (auto& [k, v] : s) o += (o.empty() ? "" : ";") + k + "=" + v; return o; }
Settings Unpairs(const std::string& s) { Settings o; for (auto& p : Split(s, ';')) { size_t e = p.find('='); if (e != std::string::npos && e) o[p.substr(0, e)] = p.substr(e + 1); } return o; }
Rule ToRule(const std::vector<std::string>& c, size_t i) { return c.size() > i + 3 ? Rule{Widen(c[i]), Widen(c[i + 1]), c[i + 2] == "front", c[i + 3] == "mute", c[i + 3].starts_with("list:") ? Widen(c[i + 3].substr(5)) : L""} : Rule{}; }
std::string Line(const Rule& r) { return Narrow(r.exe) + "\t" + Narrow(r.name) + "\t" + (r.front ? "front" : "open") + "\t" + (r.mute ? "mute" : r.list.empty() ? "stop" : "list:" + Narrow(r.list)); }

/* ---------- playlists: written by the window, run by this part ---------- */
constexpr int kDaily = 1440, kSignIn = -1;                                         // every so many minutes; 0 only by Next
struct List { std::wstring id, name; std::vector<Paper> items; int every = 30, from = -1, until = -1; bool shuffle = true; };
std::vector<List> g_lists; std::map<std::wstring, std::set<std::wstring>> g_seen; std::map<std::wstring, std::wstring> g_last;        // shown in this round, and shown last, by playlist
long long g_due = 0; std::wstring g_slot, g_by; Paper g_before; std::string g_signIn; int g_testHour = -1; bool g_auto = false; std::wstring g_rolled;       // slot: whose hours these are. by: the playlist that took over by its hours, before: what was on until then
List* ListOf(const std::wstring& id) { if (!id.empty()) for (auto& l : g_lists) if (l.id == id) return &l; return nullptr; }
void ReadLists(const std::string& s) {
  g_lists.clear(); for (auto& l : Split(s, '\n')) { auto c = Split(l, '\t');
    if (c[0] == "list" && c.size() > 6 && !c[1].empty()) { List n; n.id = Widen(c[1]); n.name = Widen(c[2]); n.every = std::clamp(atoi(c[3].c_str()), kSignIn, kDaily); n.shuffle = c[4] == "1"; n.from = atoi(c[5].c_str()); n.until = atoi(c[6].c_str()); if (n.from < 0 || n.from > 23 || n.until < 0 || n.until > 23 || n.from == n.until) n.from = n.until = -1; g_lists.push_back(std::move(n)); }
    else if (c[0] == "item" && !g_lists.empty()) { Paper p = Unline(c, 1); p.list = g_lists.back().id; if (!p.file.empty()) g_lists.back().items.push_back(std::move(p)); } }
}

std::string PaintNote(); void PaintWas(const std::string& what, const std::string& key); void FadeIcons(); void PaintSoon(UINT ms); void Pointer(); void Changed();          // in extras.h and pointer.h
void Save() {
  KillTimer(g_me, T_SAVE); std::string s = "now\t" + Line(g_now) + "\non\t" + (g_on ? "1" : "0") + "\n"; for (auto& [k, v] : g_set) s += "set\t" + k + "\t" + v + "\n";
  for (auto& [k, v] : g_papers) if (!v.empty()) s += "paper\t" + k + "\t" + Pairs(v) + "\n"; for (auto& [k, v] : g_used) s += "used\t" + k + "\t" + std::to_string(v) + "\n"; for (auto& r : g_rules) s += "rule\t" + Line(r) + "\n"; for (auto& p : g_past) s += "past\t" + Line(p) + "\n";
  s += PaintNote() + "due\t" + std::to_string(g_due) + "\nsignin\t" + g_signIn + "\nhours\t" + Narrow(g_slot) + "\t" + Narrow(g_by) + "\n"; if (!g_before.file.empty()) s += "before\t" + Line(g_before) + "\n";
  for (auto& [k, v] : g_seen) if (ListOf(k) && !v.empty()) { s += "seen\t" + Narrow(k); for (auto& i : v) s += "\t" + Narrow(i); s += "\n"; } for (auto& [k, v] : g_last) if (ListOf(k)) s += "last\t" + Narrow(k) + "\t" + Narrow(v) + "\n";
  WriteAll(g_dir + L"\\state.txt", s);
}
void SaveSoon() { SetTimer(g_me, T_SAVE, 400, nullptr); }

void Load() {
  ReadLists(ReadAll(g_dir + L"\\lists.txt"));
  for (auto& l : Split(ReadAll(g_dir + L"\\state.txt"), '\n')) { auto c = Split(l, '\t'); if (c.size() < 2) continue; const std::string& k = c[0];
    if (k == "painted" && c.size() > 2) PaintWas(c[1], c[2]); else if (k == "due") g_due = atoll(c[1].c_str()); else if (k == "signin") g_signIn = c[1]; else if (k == "hours" && c.size() > 2) { g_slot = Widen(c[1]); g_by = Widen(c[2]); } else if (k == "before") g_before = Unline(c, 1);
    else if (k == "seen") { auto& s = g_seen[Widen(c[1])]; for (size_t i = 2; i < c.size(); i++) s.insert(Widen(c[i])); } else if (k == "last" && c.size() > 2) g_last[Widen(c[1])] = Widen(c[2]);
    if (k == "now") g_now = Unline(c, 1); else if (k == "on") g_on = c[1] != "0"; else if (k == "set" && c.size() > 2) g_set[c[1]] = c[2]; else if (k == "paper" && c.size() > 2) g_papers[c[1]] = Unpairs(c[2]); else if (k == "used" && c.size() > 2) g_used[c[1]] = atoi(c[2].c_str());
    else if (k == "rule") { Rule r = ToRule(c, 1); if (!r.exe.empty()) g_rules.push_back(r); } else if (k == "past") { Paper p = Unline(c, 1); if (!p.file.empty()) g_past.push_back(p); }
    else if (k == "file") { g_now.file = Widen(c[1]); size_t a = g_now.file.rfind(L'\\') + 1; g_now.id = L"f" + Hash(g_now.file); g_now.title = g_now.file.substr(a, g_now.file.rfind(L'.') - a); } }                      // written by version 0.2
  if (g_now.file.empty()) g_now = {}; if (!ListOf(g_now.list)) g_now.list.clear();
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
  WORD id = 0; HANDLE proc = nullptr, pipe = nullptr; HWND wnd = nullptr; bool shown = false, quitting = false, paused = false; ULONGLONG since = GetTickCount64(); std::wstring file; Paper of; Settings said;       // file: what it plays, which can be the lighter copy
  ~Player() { if (pipe) CloseHandle(pipe); if (proc) { if (WaitForSingleObject(proc, 0) == WAIT_TIMEOUT) TerminateProcess(proc, 1); CloseHandle(proc); } }
  void Say(const std::string& k, const std::string& v = "") { std::string l = k + "\t" + v + "\n"; DWORD n; if (pipe) WriteFile(pipe, l.data(), (DWORD)l.size(), &n, nullptr); }
  bool Set(const std::string& k, const std::string& v) { auto i = said.find(k); if (i != said.end() && i->second == v) return false; said[k] = v; Say(k, v); return true; }
  void Quit() { if (quitting) return; quitting = true; since = GetTickCount64(); Say("quit"); SetTimer(g_me, T_SLOW, 2500, nullptr); }
};
struct Screen {
  std::wstring name; RECT rc{}; HWND still = nullptr; HANDLE stillMem = nullptr, pic = nullptr; std::unique_ptr<Player> now, next; std::vector<std::unique_ptr<Player>> leaving; bool covered = false; ULONGLONG fadeDone = 0;
  std::wstring atFile, atSrc; long long at = 0; ULONGLONG atTick = 0; bool asked = false, swap = false, redo = false;       // where to carry on: in this original, at this moment. swap: the same wallpaper from another file
};
std::vector<std::unique_ptr<Screen>> g_screens; WORD g_ids = 0;

bool Quiet() { return g_locked || g_dark || g_away || g_asleep; }                  // nobody can see any screen

/* ---------- lighter copies: which file to play for a wallpaper ---------- */
// Scenes and web wallpapers have no original that could be played: for them it is a recording, and its first picture (.jpg) until that is ready.
struct { HANDLE proc = nullptr; Paper of; std::wstring out; int pct = 0; WPARAM id = 0; bool dropped = false; } g_copy; std::map<std::wstring, int> g_copyFails; std::wstring g_light; bool g_big = false;
std::map<std::string, std::string> g_options; std::vector<Paper> g_again;          // the artist's options as he wants them, by wallpaper. again: to be recorded anew though they aren't on the desktop
std::wstring Copies() { return g_dir + L"\\Copies\\"; }
std::wstring Room() { return g_dir + L"\\Recorder"; }                              // where Wallpaper Engine is run from, see record.h
std::string OptionsOf(const std::wstring& id) { auto i = g_options.find(Narrow(id)); return i == g_options.end() ? "" : i->second; }
void ReadOptions(const std::string& s) { g_options.clear(); for (auto& l : Split(s, '\n')) { size_t t = l.find('\t'); if (t != std::string::npos && t && t + 1 < l.size()) g_options[l.substr(0, t)] = l.substr(t + 1); } }
std::wstring CopyName(const Paper& p) {                                            // empty: the original isn't there any more
  const std::wstring& file = p.file; std::wstring st = Stamp(file); long w = 0, h = 0; if (st.empty()) return L""; for (auto& s : g_screens) { w = std::max(w, s->rc.right - s->rc.left); h = std::max(h, s->rc.bottom - s->rc.top); }
  wchar_t b[96]; swprintf_s(b, L"%s-%s-%ldx%ld-%s", Hash(file).c_str(), st.c_str(), w, h, Widen(Get("fps")).c_str()); return Copies() + b + (IsLive(file) ? L"-" + Hash(Widen(OptionsOf(p.id))).substr(0, 8) : L"");
}
std::wstring LightOf(const Paper& p) {
  const std::wstring& file = p.file; if (file.empty() || IsPicture(file)) return L""; bool live = IsLive(file); std::wstring n = CopyName(p), best; if (!n.empty()) { if (Exists(n + L".mp4")) return n + L".mp4"; if (!live) return L""; if (Exists(n + L".none") && Exists(n + L".jpg")) return n + L".jpg"; }
  ULONGLONG at = 0; WIN32_FIND_DATA d; HANDLE h = FindFirstFile((Copies() + Hash(file) + L"-*.mp4").c_str(), &d); if (h != INVALID_HANDLE_VALUE) { do { ULONGLONG t = ((ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32) + d.ftLastWriteTime.dwLowDateTime; if (!wcsstr(d.cFileName, L".part") && t >= at) { at = t; best = Copies() + d.cFileName; } } while (FindNextFile(h, &d)); FindClose(h); }      // Steam removed it: its copy still plays. Recorded with other options: that one plays until the new one is ready
  return best.empty() && live && !n.empty() && Exists(n + L".jpg") ? n + L".jpg" : best;
}
void Fresh(bool used = false) {                                                    // look again at what there is to play
  g_light = LightOf(g_now); g_big = !IsLive(g_now.file) && Num(Own(g_now.id), "zoom", 100) > 130 && Exists(g_now.file);          // zoomed in this far, the original is sharper
  if (used && !g_light.empty()) { HANDLE h = CreateFile(g_light.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr); if (h != INVALID_HANDLE_VALUE) { FILETIME t; GetSystemTimeAsFileTime(&t); SetFileTime(h, nullptr, nullptr, &t); CloseHandle(h); } }       // the ones used least go first
}
const std::wstring& Source() { return IsLive(g_now.file) || !(g_light.empty() || g_big) ? g_light : g_now.file; }          // empty: still to be recorded, so what was there stays

/* ---------- how the wallpaper looks, as the player wants to hear it ---------- */
Settings Dressed(bool first) {
  const Settings& p = Own(g_now.id); auto t = [&](const char* k, const char* d) { auto i = p.find(k); return i == p.end() ? std::string(d) : i->second; };
  Settings o{{"fit", t("fit", "fill")}, {"zoom", t("zoom", "100")}, {"x", t("x", "50")}, {"y", t("y", "50")}, {"flip", t("flip", "0")}, {"speed", t("speed", "100")}, {"quiet", Get("quiet")}}; std::string look = t("look", ""); char b[48];
  for (auto [k, n] : {std::pair{"b", "brightness"}, {"c", "contrast"}, {"s", "saturate"}}) if (double v = Num(p, k, 100); v != 100) { sprintf_s(b, " %s(%g)", n, v / 100); look += b; }
  if (double v = Num(p, "h", 0); v != 0) { sprintf_s(b, " hue-rotate(%gdeg)", v); look += b; } o["look"] = look;
  sprintf_s(b, "%g", first && Get("sound") == "1" && !g_mute ? atof(Get("volume").c_str()) * Num(p, "vol", 100) / 100 : 0.); o["vol"] = b; return o;           // two screens, one sound
}

std::unique_ptr<Player> Start(Screen& s) {
  bool resume = s.atFile == g_now.file;                                            // the still on the desktop is this video's, or it changes to its lighter copy: carry on from there
  HWND desk = Desk(); if (!desk) { Log(L"no desktop layer"); return nullptr; }
  wchar_t exe[MAX_PATH * 2]; GetModuleFileName(nullptr, exe, _countof(exe)); std::wstring path = exe; path = path.substr(0, path.rfind(L'\\') + 1) + L"Backdrop Player.exe";
  POINT o{s.rc.left, s.rc.top}; ScreenToClient(desk, &o);
  auto p = std::make_unique<Player>(); p->id = ++g_ids; p->file = Source(); p->of = g_now;
  wchar_t args[1200]; swprintf_s(args, L"\"%s\" %llu %ld,%ld,%ld,%ld %llu %u", path.c_str(), (UINT64)desk, o.x, o.y, s.rc.right - s.rc.left, s.rc.bottom - s.rc.top, (UINT64)g_me, p->id);
  SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; HANDLE rd; if (!CreatePipe(&rd, &p->pipe, &sa, 16384)) return nullptr; SetHandleInformation(p->pipe, HANDLE_FLAG_INHERIT, 0);
  DWORD never = PIPE_NOWAIT; SetNamedPipeHandleState(p->pipe, &never, nullptr, nullptr);          // a stuck player must never hold this process up
  p->proc = Spawn(path, args, g_job, rd); DWORD err = GetLastError(); CloseHandle(rd); if (!p->proc) { Log(L"the player could not start (%lu)", err); return nullptr; } if (ULONGLONG t = GetTickCount64() - p->since; t > 1000) Log(L"Windows needed %llu ms to start the player", t);
  p->Say("open", Narrow(p->file)); for (auto& [k, v] : Dressed(g_screens.empty() || g_screens[0].get() == &s)) p->Set(k, v);
  bool anew = IsLive(g_now.file) && s.atSrc != p->file; if (resume && !anew) p->Say("at", std::to_string(s.at + (s.swap ? (long long)((GetTickCount64() - s.atTick + 450) * Num(Own(g_now.id), "speed", 100) / 100) : 0)));        // the new one needs about that long to get ready
  std::string change = Get("change"); p->Say("enter", resume && (s.still || s.swap) ? anew ? "fade 900" : s.swap ? "fade 400" : "fade 200" : g_set.count("enter") ? g_set["enter"] : change == "slow" ? "fade 2200" : change == "slide" ? "slide 650" : change == "none" ? "none" : "fade 700"); p->Say("go");
  s.swap = false; SetTimer(g_me, T_SLOW, 1000, nullptr); return p;
}

/* ---------- the still picture: nothing runs for it ---------- */
// It paints itself, from memory it shares with nobody (Windows puts that aside while it isn't needed). A window that is only handed its picture
// (UpdateLayeredWindow) stays invisible on the real desktop, because that has no surface of its own.
void DropStill(Screen& s) { if (s.still) { DestroyWindow(s.still); s.still = nullptr; } if (s.pic) { CloseHandle(s.pic); s.pic = nullptr; } }
LRESULT CALLBACK StillProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_ERASEBKGND) return 1; if (m != WM_PAINT) return DefWindowProc(h, m, w, l);
  PAINTSTRUCT p; HDC to = BeginPaint(h, &p);
  for (auto& s : g_screens) if (s->still == h && s->pic) {
    int x = s->rc.right - s->rc.left, y = s->rc.bottom - s->rc.top; BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), x, -y, 1, 32, BI_RGB}; void* bits; HDC dc = CreateCompatibleDC(to);
    if (HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, s->pic, 0)) { HGDIOBJ old = SelectObject(dc, bmp); BitBlt(to, 0, 0, x, y, dc, 0, 0, SRCCOPY); SelectObject(dc, old); DeleteObject(bmp); } else Log(L"still picture failed (%lu)", GetLastError());
    DeleteDC(dc);
  }
  EndPaint(h, &p); return 0;
}
void ShowStill(Screen& s, HWND above) {
  int w = s.rc.right - s.rc.left, h = s.rc.bottom - s.rc.top; HWND desk = Desk(); if (!desk || !s.stillMem) return; DropStill(s); POINT at{s.rc.left, s.rc.top}; ScreenToClient(desk, &at);
  s.still = CreateWindowEx(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY, L"BackdropStill", L"", WS_CHILD | WS_DISABLED, at.x, at.y, w, h, desk, nullptr, g_inst, nullptr); if (!s.still) return; s.pic = s.stillMem; s.stillMem = nullptr;
  SetLayeredWindowAttributes(s.still, 0, 255, LWA_ALPHA); SetWindowPos(s.still, above ? above : HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW); RedrawWindow(s.still, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
  if (!Quiet()) DwmFlush();                                                        // on the screen before the player above it goes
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
bool g_paintWant = false;                                                          // a player has to come for a moment just to hand over its picture (extras.h)
bool Saving() { std::string b = Get("battery"); return (g_saver && b != "play") || (g_battery && b == "always"); }
bool Open(const Screen& s) { return g_on && !g_userPaused && !Saving() && !g_otherApp && g_stopFor.empty() && !s.covered && !Quiet(); }          // something may move on this screen now
bool There(const Screen& s) { return (s.still && s.atFile == g_now.file) || (s.now && s.now->shown && s.now->of.file == g_now.file); }
bool Wanted(const Screen& s) { return !g_now.file.empty() && g_trouble.empty() && (Open(s) || (g_paintWant && g_on && !Quiet() && &s == g_screens[0].get()) || (g_on && !g_userPaused && !s.covered && !Quiet() && !There(s) && (!s.next || s.next->of.file == g_now.file))); }       // one he chooses while nothing may move comes all the same, and then stands still
bool Resting(const Screen& s) { return s.still && s.atFile == g_now.file && IsPicture(Source()); }          // a picture needs nothing running once it is there
void Tray(); void CopySoon(); void Round();
void Settle() {
  if (!g_lists.empty()) SetTimer(g_me, T_ROUND, 60, nullptr);                      // is it a playlist's turn? Asked again whenever something changed
  bool park = false, moving = false; const std::wstring src = Source(); for (auto& p : g_screens) for (auto* q : {&p->now, &p->next}) if (*q && (*q)->of.file == g_now.file) (*q)->of = g_now;       // the same video under another name (his own version of it)
  for (auto& p : g_screens) { Screen& s = *p;
    if (!g_on || g_now.file.empty()) { for (auto* q : {&s.now, &s.next}) if (*q) { (*q)->Quit(); s.leaving.push_back(std::move(*q)); } DropStill(s); s.atFile.clear(); s.asked = s.swap = false; if (s.stillMem) { CloseHandle(s.stillMem); s.stillMem = nullptr; } continue; }
    bool want = Wanted(s), other = s.now && s.now->file != src; moving |= want && !Resting(s);
    if (want && src.empty() && Open(s)) { if (s.now && !s.now->quitting && s.now->paused) { s.now->Say("play"); s.now->paused = false; } }                // it is being recorded
    else if (want && !src.empty()) {
      if (s.next && s.next->file != src && !s.next->shown) { s.next->Quit(); s.leaving.push_back(std::move(s.next)); }     // another one was chosen meanwhile: the last one wins, after any fade already running
      if (!s.next && other && s.now->of.file == g_now.file && s.now->shown && !s.now->quitting && !s.now->paused && !s.swap) { if (!s.asked) { s.asked = true; s.now->Say("where"); } }      // the same wallpaper from its lighter copy: first ask where it is
      else if (!s.next && !Resting(s) && (!s.now || s.now->quitting || other)) { s.next = Start(s); if (!s.next && !Desk()) SetTimer(g_me, T_DESK, 500, nullptr); }
      if (s.now && !s.now->quitting && s.now->paused) { s.now->Say("play"); s.now->paused = false; }
    } else {
      if (s.now && !s.now->quitting) { if (!s.now->paused) { s.now->Say("pause"); s.now->paused = true; } if (Quiet()) Park(s); else park = true; }
      if (s.next && Quiet() && !s.next->shown) { s.next->Quit(); s.leaving.push_back(std::move(s.next)); }
    }
  }
  if (park) SetTimer(g_me, T_PARK, kPark, nullptr); else KillTimer(g_me, T_PARK);
  bool sure = !Quiet() && ((g_on && !g_now.file.empty() && (moving || !IsPicture(src))) || Get("icons") == "idle" || Get("pointer") != "0" || Get("typing") == "1"); if (sure) SetCoalescableTimer(g_me, T_SURE, 5000, nullptr, 2500); else KillTimer(g_me, T_SURE);      // should Windows ever miss telling us something, it is put right within seconds
  CopySoon(); FadeIcons(); Pointer(); Tray();
}
void Dress() {                                                                     // tell the players what changed about the looks or the sound
  bool photo = IsPicture(Source()), again = false;
  for (auto& p : g_screens) { Screen& s = *p; auto want = Dressed(p == g_screens[0]); bool any = false; for (auto* q : {&s.now, &s.next}) if (*q && !(*q)->quitting && (*q)->of.id == g_now.id) for (auto& [k, v] : want) any |= (*q)->Set(k, v) && k != "vol" && k != "quiet";
    if (photo && any) { s.redo = s.stillMem != nullptr; SetTimer(g_me, T_REST, kRest, nullptr); } if (Resting(s) && !s.now && !s.next) { s.atFile.clear(); again = true; } if (any) PaintSoon(1500); }                 // its picture was already resting: draw it anew
  if (again) Settle();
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
bool TaskbarOrDesk(HWND h) { if (!h || IsDesk(h)) return true; wchar_t c[64]; GetClassName(h, c, 64); return !wcscmp(c, L"Shell_TrayWnd") || !wcscmp(c, L"Shell_SecondaryTrayWnd") || !wcscmp(c, L"Windows.UI.Core.CoreWindow") || !wcscmp(c, L"XamlExplorerHostIslandWindow") || !wcscmp(c, L"TopLevelWindowForOverflowXamlIsland"); }
std::wstring ExeOf(HWND h) { DWORD pid = 0, n = MAX_PATH; GetWindowThreadProcessId(h, &pid); wchar_t b[MAX_PATH]{}; if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) { if (!QueryFullProcessImageName(p, 0, b, &n)) b[0] = 0; CloseHandle(p); } std::wstring s = b; return s.substr(s.rfind(L'\\') + 1); }
void Rules(HWND front) {                                                           // which rules hold right now
  g_stopFor.clear(); g_listFor.clear(); g_mute = false; if (g_rules.empty()) return; std::vector<std::wstring> open; std::wstring first = front ? ExeOf(front) : L"";
  EnumWindows([](HWND h, LPARAM l) -> BOOL { DWORD c = 0; RECT r; if (IsWindowVisible(h) && GetWindowRect(h, &r) && !IsRectEmpty(&r) && !GetWindow(h, GW_OWNER) && !(GetWindowLongPtr(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) && (FAILED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &c, sizeof c)) || !c || c == DWM_CLOAKED_SHELL)) ((std::vector<std::wstring>*)l)->push_back(ExeOf(h)); return TRUE; }, (LPARAM)&open);
  for (auto& r : g_rules) { bool holds = r.front ? !_wcsicmp(first.c_str(), r.exe.c_str()) : std::any_of(open.begin(), open.end(), [&](auto& e) { return !_wcsicmp(e.c_str(), r.exe.c_str()); }); if (!holds) continue; if (r.mute) g_mute = true; else if (!r.list.empty()) { if (List* l = ListOf(r.list); l && !l->items.empty() && g_listFor.empty()) g_listFor = r.list; } else if (g_stopFor.empty()) g_stopFor = r.name; }
}
void DropCopy() { if (g_copy.proc && !g_copy.dropped) { g_copy.dropped = true; TerminateProcess(g_copy.proc, 1); } }
void Look() {
  g_looking = false; g_looks++; KillTimer(g_me, T_LOOK); bool changed = false, any = false; HWND front = GetForegroundWindow(); Watch(front);
  std::vector<RECT> bars; RECT b; if (kDesk.empty()) { if (GetWindowRect(FindWindow(L"Shell_TrayWnd", nullptr), &b)) bars.push_back(b); for (HWND t = nullptr; (t = FindWindowEx(nullptr, t, L"Shell_SecondaryTrayWnd", nullptr)) != nullptr;) if (GetWindowRect(t, &b)) bars.push_back(b); }
  for (auto& p : g_screens) { RECT a = p->rc, i; for (auto& t : bars) if (IntersectRect(&i, &a, &t) && t.bottom - t.top < 200) SubtractRect(&a, &a, &t);        // the taskbar isn't desktop
    bool c = Covered(a); any |= c; if (c != p->covered) { p->covered = c; changed = true; Log(L"desktop %s", c ? L"covered" : L"visible"); } }
  bool app = Get("away") == "pause" && !TaskbarOrDesk(front) && !IsIconic(front) && front != g_window && front != g_me; if (app != g_otherApp) { g_otherApp = app; changed = true; }
  std::wstring was = g_stopFor, list = g_listFor; bool mute = g_mute; Rules(front); if (was != g_stopFor) { changed = true; Log(g_stopFor.empty() ? L"no rule holds" : L"stopped by a rule"); } changed |= list != g_listFor; if (mute != g_mute) Dress();
  QUERY_USER_NOTIFICATION_STATE q = QUNS_ACCEPTS_NOTIFICATIONS; bool game = any && SUCCEEDED(SHQueryUserNotificationState(&q)) && (q == QUNS_RUNNING_D3D_FULL_SCREEN || q == QUNS_BUSY || q == QUNS_PRESENTATION_MODE); if (game != g_game) { g_game = game; changed = true; if (game) DropCopy(); }           // a game gets the whole PC
  if (changed) { Round(); Settle(); }                                              // seen again, and a playlist was due: the next one comes at once, not the old one first
}

#include "extras.h"
#include "pointer.h"

void Screens() {                                                                   // each screen is known by its own identity, so they can't swap places
  std::vector<std::unique_ptr<Screen>> old; old.swap(g_screens); struct Found { std::wstring n; RECT r; }; std::vector<Found> f;
  if (!kDesk.empty()) { if (HWND d = Desk()) { RECT r; GetClientRect(d, &r); MapWindowPoints(d, nullptr, (POINT*)&r, 2); if (Env(L"BACKDROP_TEST_SPLIT", L"").empty()) f.push_back({L"test", r}); else { long m = (r.left + r.right) / 2; f.push_back({L"left", {r.left, r.top, m, r.bottom}}); f.push_back({L"right", {m, r.top, r.right, r.bottom}}); } } }
  else EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM l) -> BOOL { MONITORINFOEX i{}; i.cbSize = sizeof i; GetMonitorInfo(m, &i); DISPLAY_DEVICE d{sizeof d}; std::wstring n = i.szDevice; if (EnumDisplayDevices(i.szDevice, 0, &d, EDD_GET_DEVICE_INTERFACE_NAME)) n = d.DeviceID; ((std::vector<Found>*)l)->push_back({n, i.rcMonitor}); return TRUE; }, (LPARAM)&f);
  for (auto& x : f) {
    auto it = std::find_if(old.begin(), old.end(), [&](auto& o) { return o && o->name == x.n; }); std::unique_ptr<Screen> s = it != old.end() ? std::move(*it) : std::make_unique<Screen>(); s->name = x.n;
    if (!EqualRect(&s->rc, &x.r)) { s->rc = x.r; for (auto* q : {&s->now, &s->next}) if (*q) { (*q)->Quit(); s->leaving.push_back(std::move(*q)); } DropStill(*s); }
    g_screens.push_back(std::move(s));
  }
  for (auto& o : old) if (o) DropStill(*o); Fresh();
}

void Step(int d); void Changed(); void GoOn(const std::wstring& list);
void Say(const std::wstring& title, const std::wstring& text) { if (!g_tray.cbSize || (g_window && IsWindowVisible(g_window) && !IsIconic(g_window))) return; auto n = g_tray; n.uFlags = NIF_INFO; n.dwInfoFlags = NIIF_NONE | NIIF_RESPECT_QUIET_TIME; wcsncpy_s(n.szInfoTitle, title.c_str(), _TRUNCATE); wcsncpy_s(n.szInfo, text.c_str(), _TRUNCATE); Shell_NotifyIcon(NIM_MODIFY, &n); }        // the window says it itself
void Failed(const Paper& of, const char* how, const Paper* kept) {                 // kept: what stays on the desktop instead
  bool rolled = !of.list.empty() && g_rolled == of.id, closed = !strcmp(how, "open"); g_bad.insert(of.file); g_failed = of; g_failedHow = how; g_fails++;
  Say(L"Can't play " + of.title, (!strcmp(how, "slow") ? L"It took too long to start." : closed ? L"Backdrop can't record it while Wallpaper Engine is open." : !strcmp(how, "none") ? L"Backdrop needs Wallpaper Engine to record it." : !strcmp(how, "record") ? L"It couldn't be recorded." : L"Windows can't open this file.") + std::wstring(kept ? L" Your last wallpaper is still on." : L""));
  if (kept) { g_now = *kept; if (!g_past.empty() && g_past.back().file == g_now.file) g_past.pop_back(); Fresh(); SaveSoon(); Settle(); if (rolled) GoOn(of.list); } else { g_trouble = !strcmp(how, "slow") ? L"it took too long to start" : closed ? L"Wallpaper Engine is open" : !strcmp(how, "none") ? L"Wallpaper Engine isn't installed" : !strcmp(how, "record") ? L"it couldn't be recorded" : L"this file can't be played"; if (!of.list.empty()) Step(1); Tray(); }              // a playlist goes on with its next one. Those that failed aren't tried again, so this ends
}
void Fail(Screen& s, Player& q, const std::wstring& why, bool slow = false) {                         // the one that was playing stays; nothing is tried over and over
  bool next = s.next.get() == &q, mine = q.of.file == g_now.file, copy = q.file != q.of.file; Paper of = q.of; Log(L"can't play: %s%s", why.c_str(), copy ? L" (the lighter copy)" : L""); std::wstring file = q.file;
  q.Quit(); s.leaving.push_back(std::move(next ? s.next : s.now)); s.asked = s.swap = false; if (!mine) return;
  if (copy) { TerminateProcess(s.leaving.back()->proc, 1); WaitForSingleObject(s.leaving.back()->proc, 500); DeleteFile(file.c_str()); g_copyFails[of.file]++; Fresh(); if (Exists(of.file) && (!IsLive(of.file) || g_copyFails[of.file] < 2)) return Settle(); }                // a damaged copy: back to the original
  Paper was = next && s.now && !s.now->quitting && s.now->of.file != of.file ? s.now->of : Paper{}; Failed(of, slow ? "slow" : "", was.file.empty() ? nullptr : &was);
}
void OnPlayer(WPARAM w, LPARAM v) {
  WORD ev = LOWORD(w), id = HIWORD(w);
  for (auto& p : g_screens) { Screen& s = *p; Player* q = s.now && s.now->id == id ? s.now.get() : s.next && s.next->id == id ? s.next.get() : nullptr; if (!q || q->quitting) continue;
    if (ev == PE_WINDOW) q->wnd = (HWND)v;
    else if (ev == PE_FAILED) { wchar_t b[80]; swprintf_s(b, L"error %08X", (unsigned)v); return Fail(s, *q, b); }
    else if (ev == PE_SHOWN) { q->shown = true; g_slow.clear(); s.fadeDone = GetTickCount64() + v + 120; SetTimer(g_me, T_FADE, (UINT)v + 130, nullptr); PaintSoon(g_paintWant ? (UINT)v + 200 : 1500); Log(L"playing %s after %llu ms", q->file.substr(q->file.rfind(L'\\') + 1).c_str(), GetTickCount64() - q->since); if (IsPicture(q->file)) SetTimer(g_me, T_REST, (UINT)v + kRest, nullptr); Tray(); }
    else if (ev == PE_AT && q == s.now.get()) { s.asked = false; if (q->file == Source() || q->of.file != g_now.file) return; s.at = v; s.atFile = q->of.file; s.atSrc = q->file; s.atTick = GetTickCount64(); s.swap = true; return Settle(); }
    else if (ev == PE_SHOT) { if (&s == g_screens[0].get()) { PaintNow(s); return; } }
    else if (ev == PE_STILL && q == s.now.get()) {
      bool old = s.redo; s.redo = false; if (old) SetTimer(g_me, T_REST, kRest, nullptr);                            // it was changed while the picture was being taken
      else { s.at = v; s.atFile = q->of.file; s.atSrc = q->file; if ((!Wanted(s) || IsPicture(q->file)) && g_on) { ShowStill(s, q->wnd); s.now->Quit(); s.leaving.push_back(std::move(s.now)); Log(L"video process ended, still picture at %lld ms", s.at); } }
      if (s.stillMem) { CloseHandle(s.stillMem); s.stillMem = nullptr; }
    } }
}
void Faded() {                                                                     // the new picture is fully there: what was under it can go
  KillTimer(g_me, T_FADE); ULONGLONG t = GetTickCount64();
  for (auto& p : g_screens) { Screen& s = *p; if (!s.next || !s.next->shown) continue; if (t < s.fadeDone) { SetTimer(g_me, T_FADE, (UINT)(s.fadeDone - t) + 10, nullptr); continue; }
    if (s.now) { s.now->Quit(); s.leaving.push_back(std::move(s.now)); } s.now = std::move(s.next); s.asked = false; DropStill(s); if (!IsPicture(s.now->file)) s.atFile.clear(); }
  Settle();
}

/* ---------- having lighter copies made ---------- */
struct CopyFile { std::wstring name; ULONGLONG size, used; };
std::vector<CopyFile> AllCopies() { std::vector<CopyFile> o; WIN32_FIND_DATA d; HANDLE h = FindFirstFile((Copies() + L"*").c_str(), &d); if (h == INVALID_HANDLE_VALUE) return o; do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) o.push_back({d.cFileName, ((ULONGLONG)d.nFileSizeHigh << 32) + d.nFileSizeLow, ((ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32) + d.ftLastWriteTime.dwLowDateTime}); while (FindNextFile(h, &d)); FindClose(h); return o; }
bool IsCopy(const std::wstring& n) { return n.size() > 4 && !_wcsicmp(n.c_str() + n.size() - 4, L".mp4") && n.find(L".part") == std::wstring::npos; }
void Trim() {                                                                      // inside the limit he chose: the ones used least go first, never the one on the desktop
  auto all = AllCopies(); std::sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.used < b.used; }); ULONGLONG sum = 0, most = (ULONGLONG)(std::max(1., atof(Get("limit").c_str())) * 1073741824.); for (auto& c : all) sum += c.size;
  for (auto& c : all) { if (sum <= most) break; if (!(IsCopy(c.name) || c.name.ends_with(L".jpg")) || Copies() + c.name == g_light) continue; if (DeleteFile((Copies() + c.name).c_str())) { sum -= c.size; Log(L"removed a lighter copy to stay inside the limit"); } }
}
bool Made(const Paper& p, std::wstring& n) { n = CopyName(p); return n.empty() || Exists(n + L".mp4") || (Exists(n + L".none") && (!IsLive(p.file) || Exists(n + L".jpg"))); }         // there is nothing to do for it. n: what it is called
bool CopyWanted(Paper& p, std::wstring& n) {                                       // what to work on next: the one on the desktop, then the ones to be recorded again
  std::erase_if(g_again, [&](auto& a) { return Made(a, n); }); if (!kCopy || Quiet() || g_game) return false; bool live = IsLive(g_now.file); auto f = g_copyFails.find(g_now.file);
  if (g_on && !g_now.file.empty() && g_trouble.empty() && !IsPicture(g_now.file) && (live ? g_light.empty() || !Saving() : g_light.empty() && !Saving()) && !g_bad.count(g_now.file) && (f == g_copyFails.end() || f->second < 2) && !Made(g_now, n)) { p = g_now; return true; }
  if (g_again.empty()) return false; p = g_again[0]; n = CopyName(p); return true;
}
void CopySoon() {
  static std::wstring of; Paper p; std::wstring n; bool want = CopyWanted(p, n); if (want && g_copy.proc && n != g_copy.out && p.id == g_now.id && IsLive(p.file) && (g_copy.of.id == p.id || ((g_light.empty() || IsPicture(g_light)) && g_copy.pct < 80))) DropCopy();         // he is waiting for this one to move, or wants it recorded differently. Another one that is as good as done is finished first
  if (!want || g_copy.proc) { KillTimer(g_me, T_COPY); of.clear(); } else if (of != n) { of = n; SetTimer(g_me, T_COPY, IsLive(p.file) ? std::min(kCopy, 350u) : kCopy, nullptr); }
}
std::wstring EngineFor(const std::wstring& file) { size_t a = file.find(L"\\steamapps\\"); return a == std::wstring::npos ? L"-" : file.substr(0, a) + L"\\steamapps\\common\\wallpaper_engine"; }        // Steam keeps a program and its Workshop items on the same drive
void Copy() {
  KillTimer(g_me, T_COPY); Paper p; std::wstring n; if (g_copy.proc || !CopyWanted(p, n)) return; bool live = IsLive(p.file); CreateDirectory(Copies().c_str(), nullptr); long w = 0, h = 0; for (auto& s : g_screens) { w = std::max(w, s->rc.right - s->rc.left); h = std::max(h, s->rc.bottom - s->rc.top); }
  wchar_t exe[MAX_PATH * 2]; GetModuleFileName(nullptr, exe, _countof(exe)); std::wstring path = exe; path = path.substr(0, path.rfind(L'\\') + 1) + L"Backdrop Copier.exe"; static WPARAM ids = 0;
  std::wstring args = L"\"" + path + (live ? L"\" record \"" : L"\" copy \"") + p.file + L"\" \"" + n + L".mp4\" " + std::to_wstring(w) + L" " + std::to_wstring(h) + L" " + Widen(Get("fps")) + L" " + std::to_wstring((UINT64)g_me) + L" " + std::to_wstring(++ids);
  if (live) { std::string o = OptionsOf(p.id); std::wstring f = g_dir + L"\\recording.txt", pic = g_dir + L"\\Pictures"; if (!o.empty()) WriteAll(f, o); CreateDirectory(pic.c_str(), nullptr); args += L" \"" + EngineFor(p.file) + L"\" \"" + Room() + L"\" \"" + (o.empty() ? L"-" : f) + L"\" \"" + pic + L"\\" + Hash(p.file) + L"-" + Stamp(p.file) + L".jpg\""; }
  HANDLE proc = Spawn(path, args, g_job, nullptr, BELOW_NORMAL_PRIORITY_CLASS); if (!proc) { Log(L"the copier could not start (%lu)", GetLastError()); g_copyFails[p.file] = 9; g_again.clear(); return; }
  g_copy = {proc, p, n, 0, ids, false}; Log(live ? L"recording" : L"making a lighter copy"); Tray();
}
void Unrecorded(const Paper& of, const char* how) {                                // nothing came of it
  if (std::erase_if(g_again, [&](auto& a) { return a.id == of.id; }) && of.id != g_now.id) { g_failed = of; g_failedHow = how; g_fails++; return; } if (of.id != g_now.id) return;
  if (!g_light.empty()) { g_copyFails[of.file] = 9; g_failed = of; g_failedHow = how; g_fails++; return; }                           // its last recording, or its first picture, stays
  Paper was; for (auto& s : g_screens) if (was.file.empty()) { if (s->next && s->next->shown && s->next->of.file != of.file) was = s->next->of; else if (s->now && !s->now->quitting && s->now->of.file != of.file) was = s->now->of; else if (s->still && s->atFile != of.file && !g_past.empty() && g_past.back().file == s->atFile) was = g_past.back(); } Failed(of, how, was.file.empty() ? nullptr : &was);
}
void Copied() {
  DWORD code = 0; GetExitCodeProcess(g_copy.proc, &code); CloseHandle(g_copy.proc); g_copy.proc = nullptr; std::wstring f = g_copy.of.file; bool live = IsLive(f); const char* how = nullptr; if (live) Unlink(Room()); Log(live ? L"recording: %s" : L"lighter copy: %s", code == PX_OK ? L"ready" : code == PX_ENOUGH ? L"not needed" : g_copy.dropped ? L"stopped for now" : L"failed");
  if (live && code != PX_OK && code != PX_ENOUGH) { DeleteFile((g_copy.out + L".mp4.take.part.mp4").c_str()); DeleteFile((g_copy.out + L".mp4.part.mp4").c_str()); if (!g_copy.dropped) { if (code == PX_ENGINE_OPEN) how = "open"; else if (code == PX_NO_ENGINE) how = "none"; else if (++g_copyFails[f] > 1) how = "record"; } }
  else if (code == PX_ENOUGH) { HANDLE h = CreateFile((g_copy.out + L".none").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (h != INVALID_HANDLE_VALUE) CloseHandle(h); } else if (code != PX_OK) { DeleteFile((g_copy.out + L".mp4.part.mp4").c_str()); if (!g_copy.dropped) g_copyFails[f]++; }
  else { std::wstring keep = g_copy.out.substr(g_copy.out.rfind(L'\\') + 1), stamp = keep.substr(0, keep.find(L'-', keep.find(L'-') + 1)), hash = Hash(f); for (auto& c : AllCopies()) if (c.name.starts_with(hash) && !c.name.starts_with(stamp)) DeleteFile((Copies() + c.name).c_str()); if (live) DeleteFile((g_copy.out + L".jpg").c_str()); }     // the video itself was replaced: its old copies go
  Fresh(true); Trim(); if (how) Unrecorded(g_copy.of, how); Settle();
}
void Gone() {                                                                      // some player process has ended
  bool again = false; MSG m; while (PeekMessage(&m, g_me, WM_BD_PLAYER, WM_BD_PLAYER, PM_REMOVE)) OnPlayer(m.wParam, m.lParam);             // its last words first
  Painted(); if (g_copy.proc && WaitForSingleObject(g_copy.proc, 0) == WAIT_OBJECT_0) Copied();
  for (auto& p : g_screens) { Screen& s = *p;
    std::erase_if(s.leaving, [](auto& q) { return WaitForSingleObject(q->proc, 0) == WAIT_OBJECT_0; });
    for (auto* q : {&s.now, &s.next}) if (*q && WaitForSingleObject((*q)->proc, 0) == WAIT_OBJECT_0) {
      DWORD code = 0; GetExitCodeProcess((*q)->proc, &code); bool quitting = (*q)->quitting; q->reset(); s.asked = s.swap = false; if (s.stillMem) { CloseHandle(s.stillMem); s.stillMem = nullptr; } if (quitting || code == PX_BAD_FILE) continue;
      if (code == PX_NO_WINDOW) { Log(L"the desktop layer went away"); DropStill(s); again = true; continue; }
      ULONGLONG t = GetTickCount64(); if (t - g_firstCrash > 60000) { g_firstCrash = t; g_crashes = 0; } g_crashes++; Log(L"the player ended by itself (%lu), time %d", code, g_crashes);
      if (g_crashes > 3) { g_trouble = L"the player keeps stopping"; Log(L"gave up"); Tray(); } else again = true;
    } }
  if (again) SetTimer(g_me, T_RETRY, 150 * std::max(1, g_crashes), nullptr);
  bool idle = !g_copy.proc && std::all_of(g_screens.begin(), g_screens.end(), [](auto& s) { return !s->now && !s->next && s->leaving.empty(); }); if (idle) SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);        // nothing to do for a while: Windows can have the memory
}
void Slow() {                                                                      // a player that doesn't answer is ended by force
  Gone(); bool more = false; ULONGLONG t = GetTickCount64();
  for (auto& p : g_screens) { Screen& s = *p; for (auto& q : s.leaving) { if (t - q->since > 2000) TerminateProcess(q->proc, 1); more = true; }
    if (s.next && !s.next->shown) { bool late = t - s.next->since > kGiveUp; if (late && g_slow == s.next->file) Fail(s, *s.next, L"it took too long to start", true); else more = true;
      if (late && s.next) { g_slow = s.next->file; Log(L"slow to start: once more"); s.next->Quit(); s.leaving.push_back(std::move(s.next)); s.asked = s.swap = false; SetTimer(g_me, T_RETRY, 50, nullptr); } } }          // a busy PC, or a graphics driver that hangs
  if (!more) KillTimer(g_me, T_SLOW);
}

/* ---------- choosing ---------- */
bool Starting() {                                                                  // chosen and to be seen, but not on the desktop yet (perhaps the one before it is still fading in)
  for (auto& p : g_screens) { Screen& s = *p; bool there = s.still && s.atFile == g_now.file; for (auto* q : {&s.now, &s.next}) there |= *q && (*q)->shown && (*q)->of.id == g_now.id; if (Wanted(s) && !there) return true; } return false;
}
long long Now() { FILETIME f; GetSystemTimeAsFileTime(&f); return (long long)((((ULONGLONG)f.dwHighDateTime << 32) + f.dwLowDateTime) / 10000 - 11644473600000); }          // milliseconds since 1970
void Due() {                                                                       // when the playlist changes next, counted from now
  List* l = ListOf(g_now.list); g_due = 0; if (!l || l->every <= 0) return; g_due = Now() + (long long)l->every * kMinute; if (l->every != kDaily) return;
  SYSTEMTIME t, u; GetLocalTime(&t); FILETIME f; SystemTimeToFileTime(&t, &f); ULARGE_INTEGER x{{f.dwLowDateTime, f.dwHighDateTime}}; x.QuadPart += 864000000000; f = {x.LowPart, x.HighPart}; FileTimeToSystemTime(&f, &t); t.wHour = t.wMinute = t.wSecond = t.wMilliseconds = 0;       // a new day, a new wallpaper
  if (TzSpecificLocalTimeToSystemTime(nullptr, &t, &u) && SystemTimeToFileTime(&u, &f)) g_due = (long long)((((ULONGLONG)f.dwHighDateTime << 32) + f.dwLowDateTime) / 10000 - 11644473600000);
}
void Resumed() { if (List* l = ListOf(g_now.list); l && l->every > 0 && l->every != kDaily) Due(); }         // what he paused on shouldn't vanish the moment it moves again
void Again() { g_userPaused = false; g_trouble.clear(); g_crashes = 0; }
void Shown() { if (g_now.list.empty()) return; g_seen[g_now.list].insert(g_now.id); g_last[g_now.list] = g_now.id; }
void Play(Paper p, bool back = false) {                                            // one that is passed before it could be seen is no place to go back to
  if (!ListOf(p.list)) p.list.clear(); if (!g_auto && p.list != g_by) { g_by.clear(); g_before = {}; } g_rolled = g_auto ? p.id : L"";        // he chose something else during a playlist's hours: that stays
  if (g_on && p.file == g_now.file && p.id == g_now.id && g_trouble.empty()) { g_userPaused = false; g_now.list = p.list; Shown(); Due(); SaveSoon(); return Settle(); }          // already there: at most it was paused, or comes from another playlist now
  if (!back && g_on && !g_now.file.empty() && p.id != g_now.id && !Starting()) { g_past.push_back(g_now); if (g_past.size() > 50) g_past.erase(g_past.begin()); }
  g_now = std::move(p); g_on = true; Again(); g_bad.erase(g_now.file); if (!g_auto) g_used[Narrow(g_now.id)]++; g_copyFails.erase(g_now.file); Shown(); Due(); Fresh(true); SaveSoon(); Settle(); Dress();
}
bool Playable(const Paper& p) { return !p.file.empty() && p.id != g_now.id && !g_bad.count(p.file) && (Exists(p.file) || !LightOf(p).empty()); }
Paper Pick(List& l, int d) {                                                       // the playlist's next one: in order, or any that wasn't shown yet in this round
  int n = (int)l.items.size(), at = -1; if (!n) return {}; if (l.shuffle && d > 0) {
    static std::mt19937 dice{std::random_device{}()}; auto& seen = g_seen[l.id];
    for (int round = 0; round < 2; round++) { std::vector<Paper*> o; for (auto& p : l.items) if (!seen.count(p.id)) o.push_back(&p); std::shuffle(o.begin(), o.end(), dice); for (auto* p : o) if (Playable(*p)) return *p; seen.clear(); } return {};
  }
  std::wstring from = g_now.list == l.id ? g_now.id : g_last[l.id]; for (auto& id : {from, g_last[l.id]}) for (int i = 0; i < n && at < 0; i++) if (l.items[i].id == id) at = i; if (at < 0 && d < 0) at = 0;          // the one on the desktop may have been taken out of it
  for (int k = 1; k <= n; k++) { Paper& p = l.items[(size_t)(((at + d * k) % n + n) % n)]; if (Playable(p)) return p; } return {};
}
void PlayList(List& l) {                                                           // starts it, or goes on with it
  if (g_now.list == l.id && g_trouble.empty()) { if (g_userPaused) Resumed(); g_on = true; g_userPaused = false; SaveSoon(); return Settle(); }
  Paper p = Pick(l, 1); if (p.file.empty()) for (auto& i : l.items) if (i.id == g_now.id) p = i; if (!p.file.empty()) Play(p); else if (g_window) Changed();
}
int Hour() { if (g_testHour >= 0) return g_testHour; SYSTEMTIME t; GetLocalTime(&t); return t.wHour; }
bool In(const List& l, int h) { return l.from >= 0 && !l.items.empty() && (l.from < l.until ? h >= l.from && h < l.until : h >= l.from || h < l.until); }
void Round() {                                                                     // is it time for a playlist to start, change or end? While nobody can see the desktop it waits, without waking up for it
  KillTimer(g_me, T_ROUND); if (g_lists.empty() || std::none_of(g_screens.begin(), g_screens.end(), [](auto& s) { return Open(*s); })) return;
  std::wstring cur = ListOf(g_listFor) ? g_listFor : L""; bool hours = false; for (auto& l : g_lists) { hours |= l.from >= 0; if (cur.empty() && In(l, Hour())) cur = l.id; } List* on = ListOf(g_now.list); long long now = Now();
  if (on && on->every > 0 && g_due > now + (long long)on->every * kMinute) Due();                              // the clock was put back
  g_auto = true;
  if (cur != g_slot) {
    g_slot = cur; SaveSoon(); Log(cur.empty() ? L"a playlist's time is over" : L"a playlist's time begins");
    if (!cur.empty()) { if (g_now.list != cur) { if (g_by.empty()) g_before = g_now; g_by = cur; PlayList(*ListOf(cur)); } }
    else if (!g_by.empty()) { Paper p = g_before; bool ours = g_now.list == g_by; g_by.clear(); g_before = {}; if (ours && Playable(p)) Play(p); }          // what was on before comes back
  } else if (on && g_due && now >= g_due) { Due(); std::erase_if(g_bad, [](auto& f) { return IsLive(f); }); Step(1); }          // what couldn't be recorded then may be possible now
  g_auto = false; SYSTEMTIME t; GetLocalTime(&t); long long next = hours ? 3600500 - (t.wMinute * 60 + t.wSecond) * 1000 - t.wMilliseconds : 0; if (g_due && ListOf(g_now.list)) { long long left = std::clamp(g_due - Now(), 50ll, 3600000ll); next = next ? std::min(next, left) : left; }
  if (next) SetCoalescableTimer(g_me, T_ROUND, (UINT)next, nullptr, (ULONG)std::min<long long>(next / 20, 3000)); else KillTimer(g_me, T_ROUND);
}
void NewLists(const std::string& s) {                                              // the window changed something about them
  List was; if (List* l = ListOf(g_now.list)) { was = *l; l = nullptr; } WriteAll(g_dir + L"\\lists.txt", s); ReadLists(s);
  if (List* l = ListOf(g_now.list)) { if (l->every != was.every) Due(); if (std::none_of(l->items.begin(), l->items.end(), [](auto& p) { return p.id == g_now.id; })) for (size_t i = 0; i < was.items.size(); i++) if (was.items[i].id == g_now.id) g_last[l->id] = i ? was.items[i - 1].id : L""; } else { g_now.list.clear(); g_due = 0; }
  if (List* l = ListOf(g_by); !g_by.empty() && g_by != g_listFor && (!l || !In(*l, Hour()))) { g_by.clear(); g_before = {}; g_slot.clear(); } SaveSoon(); Settle();              // he took its hours away while it was playing: it stays on
}
std::string SignedIn() {                                                           // when he signed in to Windows this time
  std::wstring t = Env(L"BACKDROP_TEST_SIGNIN", L""); if (!t.empty()) return Narrow(t); std::string o; HANDLE h; TOKEN_STATISTICS s; DWORD n; if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &h)) return o;
  PSECURITY_LOGON_SESSION_DATA d = nullptr; if (GetTokenInformation(h, TokenStatistics, &s, sizeof s, &n) && !LsaGetLogonSessionData(&s.AuthenticationId, &d) && d) { o = std::to_string(d->LogonTime.QuadPart); LsaFreeReturnBuffer(d); } CloseHandle(h); return o;
}
void GoOn(const std::wstring& list) { if (List* l = ListOf(list)) { Paper p = Pick(*l, 1); if (!p.file.empty()) { g_auto = true; Play(p); g_auto = false; } } }          // past one that can't be played. It may have been the playlist's first, so what is on the desktop needn't be from it
void Step(int d) {                                                                 // through the playlist that is on, or the list he was last looking at in the window
  if (List* l = ListOf(g_now.list)) { Paper p = Pick(*l, d); if (!p.file.empty()) Play(p, d < 0); return; }
  std::vector<Paper> o; for (auto& l : Split(ReadAll(g_dir + L"\\order.txt"), '\n')) { Paper p = Unline(Split(l, '\t'), 0); if (!p.file.empty()) o.push_back(p); }
  int n = (int)o.size(), at = d > 0 ? -1 : n; for (int i = 0; i < n; i++) if (o[i].id == g_now.id) at = i;
  for (int k = 1; k <= n; k++) { Paper& p = o[(size_t)(((at + d * k) % n + n) % n)]; if (Playable(p)) return Play(p, d < 0); }
}
void Back() { while (!g_past.empty()) { Paper p = g_past.back(); g_past.pop_back(); if (Playable(p)) return Play(p, true); } Step(-1); }
void Turn(bool on) { if (on && !g_on) Resumed(); g_on = on; if (on) Again(); SaveSoon(); Settle(); PaintSoon(on ? 1500 : 50); }
void Hold(bool on) { if (g_userPaused && !on) Resumed(); g_userPaused = on; Settle(); }
void Toggle() { if (!g_on || !g_trouble.empty()) Turn(true); else Hold(!g_userPaused); }

/* ---------- shortcuts that work in any program ---------- */
const char* kKeys[] = {"next", "prev", "pause", "open", "mute", "onoff", "icons"}; std::set<std::string> g_taken;       // taken: another program already has it
UINT KeyCode(const std::string& k) {
  static const std::map<std::string, UINT> named{{"Right", VK_RIGHT}, {"Left", VK_LEFT}, {"Up", VK_UP}, {"Down", VK_DOWN}, {"Space", VK_SPACE}, {"Enter", VK_RETURN}, {"Tab", VK_TAB}, {"Home", VK_HOME}, {"End", VK_END}, {"PageUp", VK_PRIOR}, {"PageDown", VK_NEXT}, {"Insert", VK_INSERT}, {"Delete", VK_DELETE}, {"Pause", VK_PAUSE}};
  auto i = named.find(k); if (i != named.end()) return i->second; if (k.size() > 1 && k[0] == 'F' && isdigit((unsigned char)k[1])) { int n = atoi(k.c_str() + 1); return n >= 1 && n <= 24 ? VK_F1 + n - 1 : 0; }
  std::wstring w = Widen(k); if (w.size() != 1) return 0; SHORT v = VkKeyScan((wchar_t)towlower(w[0])); return v == -1 ? 0 : LOBYTE(v);
}
void Keys(bool on) {
  g_taken.clear(); for (int i = 0; i < (int)_countof(kKeys); i++) { UnregisterHotKey(g_me, i + 1); std::string c = Get(std::string("key.") + kKeys[i]); if (!on || c.empty()) continue; UINT mod = MOD_NOREPEAT, vk = 0;
    for (size_t a = 0; a <= c.size();) { size_t b = c.find(" + ", a); std::string t = c.substr(a, b == std::string::npos ? b : b - a); if (t == "Ctrl") mod |= MOD_CONTROL; else if (t == "Alt") mod |= MOD_ALT; else if (t == "Shift") mod |= MOD_SHIFT; else vk = KeyCode(t); if (b == std::string::npos) break; a = b + 3; }
    if (!vk || !RegisterHotKey(g_me, i + 1, mod, vk)) g_taken.insert(kKeys[i]); }
}

/* ---------- starting with Windows: only ever switched by him ---------- */
constexpr wchar_t kRun[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
bool Starts() { DWORD n = 0; return kDesk.empty() ? !RegGetValue(HKEY_CURRENT_USER, kRun, L"Backdrop", RRF_RT_REG_SZ, nullptr, nullptr, &n) : Get("test.start") == "1"; }
void SetStart(bool on) {
  if (!kDesk.empty()) { g_set["test.start"] = on ? "1" : "0"; return; } wchar_t exe[MAX_PATH * 2]; GetModuleFileName(nullptr, exe, _countof(exe)); std::wstring v = L"\"" + std::wstring(exe) + L"\" start";
  if (on) RegSetKeyValue(HKEY_CURRENT_USER, kRun, L"Backdrop", REG_SZ, v.c_str(), (DWORD)(v.size() + 1) * 2); else RegDeleteKeyValue(HKEY_CURRENT_USER, kRun, L"Backdrop");
}

/* ---------- tray, and the window ---------- */
bool OtherEngine() { HWND d = Desk(); for (HWND h = d ? GetWindow(d, GW_CHILD) : nullptr; h; h = GetWindow(h, GW_HWNDNEXT)) { wchar_t c[64]; if (GetClassName(h, c, 64) && !wcsncmp(c, L"WPE", 3)) return true; } return false; }        // its window has another name for each kind of wallpaper
void OpenWindow() {
  if (g_window && IsWindow(g_window)) { DWORD pid; GetWindowThreadProcessId(g_window, &pid); AllowSetForegroundWindow(pid); PostMessage(g_window, WM_BD_SHOW, 0, 0); return; }
  std::wstring f = Ours(L"Backdrop Window.exe"), a = L"\"" + f + L"\""; STARTUPINFO si{sizeof si}; PROCESS_INFORMATION pi{};
  if (!CreateProcess(f.c_str(), a.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {                                   // someone is waiting for a window: say why none comes
    DWORD err = GetLastError(); Log(L"the window could not start (%lu)", err); static std::atomic<bool> saying{false}; if (saying.exchange(true)) return;
    std::thread([err] { MessageBox(nullptr, err == ERROR_FILE_NOT_FOUND ? L"The file \"Backdrop Window.exe\" is missing. It belongs in the same folder as Backdrop.exe.\n\nYour wallpaper isn't affected." : L"Windows couldn't open Backdrop's window. Try again in a moment.\n\nYour wallpaper isn't affected.", L"Backdrop", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND); saying = false; }).detach(); return;
  } AllowSetForegroundWindow(pi.dwProcessId); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
}
bool g_panelTold = false;
void Changed() { if (g_panel && !g_panelTold) { g_panelTold = true; if (!PostMessage(g_panel, WM_BD_CHANGED, 0, 0)) { g_panel = nullptr; g_panelTold = false; } } if (g_window && !g_told) { g_told = true; if (!PostMessage(g_window, WM_BD_CHANGED, 0, 0)) { g_window = nullptr; g_told = false; } } }          // the window asks for the rest when it has time
void Tray() {
  Changed(); if (!g_tray.cbSize) return; std::wstring t = !g_on ? L"Backdrop is off" : !g_trouble.empty() ? L"Backdrop: " + g_trouble : (g_now.file.empty() ? L"No wallpaper chosen" : g_now.title) + (ListOf(g_now.list) ? L"\n" + ListOf(g_now.list)->name + L" playlist" : L"") + (g_userPaused ? L"\nPaused" : Saving() ? L"\nPaused to save the battery" : L"");
  if (t.size() > 120) t = t.substr(0, 119) + L"…"; if (t == g_tray.szTip) return; wcscpy_s(g_tray.szTip, t.c_str()); g_tray.uFlags = NIF_TIP | NIF_SHOWTIP; Shell_NotifyIcon(NIM_MODIFY, &g_tray);
}
void AddTray() {
  if (!kDesk.empty()) return; g_tray = {sizeof g_tray}; g_tray.hWnd = g_me; g_tray.uID = 1; g_tray.uFlags = NIF_ICON | NIF_MESSAGE; g_tray.uCallbackMessage = WM_TRAY;
  LoadIconMetric(g_inst, MAKEINTRESOURCE(IDI_BACKDROP), LIM_SMALL, &g_tray.hIcon); Shell_NotifyIcon(NIM_ADD, &g_tray); g_tray.uVersion = NOTIFYICON_VERSION_4; Shell_NotifyIcon(NIM_SETVERSION, &g_tray); Tray();
}
void Menu(POINT at) {
  HMENU m = CreatePopupMenu(); auto item = [&](UINT id, const std::wstring& t, bool dead = false) { std::wstring s; for (wchar_t c : t) { s += c; if (c == L'&') s += c; } AppendMenu(m, dead ? MF_GRAYED : 0, id, s.c_str()); }; bool has = !g_now.file.empty();
  if (has) { item(1, g_now.title.size() > 60 ? g_now.title.substr(0, 59) + L"…" : g_now.title, true); if (!g_trouble.empty()) item(1, g_trouble, true); } if (OtherEngine()) item(1, L"Wallpaper Engine is running too", true); if (has || OtherEngine()) AppendMenu(m, MF_SEPARATOR, 0, nullptr);
  item(6, L"Open Backdrop"); SetMenuDefaultItem(m, 6, FALSE); if (has && g_on) { AppendMenu(m, MF_SEPARATOR, 0, nullptr); item(2, g_userPaused || !g_trouble.empty() ? L"Play" : L"Pause"); item(7, L"Next wallpaper"); item(8, L"Previous wallpaper"); }
  if (!g_lists.empty()) { HMENU main = m; m = CreatePopupMenu(); int on = -1; for (int i = 0; i < (int)g_lists.size() && i < 40; i++) { item(100 + i, g_lists[i].name.size() > 60 ? g_lists[i].name.substr(0, 59) + L"…" : g_lists[i].name, g_lists[i].items.empty()); if (g_on && g_lists[i].id == g_now.list) on = 100 + i; } if (on > 0) CheckMenuRadioItem(m, 100, 139, on, MF_BYCOMMAND); AppendMenu(main, MF_POPUP, (UINT_PTR)m, L"Playlists"); m = main; }
  AppendMenu(m, MF_SEPARATOR, 0, nullptr); if (has) item(4, g_on ? L"Turn off" : L"Turn on"); item(5, L"Exit");
  SetForegroundWindow(g_me); UINT c = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, at.x, at.y, g_me, nullptr); PostMessage(g_me, WM_NULL, 0, 0); DestroyMenu(m);
  if (c == 2) Toggle(); else if (c == 4) Turn(!g_on); else if (c == 5) DestroyWindow(g_me); else if (c == 6) OpenWindow(); else if (c == 7) Step(1); else if (c == 8) Back(); else if (c >= 100 && c - 100 < g_lists.size()) PlayList(g_lists[c - 100]);
}
/* ---------- the small panel: a click on the icon ---------- */
ULONGLONG g_noPanel = 0, g_clicked = 0; bool g_panelWas = false; HANDLE g_panelProc = nullptr;        // a double-click opens the window and nothing else; a click while the panel is open only closes it
constexpr UINT kOnce = 300;                                                        // so long a click waits for a second one
void OpenPanel(POINT at, bool keys, ULONGLONG due = 0) {                             // due: it gets ready at once, but shows itself only then
  if (GetTickCount64() - g_noPanel < 700) return; std::wstring f = Ours(L"Backdrop Panel.exe"), a = L"\"" + f + L"\" " + std::to_wstring(at.x) + L" " + std::to_wstring(at.y) + (keys ? L" keys" : L"") + (due ? L" due " + std::to_wstring(due) : L""); HANDLE p = Spawn(f, a, g_job);
  if (!p) { Log(L"the panel could not start (%lu)", GetLastError()); return OpenWindow(); } AllowSetForegroundWindow(GetProcessId(p)); if (g_panelProc) CloseHandle(g_panelProc); g_panelProc = p; if (!IsWindow(g_panel)) g_panel = nullptr;
}
void Twice() {                                                                     // a panel that is still starting hasn't said hello yet: it may just as well stop, it keeps nothing
  g_noPanel = GetTickCount64(); g_clicked = 0; g_panelWas = false; if (g_panel && IsWindow(g_panel)) PostMessage(g_panel, WM_CLOSE, 0, 0); else if (g_panelProc) TerminateProcess(g_panelProc, 0); OpenWindow();
}
void TrayClick(POINT at) {                                                           // Windows may say "double-click" for the second one, or just "click" again
  ULONGLONG t = GetTickCount64(); if (t - g_noPanel < 700) return; if (t - g_clicked <= GetDoubleClickTime()) return Twice(); g_clicked = t; if (std::exchange(g_panelWas, false)) PostMessage(g_panel, WM_CLOSE, 0, 0); else OpenPanel(at, false, t + kOnce);
}
std::wstring Said() {                                                              // one line, in the same words as the bar in the window
  if (g_now.file.empty()) return L"Choose one in your library"; if (!g_on) return L"Your normal desktop picture is showing"; if (!g_trouble.empty()) return L"It can't be played"; bool live = IsLive(g_now.file); if (live && g_copy.proc && g_copy.of.id == g_now.id) return (g_light.empty() || IsPicture(g_light) ? L"Moves once it's recorded, " : L"Recording it again, ") + std::to_wstring(g_copy.pct) + L"%";
  if (Starting()) return L"Setting…"; if (g_userPaused) return L"Paused"; if (Quiet()) return L"Stopped"; if (!g_stopFor.empty()) { std::wstring n = g_stopFor; for (auto& r : g_rules) if (!_wcsicmp(r.exe.c_str(), n.c_str()) && !r.name.empty()) { n = r.name; break; } return L"Stopped while " + n + L" is open"; }
  if (Saving()) return L"Paused to save your battery"; if (std::all_of(g_screens.begin(), g_screens.end(), [](auto& s) { return s->covered; })) return L"Stopped while your desktop is covered"; if (g_otherApp) return L"Paused while you use another app";
  if (List* l = ListOf(g_now.list)) { std::wstring s = (l->name.size() > 30 ? l->name.substr(0, 30) + L"…" : l->name) + L" playlist"; if (l->every == kSignIn) return s + L", changes when you sign in"; if (!l->every || !g_due || l->items.size() < 2) return s; if (l->every == kDaily) return s + L", next one tomorrow"; long long m = std::max(1ll, (g_due - Now() + 59999) / 60000); return s + L", next in " + (m < 60 ? std::to_wstring(m) + L" min" : std::to_wstring(m / 60) + L" h" + (m % 60 ? L" " + std::to_wstring(m % 60) + L" min" : L"")); }
  if (live && g_light.empty()) return GetFileAttributes((Copies() + Hash(g_now.file) + L".none").c_str()) == INVALID_FILE_ATTRIBUTES ? L"Waiting to be recorded" : L"A still picture"; return IsPicture(g_now.file) ? L"A still picture" : L"Playing";
}
std::string PanelState() {                                                         // title, line under it, picture, colours, switches, light or dark
  std::wstring pic; if (g_on && !g_now.file.empty()) { ULONGLONG at = 0; WIN32_FIND_DATA d; HANDLE h = FindFirstFile((g_dir + L"\\Pictures\\" + Hash(g_now.file) + L"-*.jpg").c_str(), &d); if (h != INVALID_HANDLE_VALUE) { do { ULONGLONG t = ((ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32) + d.ftLastWriteTime.dwLowDateTime; if (t >= at) { at = t; pic = g_dir + L"\\Pictures\\" + d.cFileName; } } while (FindNextFile(h, &d)); FindClose(h); } if (pic.empty() && IsPicture(g_now.file)) pic = g_now.file; }
  Settings s = Dressed(false); bool has = !g_now.file.empty(), run = has && g_on && !g_userPaused && g_trouble.empty(), step = ListOf(g_now.list) || GetFileAttributes((g_dir + L"\\order.txt").c_str()) != INVALID_FILE_ATTRIBUTES; auto b = [](bool v) { return v ? "1 " : "0 "; };
  return Narrow(!has ? L"No wallpaper yet" : g_on ? g_now.title : L"Backdrop is off") + "\n" + Narrow(Said()) + "\n" + Narrow(pic) + "\n" + s["look"] + "\n" + b(g_on) + b(run) + b(has) + b(step) + b(IsPicture(g_now.file)) + b(s["flip"] == "1") + s["zoom"] + " " + s["x"] + " " + s["y"] + " " + s["fit"] + "\n" + Get("theme");
}
std::string State() {                                                              // everything the window shows, as JSON
  auto b = [](bool v) { return v ? "true" : "false"; }; auto paper = [](const Paper& p) { return "{\"id\":" + Quoted(p.id) + ",\"title\":" + Quoted(p.title) + ",\"file\":" + Quoted(p.file) + "}"; }; auto map = [](const Settings& s) { std::string o; for (auto& [k, v] : s) o += (o.empty() ? "" : ",") + Quoted(k) + ":" + Quoted(v); return "{" + o + "}"; };
  bool covered = !g_screens.empty(), busy = Starting(); std::string pids; for (auto& s : g_screens) { covered &= s->covered; for (auto* q : {&s->now, &s->next}) if (*q) pids += "," + std::to_string(GetProcessId((*q)->proc)); }
  Settings all = kDefault; for (auto& [k, v] : g_set) all[k] = v; all["icons"] = IconsNow(); std::string films, again, light, none, papers, used, rules, taken; ULONGLONG bytes = 0; std::set<std::wstring> seen;
  for (auto& c : AllCopies()) { bytes += c.size; bool copy = IsCopy(c.name); std::wstring h = c.name.substr(0, 16); if (copy) { films += "," + Quoted(c.name); if (seen.insert(h).second) light += "," + Quoted(h) + ":" + Quoted(c.name); } else if (c.name.ends_with(L".none")) none += "," + Quoted(h); }
  for (auto& [k, v] : g_papers) if (!v.empty()) papers += "," + Quoted(k) + ":" + map(v); for (auto& [k, v] : g_used) used += "," + Quoted(k) + ":" + std::to_string(v); for (auto& k : g_taken) taken += "," + Quoted(k);
  for (auto& r : g_rules) rules += ",{\"exe\":" + Quoted(r.exe) + ",\"app\":" + Quoted(r.name) + ",\"when\":\"" + (r.front ? "front" : "open") + "\",\"then\":\"" + (r.mute ? "mute" : r.list.empty() ? "stop" : Narrow(r.list)) + "\"}"; auto list = [](std::string s) { return s.empty() ? s : s.substr(1); };
  for (auto& a : g_again) again += "," + Quoted(a.id); std::string why = Quiet() ? "locked" : !g_stopFor.empty() ? "rule" : Saving() ? "battery" : covered ? "covered" : g_otherApp ? "app" : "";
  return std::string("{\"on\":") + b(g_on) + ",\"paused\":" + b(g_userPaused) + ",\"why\":\"" + why + "\",\"rule\":" + Quoted(g_stopFor) + ",\"now\":" + (g_now.file.empty() ? "null" : paper(g_now)) + ",\"list\":" + Quoted(g_now.list) + ",\"due\":" + std::to_string(g_due) + ",\"busy\":" + b(busy) + ",\"trouble\":" + Quoted(g_trouble)
    + ",\"fails\":" + std::to_string(g_fails) + ",\"failed\":" + paper(g_failed) + ",\"how\":\"" + g_failedHow + "\",\"again\":[" + list(again) + "],\"films\":[" + list(films) + "],\"copy\":" + (g_copy.proc ? "{\"id\":" + Quoted(g_copy.of.id) + ",\"key\":" + Quoted(Hash(g_copy.of.file)) + ",\"pct\":" + std::to_string(g_copy.pct) + ",\"live\":" + b(IsLive(g_copy.of.file)) + "}" : "null") + ",\"light\":{" + list(light) + "},\"none\":[" + list(none) + "],\"bytes\":" + std::to_string(bytes)
    + ",\"set\":" + map(all) + ",\"def\":" + map(kDefault) + ",\"papers\":{" + list(papers) + "},\"used\":{" + list(used) + "},\"rules\":[" + list(rules) + "],\"taken\":[" + list(taken) + "],\"fades\":" + b(CanFade()) + ",\"elsewhere\":" + b(Elsewhere()) + ",\"refused\":\"" + g_paint.refused + (g_pointer.refused ? "p" : "") + "\",\"start\":" + b(Starts()) + ",\"other\":" + b(OtherEngine()) + ",\"past\":" + std::to_string(g_past.size()) + ",\"pids\":[" + std::to_string(GetCurrentProcessId()) + pids + "]}";
}

/* ---------- orders, from the command line and from the window ---------- */
void Set(const std::string& k, const std::string& v) {
  static const std::set<std::string> own{"fit", "zoom", "x", "y", "flip", "look", "speed", "vol", "b", "c", "s", "h"};
  if (own.count(k)) { g_papers[Narrow(g_now.id)][k] = v; SaveSoon(); Dress(); SetTimer(g_me, T_SWAP, 800, nullptr); return; } if (k == "start") return SetStart(v == "1"); if (k == "icons" && v == "hide") { ShowIcons(false); return FadeIcons(); } if (!kDefault.count(k) && k != "enter") return;
  auto d = kDefault.find(k); if (d != kDefault.end() && d->second == v) g_set.erase(k); else g_set[k] = v; SaveSoon();
  if (k == "sound" || k == "volume" || k == "quiet") Dress(); else if (k == "fps") { g_copyFails.clear(); Fresh(); Settle(); } else if (k == "away") Look(); else if (k == "battery") Settle(); else if (k == "limit") Trim(); else if (k.starts_with("key.")) Keys(true); else if (k == "icons") { ShowIcons(true); FadeIcons(); } else if (k.starts_with("icons")) { FadeIcons(); if (g_icons.on) IconsTick(); } else if (k == "pointer" || k == "typing") { g_pointer.refused = false; Settle(); } else if (k == "accent" || k == "lock") { g_paint.refused.clear(); PaintSoon(50); }
}
void Order(const std::wstring& text) {
  std::string all = Narrow(text); size_t nl = all.find('\n'); std::string head = all.substr(0, nl); auto c = Split(head, '\t'); std::vector<std::string> rest; if (nl != std::string::npos) for (auto& l : Split(all.substr(nl + 1), '\n')) if (!l.empty()) rest.push_back(l);
  const std::string& w = c[0];
  if (w == "show") { Paper p = Unline(c, 1); if (!p.file.empty()) Play(p); }
  else if (w == "options") { std::string s = nl == std::string::npos ? "" : all.substr(nl + 1); if (s != ReadAll(g_dir + L"\\options.txt")) { WriteAll(g_dir + L"\\options.txt", s); ReadOptions(s); g_copyFails.erase(g_now.file); Fresh(); Settle(); } }
  else if (w == "record") { Paper p = Unline(c, 1); p.list.clear(); g_copyFails.erase(p.file); if (IsLive(p.file) && std::none_of(g_again.begin(), g_again.end(), [&](auto& a) { return a.id == p.id; })) g_again.push_back(p); CopySoon(); }
  else if (w == "lists") NewLists(nl == std::string::npos ? "" : all.substr(nl + 1));
  else if (w == "playlist" && c.size() > 1) { if (List* l = ListOf(Widen(c[1]))) PlayList(*l); }
  else if (w == "order") WriteAll(g_dir + L"\\order.txt", nl == std::string::npos ? "" : all.substr(nl + 1));
  else if (w == "papers") { for (auto& l : rest) { auto q = Split(l, '\t'); if (q.size() < 2) continue; Settings s = Unpairs(q[1]); if (s.empty()) g_papers.erase(q[0]); else g_papers[q[0]] = s; } SaveSoon(); Dress(); SetTimer(g_me, T_SWAP, 800, nullptr); }
  else if (w == "sets") { for (auto& l : rest) { auto q = Split(l, '\t'); if (q.size() > 1) Set(q[0], q[1]); } }
  else if (w == "rules") { g_rules.clear(); for (auto& l : rest) { Rule r = ToRule(Split(l, '\t'), 0); if (!r.exe.empty()) g_rules.push_back(r); } SaveSoon(); Look(); }
  else if (w == "forget" && c.size() > 1) { std::wstring id = Widen(c[1]); std::erase_if(g_past, [&](auto& p) { return p.id == id; }); SaveSoon(); }
  else if (w == "clear") { DropCopy(); std::wstring was = g_light; bool live = IsLive(g_now.file); g_light.clear(); for (auto& f : AllCopies()) if (!live || Copies() + f.name != was) DeleteFile((Copies() + f.name).c_str()); g_light = was; Fresh(); g_copyFails.clear(); if (g_light.empty()) g_copyFails[g_now.file] = 9; Settle(); }      // the one on the desktop carries on from its original, and gets a new copy the next time it is chosen
  else if (w == "keys" && c.size() > 1) Keys(c[1] == "on");
  else {
    size_t a = head.find(' '); std::string v = head.substr(0, a), r = a == std::string::npos ? "" : head.substr(a + 1); if (v != "tell" && v != "panel") Log(L"asked: %s", Widen(v).c_str());
    if (v == "open" || v.empty()) OpenWindow(); else if (v == "play" && !r.empty()) { std::wstring f = Widen(r); size_t s = f.rfind(L'\\') + 1; Play({L"f" + Hash(f), f.substr(s, f.rfind(L'.') - s), f}); } else if (v == "pause") Hold(true); else if (v == "resume") Hold(false); else if (v == "toggle") Toggle();
    else if (v == "playlist") { std::wstring name = Widen(r); for (auto& l : g_lists) if (!_wcsicmp(l.name.c_str(), name.c_str())) { PlayList(l); break; } } else if (v == "hour" && !kDesk.empty()) { g_testHour = atoi(r.c_str()); Round(); } else if (v == "game" && !kDesk.empty()) { g_game = r == "on"; Settle(); } else if (v == "type" && !kDesk.empty()) Typed();
    else if (v == "mouse" && !kDesk.empty()) { if (r == "move") g_fake.at.x += 40; if (r == "nudge") g_fake.at.x ^= 2; g_fake.arrow |= r == "arrow"; g_fake.tap |= r == "hold"; if (r == "hold" || r == "let") g_fake.held = r == "hold"; if (r != "arrow" && r != "hold" && r != "let") Moused(r == "move" ? 40 : r == "nudge" ? 2 : 0, r == "left" ? 1 : r == "middle" ? 2 : r == "right" ? 3 : 0); }
    else if (v == "next") Step(1); else if (v == "prev") Back(); else if (v == "off") Turn(false); else if (v == "on") Turn(true); else if (v == "exit") DestroyWindow(g_me); else if (v == "set") { size_t b = r.find(' '); Set(r.substr(0, b), b == std::string::npos ? "" : r.substr(b + 1)); }
    else if (v == "panel") { HWND p = (HWND)_strtoui64(r.c_str(), nullptr, 10); if (!p) { if (!kDesk.empty()) OpenPanel({}, r == "keys"); return; } g_panel = p; g_panelTold = false; std::string s = PanelState(); COPYDATASTRUCT d{0x4246, (DWORD)s.size(), s.data()}; DWORD_PTR x; SendMessageTimeout(p, WM_COPYDATA, (WPARAM)g_me, (LPARAM)&d, SMTO_ABORTIFHUNG, 1000, &x); return; }
    else if (v == "tell") { g_window = (HWND)_strtoui64(r.c_str(), nullptr, 10); g_told = false; std::string s = State(); COPYDATASTRUCT d{0x4245, (DWORD)s.size(), s.data()}; DWORD_PTR x; SendMessageTimeout(g_window, WM_COPYDATA, (WPARAM)g_me, (LPARAM)&d, SMTO_ABORTIFHUNG, 1000, &x); return; }        // it is waiting for exactly this
  }
  if (w != "order" && w != "papers") Changed();                                    // those two only ever come from the window itself
}

LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == g_shellHook && g_shellHook) { UINT c = (UINT)w & 0x7fff; if (c == HSHELL_WINDOWCREATED || c == HSHELL_WINDOWDESTROYED || c == HSHELL_WINDOWACTIVATED || c == HSHELL_GETMINRECT || c == 16) LookSoon(); return 0; }
  if (m == g_taskbarCreated && g_taskbarCreated) { Log(L"Explorer restarted"); IconsAnew(); AddTray(); for (auto& s : g_screens) DropStill(*s); SetTimer(h, T_DESK, 200, nullptr); return 0; }
  switch (m) {
    case WM_BD_PLAYER: OnPlayer(w, l); return 0;
    case WM_BD_COPY: if (l == kSeen) { if (g_copy.proc && g_copy.id == w && g_copy.of.id == g_now.id) { Fresh(); Settle(); } } else if (g_copy.proc && g_copy.id == w && g_copy.pct != (int)l) { g_copy.pct = (int)l; Changed(); } return 0;
    case WM_HOTKEY: if (w >= 1 && w <= _countof(kKeys)) { std::string k = kKeys[w - 1]; Log(L"shortcut: %s", Widen(k).c_str()); if (k == "next") Step(1); else if (k == "prev") Back(); else if (k == "pause") Toggle(); else if (k == "open") OpenWindow(); else if (k == "mute") Set("sound", Get("sound") == "1" ? "0" : "1"); else if (k == "icons") Set("icons", NoIcons() ? Get("icons") : "hide"); else Turn(!g_on); Changed(); } return 0;
    case WM_TIMER:
      switch (w) { case T_LOOK: Look(); break; case T_PARK: KillTimer(h, T_PARK); for (auto& s : g_screens) if (!Wanted(*s)) Park(*s); break; case T_FADE: Faded(); break; case T_SLOW: Slow(); break; case T_SURE: Look(); break; case T_ROUND: Round(); break; case T_ICONS: IconsTick(); break; case T_PAINT: Paint(); break; case T_POINTER: PointerTick(); break; case T_SAVE: Save(); break; case T_COPY: Copy(); break;
        case T_REST: KillTimer(h, T_REST); if (IsPicture(Source())) for (auto& s : g_screens) if (!s->next) Park(*s); break; case T_SWAP: KillTimer(h, T_SWAP); Fresh(); Settle(); break;
        case T_RETRY: KillTimer(h, T_RETRY); if (!Desk()) SetTimer(h, T_DESK, 500, nullptr); else Settle(); break;
        case T_DESK: if (Desk()) { KillTimer(h, T_DESK); Screens(); Look(); Settle(); } break; } return 0;
    case WM_COPYDATA: { auto c = (COPYDATASTRUCT*)l; if (c->dwData != 0x4244 || !c->cbData || c->cbData > 8 << 20 || c->cbData % 2) return FALSE; std::wstring s((wchar_t*)c->lpData, c->cbData / 2); while (!s.empty() && !s.back()) s.pop_back(); Order(s); return TRUE; }
    case WM_TRAY: if (LOWORD(l) == WM_CONTEXTMENU) Menu({(short)LOWORD(w), (short)HIWORD(w)}); else if (LOWORD(l) == WM_LBUTTONDOWN) g_panelWas = g_panel && IsWindow(g_panel); else if (LOWORD(l) == WM_LBUTTONDBLCLK) Twice();
      else if (LOWORD(l) == NIN_SELECT) TrayClick({(short)LOWORD(w), (short)HIWORD(w)}); else if (LOWORD(l) == NIN_KEYSELECT) OpenPanel({(short)LOWORD(w), (short)HIWORD(w)}, true); return 0;
    case WM_ASK: { if ((size_t)l >= g_screens.size()) return -1; Screen& s = *g_screens[l]; switch (w) { case 0: return s.now && !s.now->quitting ? s.now->paused ? 2 : 1 : 0; case 1: return s.covered; case 2: return s.now ? GetProcessId(s.now->proc) : 0; case 3: return s.still != nullptr; case 4: return (LRESULT)s.at; case 5: return s.next != nullptr; case 6: return (LRESULT)s.leaving.size(); case 7: return !g_trouble.empty(); case 8: return (LRESULT)g_events; case 9: return (LRESULT)g_looks; case 10: return s.next ? GetProcessId(s.next->proc) : 0; case 11: { DWORD n = 0; GetProcessHandleCount(GetCurrentProcess(), &n); return n + GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) + GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS); } case 12: return s.now && s.now->file != s.now->of.file; case 13: return g_copy.proc ? 1 : 0; case 14: return (g_pointer.mouse ? 1 : 0) + (g_pointer.keys ? 2 : 0); } return 0; }
    case WM_WTSSESSION_CHANGE:
      if (w == WTS_SESSION_LOCK) g_locked = true; else if (w == WTS_SESSION_UNLOCK || w == WTS_SESSION_LOGON) g_locked = false; else if (w == WTS_REMOTE_CONNECT || w == WTS_CONSOLE_DISCONNECT) g_away = true; else if (w == WTS_CONSOLE_CONNECT || w == WTS_REMOTE_DISCONNECT) g_away = false; else return 0;
      Log(L"session change %u", (unsigned)w); Look(); Settle(); return 0;
    case WM_POWERBROADCAST:
      if (w == PBT_APMSUSPEND) { g_asleep = true; Settle(); } else if (w == PBT_APMRESUMEAUTOMATIC || w == PBT_APMRESUMESUSPEND) { g_asleep = false; Look(); Settle(); }
      else if (w == PBT_POWERSETTINGCHANGE) { auto p = (POWERBROADCAST_SETTING*)l;
        if (p->PowerSetting == GUID_CONSOLE_DISPLAY_STATE) { bool d = p->Data[0] == 0; if (d != g_dark) { g_dark = d; Log(L"screen %s", d ? L"off" : L"on"); Look(); Settle(); } }
        else if (p->PowerSetting == GUID_POWER_SAVING_STATUS) { bool d = p->Data[0] != 0; if (d != g_saver) { g_saver = d; Log(L"battery saver %s", d ? L"on" : L"off"); Settle(); } }
        else if (p->PowerSetting == GUID_ACDC_POWER_SOURCE) { bool d = p->Data[0] == 1; if (d != g_battery) { g_battery = d; Log(L"%s", d ? L"on battery" : L"plugged in"); Settle(); } } }
      return TRUE;
    case WM_DISPLAYCHANGE: Log(L"screens changed"); SetTimer(h, T_DESK, 400, nullptr); return 0;
    case WM_TIMECHANGE: Round(); return 0;
    case WM_INPUT: OnInput((HRAWINPUT)l); break;                                   // and Windows tidies up after it
    case WM_ENDSESSION: if (w) { ShowPointer(true); Save(); } return 0;
    case WM_DESTROY: ShowPointer(true); IconsBack(); if (!g_paint.what.empty()) Unpaint(g_paint.what); Save(); Keys(false); if (HWND open = g_window ? g_window : FindWindow((kClass + L"Window").c_str(), nullptr)) PostMessage(open, WM_CLOSE, 0, 0); if (g_tray.cbSize) Shell_NotifyIcon(NIM_DELETE, &g_tray); for (auto& s : g_screens) { for (auto* q : {&s->now, &s->next}) if (*q) (*q)->Quit(); DropStill(*s); } PostQuitMessage(0); return 0;
  }
  return DefWindowProc(h, m, w, l);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR words, int) {
  std::wstring line = words; while (!line.empty() && line.front() == L' ') line.erase(0, 1); std::erase(line, L'"');
  HANDLE one = CreateMutex(nullptr, TRUE, (L"Local\\" + kClass).c_str());
  if (GetLastError() == ERROR_ALREADY_EXISTS) {                                    // already running: pass the words on
    HWND h = nullptr; for (int i = 0; i < 40 && !(h = FindWindow(kClass.c_str(), nullptr)); i++) Sleep(50); if (!h) return 1; DWORD pid; GetWindowThreadProcessId(h, &pid); AllowSetForegroundWindow(pid); if (line == L"start") return 0; if (line.empty()) line = L"open";
    COPYDATASTRUCT c{0x4244, (DWORD)(line.size() + 1) * 2, line.data()}; DWORD_PTR r = 0; SendMessageTimeout(h, WM_COPYDATA, 0, (LPARAM)&c, SMTO_ABORTIFHUNG, 5000, &r); return r ? 0 : 1;
  }
  if (line == L"exit") return 0;
  g_inst = inst; BeGentle(false); SetErrorMode(SEM_FAILCRITICALERRORS); g_dir = Env(L"BACKDROP_DATA", L""); if (g_dir.empty()) g_dir = Env(L"LOCALAPPDATA", L".") + L"\\Backdrop"; CreateDirectory(g_dir.c_str(), nullptr); Load(); ReadOptions(ReadAll(g_dir + L"\\options.txt")); Unlink(Room()); for (auto& c : AllCopies()) if (c.name.find(L".part") != std::wstring::npos) DeleteFile((Copies() + c.name).c_str());
  g_job = CreateJobObject(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION j{}; j.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE; SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &j, sizeof j);        // players can never outlive this process

  WNDCLASS wc{}; wc.lpfnWndProc = Proc; wc.hInstance = inst; wc.lpszClassName = kClass.c_str(); RegisterClass(&wc); wc.lpfnWndProc = StillProc; wc.lpszClassName = L"BackdropStill"; RegisterClass(&wc);
  g_me = CreateWindowEx(WS_EX_TOOLWINDOW, kClass.c_str(), L"Backdrop", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr); if (!g_me) return 1;
  if (HMODULE ux = LoadLibraryEx(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) if (auto dark = (int(WINAPI*)(int))GetProcAddress(ux, MAKEINTRESOURCEA(135))) dark(1);        // the menu follows Windows' light or dark setting
  g_taskbarCreated = RegisterWindowMessage(L"TaskbarCreated"); g_shellHook = RegisterWindowMessage(L"SHELLHOOK"); RegisterShellHookWindow(g_me);
  for (DWORD e : {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED}) SetWinEventHook(e, e, nullptr, OnEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
  if (kDesk.empty()) { SetWinEventHook(EVENT_SYSTEM_DESKTOPSWITCH, EVENT_SYSTEM_DESKTOPSWITCH, nullptr, OnDesktopSwitch, 0, 0, WINEVENT_OUTOFCONTEXT); SetUnhandledExceptionFilter(BeforeCrash); }
  WTSRegisterSessionNotification(g_me, NOTIFY_FOR_THIS_SESSION); for (auto* g : {&GUID_CONSOLE_DISPLAY_STATE, &GUID_POWER_SAVING_STATUS, &GUID_ACDC_POWER_SOURCE}) RegisterPowerSettingNotification(g_me, g, DEVICE_NOTIFY_WINDOW_HANDLE);
  g_away = GetSystemMetrics(SM_REMOTESESSION) != 0; Log(L"started"); AddTray(); Screens(); if (kDesk.empty()) Keys(true); if (std::string s = SignedIn(); s != g_signIn) { if (List* l = ListOf(g_now.list); l && l->every == kSignIn && !g_signIn.empty()) g_due = 1; g_signIn = s; SaveSoon(); } Look(); Round(); Settle(); if (line.empty()) { if (kDesk.empty()) OpenWindow(); } else if (line != L"start") Order(line);

  for (;;) {                                                                       // sleeps until Windows says something or a player ends
    std::vector<HANDLE> h; if (g_copy.proc) h.push_back(g_copy.proc); if (g_paint.proc) h.push_back(g_paint.proc); for (auto& s : g_screens) { for (auto* q : {&s->now, &s->next}) if (*q) h.push_back((*q)->proc); for (auto& q : s->leaving) h.push_back(q->proc); } if (h.size() > 60) h.resize(60);
    DWORD r = MsgWaitForMultipleObjectsEx((DWORD)h.size(), h.data(), INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE); if (r < WAIT_OBJECT_0 + h.size()) { Gone(); continue; }
    MSG m; while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) goto out; TranslateMessage(&m); DispatchMessage(&m); }
  }
out:
  { ULONGLONG t = GetTickCount64(); for (auto& s : g_screens) { for (auto* q : {&s->now, &s->next}) if (*q) s->leaving.push_back(std::move(*q)); for (auto& q : s->leaving) WaitForSingleObject(q->proc, (DWORD)std::max<LONGLONG>(0, 1500 - (LONGLONG)(GetTickCount64() - t))); } }
  Log(L"ended"); g_screens.clear(); CloseHandle(one); return 0;
}
