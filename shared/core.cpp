// See core.h. The rules here are the ones of the Windows controller (src/backdrop.cpp), without what only Windows has:
// recordings of scenes, lighter copies, desktop icons, the pointer, the lock screen.
#include "core.h"
#include "../src/version.h"
#include <sys/stat.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <system_error>
namespace fs = std::filesystem;

namespace bd {

/* ---------- small things ---------- */
std::string Env(const char* name, const char* otherwise) { const char* v = getenv(name); return v && *v ? v : otherwise; }

static bool Stat(const std::string& f, struct stat& s) { return !f.empty() && stat(f.c_str(), &s) == 0; }
static bool IsFile(const std::string& f) { struct stat s; return Stat(f, s) && S_ISREG(s.st_mode); }
static bool IsDir(const std::string& f) { struct stat s; return Stat(f, s) && S_ISDIR(s.st_mode); }
static long long TimeOf(const std::string& f) { struct stat s; return Stat(f, s) ? (long long)s.st_mtime : 0; }
static std::string Base(const std::string& f) { return f.substr(f.rfind('/') + 1); }
static std::string Lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
static bool Digits(const std::string& s) { return !s.empty() && s.size() < 20 && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }); }
static std::string Bool(bool v) { return v ? "true" : "false"; }

std::string Quoted(std::string_view s) {
  std::string o = "\""; char b[8];
  for (size_t i = 0; i < s.size();) {
    unsigned char c = (unsigned char)s[i], d = i + 1 < s.size() ? (unsigned char)s[i + 1] : 0;
    if (c == '"' || c == '\\') { o += '\\'; o += (char)c; i++; }
    else if (c < 32) { snprintf(b, sizeof b, "\\u%04x", c); o += b; i++; }
    else if (c < 128) { o += (char)c; i++; }
    else {
      size_t n = c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0; bool ok = n && i + n <= s.size();
      for (size_t k = 1; ok && k < n; k++) ok = ((unsigned char)s[i + k] & 0xC0) == 0x80;
      if ((c == 0xE0 && d < 0xA0) || (c == 0xED && d > 0x9F) || (c == 0xF0 && d < 0x90) || (c == 0xF4 && d > 0x8F)) ok = false;
      if (ok) { o += s.substr(i, n); i += n; } else { o += "\xEF\xBF\xBD"; i++; }
    }
  }
  return o + "\"";
}
std::string Hash(std::string_view s) {
  unsigned long long h = 14695981039346656037ull; for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
  char b[20]; snprintf(b, sizeof b, "%016llx", h); return b;
}
static std::string Escaped(std::string_view s, const char* keep = "") {
  std::string o; char b[4];
  for (unsigned char c : s) if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c && strchr(keep, c))) o += (char)c; else { snprintf(b, sizeof b, "%%%02X", c); o += b; }
  return o;
}
std::string FileUrl(const std::string& f) { return f.empty() ? "" : "file://" + Escaped(f, "/-_.~"); }
std::vector<std::string> Split(const std::string& s, char by) {
  std::vector<std::string> o; size_t a = 0; for (size_t b; (b = s.find(by, a)) != std::string::npos; a = b + 1) o.push_back(s.substr(a, b - a)); o.push_back(s.substr(a)); return o;
}
std::string ReadAll(const std::string& f, size_t most) {
  if (!IsFile(f)) return ""; std::ifstream i(f, std::ios::binary); std::string s, b(65536, 0);
  while (i && s.size() < most) { i.read(b.data(), (std::streamsize)b.size()); s.append(b, 0, (size_t)i.gcount()); } if (s.size() > most) s.resize(most);
  if (s.starts_with("\xEF\xBB\xBF")) s.erase(0, 3); return s;
}
bool WriteAll(const std::string& f, const std::string& s, bool secret) {
  std::string tmp = f + ".new"; std::error_code e; bool ok;
  { std::ofstream o(tmp, std::ios::binary | std::ios::trunc); if (secret) fs::permissions(tmp, fs::perms::owner_read | fs::perms::owner_write, e); o.write(s.data(), (std::streamsize)s.size()); o.flush(); ok = o.good(); }
  if (ok) fs::rename(tmp, f, e); if (ok && !e) return true; fs::remove(tmp, e); return false;
}
static bool OneOf(const std::string& f, std::initializer_list<const char*> kinds) { size_t d = f.rfind('.'); if (d == std::string::npos) return false; std::string x = Lower(f.substr(d + 1)); for (auto* k : kinds) if (x == k) return true; return false; }
bool IsPicture(const std::string& f) { return OneOf(f, {"jpg", "jpeg", "png", "bmp", "webp", "heic", "avif", "tif", "tiff"}); }
static bool IsVideo(const std::string& f) { return OneOf(f, {"mp4", "m4v", "mov", "webm", "mkv", "avi", "wmv"}); }
static double Num(const Settings& s, const char* k, double d) { auto i = s.find(k); return i == s.end() ? d : atof(i->second.c_str()); }
Box Place(double pw, double ph, double sw, double sh, const Settings& s) {
  if (pw <= 0 || ph <= 0) return {0, 0, sw, sh}; auto f = s.find("fit"); std::string fit = f == s.end() ? "fill" : f->second;
  double kx = sw / pw, ky = sh / ph; if (fit != "stretch") kx = ky = fit == "all" ? std::min(kx, ky) : std::max(kx, ky);
  double z = std::clamp(Num(s, "zoom", 100), 10., 1000.) / 100, w = pw * kx * z, h = ph * ky * z;
  return {(sw - w) * std::clamp(Num(s, "x", 50), 0., 100.) / 100, (sh - h) * std::clamp(Num(s, "y", 50), 0., 100.) / 100, w, h};
}

