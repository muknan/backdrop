// What is the same in Backdrop on macOS and Linux: what plays, playlists, app rules, settings, the library and the Steam search.
// It makes no system calls of its own. Everything a system does its own way goes through Os, so this part can be tested anywhere.
// The Windows version has its own controller in src/; both keep the same files and talk to the same pages.
#pragma once
#include <functional>
#include <map>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace bd {

using Settings = std::map<std::string, std::string>;
struct Paper { std::string id, title, file, list; };                 // list: the playlist it was shown by, if any
struct Rule { std::string exe, name; bool front = false, mute = false; std::string list; };
struct List { std::string id, name; std::vector<Paper> items; int every = 30, from = -1, until = -1; bool shuffle = true; };
struct Screen { int w = 0, h = 0, hz = 60; bool main = false, covered = false; };
struct App { std::string exe, name; };
enum Timer { T_SAVE, T_ROUND, T_SLOW, T_WATCH, T_LOOK, T_COUNT };

/* ---------- small things both parts use ---------- */
std::string Quoted(std::string_view s);                              // as JSON writes it; bytes that are no text become U+FFFD
std::string Hash(std::string_view s);
std::string FileUrl(const std::string& file);
std::vector<std::string> Split(const std::string& s, char by);
std::string ReadAll(const std::string& file, size_t most = 16 << 20);
bool WriteAll(const std::string& file, const std::string& s, bool secret = false);          // never half a file
bool IsPicture(const std::string& file);
std::string Env(const char* name, const char* otherwise = "");
struct Box { double x = 0, y = 0, w = 0, h = 0; };
Box Place(double pw, double ph, double sw, double sh, const Settings& dressed);              // where a picture of this size goes on a screen of that size, before any flip

/* ---------- what each system does its own way ---------- */
struct Os {
  virtual ~Os() = default;
  virtual std::string Name() = 0;                                    // "mac" or "linux"
  virtual std::string Can() = 0;                                     // JSON: what this desktop allows, so that the pages offer nothing else
  virtual std::string System() = 0;                                  // for a problem report
  virtual void After(Timer t, int ms) = 0;                           // once; then Core::Tick(t)
  virtual void Never(Timer t) = 0;
  virtual std::vector<Screen> Screens() = 0;

  virtual void Show(const std::string& file, const Settings& dressed) = 0;     // on every screen. What is there stays until the first picture is ready, then Core::Ready or Core::Failed
  virtual void Drop() = 0;                                           // the one that is still on its way isn't wanted any more
  virtual void Dress(const Settings& dressed) = 0;
  virtual void Run(const std::vector<bool>& may) = 0;                // by screen: may it move?
  virtual void Clear() = 0;                                          // the system's own desktop picture shows again

  virtual void Page(const std::string& json) = 0;                    // to the window, if it is open
  virtual bool Window(const std::string& word, const std::string& rest) = 0;   // min, max, close, add ...: false if it isn't one of those
  virtual void OpenWindow() = 0;
  virtual std::string Looks() = 0;
  virtual void Changed() = 0;                                        // the menu by the clock may have to say something else
  virtual void Quit() = 0;

  virtual void Go(const std::string& url) = 0;
  virtual void Reveal(const std::string& file) = 0;
  virtual void Still(const std::string& from, const std::string& to, std::function<void(bool)> done) = 0;
  virtual std::vector<App> Apps() = 0;
  virtual std::set<std::string> Open() = 0;                          // the programs that run right now, by the same name as App::exe, in small letters
  virtual std::string Front() = 0;                                   // the one he is using; empty: the desktop, Backdrop itself, or unknown
  virtual std::set<std::string> Keys(const Settings& keys) = 0;      // shortcuts that work everywhere. Gives back the ones another program has
  virtual bool Starts() = 0;
  virtual void Start(bool on) = 0;
  virtual std::string Session() = 0;                                 // another text after each time he signs in
  virtual std::string Numbers() = 0;
  virtual std::string LoadKey() = 0;
  virtual bool KeepKey(const std::string& key) = 0;                  // empty: forget it
  virtual void Fetch(const std::string& url, const std::string& key, std::function<void(int code, int result, std::string body)> done) = 0;   // code 0: no connection
};

