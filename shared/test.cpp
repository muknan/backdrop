// Checks of the shared part, with a pretend system. Runs on any computer in a second or two: see .github/workflows/build.yml.
#include "core.h"
#include "../src/look.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <thread>
namespace fs = std::filesystem;
using namespace bd;
static int bad = 0, good = 0;
static void Check(bool ok, const std::string& what, const std::string& got = "") { if (ok) good++; else { bad++; printf("FAIL %s%s\n", what.c_str(), got.empty() ? "" : (": " + got).c_str()); } }
static void Same(const std::string& got, const std::string& want, const std::string& what) { Check(got == want, what, "got [" + got + "], wanted [" + want + "]"); }

struct Fake : Os {                                                    // remembers what it was told, and answers like a real one
  Core* core = nullptr; std::map<Timer, int> due; std::vector<Screen> screens{{1920, 1080, 60, true, false}, {1280, 1024, 60, false, false}};
  std::string showing, coming, front, key, url, session = "one", went; Settings dress, keys; std::vector<bool> may; std::vector<std::string> pages; std::set<std::string> open, broken, refuse;
  int shows = 0, clears = 0, drops = 0, dresses = 0, opened = 0; bool start = false, quit = false; std::function<void(int, int, std::string)> answer;
  std::string Name() override { return "linux"; }
  std::string Can() override { return "{}"; }
  std::string System() override { return "a pretend one"; }
  void After(Timer t, int ms) override { due[t] = ms; }
  void Never(Timer t) override { due.erase(t); }
  std::vector<Screen> Screens() override { return screens; }
  void Show(const std::string& f, const Settings& d) override { shows++; coming = f; dress = d; }
  void Drop() override { drops++; coming.clear(); }
  void Dress(const Settings& d) override { dresses++; dress = d; }
  void Run(const std::vector<bool>& m) override { may = m; }
  void Clear() override { clears++; showing = coming = ""; }
  void Page(const std::string& j) override { pages.push_back(j); }
  bool Window(const std::string& w, const std::string&) override { went = w; return true; }
  void OpenWindow() override { opened++; }
  std::string Looks() override { return "{}"; }
  void Changed() override {}
  void Quit() override { quit = true; }
  void Go(const std::string& u) override { went = u; }
  void Reveal(const std::string& f) override { went = f; }
  void Still(const std::string&, const std::string& to, std::function<void(bool)> done) override { went = to; done(true); }
  std::vector<App> Apps() override { return {{"firefox", "Firefox"}}; }
  std::set<std::string> Open() override { return open; }
  std::string Front() override { return front; }
  std::set<std::string> Keys(const Settings& k) override { keys = k; std::set<std::string> o; for (auto& [n, v] : k) if (refuse.count(v)) o.insert(n); return o; }
  bool Starts() override { return start; }
  void Start(bool on) override { start = on; }
  std::string Session() override { return session; }
  std::string Numbers() override { return "{}"; }
  std::string LoadKey() override { return key; }
  bool KeepKey(const std::string& k) override { key = k; return true; }
  void Fetch(const std::string& u, const std::string&, std::function<void(int, int, std::string)> d) override { url = u; answer = d; }