/* ---------- settings and how they start out ---------- */
static const int kDaily = 1440, kSignIn = -1;                         // a playlist changes every so many minutes; 0 only by Next
static const int kMinute = atoi(Env("BACKDROP_MINUTE_MS", "60000").c_str()), kGiveUp = atoi(Env("BACKDROP_GIVEUP_MS", "15000").c_str());
static const bool kTest = !Env("BACKDROP_TEST").empty();
static const Settings kDefault{{"theme", "windows"}, {"change", "fade"}, {"away", "play"}, {"battery", "saver"}, {"sound", "0"}, {"volume", "40"}, {"mature", "0"},
  {"fps", "0"}, {"quiet", "0"}, {"limit", "10"}, {"icons", "show"}, {"iconsafter", "5"}, {"iconsback", "move"}, {"pointer", "0"}, {"typing", "0"}, {"accent", "0"}, {"lock", "0"},      // this line: only for Windows, but the pages read them
  {"key.next", "Ctrl + Alt + Right"}, {"key.prev", "Ctrl + Alt + Left"}, {"key.pause", "Ctrl + Alt + Space"}, {"key.open", "Ctrl + Alt + B"}, {"key.mute", ""}, {"key.onoff", ""}};
std::string Core::Get(const std::string& k) const { auto i = set_.find(k); if (i != set_.end()) return i->second; auto d = def_.find(k); return d == def_.end() ? "" : d->second; }

static std::string Line(const Paper& p) { return p.id + "\t" + p.file + "\t" + p.title + (p.list.empty() ? "" : "\t" + p.list); }
static Paper Unline(const std::vector<std::string>& c, size_t i) { return c.size() > i + 2 ? Paper{c[i], c[i + 2], c[i + 1], c.size() > i + 3 ? c[i + 3] : ""} : Paper{}; }
static std::string Pairs(const Settings& s) { std::string o; for (auto& [k, v] : s) o += (o.empty() ? "" : ";") + k + "=" + v; return o; }
static Settings Unpairs(const std::string& s) { Settings o; for (auto& p : Split(s, ';')) { size_t e = p.find('='); if (e != std::string::npos && e) o[p.substr(0, e)] = p.substr(e + 1); } return o; }
static Rule ToRule(const std::vector<std::string>& c, size_t i) { return c.size() > i + 3 ? Rule{c[i], c[i + 1], c[i + 2] == "front", c[i + 3] == "mute", c[i + 3].starts_with("list:") ? c[i + 3].substr(5) : ""} : Rule{}; }
static std::string Line(const Rule& r) { return r.exe + "\t" + r.name + "\t" + (r.front ? "front" : "open") + "\t" + (r.mute ? "mute" : r.list.empty() ? "stop" : "list:" + r.list); }

Core::Core(Os& os, std::string dir, std::vector<std::string> steam) : os_(os), dir_(std::move(dir)), steam_(std::move(steam)), def_(kDefault) {
  if (os.Name() == "mac") for (auto& [k, v] : def_) if (k.starts_with("key.")) v.clear();          // there, Control and Option with an arrow or Space often belong to the system or a window manager already
}

void Core::Log(const std::string& s) {                                // kept small: one file, started again at 256 KB
  std::string f = dir_ + "/log.txt"; struct stat t; bool big = Stat(f, t) && t.st_size > 256 * 1024; time_t c = time(nullptr); char b[32]; strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", localtime(&c));
  std::ofstream(f, std::ios::binary | (big ? std::ios::trunc : std::ios::app)) << b << " " << s << "\n";
}
List* Core::ListOf(const std::string& id) { if (!id.empty()) for (auto& l : lists_) if (l.id == id) return &l; return nullptr; }
void Core::ReadLists(const std::string& s) {
  lists_.clear();
  for (auto& l : Split(s, '\n')) {
    auto c = Split(l, '\t');
    if (c[0] == "list" && c.size() > 6 && !c[1].empty()) {
      List n; n.id = c[1]; n.name = c[2]; n.every = std::clamp(atoi(c[3].c_str()), kSignIn, kDaily); n.shuffle = c[4] == "1"; n.from = atoi(c[5].c_str()); n.until = atoi(c[6].c_str());
      if (n.from < 0 || n.from > 23 || n.until < 0 || n.until > 23 || n.from == n.until) n.from = n.until = -1;
      lists_.push_back(std::move(n));
    } else if (c[0] == "item" && !lists_.empty()) { Paper p = Unline(c, 1); p.list = lists_.back().id; if (!p.file.empty()) lists_.back().items.push_back(std::move(p)); }
  }
}
void Core::Save() {
  os_.Never(T_SAVE); std::string s = "now\t" + Line(now_) + "\non\t" + (on_ ? "1" : "0") + "\n";
  for (auto& [k, v] : set_) s += "set\t" + k + "\t" + v + "\n";
  for (auto& [k, v] : papers_) if (!v.empty()) s += "paper\t" + k + "\t" + Pairs(v) + "\n";
  for (auto& [k, v] : used_) s += "used\t" + k + "\t" + std::to_string(v) + "\n";
  for (auto& r : rules_) s += "rule\t" + Line(r) + "\n";
  for (auto& p : past_) s += "past\t" + Line(p) + "\n";
  s += "due\t" + std::to_string(due_) + "\nsignin\t" + signIn_ + "\nhours\t" + slot_ + "\t" + by_ + "\n"; if (!before_.file.empty()) s += "before\t" + Line(before_) + "\n";
  for (auto& [k, v] : seen_) if (ListOf(k) && !v.empty()) { s += "seen\t" + k; for (auto& i : v) s += "\t" + i; s += "\n"; }
  for (auto& [k, v] : last_) if (ListOf(k)) s += "last\t" + k + "\t" + v + "\n";
  WriteAll(dir_ + "/state.txt", s);
}
void Core::Load() {
  ReadLists(ReadAll(dir_ + "/lists.txt"));
  for (auto& l : Split(ReadAll(dir_ + "/state.txt"), '\n')) {
    auto c = Split(l, '\t'); if (c.size() < 2) continue; const std::string& k = c[0];
    if (k == "now") now_ = Unline(c, 1);
    else if (k == "on") on_ = c[1] != "0";
    else if (k == "due") due_ = atoll(c[1].c_str());
    else if (k == "signin") signIn_ = c[1];
    else if (k == "before") before_ = Unline(c, 1);
    else if (k == "past") { Paper p = Unline(c, 1); if (!p.file.empty()) past_.push_back(p); }
    else if (k == "rule") { Rule r = ToRule(c, 1); if (!r.exe.empty()) rules_.push_back(r); }
    else if (k == "seen") { auto& s = seen_[c[1]]; for (size_t i = 2; i < c.size(); i++) s.insert(c[i]); }
    else if (c.size() < 3) continue;
    else if (k == "set") set_[c[1]] = c[2];
    else if (k == "paper") papers_[c[1]] = Unpairs(c[2]);
    else if (k == "used") used_[c[1]] = atoi(c[2].c_str());
    else if (k == "last") last_[c[1]] = c[2];
    else if (k == "hours") { slot_ = c[1]; by_ = c[2]; }
  }
  if (now_.file.empty()) now_ = {}; if (!ListOf(now_.list)) now_.list.clear();
}