/* ---------- the one that decides ---------- */
class Core {
 public:
  Core(Os& os, std::string dir, std::vector<std::string> steam);
  void Begin();
  std::string Order(const std::string& text);                        // from the command line: "next", "play <file>", "state" ...
  void OnPage(const std::string& message);                           // "number\nword\nrest"
  void Shortcut(const std::string& name);                            // next, prev, pause, open, mute, onoff
  void Tick(Timer t);
  void Ready(const std::string& file);
  void Failed(const std::string& file, const std::string& how = "");

  void Hidden(const std::string& why, bool on);                      // locked, asleep ...: nobody can see any screen
  void Power(bool battery, bool saver);
  void Look();                                                       // windows, programs or screens changed
  void Focused();                                                    // he came back to the window
  void Looks() { os_.Page("{\"t\":\"looks\",\"looks\":" + os_.Looks() + "}"); }
  void NewScreens();
  void Picked(const std::vector<std::string>& files);

  // for the menu by the clock
  bool On() const { return on_; }
  bool Has() const { return !now_.file.empty(); }
  bool Plays() const { return on_ && !paused_ && trouble_.empty(); }
  const Paper& Now() const { return now_; }
  const std::vector<List>& Lists() const { return lists_; }
  std::string Said();
  std::string Get(const std::string& k) const;
  Settings Dressed();
  Settings Shortcuts() const;
  std::string State();
  std::string Report();
  void Save();
  void Log(const std::string& s);
  const std::string& Dir() const { return dir_; }
  std::string Pictures() const { return dir_ + "/Pictures"; }

 private:
  Os& os_; std::string dir_; std::vector<std::string> steam_, shops_; std::string engine_; Settings def_;
  Paper now_, shown_, before_, failed_; std::vector<Paper> past_; std::string asked_;       // shown: on the desktop. asked: on its way
  Settings set_, dressed_; std::map<std::string, Settings> papers_; std::map<std::string, int> used_; std::vector<Rule> rules_; std::vector<List> lists_;
  std::map<std::string, std::set<std::string>> seen_; std::map<std::string, std::string> last_; std::set<std::string> bad_, hidden_, taken_;
  bool on_ = true, paused_ = false, battery_ = false, saver_ = false, otherApp_ = false, mute_ = false, auto_ = false, again_ = false;
  std::string trouble_, how_, stopFor_, listFor_, slot_, by_, signIn_, key_, why_; int fails_ = 0, calls_ = 0, hour_ = -1; long long due_ = 0; unsigned n_ = 0;
  std::map<std::string, int> coming_; std::string stamp_; std::mt19937 dice_{std::random_device{}()};

  List* ListOf(const std::string& id);
  void ReadLists(const std::string& s);
  void Load();
  void SaveSoon() { os_.After(T_SAVE, 400); }
  void Play(Paper p, bool back = false);
  bool Playable(const Paper& p);
  Paper Pick(List& l, int d);
  void PlayList(List& l);
  void Step(int d);
  void Back();
  void GoOn(const std::string& list);
  void Turn(bool on);
  void Hold(bool on);
  void Toggle();
  void Due();
  void Round();
  void NewLists(const std::string& s);
  void Shown();
  void Bring();
  void Settle();
  void Rules();
  void Changed();
  void Set(const std::string& k, const std::string& v);
  void Do(const std::string& all);
  bool Saving() const;
  std::string Why();
  std::vector<bool> May();
  void Dress();
  std::string Library();
  std::string Facts(const std::vector<std::string>& files);
  std::string Stamp();
  void Items();
  void Init();
  void Shop(const std::string& what, const std::string& with);
  void Watch();
  std::string ScreensJson();
};

}  // namespace bd