  void Play() { for (int i = 0; i < 20 && !coming.empty(); i++) { std::string f = coming; if (broken.count(f)) core->Failed(f); else { coming.clear(); showing = f; core->Ready(f); } } }          // what was asked for is ready, or can't be read
  void Round() { for (int i = 0; i < 4 && due.count(T_ROUND) && due[T_ROUND] <= 100; i++) { core->Tick(T_ROUND); Play(); } }
  std::string Last(const std::string& t) { for (auto i = pages.rbegin(); i != pages.rend(); ++i) if (i->starts_with("{\"t\":\"" + t + "\"")) return *i; return ""; }
};
static std::string root; static int made = 0;
static std::string File(const std::string& name, const std::string& text = "x") { std::string f = root + "/" + name; fs::create_directories(fs::path(f).parent_path()); std::ofstream(f, std::ios::binary) << text; return f; }
struct World {                                                        // a fresh Backdrop with its own folder
  std::string dir; Fake os; std::unique_ptr<Core> c;
  World(const std::string& at = "") : dir(at.empty() ? root + "/w" + std::to_string(++made) : at) {}
  Core& Go(std::vector<std::string> steam = {}) { c = std::make_unique<Core>(os, dir, steam); os.core = c.get(); c->Begin(); os.Play(); return *c; }
  void Ask(const std::string& order) { c->OnPage("7\ndo\n" + order); }
  void Say(const std::string& order) { Ask(order); os.Play(); }
  std::string Show(const std::string& id) { std::string f = File("v/" + id + ".mp4"); Say("show\t" + id + "\t" + f + "\tThe " + id); return f; }
  std::string Now() { return c->Now().id; }
};
static std::string List_(const std::string& head, const std::string& items) { std::string o = "list\t" + head + "\n"; for (char i : items) o += std::string("item\t") + i + "\t" + File(std::string("v/") + i + ".mp4") + "\t" + i + "\n"; return "lists\n" + o; }          // id, name, every, shuffle, from, until
static bool Has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }
static void Wait(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

static void Playing() {
  World w; w.Go(); Same(w.c->Said(), "Choose one in your library", "nothing chosen yet");
  std::string a = w.Show("a"), b = w.Show("b"); Same(w.os.showing, b, "the second one is on the desktop"); Same(w.c->Said(), "Playing", "says playing");
  w.Say("prev"); Same(w.Now(), "a", "Previous goes back");
  w.Say("pause"); Check(!w.os.may[0] && !w.os.may[1], "paused: nothing moves"); w.Say("toggle"); Check(w.os.may[0], "toggle plays again");
  w.os.screens[1].covered = true; w.c->Look(); Check(w.os.may[0] && !w.os.may[1], "only the covered screen stops");
  w.os.screens[0].covered = true; w.c->Look(); Same(w.c->Said(), "Stopped while your desktop is covered", "both covered"); Check(Has(w.os.Last("state"), "\"why\":\"covered\""), "and the window hears it");
  w.os.screens[0].covered = w.os.screens[1].covered = false; w.c->Look();
  w.Say("off"); Check(w.os.clears == 1 && w.os.showing.empty(), "off brings the normal desktop back"); w.Say("on"); Same(w.os.showing, a, "on brings the wallpaper back");
  w.c->Hidden("locked", true); w.c->Hidden("asleep", true); w.c->Hidden("locked", false); Check(!w.os.may[0], "still asleep after the lock went"); w.c->Hidden("asleep", false); Check(w.os.may[0], "awake: plays");
  w.c->Power(true, false); Check(w.os.may[0], "on battery it plays"); w.c->Power(true, true); Same(w.c->Said(), "Paused to save your battery", "the battery saver stops it");
  w.Say("sets\nbattery\tplay\n"); Check(w.os.may[0], "unless he wants it to play"); w.Say("sets\nbattery\talways\n"); w.c->Power(true, false); Check(!w.os.may[0], "or to stop whenever on battery");
  std::string s = w.c->State(); Check(Has(s, "\"now\":{\"id\":\"a\",\"title\":\"The a\"") && Has(s, "\"why\":\"battery\"") && Has(s, "\"used\":{\"a\":2,\"b\":1}"), "the state the window gets", s);
  w.os.screens.pop_back(); int n = w.os.shows; w.c->NewScreens(); w.os.Play(); Check(w.os.shows == n + 1 && w.os.may.size() == 1, "a screen went: shown again on what is left");
}
static void Broken() {
  World w; w.Go(); std::string a = w.Show("a"), x = root + "/v/x.mp4"; w.os.broken.insert(x); w.Show("x"); Same(w.Now(), "a", "the one that was there stays"); Same(w.os.showing, a, "and plays on");
  Check(Has(w.c->State(), "\"fails\":1,\"failed\":{\"id\":\"x\"") && w.os.drops == 1, "the window hears about it"); Check(w.os.coming.empty(), "it isn't tried again");
  w.Ask("show\ts\t" + File("v/s.mp4") + "\tSlow"); Check(w.os.due.count(T_SLOW) == 1, "it waits for a slow one"); int shows = w.os.shows; w.c->Tick(T_SLOW); Check(w.os.shows == shows + 1, "tries once more");
  w.c->Tick(T_SLOW); Same(w.Now(), "a", "then goes back"); Check(Has(w.c->State(), "\"how\":\"slow\""), "and says it was slow");
  World y; y.Go(); y.os.broken.insert(x); y.Show("x"); Same(y.c->Said(), "It can't be played", "nothing to go back to"); y.Show("a"); Same(y.c->Said(), "Playing", "the next one is fine");
  World p; p.Go(); p.os.broken.insert(root + "/v/b.mp4"); p.Say(List_("L\tDay\t0\t0\t-1\t-1", "abc")); p.Say("playlist\tL"); Same(p.Now(), "a", "a playlist starts at its first"); p.Say("next"); Same(p.Now(), "c", "and goes past one that can't be played");
  std::string q = p.Show("quick"); p.Ask("show\tu\t" + File("v/u.mp4") + "\tU"); p.Ask("show\tquick\t" + q + "\tQuick"); Check(p.os.coming.empty() && p.os.showing == q && p.Now() == "quick", "choosing the one that is there again drops the one on its way");
}
static void Playlists() {
  World w; w.Go(); w.Say(List_("S\tMix\t30\t1\t-1\t-1", "abcdef")); w.Say("playlist\tS"); std::string order = w.Now(); std::set<std::string> seen{order};
  for (int i = 0; i < 5; i++) { w.Say("next"); order += w.Now(); seen.insert(w.Now()); } Check(seen.size() == 6, "shuffle shows all six before one comes back", order);
  std::string was = w.Now(); w.Say("next"); Check(w.Now() != was && !w.Now().empty(), "then a new round starts"); w.Say("prev"); Same(w.Now(), was, "Previous walks back through what was shown");
  Same(w.c->Said(), "Mix playlist", "says which playlist"); Check(Has(w.c->State(), "\"list\":\"S\",\"due\":1"), "and when it changes");
  w.c->Save(); World again(w.dir); again.Go(); Same(again.Now(), was, "the same one after a restart"); Check(again.c->Lists().size() == 1 && Has(again.c->State(), "\"list\":\"S\""), "in the same playlist");
  World o; o.Go(); o.Say(List_("O\tOrder\t-1\t0\t-1\t-1", "abc")); o.Say("playlist\tO"); o.Say("next"); o.Say("next"); o.Say("next"); Same(o.Now(), "a", "in order, and round again");
  fs::remove(root + "/v/b.mp4"); o.Say("next"); Same(o.Now(), "c", "a file that is gone is passed"); File("v/b.mp4");
  o.c->Save(); World in(o.dir); in.os.session = "two"; in.Go(); in.os.Round(); Same(in.Now(), "a", "'at sign-in' changes once after he signed in"); in.c->Save();
  World in2(o.dir); in2.os.session = "two"; in2.Go(); in2.os.Round(); Same(in2.Now(), "a", "and not when Backdrop itself starts again");
  World p; p.Go(); p.Say("order\na\t" + File("v/a.mp4") + "\tA\nb\t" + File("v/b.mp4") + "\tB\n"); p.Show("a"); p.Say("next"); Same(p.Now(), "b", "without a playlist Next goes through the library"); p.Say("next"); Same(p.Now(), "a", "and round");
}
static void Time() {                                                  // BACKDROP_MINUTE_MS=100
  World w; w.Go(); w.Say("hour 12"); w.Say(List_("N\tNight\t0\t0\t22\t6", "ab")); w.os.Round(); w.Show("z"); w.os.Round(); Same(w.Now(), "z", "by day his own choice");
  w.Say("hour 23"); w.os.Round(); Same(w.Now(), "a", "at night the playlist starts"); w.Say("hour 3"); w.os.Round(); Same(w.Now(), "a", "past midnight it goes on"); w.Say("hour 6"); w.os.Round(); Same(w.Now(), "z", "in the morning his own choice is back");
  w.Say("hour 22"); w.os.Round(); w.Show("y"); w.os.Round(); Same(w.Now(), "y", "what he picks during its hours stays"); w.Say("hour 7"); w.os.Round(); Same(w.Now(), "y", "and isn't taken away afterwards");
  World m; m.Go(); m.Say(List_("M\tMinutes\t1\t0\t-1\t-1", "abc")); m.Say("playlist\tM"); m.os.Round(); Same(m.Now(), "a", "not due yet"); auto turn = [&] { m.c->Tick(T_ROUND); m.os.Play(); return m.Now(); };
  Wait(130); m.Say("pause"); Same(turn(), "a", "paused: it doesn't change"); m.Say("resume"); Same(turn(), "a", "and not the moment it goes on"); Wait(130); Same(turn(), "b", "changes when its time is over");
}
static void AppRules() {
  World w; w.Go(); w.Show("a"); w.Say("sets\nsound\t1\nvolume\t50\n"); Same(w.os.dress["vol"], "50", "sound on"); w.Say("rules\nGame\tThe Game\topen\tstop\nmusic\tMusic\topen\tmute\nmail\tMail\tfront\tstop\n"); Check(w.os.may[0], "none of them runs");
  w.os.open = {"music"}; w.c->Look(); Same(w.os.dress["vol"], "0", "muted while the music player is open"); Check(w.os.may[0], "but it plays");
  w.os.open = {"game"}; w.c->Look(); Same(w.c->Said(), "Stopped while The Game is open", "stops for the game"); Same(w.os.dress["vol"], "50", "sound is back");
  w.os.open = {"mail"}; w.c->Look(); Check(w.os.may[0], "mail is open but not in front"); w.os.front = "mail"; w.c->Look(); Check(!w.os.may[0], "now it is"); w.os.front = ""; w.os.open = {}; w.c->Look();
  w.Say("sets\naway\tpause\n"); w.os.front = "editor"; w.c->Look(); Same(w.c->Said(), "Paused while you use another app", "only when he looks at the desktop"); w.os.front = ""; w.c->Look(); Same(w.c->Said(), "Playing", "the desktop again");
}
static void HowItLooks() {
  World w; w.Go(); w.Show("a"); int n = w.os.dresses; w.c->Look(); w.c->Look(); Check(w.os.dresses == n, "nothing new, nothing said");
  w.Say("papers\na\tfit=all;zoom=120;look=saturate(1.4);b=90;h=20;flip=1\n"); Same(w.os.dress["look"], "saturate(1.4) brightness(0.9) hue-rotate(20deg)", "his look"); Same(w.os.dress["zoom"] + w.os.dress["fit"] + w.os.dress["flip"], "120all1", "and his place");
  w.Show("b"); Same(w.os.dress["look"] + w.os.dress["fit"], "fill", "only for that one"); w.Say("papers\na\t\n"); Check(!Has(w.c->State(), "saturate"), "and it can be taken off");
  Box b = Place(1920, 1080, 1280, 1024, {{"fit", "fill"}}); Check(b.h == 1024 && b.w > 1820 && b.w < 1821 && b.x < -270 && b.y == 0, "fill cuts the sides"); b = Place(1920, 1080, 1280, 1024, {{"fit", "all"}}); Check(b.w == 1280 && b.h == 720 && b.y == 152, "all shows all of it");
  b = Place(1920, 1080, 1280, 1024, {{"fit", "stretch"}}); Check(b.w == 1280 && b.h == 1024, "stretch fits exactly"); b = Place(1920, 1080, 1280, 1024, {{"x", "0"}, {"zoom", "200"}}); Check(b.x == 0 && b.h == 2048 && b.y == -512, "placed and zoomed");
  auto steps = ParseLook("brightness(0.5) saturate(0)"); Check(steps.size() == 2, "a look is read step by step"); float c[3] = {1, 0, 0};
  for (auto& s : steps) { float o[3]; for (int i = 0; i < 3; i++) o[i] = s.m[i * 4] * c[0] + s.m[i * 4 + 1] * c[1] + s.m[i * 4 + 2] * c[2] + s.m[i * 4 + 3]; for (int i = 0; i < 3; i++) c[i] = o[i]; }
  Check(c[0] > .1 && c[0] < .11 && c[0] - c[1] < .001 && c[1] - c[0] < .001, "half as bright, no colour", std::to_string(c[0]));
}
static void Files() {
  std::string steam = root + "/steam", other = root + "/disk two/steam", shop = other + "/steamapps/workshop/content/431960", half = other + "/steamapps/workshop/downloads/431960"; auto in = [&](const std::string& f, const std::string& t = "{}") { return File(f.substr(root.size() + 1), t); };
  in(steam + "/steamapps/libraryfolders.vdf", "\"libraryfolders\"\n{\n \"0\" { \"path\" \"" + steam + "\" }\n \"1\" { \"path\" \"" + other + "\" }\n}\n"); in(shop + "/111/project.json", "{\"title\":\"Sea \\\"1\\\"\"}"); in(shop + "/222/project.json"); in(half + "/222/part"); in(shop + "/notes/project.json");
  World w; w.Go({steam, steam}); w.c->OnPage("1\nready"); std::string i = w.os.Last("init"); Check(Has(i, "{\"id\":\"111\",\"dir\":" + Quoted(shop + "/111")) && Has(i, Quoted("{\"title\":\"Sea \\\"1\\\"\"}")), "finds what Steam has on another disk", i);
  Check(!Has(i, "\"222\"") && !Has(i, "notes"), "not what is still coming, not what isn't Steam's"); Check(Has(i, "\"own\":null") && Has(i, "\"key\":false") && Has(i, "\"engine\":false"), "a first start", i);
  w.c->OnPage("2\ncoming\n222"); w.c->Tick(T_WATCH); Check(Has(w.os.Last("coming"), "\"id\":\"222\",\"down\":true"), "says it is being downloaded");
  fs::remove_all(half + "/222"); w.os.pages.clear(); w.os.due.erase(T_WATCH); w.c->Tick(T_WATCH); Check(w.os.due.count(T_WATCH) == 1, "looks once more when it seems to be there"); w.os.due.erase(T_WATCH); w.c->Tick(T_WATCH); Check(Has(w.os.Last("items"), "\"222\""), "and tells the library"); Check(!w.os.due.count(T_WATCH), "then stops looking");
  std::string f = File("v/a b.mp4", "12345"); w.c->OnPage("3\nfacts\n" + f + "\n" + root + "/v/gone.mp4"); std::string q = w.os.Last("facts"); Check(Has(q, "\"ok\":true,\"bytes\":5") && Has(q, "a%20b.mp4") && Has(q, "\"ok\":false,\"bytes\":0"), "facts about files", q);
  w.c->OnPage("4\nstills\n9\t" + f + "\t../x.jpg"); Check(w.os.went.empty(), "a picture never lands outside its folder"); w.c->OnPage("4\nstills\n9\t" + f + "\tok.jpg"); Same(w.os.went, w.dir + "/Pictures/ok.jpg", "but in it");
  File("many/two.png"); File("many/one.mp4"); File("many/readme.txt"); File("many/.hidden.mp4"); w.c->Picked({root + "/many", f}); Same(w.os.Last("picked"), "{\"t\":\"picked\",\"files\":[" + Quoted(root + "/many/one.mp4") + "," + Quoted(root + "/many/two.png") + "," + Quoted(f) + "]}", "a folder brings what is in it");
  w.c->OnPage("5\nsave\n{\"v\":1}"); Same(ReadAll(w.dir + "/library.json"), "{\"v\":1}", "the library is kept"); w.os.went.clear(); w.c->OnPage("5\nsteam\n123;rm"); Check(w.os.went.empty(), "only numbers reach Steam's link"); w.c->OnPage("5\nsteam\n123"); Same(w.os.went, "steam://url/CommunityFilePage/123", "the wallpaper's page in Steam");
  Same(Quoted("a\"\\\n\xC3\xA9\xFF\xED\xA0\x80"), "\"a\\\"\\\\\\u000a\xC3\xA9\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\"", "odd bytes never break a message");
}
static void Key() {
  const std::string key = "0123456789abcdef0123456789ABCDEF"; World w; w.Go(); w.c->OnPage("1\nshop\nfind\n{}"); Check(Has(w.os.Last("shop"), "\"code\":403"), "no key, no search"); w.c->OnPage("2\nkey\nshort"); Check(!w.os.answer, "what can't be a key isn't sent");
  w.c->OnPage("3\nkey\n" + key); w.os.answer(403, 1, ""); Check(w.os.key.empty() && Has(w.os.Last("key"), "\"ok\":false,\"code\":403"), "a key Steam refuses isn't kept"); w.c->OnPage("4\nkey\n" + key); w.os.answer(200, 1, "{}"); Check(w.os.key == key && Has(w.os.Last("key"), "\"ok\":true"), "one it accepts is");
  w.c->OnPage("5\nshop\nfind\n{\"a\":\"b c\"}"); Check(Has(w.os.url, "QueryFiles/v1/?input_json=%7B%22a%22%3A%22b%20c%22%7D") && !Has(w.os.url, key), "the question, without the key in it", w.os.url);
  w.os.answer(200, 84, "{\"response\":{}}"); Check(Has(w.os.Last("shop"), "\"n\":5,\"code\":429"), "Steam is busy: not the same as nothing found"); w.c->OnPage("6\nshop\nwho\n1&key=2"); Check(Has(w.os.Last("shop"), "\"n\":6,\"code\":429"), "only numbers");
  w.c->Save(); std::string all = w.c->State() + w.c->Report() + ReadAll(w.dir + "/state.txt"); for (auto& p : w.os.pages) all += p; Check(!Has(all, key), "the key is never told, logged or reported"); w.c->OnPage("7\nkeyoff"); Check(w.os.key.empty(), "and can be taken away");
}
static void Sets() {
  World w; w.os.refuse = {"Ctrl + Alt + B"}; w.Go(); Check(Has(w.c->State(), "\"taken\":[\"open\"]"), "says which shortcut another program has"); w.Say("sets\ntheme\tdark\nstart\t1\nnonsense\t1\nkey.mute\tCtrl + M\n"); Check(w.os.start, "starts when he signs in"); Same(w.os.keys["mute"], "Ctrl + M", "a new shortcut");
  w.Say("keys\toff"); Check(w.os.keys.empty(), "none while he records one"); w.Say("keys\ton"); Check(w.os.keys.size() == 6, "and back"); w.c->Save(); std::string t = ReadAll(w.dir + "/state.txt"); Check(Has(t, "set\ttheme\tdark") && !Has(t, "nonsense"), "kept", t);
  w.Say("sets\ntheme\twindows\n"); w.c->Save(); Check(!Has(ReadAll(w.dir + "/state.txt"), "theme"), "what is as it came isn't written down"); w.Show("a"); w.c->Shortcut("onoff"); Check(!w.c->On(), "a shortcut turns it off");
  w.c->Order("play " + File("v/own one.mp4")); w.os.Play(); Same(w.c->Now().title, "own one", "a file from the command line"); w.c->Order("exit"); Check(w.os.quit, "and it ends when told");
}
int main(int n, char** a) {
  root = fs::absolute(n > 1 ? a[1] : "core-test").generic_string(); fs::remove_all(root); fs::create_directories(root);
  Playing(); Broken(); Playlists(); Time(); AppRules(); HowItLooks(); Files(); Key(); Sets();
  fs::remove_all(root); printf("%d right, %d wrong\n", good, bad); return bad ? 1 : 0;
}