void Core::Begin() {
  std::error_code e; fs::create_directories(Pictures(), e); fs::permissions(dir_, fs::perms::owner_all, e); Load(); Log("started, " VERSION);
  std::vector<std::string> all; std::set<std::string> once;             // Steam's own folder, and the others it was told to use
  auto add = [&](const std::string& f) { if (!IsDir(f)) return; std::error_code x; auto real = fs::canonical(f, x); if (!x && once.insert(real.string()).second) all.push_back(f); };
  for (auto& s : steam_) add(s);
  for (size_t i = 0, n = all.size(); i < n; i++) {
    std::string v = ReadAll(all[i] + "/steamapps/libraryfolders.vdf");
    for (size_t p = 0; (p = v.find("\"path\"", p)) != std::string::npos;) { p += 6; size_t a = v.find('"', p), b = a == std::string::npos ? a : v.find('"', a + 1); if (b == std::string::npos) break; add(v.substr(a + 1, b - a - 1)); p = b; }
  }
  steam_ = all;
  for (auto& s : steam_) { std::string shop = s + "/steamapps/workshop/content/431960", app = s + "/steamapps/common/wallpaper_engine"; if (IsDir(shop)) shops_.push_back(shop); if (engine_.empty() && IsDir(app)) engine_ = app; }
  key_ = os_.LoadKey(); stamp_ = Stamp(); taken_ = os_.Keys(Shortcuts());
  if (std::string s = os_.Session(); s != signIn_) { if (List* l = ListOf(now_.list); l && l->every == kSignIn && !signIn_.empty()) due_ = 1; signIn_ = s; SaveSoon(); }
  Look();
}
Settings Core::Shortcuts() const { Settings o; for (auto& [k, v] : def_) if (k.starts_with("key.")) o[k.substr(4)] = Get(k); return o; }

/* ---------- how the wallpaper looks, as the player wants to hear it ---------- */
Settings Core::Dressed() {
  static const Settings none; auto f = papers_.find(now_.id); const Settings& p = f == papers_.end() ? none : f->second; auto t = [&](const char* k, const char* d) { auto i = p.find(k); return i == p.end() ? std::string(d) : i->second; };
  Settings o{{"fit", t("fit", "fill")}, {"zoom", t("zoom", "100")}, {"x", t("x", "50")}, {"y", t("y", "50")}, {"flip", t("flip", "0")}, {"speed", t("speed", "100")}, {"change", Get("change")}}; std::string look = t("look", ""); char b[48];
  for (auto [k, n] : {std::pair{"b", "brightness"}, {"c", "contrast"}, {"s", "saturate"}}) if (double v = Num(p, k, 100); v != 100) { snprintf(b, sizeof b, " %s(%g)", n, v / 100); look += b; }
  if (double v = Num(p, "h", 0); v != 0) { snprintf(b, sizeof b, " hue-rotate(%gdeg)", v); look += b; }
  o["look"] = look; snprintf(b, sizeof b, "%g", Get("sound") == "1" && !mute_ ? atof(Get("volume").c_str()) * Num(p, "vol", 100) / 100 : 0.); o["vol"] = b; return o;
}
void Core::Dress() { if (shown_.file.empty() && asked_.empty()) return; Settings d = Dressed(); if (d != dressed_) os_.Dress(dressed_ = d); }

/* ---------- what should be happening, and making it so ---------- */
bool Core::Saving() const { std::string b = Get("battery"); return (saver_ && b != "play") || (battery_ && b == "always"); }
std::string Core::Why() {
  auto s = os_.Screens(); bool covered = !s.empty() && std::all_of(s.begin(), s.end(), [](auto& x) { return x.covered; });
  return !hidden_.empty() ? "locked" : !stopFor_.empty() ? "rule" : Saving() ? "battery" : covered ? "covered" : otherApp_ ? "app" : "";
}
std::vector<bool> Core::May() {                                       // by screen: may something move on it now?
  bool any = on_ && !paused_ && !Saving() && !otherApp_ && stopFor_.empty() && hidden_.empty(); std::vector<bool> o; for (auto& s : os_.Screens()) o.push_back(any && !s.covered); return o;
}
void Core::Bring() {                                                  // has the desktop show what is chosen
  if (asked_ == now_.file) return Dress(); os_.Never(T_SLOW);
  if (shown_.file == now_.file) { if (!asked_.empty()) { os_.Drop(); dressed_.clear(); } asked_.clear(); shown_ = now_; return Dress(); }
  asked_ = now_.file; again_ = false; os_.Show(asked_, dressed_ = Dressed()); os_.After(T_SLOW, kGiveUp);
}
void Core::Settle() {
  if (!lists_.empty()) os_.After(T_ROUND, 60);                        // is it a playlist's turn? Asked again whenever something changed
  if (!on_ || now_.file.empty()) { os_.Never(T_SLOW); if (!shown_.file.empty() || !asked_.empty()) os_.Clear(); shown_ = {}; asked_.clear(); }
  else if (trouble_.empty()) Bring();
  os_.Run(May()); os_.Changed();
}
void Core::Ready(const std::string& file) { if (file != asked_) return; asked_.clear(); os_.Never(T_SLOW); shown_ = now_; Settle(); Changed(); }
void Core::Failed(const std::string& file, const std::string& how) {  // the one that was there stays; nothing is tried over and over
  bool next = file == asked_ && !asked_.empty(); if (!next && (file != shown_.file || shown_.file.empty())) return;
  Log("can't play " + std::string(IsPicture(file) ? "a picture" : "a video") + (how.empty() ? ": damaged, or of an unknown kind" : ": " + how)); os_.Never(T_SLOW); asked_.clear(); dressed_.clear(); if (next) os_.Drop(); else { os_.Clear(); shown_ = {}; }
  bad_.insert(file); failed_ = now_; how_ = how; fails_++; std::string list = now_.list; if (!shown_.file.empty()) now_ = shown_; else trouble_ = "It can't be played";
  SaveSoon(); GoOn(list); Settle(); Changed();
}
void Core::Hidden(const std::string& why, bool on) { bool was = !hidden_.empty(); if (on) hidden_.insert(why); else hidden_.erase(why); if (was != !hidden_.empty()) { Settle(); Changed(); } }
void Core::Power(bool battery, bool saver) { if (battery == battery_ && saver == saver_) return; battery_ = battery; saver_ = saver; Settle(); Changed(); }
void Core::NewScreens() { os_.Page("{\"t\":\"screens\",\"screens\":" + ScreensJson() + "}"); shown_ = {}; asked_.clear(); Settle(); Changed(); }
void Core::Rules() {
  stopFor_.clear(); listFor_.clear(); mute_ = false; if (rules_.empty()) return; std::set<std::string> open = os_.Open(); std::string front = Lower(os_.Front());
  for (auto& r : rules_) {
    std::string exe = Lower(r.exe); if (r.front ? front != exe : !open.count(exe)) continue;
    if (r.mute) mute_ = true;
    else if (r.list.empty()) { if (stopFor_.empty()) stopFor_ = r.name; }
    else if (List* l = ListOf(r.list); l && !l->items.empty() && listFor_.empty()) listFor_ = r.list;
  }
}
void Core::Look() {
  if (!rules_.empty()) os_.After(T_LOOK, 5000);                       // not every system says when a program starts
  bool mute = mute_, told = true; std::string list = listFor_; otherApp_ = Get("away") == "pause" && !os_.Front().empty(); Rules();
  if (mute != mute_) Dress(); else told = false; if (std::string w = Why(); w != why_ || list != listFor_) { why_ = w; told = true; } Settle(); if (told) Changed();
}

/* ---------- choosing ---------- */
static long long Milli() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
static tm Local() { time_t t = time(nullptr); return *localtime(&t); }
void Core::Due() {                                                    // when the playlist changes next, counted from now
  List* l = ListOf(now_.list); due_ = 0; if (!l || l->every <= 0) return; due_ = Milli() + (long long)l->every * kMinute; if (l->every != kDaily) return;
  tm t = Local(); t.tm_mday++; t.tm_hour = t.tm_min = t.tm_sec = 0; t.tm_isdst = -1; if (time_t n = mktime(&t); n > 0) due_ = (long long)n * 1000;          // a new day, a new wallpaper
}
void Core::Shown() { if (now_.list.empty()) return; seen_[now_.list].insert(now_.id); last_[now_.list] = now_.id; }
void Core::Play(Paper p, bool back) {                                 // one that is passed before it could be seen is no place to go back to
  if (!ListOf(p.list)) p.list.clear(); if (!auto_ && p.list != by_) { by_.clear(); before_ = {}; }          // he chose something else during a playlist's hours: that stays
  if (on_ && p.file == now_.file && p.id == now_.id && trouble_.empty()) { paused_ = false; now_.list = p.list; Shown(); Due(); SaveSoon(); return Settle(); }          // already there: at most it was paused, or comes from another playlist now
  if (!back && on_ && !now_.file.empty() && p.id != now_.id && asked_.empty()) { past_.push_back(now_); if (past_.size() > 50) past_.erase(past_.begin()); }
  now_ = std::move(p); on_ = true; paused_ = false; trouble_.clear(); bad_.erase(now_.file); if (!auto_) used_[now_.id]++; Shown(); Due(); SaveSoon(); Settle();
}
bool Core::Playable(const Paper& p) { return !p.file.empty() && p.id != now_.id && !bad_.count(p.file) && IsFile(p.file); }
Paper Core::Pick(List& l, int d) {                                    // the playlist's next one: in order, or any that wasn't shown yet in this round
  int n = (int)l.items.size(), at = -1; if (!n) return {};
  if (l.shuffle && d > 0) {
    auto& seen = seen_[l.id];
    for (int round = 0; round < 2; round++) { std::vector<Paper*> o; for (auto& p : l.items) if (!seen.count(p.id)) o.push_back(&p); std::shuffle(o.begin(), o.end(), dice_); for (auto* p : o) if (Playable(*p)) return *p; seen.clear(); }
    return {};
  }
  for (auto& id : {now_.list == l.id ? now_.id : last_[l.id], last_[l.id]}) for (int i = 0; i < n && at < 0; i++) if (l.items[(size_t)i].id == id) at = i;
  if (at < 0 && d < 0) at = 0;                                        // the one on the desktop may have been taken out of it
  for (int k = 1; k <= n; k++) { Paper& p = l.items[(size_t)(((at + d * k) % n + n) % n)]; if (Playable(p)) return p; } return {};
}
void Core::PlayList(List& l) {                                        // starts it, or goes on with it
  if (now_.list == l.id && trouble_.empty()) { if (!on_) Turn(true); if (paused_) Hold(false); return SaveSoon(); }
  Paper p = Pick(l, 1); if (p.file.empty()) for (auto& i : l.items) if (i.id == now_.id) p = i; if (!p.file.empty()) Play(p);
}
void Core::GoOn(const std::string& list) { if (List* l = ListOf(list)) { Paper p = Pick(*l, 1); if (!p.file.empty()) { auto_ = true; Play(p); auto_ = false; } } }          // past one that can't be played
void Core::Step(int d) {                                              // through the playlist that is on, or the list he was last looking at in the window
  if (List* l = ListOf(now_.list)) { Paper p = Pick(*l, d); if (!p.file.empty()) Play(p, d < 0); return; }
  std::vector<Paper> o; for (auto& l : Split(ReadAll(dir_ + "/order.txt"), '\n')) { Paper p = Unline(Split(l, '\t'), 0); if (!p.file.empty()) o.push_back(p); }
  int n = (int)o.size(), at = d > 0 ? -1 : n; for (int i = 0; i < n; i++) if (o[(size_t)i].id == now_.id) at = i;
  for (int k = 1; k <= n; k++) { Paper& p = o[(size_t)(((at + d * k) % n + n) % n)]; if (Playable(p)) return Play(p, d < 0); }
}
void Core::Back() { while (!past_.empty()) { Paper p = past_.back(); past_.pop_back(); if (Playable(p)) return Play(p, true); } Step(-1); }
static bool Renews(const List* l) { return l && l->every > 0 && l->every != kDaily; }          // what he paused on shouldn't vanish the moment it moves again
void Core::Turn(bool on) { if (on && !on_ && Renews(ListOf(now_.list))) Due(); on_ = on; if (on) { paused_ = false; trouble_.clear(); } SaveSoon(); Settle(); }
void Core::Hold(bool on) { if (paused_ && !on && Renews(ListOf(now_.list))) Due(); paused_ = on; Settle(); }
void Core::Toggle() { if (!on_ || !trouble_.empty()) Turn(true); else Hold(!paused_); }

static bool In(const List& l, int h) { return l.from >= 0 && !l.items.empty() && (l.from < l.until ? h >= l.from && h < l.until : h >= l.from || h < l.until); }
void Core::Round() {                                                  // is it time for a playlist to start, change or end? While nobody can see the desktop it waits
  os_.Never(T_ROUND); auto may = May(); if (lists_.empty() || std::none_of(may.begin(), may.end(), [](bool b) { return b; })) return;
  tm t = Local(); int hour = hour_ >= 0 ? hour_ : t.tm_hour; std::string cur = ListOf(listFor_) ? listFor_ : ""; bool hours = false, told = false; for (auto& l : lists_) { hours |= l.from >= 0; if (cur.empty() && In(l, hour)) cur = l.id; }
  List* on = ListOf(now_.list); long long now = Milli(); if (on && on->every > 0 && due_ > now + (long long)on->every * kMinute) Due();          // the clock was put back
  auto_ = true;
  if (cur != slot_) {
    slot_ = cur; told = true; SaveSoon(); Log(cur.empty() ? "a playlist's time is over" : "a playlist's time begins");
    if (!cur.empty()) { if (now_.list != cur) { if (by_.empty()) before_ = now_; by_ = cur; PlayList(*ListOf(cur)); } }
    else if (!by_.empty()) { Paper p = before_; bool ours = now_.list == by_; by_.clear(); before_ = {}; if (ours && Playable(p)) Play(p); }          // what was on before comes back
  } else if (on && due_ && now >= due_) { Due(); Step(1); told = true; }
  auto_ = false; long long next = hours ? 3600500 - (t.tm_min * 60 + t.tm_sec) * 1000 : 0; if (due_ && ListOf(now_.list)) { long long left = std::clamp(due_ - Milli(), 50ll, 3600000ll); next = next ? std::min(next, left) : left; }
  if (next) os_.After(T_ROUND, (int)next); else os_.Never(T_ROUND); if (told) Changed();
}
void Core::NewLists(const std::string& s) {                           // the window changed something about them
  List was; if (List* l = ListOf(now_.list)) was = *l; WriteAll(dir_ + "/lists.txt", s); ReadLists(s);
  if (List* l = ListOf(now_.list)) {
    if (l->every != was.every) Due();
    if (std::none_of(l->items.begin(), l->items.end(), [&](auto& p) { return p.id == now_.id; })) for (size_t i = 0; i < was.items.size(); i++) if (was.items[i].id == now_.id) last_[l->id] = i ? was.items[i - 1].id : "";
  } else { now_.list.clear(); due_ = 0; }
  int hour = hour_ >= 0 ? hour_ : Local().tm_hour; if (List* l = ListOf(by_); !by_.empty() && by_ != listFor_ && (!l || !In(*l, hour))) { by_.clear(); before_ = {}; slot_.clear(); }          // he took its hours away while it was playing: it stays on
  SaveSoon(); Settle();
}

/* ---------- what it tells the window and the menu ---------- */
std::string Core::Said() {                                            // one line, in the same words as the bar in the window
  if (now_.file.empty()) return "Choose one in your library"; if (!on_) return "Your normal desktop picture is showing"; if (!trouble_.empty()) return trouble_; if (!asked_.empty()) return "Setting…"; if (paused_) return "Paused";
  std::string w = Why(); if (w == "locked") return "Stopped"; if (w == "rule") return "Stopped while " + stopFor_ + " is open"; if (w == "battery") return "Paused to save your battery"; if (w == "covered") return "Stopped while your desktop is covered"; if (w == "app") return "Paused while you use another app";
  if (List* l = ListOf(now_.list)) return l->name + " playlist"; return IsPicture(now_.file) ? "A still picture" : "Playing";
}
std::string Core::ScreensJson() {
  std::string o; for (auto& s : os_.Screens()) o += (o.empty() ? "" : ",") + ("{\"w\":" + std::to_string(s.w) + ",\"h\":" + std::to_string(s.h) + ",\"hz\":" + std::to_string(s.hz) + ",\"main\":" + Bool(s.main) + "}"); return "[" + o + "]";
}
std::string Core::State() {
  auto paper = [](const Paper& p) { return "{\"id\":" + Quoted(p.id) + ",\"title\":" + Quoted(p.title) + ",\"file\":" + Quoted(p.file) + "}"; }; auto list = [](const std::string& s) { return s.empty() ? s : s.substr(1); };
  auto map = [](const Settings& s) { std::string o; for (auto& [k, v] : s) o += (o.empty() ? "" : ",") + Quoted(k) + ":" + Quoted(v); return "{" + o + "}"; };
  Settings all = def_; for (auto& [k, v] : set_) all[k] = v; std::string papers, used, rules, taken;
  for (auto& [k, v] : papers_) if (!v.empty()) papers += "," + Quoted(k) + ":" + map(v);
  for (auto& [k, v] : used_) used += "," + Quoted(k) + ":" + std::to_string(v);
  for (auto& k : taken_) taken += "," + Quoted(k);
  for (auto& r : rules_) rules += ",{\"exe\":" + Quoted(r.exe) + ",\"app\":" + Quoted(r.name) + ",\"when\":\"" + (r.front ? "front" : "open") + "\",\"then\":" + Quoted(r.mute ? "mute" : r.list.empty() ? "stop" : r.list) + "}";
  return "{\"on\":" + Bool(on_) + ",\"paused\":" + Bool(paused_) + ",\"why\":\"" + Why() + "\",\"rule\":" + Quoted(stopFor_) + ",\"now\":" + (now_.file.empty() ? "null" : paper(now_)) + ",\"list\":" + Quoted(now_.list) + ",\"due\":" + std::to_string(due_)
    + ",\"busy\":" + Bool(!asked_.empty()) + ",\"trouble\":" + Quoted(trouble_) + ",\"fails\":" + std::to_string(fails_) + ",\"failed\":" + paper(failed_) + ",\"how\":" + Quoted(how_) + ",\"again\":[],\"films\":[],\"copy\":null,\"light\":{},\"none\":[],\"bytes\":0"
    + ",\"set\":" + map(all) + ",\"def\":" + map(def_) + ",\"papers\":{" + list(papers) + "},\"used\":{" + list(used) + "},\"rules\":[" + list(rules) + "],\"taken\":[" + list(taken) + "],\"fades\":false,\"elsewhere\":false,\"refused\":\"\",\"start\":" + Bool(os_.Starts())
    + ",\"other\":false,\"past\":" + std::to_string(past_.size()) + ",\"pids\":[]}";
}
void Core::Changed() { why_ = Why(); os_.Changed(); os_.Page("{\"t\":\"state\",\"n\":" + std::to_string(n_) + ",\"s\":" + State() + "}"); }

/* ---------- orders, from the command line and from the window ---------- */
void Core::Set(const std::string& k, const std::string& v) {
  static const std::set<std::string> own{"fit", "zoom", "x", "y", "flip", "look", "speed", "vol", "b", "c", "s", "h"};
  if (own.count(k)) { if (!now_.id.empty()) papers_[now_.id][k] = v; SaveSoon(); return Dress(); }
  if (k == "start") return os_.Start(v == "1"); auto d = def_.find(k); if (d == def_.end()) return; if (d->second == v) set_.erase(k); else set_[k] = v; SaveSoon();
  if (k == "sound" || k == "volume" || k == "change") Dress(); else if (k == "away") Look(); else if (k == "battery") Settle(); else if (k.starts_with("key.")) taken_ = os_.Keys(Shortcuts());
}
void Core::Do(const std::string& all) {
  size_t nl = all.find('\n'); std::string head = all.substr(0, nl), body = nl == std::string::npos ? "" : all.substr(nl + 1); auto c = Split(head, '\t'); std::vector<std::string> rest; for (auto& l : Split(body, '\n')) if (!l.empty()) rest.push_back(l);
  const std::string& w = c[0];
  if (w == "show") { Paper p = Unline(c, 1); if (!p.file.empty()) Play(p); }
  else if (w == "lists") NewLists(body);
  else if (w == "playlist" && c.size() > 1) { if (List* l = ListOf(c[1])) PlayList(*l); }
  else if (w == "order") { WriteAll(dir_ + "/order.txt", body); return; }          // this one and the next only ever come from the window itself
  else if (w == "papers") { for (auto& l : rest) { auto q = Split(l, '\t'); if (q.size() < 2) continue; Settings s = Unpairs(q[1]); if (s.empty()) papers_.erase(q[0]); else papers_[q[0]] = s; } SaveSoon(); return Dress(); }
  else if (w == "sets") { for (auto& l : rest) { auto q = Split(l, '\t'); if (q.size() > 1) Set(q[0], q[1]); } }
  else if (w == "rules") { rules_.clear(); for (auto& l : rest) { Rule r = ToRule(Split(l, '\t'), 0); if (!r.exe.empty()) rules_.push_back(r); } SaveSoon(); Look(); }
  else if (w == "forget" && c.size() > 1) { std::erase_if(past_, [&](auto& p) { return p.id == c[1]; }); SaveSoon(); }
  else if (w == "keys" && c.size() > 1) taken_ = os_.Keys(c[1] == "on" ? Shortcuts() : Settings{});
  else if (w != "options" && w != "record" && w != "clear") {
    size_t a = head.find(' '); std::string v = head.substr(0, a), r = a == std::string::npos ? "" : head.substr(a + 1); if (v != "tell") Log("asked: " + v);
    if (v == "open" || v.empty()) os_.OpenWindow();
    else if (v == "play" && !r.empty()) { std::string n = Base(r); Play({"f" + Hash(r), n.substr(0, n.rfind('.')), r, ""}); }
    else if (v == "playlist") { for (auto& l : lists_) if (Lower(l.name) == Lower(r)) { PlayList(l); break; } }
    else if (v == "pause") Hold(true);
    else if (v == "resume") Hold(false);
    else if (v == "toggle") Toggle();
    else if (v == "next") Step(1);
    else if (v == "prev") Back();
    else if (v == "off") Turn(false);
    else if (v == "on") Turn(true);
    else if (v == "sound") Set("sound", Get("sound") == "1" ? "0" : "1");
    else if (v == "exit") return os_.Quit();
    else if (v == "set") { size_t b = r.find(' '); Set(r.substr(0, b), b == std::string::npos ? "" : r.substr(b + 1)); }
    else if (v == "hour" && kTest) { hour_ = atoi(r.c_str()); Round(); }
  }
  Changed();
}
std::string Core::Order(const std::string& text) { if (text == "state") return State(); if (text == "report") return Report(); Do(text); return ""; }
void Core::Shortcut(const std::string& k) { Do(k == "pause" ? "toggle" : k == "mute" ? "sound" : k == "onoff" ? on_ ? "off" : "on" : k); }
void Core::Tick(Timer t) {
  if (t == T_SAVE) Save(); else if (t == T_ROUND) Round(); else if (t == T_LOOK) Look(); else if (t == T_WATCH) Watch();
  else if (t == T_SLOW && !asked_.empty()) { if (again_) return Failed(asked_, "slow"); again_ = true; Log("slow to start: once more"); os_.Show(asked_, dressed_ = Dressed()); os_.After(T_SLOW, kGiveUp); }
}

/* ---------- what is on this computer: only ever read ---------- */
std::string Core::Stamp() { std::string o; for (auto& s : shops_) o += std::to_string(TimeOf(s)) + " "; return o; }
std::string Core::Library() {
  std::string o; std::error_code e;
  for (auto& shop : shops_) {
    std::string half = shop.substr(0, shop.size() - 14) + "downloads/431960/";          // Steam is still bringing these
    for (auto& d : fs::directory_iterator(shop, fs::directory_options::skip_permission_denied, e)) {
      std::string id = d.path().filename().string(), dir = shop + "/" + id; if (!Digits(id) || IsDir(half + id)) continue; std::string p = ReadAll(dir + "/project.json", 1 << 20); if (p.empty()) continue;
      o += (o.empty() ? "" : ",") + ("{\"id\":" + Quoted(id) + ",\"dir\":" + Quoted(dir) + ",\"at\":" + std::to_string(TimeOf(dir)) + ",\"p\":" + Quoted(p) + "}");
    }
  }
  return "[" + o + "]";
}
static std::string StampOf(const std::string& f) { struct stat s; return Stat(f, s) ? Hash(std::to_string((long long)s.st_size) + "." + std::to_string((long long)s.st_mtime)).substr(0, 8) : ""; }
std::string Core::Facts(const std::vector<std::string>& files) {      // for each file: is it there, how big, its short name, where the page can see it, its library picture and when that was made
  std::string o;
  for (auto& f : files) {
    if (f.find('/') == std::string::npos) continue; struct stat s; bool y = Stat(f, s) && S_ISREG(s.st_mode); std::string k = Hash(f), pic = k + "-" + StampOf(f) + ".jpg"; bool has = IsFile(Pictures() + "/" + pic);
    if (!y) { std::error_code e; for (auto& d : fs::directory_iterator(Pictures(), e)) if (std::string n = d.path().filename().string(); n.starts_with(k)) { pic = n; has = true; } }
    o += (o.empty() ? "" : ",") + Quoted(f) + ":{\"ok\":" + Bool(y) + ",\"bytes\":" + std::to_string(y ? (long long)s.st_size : 0) + ",\"key\":" + Quoted(k) + ",\"url\":" + Quoted(FileUrl(f)) + ",\"pic\":" + Quoted(pic) + ",\"has\":" + Bool(has) + ",\"at\":" + std::to_string(has ? TimeOf(Pictures() + "/" + pic) : 0) + "}";
  }
  return "{" + o + "}";
}
void Core::Items() { os_.Page("{\"t\":\"items\",\"items\":" + Library() + ",\"cache\":" + Quoted(engine_.empty() ? "" : ReadAll(engine_ + "/bin/workshopcache.json")) + "}"); }
void Core::Focused() { if (std::string s = Stamp(); s != stamp_) { stamp_ = s; Items(); } }          // Steam may have brought something new
void Core::Picked(const std::vector<std::string>& files) {            // a folder stands for the videos and pictures in it
  std::vector<std::string> all;
  for (auto& f : files) {
    if (!IsDir(f)) { all.push_back(f); continue; } std::error_code e; std::vector<std::string> in;
    for (auto& d : fs::directory_iterator(f, fs::directory_options::skip_permission_denied, e)) { std::string n = f + (f.back() == '/' ? "" : "/") + d.path().filename().string(); if (Base(n)[0] != '.' && IsFile(n) && (IsPicture(n) || IsVideo(n)) && in.size() < 2000) in.push_back(n); }
    std::sort(in.begin(), in.end()); all.insert(all.end(), in.begin(), in.end());
  }
  std::string o; for (auto& f : all) o += (o.empty() ? "" : ",") + Quoted(f); os_.Page("{\"t\":\"picked\",\"files\":[" + o + "]}");
}

/* ---------- Steam: searching the Workshop with his own key ---------- */
// The key travels only in a header to Steam's own address, and never reaches the page, the log or a report.
static std::string Steam(const std::string& path) { static const std::string to = kTest ? Env("BACKDROP_STEAM_API") : ""; return (to.empty() ? "https://api.steampowered.com" : "http://" + to) + path; }          // only in the tests: a stand-in on this computer
static std::string Find(const std::string& json) { return Steam("/IPublishedFileService/QueryFiles/v1/?input_json=" + Escaped(json)); }
void Core::Shop(const std::string& what, const std::string& with) {   // the three questions the page may ask
  std::string url; if (what == "find") url = Find(with); else if (what == "by") url = Steam("/IPublishedFileService/GetUserFiles/v1/?input_json=" + Escaped(with));
  else if (what == "who" && !with.empty() && std::all_of(with.begin(), with.end(), [](char c) { return (c >= '0' && c <= '9') || c == ','; })) url = Steam("/ISteamUser/GetPlayerSummaries/v2/?steamids=" + with);
  auto answer = [this, n = n_](int code, const std::string& body) { os_.Page("{\"t\":\"shop\",\"n\":" + std::to_string(n) + ",\"code\":" + std::to_string(code) + ",\"body\":" + (code == 200 ? Quoted(body) : "\"\"") + "}"); };
  if (key_.empty()) return answer(403, ""); if (url.empty() || with.size() > 6000 || calls_ >= 6) return answer(429, ""); calls_++;
  os_.Fetch(url, key_, [this, answer](int code, int result, std::string body) { calls_--; if (code == 200 && result != 1) code = result == 84 ? 429 : 503; answer(code, body); });          // too busy, Steam still says 200 and sends a list with nothing in it
}
/* what Steam is bringing: looked at once a second, and only while something is on its way */
void Core::Watch() {
  bool came = false;
  for (auto i = coming_.begin(); i != coming_.end();) {
    bool here = false, half = false; for (auto& s : steam_) { here |= IsFile(s + "/steamapps/workshop/content/431960/" + i->first + "/project.json"); half |= IsDir(s + "/steamapps/workshop/downloads/431960/" + i->first); }
    int now = here && !half ? 2 : half ? 1 : 0; if (now == 2 && i->second == 2) { came = true; i = coming_.erase(i); continue; }
    if ((now == 1) != (i->second == 1) && now != 2) os_.Page("{\"t\":\"coming\",\"id\":" + Quoted(i->first) + ",\"down\":" + Bool(now == 1) + "}"); i->second = now; ++i;
  }
  if (!coming_.empty()) os_.After(T_WATCH, 1000); if (!came) return;
  for (auto& s : steam_) { std::string shop = s + "/steamapps/workshop/content/431960"; if (IsDir(shop) && std::find(shops_.begin(), shops_.end(), shop) == shops_.end()) shops_.push_back(shop); } stamp_ = Stamp(); Items();
}

/* ---------- the window ---------- */
void Core::Init() {
  std::string own = ReadAll(dir_ + "/library.json"), lists = dir_ + "/lists.txt"; bool made = IsFile(lists); coming_.clear(); auto we = [&](const char* f) { return engine_.empty() ? std::string() : ReadAll(engine_ + f); };          // no playlists file yet: the page brings over the ones from Wallpaper Engine
  os_.Page("{\"t\":\"init\",\"own\":" + (own.empty() ? "null" : Quoted(own)) + ",\"items\":" + Library() + ",\"cache\":" + Quoted(we("/bin/workshopcache.json")) + ",\"lists\":" + (made ? Quoted(ReadAll(lists)) : "null") + ",\"config\":" + (own.empty() || !made ? Quoted(we("/config.json")) : "\"\"")
    + ",\"engine\":" + Bool(!engine_.empty()) + ",\"key\":" + Bool(!key_.empty()) + ",\"looks\":" + os_.Looks() + ",\"screens\":" + ScreensJson() + ",\"max\":false,\"version\":\"" VERSION "\"}");
  Changed();
}
void Core::OnPage(const std::string& all) {
  size_t a = all.find('\n'), b = a == std::string::npos ? a : all.find('\n', a + 1); if (a == std::string::npos) return; if (unsigned n = (unsigned)strtoul(all.c_str(), nullptr, 10)) n_ = n;
  std::string w = all.substr(a + 1, b == std::string::npos ? b : b - a - 1), rest = b == std::string::npos ? "" : all.substr(b + 1);
  if (w == "ready") Init();
  else if (w == "do") Do(rest);
  else if (w == "tell") Changed();
  else if (w == "save") WriteAll(dir_ + "/library.json", rest);
  else if (w == "facts") os_.Page("{\"t\":\"facts\",\"f\":" + Facts(Split(rest, '\n')) + "}");
  else if (w == "stills") {
    for (auto& r : Split(rest, '\n')) { auto c = Split(r, '\t'); if (c.size() != 3 || c[2].find_first_of("\\/:") != std::string::npos) continue;
      os_.Still(c[1], Pictures() + "/" + c[2], [this, i = atoi(c[0].c_str())](bool ok) { os_.Page("{\"t\":\"still\",\"n\":" + std::to_string(i) + ",\"ok\":" + Bool(ok) + "}"); }); }
  }
  else if (w == "apps") { std::string o; for (auto& x : os_.Apps()) o += (o.empty() ? "" : ",") + ("{\"exe\":" + Quoted(x.exe) + ",\"app\":" + Quoted(x.name) + "}"); os_.Page("{\"t\":\"apps\",\"apps\":[" + o + "]}"); }
  else if (w == "numbers") os_.Page(os_.Numbers());
  else if (w == "reveal") os_.Reveal(rest);
  else if (w == "steam") { if (Digits(rest)) os_.Go("steam://url/CommunityFilePage/" + rest); }
  else if (w == "shop") { size_t c = rest.find('\n'); if (c != std::string::npos) Shop(rest.substr(0, c), rest.substr(c + 1)); }
  else if (w == "key") {                                              // kept only once Steam has accepted it
    if (rest.size() != 32 || rest.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return;
    os_.Fetch(Find("{\"query_type\":1,\"appid\":431960,\"numperpage\":1,\"cursor\":\"*\"}"), rest, [this, rest](int code, int, std::string) {
      bool ok = code == 200 && os_.KeepKey(rest); if (ok) key_ = rest; os_.Page("{\"t\":\"key\",\"ok\":" + Bool(ok) + ",\"code\":" + std::to_string(code) + "}"); });
  }
  else if (w == "keyoff") { key_.clear(); os_.KeepKey(""); }
  else if (w == "keypage") os_.Go("https://steamcommunity.com/dev/apikey");
  else if (w == "items") { stamp_ = Stamp(); Items(); }
  else if (w == "coming") { std::map<std::string, int> now; for (auto& i : Split(rest, ' ')) if (Digits(i)) now[i] = coming_.count(i) ? coming_[i] : 0; coming_ = now; if (now.empty()) os_.Never(T_WATCH); else os_.After(T_WATCH, 1000); }
  else os_.Window(w, rest);
}
std::string Core::Report() {                                          // for a problem report: nothing that says who he is
  std::string o = "Backdrop " VERSION "\n" + os_.System() + "\nScreens " + ScreensJson() + "\n\nSettings\n"; for (auto& l : Split(ReadAll(dir_ + "/state.txt"), '\n')) if (l.starts_with("set\t") || l.starts_with("rule\t") || l.starts_with("on\t")) o += l + "\n";
  o += "\nLog\n" + ReadAll(dir_ + "/log.txt");
  for (auto& [x, y] : {std::pair{Env("HOME"), std::string("(home)")}, {Env("USER"), std::string("(name)")}}) if (x.size() > 2) for (size_t p = 0; (p = o.find(x, p)) != std::string::npos; p += y.size()) o.replace(p, x.size(), y);
  return o;
}

}  // namespace bd
