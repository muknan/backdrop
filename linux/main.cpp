// Backdrop on Linux: what shared/core.cpp decides, done with what a Linux desktop has. The picture sits in a window behind everything else,
// one for each screen: a layer-shell surface where the desktop knows those (Sway, Hyprland, niri, KDE), otherwise an X11 window of the
// desktop kind (GNOME, XFCE, Cinnamon, MATE). libmpv decodes, one shader pass places the picture and changes its colours.
// The window with the library is a program of its own (window.cpp), so that the web engine is gone when it is closed.
#include <dirent.h>
#include <dlfcn.h>
#include <epoxy/egl.h>
#include <epoxy/gl.h>
#include <gdk/gdkwayland.h>
#include <gdk/gdkx.h>
#include <gio/gdesktopappinfo.h>
#include <glib-unix.h>
#include <gtk-layer-shell.h>
#include <gtk/gtk.h>
#include <libsoup/soup.h>
#include <locale.h>
#include <mpv/client.h>
#include <mpv/render_gl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <wayland-client.h>
#include <X11/Xatom.h>
#include <X11/extensions/dpms.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <fstream>
#include <memory>
#include "../shared/core.h"
#include "../shared/line.h"
#include "../src/look.h"
#include "../src/version.h"
#include "frames.h"
using bd::Settings;

static std::unique_ptr<bd::Core> core; static const bool test = getenv("BACKDROP_TEST") != nullptr; static bool layered = false, x11 = false, wayland = false;          // wayland: the desktop itself is, even if our own window comes through X11
static std::string Of(const Settings& s, const char* k, const char* d = "") { auto i = s.find(k); return i == s.end() ? d : i->second; }
static std::string Here() { static std::string h = [] { char b[4096]; ssize_t n = readlink("/proc/self/exe", b, sizeof b); std::string s(b, n > 0 ? (size_t)n : 0); return s.substr(0, s.rfind('/')); }(); return h; }
static std::string Low(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
static std::string Base(const std::string& s) { return s.substr(s.rfind('/') + 1); }
static gint64 Now() { return g_get_monotonic_time() / 1000; }
struct Later { std::function<void()> f; };
static void Soon(std::function<void()> f, guint ms = 0) { auto* l = new Later{std::move(f)}; auto run = [](gpointer p) -> gboolean { ((Later*)p)->f(); return G_SOURCE_REMOVE; }; auto end = [](gpointer p) { delete (Later*)p; }; if (ms) g_timeout_add_full(G_PRIORITY_DEFAULT, ms, run, l, end); else g_idle_add_full(G_PRIORITY_DEFAULT, run, l, end); }

/* ---------- libmpv: looked up when it starts, because its file has another name on older systems ---------- */
#define MPV(X) X(mpv_get_property_string) X(mpv_free) X(mpv_create) X(mpv_initialize) X(mpv_terminate_destroy) X(mpv_set_option_string) X(mpv_command_async) X(mpv_set_property_async) X(mpv_observe_property) X(mpv_wait_event) X(mpv_set_wakeup_callback) X(mpv_error_string) X(mpv_request_log_messages) \
  X(mpv_render_context_create) X(mpv_render_context_set_update_callback) X(mpv_render_context_update) X(mpv_render_context_render) X(mpv_render_context_free)
namespace lib {
#define X(n) static decltype(&::n) n;
MPV(X)
#undef X
}
static bool LoadMpv() {
  void* h = nullptr; for (auto* n : {"libmpv.so.2", "libmpv.so.1", "libmpv.so"}) if ((h = dlopen(n, RTLD_NOW | RTLD_LOCAL))) break; if (!h) return false; bool ok = true;
#define X(n) ok &= (lib::n = (decltype(&::n))dlsym(h, #n)) != nullptr;
  MPV(X)
#undef X
  return ok;
}
static void* Gl(void*, const char* name) {                            // where the graphics functions are
  static void* egl = dlopen("libEGL.so.1", RTLD_LAZY); static auto one = egl ? (void* (*)(const char*))dlsym(egl, "eglGetProcAddress") : nullptr; static void* glx = dlopen("libGL.so.1", RTLD_LAZY); static auto other = glx ? (void* (*)(const char*))dlsym(glx, "glXGetProcAddressARB") : nullptr; static void* es = dlopen("libGLESv2.so.2", RTLD_LAZY);
  void* p = x11 ? other ? other(name) : nullptr : one ? one(name) : nullptr; if (!p && glx) p = dlsym(glx, name); if (!p && es) p = dlsym(es, name); return p;
}
#ifndef EGL_DRM_RENDER_NODE_FILE_EXT
#define EGL_DRM_RENDER_NODE_FILE_EXT 0x3377
#endif
static int Chip() {                                                  // the graphics chip this desktop draws with, for the video decoder in it. mpv could also ask the desktop for it, but on one without such a chip that question never came back
  static int fd = -2; if (fd != -2) return fd; fd = -1; const char* n = nullptr; auto about = (PFNEGLQUERYDISPLAYATTRIBEXTPROC)eglGetProcAddress("eglQueryDisplayAttribEXT"); auto text = (PFNEGLQUERYDEVICESTRINGEXTPROC)eglGetProcAddress("eglQueryDeviceStringEXT"); EGLAttrib d = 0;
  if (EGLDisplay e = eglGetCurrentDisplay(); e != EGL_NO_DISPLAY && about && text && about(e, EGL_DEVICE_EXT, &d) && d) n = text((EGLDeviceEXT)d, EGL_DRM_RENDER_NODE_FILE_EXT); auto* r = (const char*)glGetString(GL_RENDERER);
  if (n || !r || (!strstr(r, "llvmpipe") && !strstr(r, "softpipe"))) fd = open(n ? n : "/dev/dri/renderD128", O_RDWR | O_CLOEXEC); return fd;
}
static mpv_handle* Player() {
  mpv_handle* m = lib::mpv_create(); if (!m) return nullptr;
  for (auto [k, v] : std::initializer_list<std::pair<const char*, const char*>>{{"vo", "libmpv"}, {"config", "no"}, {"load-scripts", "no"}, {"ytdl", "no"}, {"terminal", "no"}, {"osc", "no"}, {"osd-level", "0"}, {"sub", "no"}, {"input-default-bindings", "no"}, {"input-vo-keyboard", "no"}, {"access-references", "no"}, {"keepaspect", "no"}, {"stop-screensaver", "no"},
         {"image-display-duration", "inf"}, {"audio-client-name", "Backdrop"}, {"audio-display", "no"}, {"demuxer-max-bytes", "24MiB"}, {"demuxer-max-back-bytes", "4MiB"}, {"aid", "no"}, {"pause", "yes"}}) lib::mpv_set_option_string(m, k, v);
  for (auto [k, v] : std::initializer_list<std::pair<const char*, const char*>>{{"gpu-dumb-mode", "yes"}, {"scale", "bilinear"}, {"dscale", "bilinear"}, {"correct-downscaling", "no"}, {"linear-downscaling", "no"}, {"sigmoid-upscaling", "no"}, {"hdr-compute-peak", "no"}, {"gpu-shader-cache", "no"}}) lib::mpv_set_option_string(m, k, v);          // one pass from the video to our texture. Newer versions take several for every picture otherwise
  if (const char* l = getenv("BACKDROP_MPV")) { lib::mpv_set_option_string(m, "terminal", "yes"); lib::mpv_set_option_string(m, "msg-level", l); }
  return m;
}

/* ---------- one wallpaper on one screen ---------- */
struct Desk;
struct Film {
  struct Ping { unsigned id; std::atomic<bool> frame{false}, event{false}; };
  static inline std::map<unsigned, Film*> all; static inline unsigned last = 0;
  Desk& desk; std::string file; bool still; mpv_handle* m = nullptr; mpv_render_context* r = nullptr; Ping* ping; GLuint fbo = 0, tex = 0; int64_t w = 0, h = 0; int tw = 0, th = 0; int drawn = 0; bool ready = false, over = false, going = false, fresh = false; Settings dress; std::vector<Step> look; int lost = 0, good = 0; std::string errors; std::string aid = "no";
  Film(Desk& d, const std::string& f, const Settings& s);
  ~Film();
  void Say(const char* k, const std::string& v) { if (!m) return; const char* p = v.c_str(); lib::mpv_set_property_async(m, 0, k, MPV_FORMAT_STRING, &p); }
  void Wear(const Settings& s);
  void Go(bool on) { if (on == going) return; going = on; Say("pause", on ? "no" : "yes"); }
  void Events();
  void Frame(bool again = false);
  bool Render();
  void Bad(const std::string& why);
  void Rest();                                                        // a picture needs no player once it is drawn
};

/* ---------- one screen ---------- */
struct Desk {
  GtkWidget *win = nullptr, *area = nullptr; GdkMonitor* mon; GdkRectangle at{}; int scale = 1; bool first, may = false, hid = false, under = false; std::unique_ptr<Film> on, next, old; std::string how; gint64 began = 0, drawn = 0, wait = 0; wl_callback* seen = nullptr; GLuint prog = 0, vao = 0; int draws = 0; bool fading = false, out = false, nudged = false; guint tick = 0;
  Desk(GdkMonitor* m, bool f);
  ~Desk();
  double W() const { return at.width * scale; }
  double H() const { return at.height * scale; }
  bool Current() { gtk_gl_area_make_current(GTK_GL_AREA(area)); return !gtk_gl_area_get_error(GTK_GL_AREA(area)) && gdk_gl_context_get_current(); }
  void Redraw() { gtk_gl_area_queue_render(GTK_GL_AREA(area)); }
  void Swap(const std::string& kind);
  void Clear();
  void Draw();
  void Watch();
  void Unwatch() { if (seen) wl_callback_destroy(seen); seen = nullptr; }
  bool Lost();
  void Layer(Film& f, double alpha, double shift);
  double Length() const { return how == "none" ? 0 : how == "slow" ? 2200 : how == "slide" ? 650 : 700; }
};

struct Linux;
static std::vector<std::unique_ptr<Desk>> desks;
static int waiting = 0, turn = 0; static std::string coming, change;
static void OneReady() { if (--waiting) return; std::string f = coming; coming.clear(); for (auto& d : desks) d->Swap(change); core->Ready(f); }
static void OneBad(const std::string& why) { int mine = turn; Soon([mine, why] { if (mine != turn || coming.empty()) return; std::string f = coming; turn++; coming.clear(); core->Failed(f, why); }); }

Film::Film(Desk& d, const std::string& f, const Settings& s) : desk(d), file(f), still(bd::IsPicture(f)), ping(new Ping{++last}) {
  all[ping->id] = this; gtk_widget_show_all(d.win); gtk_widget_realize(d.area); if (!d.Current()) { Bad("this desktop has no OpenGL for it"); return; } m = Player(); if (!m) { Bad("libmpv doesn't start"); return; }
  lib::mpv_set_option_string(m, "hwdec", still ? "no" : "auto-safe"); if (!still) lib::mpv_set_option_string(m, "hwdec", "vaapi,nvdec,drm,vaapi-copy,nvdec-copy,drm-copy");          // a list only works since mpv 0.37; without it, newer ones also start Vulkan for every video
  lib::mpv_set_option_string(m, "loop-file", "inf"); if (lib::mpv_initialize(m) < 0) { Bad("libmpv doesn't start"); return; } lib::mpv_request_log_messages(m, "warn");
  mpv_opengl_init_params gl{}; gl.get_proc_address = Gl; GdkDisplay* dis = gtk_widget_get_display(d.win); static mpv_opengl_drm_params_v2 chip{-1, -1, -1, nullptr, -1}; void* native = x11 ? (void*)gdk_x11_display_get_xdisplay(dis) : (void*)&chip; if (!x11) chip.render_fd = Chip();
  mpv_render_param p[]{{MPV_RENDER_PARAM_API_TYPE, (void*)MPV_RENDER_API_TYPE_OPENGL}, {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl}, {x11 ? MPV_RENDER_PARAM_X11_DISPLAY : MPV_RENDER_PARAM_DRM_DISPLAY_V2, native}, {MPV_RENDER_PARAM_INVALID, nullptr}};
  if (int e = lib::mpv_render_context_create(&r, m, p); e < 0) { r = nullptr; Bad(lib::mpv_error_string(e)); return; }
  // both are called from threads of mpv's own: they only leave a note here
  lib::mpv_render_context_set_update_callback(r, [](void* p) { auto* k = (Ping*)p; if (!k->frame.exchange(true)) g_idle_add_full(G_PRIORITY_HIGH_IDLE, [](gpointer i) -> gboolean { if (auto f = all.find(GPOINTER_TO_UINT(i)); f != all.end()) f->second->Frame(); return G_SOURCE_REMOVE; }, GUINT_TO_POINTER(k->id), nullptr); }, ping);
  lib::mpv_set_wakeup_callback(m, [](void* p) { auto* k = (Ping*)p; if (!k->event.exchange(true)) g_idle_add_full(G_PRIORITY_DEFAULT, [](gpointer i) -> gboolean { if (auto f = all.find(GPOINTER_TO_UINT(i)); f != all.end()) f->second->Events(); return G_SOURCE_REMOVE; }, GUINT_TO_POINTER(k->id), nullptr); }, ping);
  lib::mpv_observe_property(m, 1, "dwidth", MPV_FORMAT_INT64); lib::mpv_observe_property(m, 2, "dheight", MPV_FORMAT_INT64); lib::mpv_observe_property(m, 3, "video-params/gamma", MPV_FORMAT_STRING); Wear(s); const char* cmd[]{"loadfile", file.c_str(), nullptr}; lib::mpv_command_async(m, 0, cmd);
}
Film::~Film() { all.erase(ping->id); bool gl = desk.area && gtk_widget_get_realized(desk.area) && desk.Current(); if (r) lib::mpv_render_context_free(r); if (m) { lib::mpv_set_wakeup_callback(m, nullptr, nullptr); lib::mpv_terminate_destroy(m); } if (gl) { glDeleteFramebuffers(1, &fbo); glDeleteTextures(1, &tex); } delete ping; }
void Film::Rest() { if (!m || !still) return; if (!desk.Current()) return; lib::mpv_render_context_free(r); r = nullptr; lib::mpv_set_wakeup_callback(m, nullptr, nullptr); lib::mpv_terminate_destroy(m); m = nullptr; }
void Film::Bad(const std::string& why) { if (over) return; over = true; if (!errors.empty()) core->Log("mpv: " + errors); OneBad(why); }
void Film::Wear(const Settings& s) {
  std::string was = Of(dress, "zoom") + Of(dress, "fit"), sp = Of(dress, "speed"); dress = s; look = ParseLook(Of(s, "look")); if (sp != Of(s, "speed", "100")) { char b[16]; g_ascii_formatd(b, sizeof b, "%.2f", std::clamp(atof(Of(s, "speed", "100").c_str()), 25., 200.) / 100); Say("speed", b); }
  double v = atof(Of(s, "vol", "0").c_str()); std::string a = v > 0 ? "auto" : "no"; if (v > 0) Say("volume", std::to_string((int)lround(v))); if (a != aid) Say("aid", aid = a);          // silent: no sound device is opened at all
  if (ready && was != Of(s, "zoom") + Of(s, "fit") && m) Frame(true);
}
void Film::Events() {
  ping->event = false; if (!m) return;
  for (mpv_event* e; m && (e = lib::mpv_wait_event(m, 0))->event_id != MPV_EVENT_NONE;) {
    if (e->event_id == MPV_EVENT_PROPERTY_CHANGE) { auto* p = (mpv_event_property*)e->data; if (p->format == MPV_FORMAT_INT64) (e->reply_userdata == 1 ? w : h) = *(int64_t*)p->data; if (p->format == MPV_FORMAT_STRING) { std::string g = *(char**)p->data; Say("gpu-dumb-mode", g == "pq" || g == "hlg" ? "no" : "yes"); }          // HDR needs its colours brought down to what the desktop shows
      if (w > 0 && h > 0 && !ready) Frame(true); }
    else if (e->event_id == MPV_EVENT_LOG_MESSAGE) { auto* l = (mpv_event_log_message*)e->data; if (l->log_level <= MPV_LOG_LEVEL_ERROR && errors.size() < 400) errors += std::string(l->prefix) + ": " + l->text; if (!strstr(l->text, "Error while decoding")) continue;
      if (++lost >= 30 && lost * 3 > good) { bool on = ready; Bad("the codecs on this system can't play it"); if (on) core->Failed(file, "the codecs on this system can't play it"); return; } }
    else if (e->event_id == MPV_EVENT_END_FILE) { auto* f = (mpv_event_end_file*)e->data; if (f->reason == MPV_END_FILE_REASON_ERROR) { Bad(lib::mpv_error_string(f->error)); if (ready) core->Failed(file, lib::mpv_error_string(f->error)); return; } if (!ready && f->reason == MPV_END_FILE_REASON_EOF) return Bad("there is no picture in it"); }
  }
}
void Film::Frame(bool again) {                                        // mpv has a new picture. The first one is drawn at once, even while nobody sees the desktop, so that a new wallpaper is ready when it is uncovered; the others when the screen is drawn next, or a slow machine would only ever decode and never show any
  ping->frame = false; if (!r || over) return; if (lib::mpv_render_context_update(r) & MPV_RENDER_UPDATE_FRAME) { fresh = true; good++; } if (again && ready) fresh = true; if (!fresh || w <= 0 || h <= 0) return; if (ready) return desk.Redraw(); if (!desk.Current() || !Render()) return;
  ready = true; unsigned id = ping->id; Soon([id] { if (auto f = all.find(id); f != all.end()) f->second->Rest(); }); OneReady();
}
bool Film::Render() {                                                 // into our own texture
  if (!fresh || !r || over) return false; fresh = false;
  auto b = bd::Place((double)w, (double)h, desk.W(), desk.H(), dress); GLint most = 8192; glGetIntegerv(GL_MAX_TEXTURE_SIZE, &most); int nw = (int)std::clamp(still ? (double)w : std::min((double)w, std::ceil(b.w)), 2., (double)most), nh = (int)std::clamp(still ? (double)h : std::min((double)h, std::ceil(b.h)), 2., (double)most);
  if (nw != tw || nh != th) {
    if (!tex) { glGenTextures(1, &tex); glGenFramebuffers(1, &fbo); } tw = nw; th = nh; glBindTexture(GL_TEXTURE_2D, tex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, still ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0); glBindTexture(GL_TEXTURE_2D, 0);
  }
  mpv_opengl_fbo to{(int)fbo, tw, th, GL_RGBA8}; int flip = 0, wait = 0; mpv_render_param p[]{{MPV_RENDER_PARAM_OPENGL_FBO, &to}, {MPV_RENDER_PARAM_FLIP_Y, &flip}, {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &wait}, {MPV_RENDER_PARAM_INVALID, nullptr}}; if (lib::mpv_render_context_render(r, p) < 0) return false;
  if (still) { glBindTexture(GL_TEXTURE_2D, tex); glGenerateMipmap(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, 0); } glFlush(); drawn++; return true;
}

static const char* kVertex = "out vec2 uv; void main() { vec2 p = vec2(gl_VertexID == 1 ? 3. : -1., gl_VertexID == 2 ? 3. : -1.); uv = p; gl_Position = vec4(p, 0., 1.); }";
static const char* kPixel = "in vec2 uv; out vec4 c; uniform sampler2D tex; uniform vec4 rect; uniform vec2 size; uniform float alpha, shift, flip; uniform int steps; uniform vec4 look[24];\n"
  "void main() { vec2 p = vec2(uv.x + 1., 1. - uv.y) * .5 * size; p.x -= shift; if (p.x < 0.) discard; if (flip > .5) p.x = size.x - p.x; vec2 q = (p - rect.xy) / rect.zw; vec3 v = vec3(0.);\n"
  "  if (all(greaterThanEqual(q, vec2(0.))) && all(lessThanEqual(q, vec2(1.)))) { v = texture(tex, q).rgb; for (int i = 0; i < steps; i++) { vec4 w = vec4(v, 1.); v = clamp(vec3(dot(look[i * 3], w), dot(look[i * 3 + 1], w), dot(look[i * 3 + 2], w)), 0., 1.); } }\n"
  "  c = vec4(v * alpha, alpha); }";
static GLuint Program() {
  const char* head = epoxy_is_desktop_gl() ? "#version 150\n" : "#version 300 es\nprecision highp float;\n"; GLuint p = glCreateProgram();
  for (auto [kind, text] : {std::pair{GL_VERTEX_SHADER, kVertex}, {GL_FRAGMENT_SHADER, kPixel}}) { GLuint s = glCreateShader((GLenum)kind); const char* src[]{head, text}; glShaderSource(s, 2, src, nullptr); glCompileShader(s); GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok); if (!ok) { char b[400]; glGetShaderInfoLog(s, sizeof b, nullptr, b); core->Log(std::string("shader: ") + b); } glAttachShader(p, s); glDeleteShader(s); }
  glLinkProgram(p); return p;
}
void Desk::Layer(Film& f, double alpha, double shift) {
  if (!f.tex || !f.w) return; auto b = bd::Place((double)f.w, (double)f.h, W(), H(), f.dress); auto at = [&](const char* n) { return glGetUniformLocation(prog, n); }; glUniform4f(at("rect"), (float)b.x, (float)b.y, (float)b.w, (float)b.h); glUniform2f(at("size"), (float)W(), (float)H()); glUniform1f(at("alpha"), (float)alpha); glUniform1f(at("shift"), (float)shift); glUniform1f(at("flip"), Of(f.dress, "flip") == "1");
  float v[96]{}; int n = (int)std::min<size_t>(8, f.look.size()); for (int i = 0; i < n; i++) std::copy(f.look[(size_t)i].m, f.look[(size_t)i].m + 12, v + i * 12); glUniform1i(at("steps"), n); glUniform4fv(at("look"), 24, v); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, f.tex); glUniform1i(at("tex"), 0); glDrawArrays(GL_TRIANGLES, 0, 3);
}
void Desk::Watch() {                                                  // a layer-shell desktop tells when it wants the next picture, and keeps quiet while the wallpaper can't be seen
  GdkWindow* g = layered && !seen ? gtk_widget_get_window(win) : nullptr; wl_surface* s = g ? gdk_wayland_window_get_wl_surface(g) : nullptr; if (!s) return;
  static const wl_callback_listener l{[](void* p, wl_callback*, uint32_t) { auto* d = (Desk*)p; d->Unwatch(); if (d->hid && !d->under) { d->hid = false; Soon([] { core->Look(); }); } }}; seen = wl_surface_frame(s); wait = Now(); nudged = false; wl_callback_add_listener(seen, &l, this);
}
bool Desk::Lost() {                                                   // no answer for a while. Before that counts it is asked once more, in case the question never left
  if (hid || !on || !may || !seen || Now() - wait < 1500) return false; if (nudged) return hid = Now() - wait > 2500; nudged = true; if (GdkWindow* g = gtk_widget_get_window(win)) wl_surface_commit(gdk_wayland_window_get_wl_surface(g)); return false;
}
void Desk::Draw() {
  drawn = Now(); draws++; Watch(); if (!prog) { prog = Program(); glGenVertexArrays(1, &vao); }
  bool news = old && old->Render(); if (on && on->Render()) news = true; if (news) gtk_gl_area_attach_buffers(GTK_GL_AREA(area));
  glViewport(0, 0, (int)W(), (int)H()); glDisable(GL_DEPTH_TEST); glDisable(GL_SCISSOR_TEST); glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT); glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); glUseProgram(prog); glBindVertexArray(vao);
  double len = out ? 400 : Length(), t = fading && len > 0 ? std::clamp((double)(Now() - began) / len, 0., 1.) : 1, e = 1 - std::pow(1 - t, 3); bool slide = fading && !out && how == "slide"; if (old) Layer(*old, 1, 0); if (on) Layer(*on, out ? 1 - t : slide ? 1 : t, slide ? (1 - e) * W() : 0); glBindVertexArray(0); glUseProgram(0); glBindTexture(GL_TEXTURE_2D, 0); glDisable(GL_BLEND); glBlendFunc(GL_ONE, GL_ZERO);          // mpv draws in this context too and expects it as it was
}
void Desk::Swap(const std::string& kind) {                            // the new one comes in above the old one, which ends once it can't be seen any more
  gboolean moves = TRUE; g_object_get(gtk_settings_get_default(), "gtk-enable-animations", &moves, nullptr); how = kind == "slide" && !moves ? "fade" : kind; old = std::move(on); on = std::move(next); out = false; on->Go(may); began = Now(); fading = Length() > 0; if (!fading) old.reset(); Redraw();
  if (fading && !tick) tick = gtk_widget_add_tick_callback(area, [](GtkWidget*, GdkFrameClock*, gpointer p) -> gboolean { auto* d = (Desk*)p; d->Redraw(); if (d->fading) return G_SOURCE_CONTINUE; d->tick = 0; return G_SOURCE_REMOVE; }, this, nullptr);
  gint64 mine = began; Soon([this, mine] { for (auto& d : desks) if (d.get() == this && began == mine && !out) { fading = false; old.reset(); Redraw(); } }, (guint)Length() + 60);
}
void Desk::Clear() {
  next.reset(); old.reset(); if (!on || out) return; on->Go(false); out = fading = true; began = Now(); Redraw(); if (!tick) tick = gtk_widget_add_tick_callback(area, [](GtkWidget*, GdkFrameClock*, gpointer p) -> gboolean { auto* d = (Desk*)p; d->Redraw(); if (d->fading) return G_SOURCE_CONTINUE; d->tick = 0; return G_SOURCE_REMOVE; }, this, nullptr);
  gint64 mine = began; Soon([this, mine] { for (auto& d : desks) if (d.get() == this && began == mine && out) { out = fading = false; on.reset(); if (!next) gtk_widget_hide(win); } }, 460);
}
Desk::Desk(GdkMonitor* m, bool f) : mon(m), first(f) {
  gdk_monitor_get_geometry(m, &at); scale = gdk_monitor_get_scale_factor(m); win = gtk_window_new(GTK_WINDOW_TOPLEVEL); GtkWindow* w = GTK_WINDOW(win); gtk_window_set_title(w, "Backdrop wallpaper"); gtk_widget_set_app_paintable(win, TRUE); if (GdkVisual* v = gdk_screen_get_rgba_visual(gtk_widget_get_screen(win))) gtk_widget_set_visual(win, v);
  if (layered) { gtk_layer_init_for_window(w); gtk_layer_set_namespace(w, "backdrop"); gtk_layer_set_layer(w, GTK_LAYER_SHELL_LAYER_BACKGROUND); gtk_layer_set_monitor(w, m); gtk_layer_set_exclusive_zone(w, -1); for (auto e : {GTK_LAYER_SHELL_EDGE_LEFT, GTK_LAYER_SHELL_EDGE_RIGHT, GTK_LAYER_SHELL_EDGE_TOP, GTK_LAYER_SHELL_EDGE_BOTTOM}) gtk_layer_set_anchor(w, e, TRUE); }
  else { gtk_window_set_type_hint(w, GDK_WINDOW_TYPE_HINT_DESKTOP); gtk_window_set_decorated(w, FALSE); gtk_window_set_skip_taskbar_hint(w, TRUE); gtk_window_set_skip_pager_hint(w, TRUE); gtk_window_set_accept_focus(w, FALSE); gtk_window_set_keep_below(w, TRUE); gtk_window_stick(w); gtk_window_move(w, at.x, at.y); gtk_widget_set_size_request(win, at.width, at.height); gtk_window_set_resizable(w, FALSE); }
  area = gtk_gl_area_new(); gtk_gl_area_set_has_alpha(GTK_GL_AREA(area), TRUE); gtk_gl_area_set_auto_render(GTK_GL_AREA(area), FALSE); gtk_container_add(GTK_CONTAINER(win), area); cairo_region_t* none = cairo_region_create(); gtk_widget_input_shape_combine_region(win, none); cairo_region_destroy(none);          // clicks go to what is below: the desktop itself
  g_signal_connect(area, "render", G_CALLBACK(+[](GtkGLArea*, GdkGLContext*, gpointer p) -> gboolean { ((Desk*)p)->Draw(); return TRUE; }), this); g_signal_connect(win, "delete-event", G_CALLBACK(+[](GtkWidget*) -> gboolean { return TRUE; }), nullptr); g_signal_connect(win, "unmap", G_CALLBACK(+[](GtkWidget*, gpointer p) { ((Desk*)p)->Unwatch(); ((Desk*)p)->hid = ((Desk*)p)->under; }), this);
}
Desk::~Desk() { if (tick) gtk_widget_remove_tick_callback(area, tick); next.reset(); old.reset(); on.reset(); Unwatch(); if (win) gtk_widget_destroy(win); win = area = nullptr; }

/* ---------- other windows, where the desktop tells about them (X11) ---------- */
static Display* dpy; static ::Window root; static guint looking = 0;
static Atom A(const char* n) { static std::map<std::string, Atom> all; auto& a = all[n]; if (!a) a = XInternAtom(dpy, n, False); return a; }
static std::vector<unsigned long> Prop(::Window w, const char* n, long most = 1024) { Atom t; int f; unsigned long c = 0, more; unsigned char* d = nullptr; std::vector<unsigned long> o; if (XGetWindowProperty(dpy, w, A(n), 0, most, False, AnyPropertyType, &t, &f, &c, &more, &d) == Success && d) { if (f == 32) o.assign((unsigned long*)d, (unsigned long*)d + c); XFree(d); } return o; }
static void CoveredX() {                                              // one window that leaves nothing of the screen to see
  std::vector<bool> c(desks.size()); auto now = Prop(root, "_NET_CURRENT_DESKTOP");
  for (::Window w : Prop(root, "_NET_CLIENT_LIST_STACKING")) {
    XWindowAttributes a; if (!XGetWindowAttributes(dpy, w, &a) || a.map_state != IsViewable) continue; XSelectInput(dpy, w, a.your_event_mask | PropertyChangeMask | StructureNotifyMask); auto d = Prop(w, "_NET_WM_DESKTOP"), st = Prop(w, "_NET_WM_STATE"), kind = Prop(w, "_NET_WM_WINDOW_TYPE"), see = Prop(w, "_NET_WM_WINDOW_OPACITY"), fr = Prop(w, "_NET_FRAME_EXTENTS");
    auto is = [](const std::vector<unsigned long>& v, const char* n) { return std::find(v.begin(), v.end(), A(n)) != v.end(); }; if (!d.empty() && !now.empty() && (unsigned)d[0] != 0xFFFFFFFFu && d[0] != now[0]) continue; if (is(st, "_NET_WM_STATE_HIDDEN") || is(kind, "_NET_WM_WINDOW_TYPE_DESKTOP") || is(kind, "_NET_WM_WINDOW_TYPE_DOCK") || (!see.empty() && (unsigned)see[0] < 0xFA000000u)) continue;
    int x = 0, y = 0; ::Window kid; XTranslateCoordinates(dpy, w, root, 0, 0, &x, &y, &kid); int l = 0, r = 0, t = 0, b = 0; if (fr.size() == 4) { l = (int)fr[0]; r = (int)fr[1]; t = (int)fr[2]; b = (int)fr[3]; }
    for (size_t i = 0; i < desks.size(); i++) { GdkRectangle q; gdk_monitor_get_workarea(desks[i]->mon, &q); int k = desks[i]->scale; if (x - l <= q.x * k + 2 && y - t <= q.y * k + 2 && x + a.width + r >= (q.x + q.width) * k - 2 && y + a.height + b >= (q.y + q.height) * k - 2) c[i] = true; }
  }
  for (size_t i = 0; i < desks.size(); i++) desks[i]->hid = c[i];
}
static GdkFilterReturn Heard(GdkXEvent* e, GdkEvent*, gpointer) { auto* x = (XEvent*)e; if ((x->type == PropertyNotify || x->type == ConfigureNotify || x->type == UnmapNotify || x->type == MapNotify) && !looking) looking = g_timeout_add(150, [](gpointer) -> gboolean { looking = 0; gdk_x11_display_error_trap_push(gdk_display_get_default()); CoveredX(); gdk_x11_display_error_trap_pop_ignored(gdk_display_get_default()); core->Look(); return G_SOURCE_REMOVE; }, nullptr); return GDK_FILTER_CONTINUE; }

/* ---------- programs ---------- */
static std::set<std::string> NamesOf(const std::string& pid) {        // the names one of them goes by
  std::set<std::string> o; std::string p = "/proc/" + pid; char b[4096]; if (ssize_t n = readlink((p + "/exe").c_str(), b, sizeof b); n > 0) o.insert(Low(Base(std::string(b, (size_t)n)))); else return o;
  std::ifstream c(p + "/cmdline", std::ios::binary); std::string a; for (int i = 0; i < 2 && std::getline(c, a, '\0'); i++) if (!a.empty() && (a[0] == '/' || !i)) o.insert(Low(Base(a)));
  std::ifstream g(p + "/cgroup"); while (std::getline(g, a)) if (size_t f = a.find("app-flatpak-"); f != std::string::npos) { a = a.substr(f + 12); o.insert("flatpak:" + Low(a.substr(0, a.rfind('-')))); } return o;
}
static std::set<std::string> Running() { std::set<std::string> o; if (DIR* d = opendir("/proc")) { while (dirent* e = readdir(d)) if (isdigit((unsigned char)e->d_name[0])) { struct stat s; if (!stat((std::string("/proc/") + e->d_name).c_str(), &s) && s.st_uid == getuid()) o.merge(NamesOf(e->d_name)); } closedir(d); } return o; }
static std::string ExeOf(GAppInfo* a) {
  const char* c = g_app_info_get_commandline(a); gchar** v = nullptr; std::string o; if (!c || !g_shell_parse_argv(c, nullptr, &v, nullptr)) return o; size_t i = 0; if (v[0] && Base(v[0]) == "env") for (i = 1; v[i] && strchr(v[i], '='); i++) {}
  if (v[i]) { o = Base(v[i]); if (o == "flatpak") { o.clear(); for (size_t k = i + 2; v[k]; k++) if (v[k][0] != '-') { o = std::string("flatpak:") + v[k]; break; } } } g_strfreev(v); return o;
}

/* ---------- messages from the rest of the system ---------- */
static GDBusConnection *user, *whole;
static std::string Ask(GDBusConnection* c, const char* name, const char* path, const char* face, const char* prop) {          // one property, as text
  if (!c) return ""; GVariant* r = g_dbus_connection_call_sync(c, name, path, "org.freedesktop.DBus.Properties", "Get", g_variant_new("(ss)", face, prop), G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, 800, nullptr, nullptr); if (!r) return ""; GVariant* v; g_variant_get(r, "(v)", &v); std::string o; if (g_variant_is_of_type(v, G_VARIANT_TYPE_BOOLEAN)) o = g_variant_get_boolean(v) ? "1" : "0"; else if (g_variant_is_of_type(v, G_VARIANT_TYPE_STRING)) o = g_variant_get_string(v, nullptr); g_variant_unref(v); g_variant_unref(r); return o;
}
static GVariant* Portal(const char* key) {                            // the desktop's own choice of light, dark and colour
  GVariant* r = user ? g_dbus_connection_call_sync(user, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Settings", "Read", g_variant_new("(ss)", "org.freedesktop.appearance", key), G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, 1500, nullptr, nullptr) : nullptr; if (!r) return nullptr; GVariant* v; g_variant_get(r, "(v)", &v); g_variant_unref(r);
  while (g_variant_is_of_type(v, G_VARIANT_TYPE_VARIANT)) { GVariant* in = g_variant_get_variant(v); g_variant_unref(v); v = in; } return v;
}
static void Listen(GDBusConnection* c, const char* from, const char* face, const char* name, std::function<void(GVariant*)> f) { if (c) g_dbus_connection_signal_subscribe(c, from, face, name, nullptr, nullptr, G_DBUS_SIGNAL_FLAGS_NONE, [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant* v, gpointer p) { (*(std::function<void(GVariant*)>*)p)(v); }, new std::function<void(GVariant*)>(std::move(f)), nullptr); }
static void PowerNow() { std::string p = Ask(whole, "org.freedesktop.UPower.PowerProfiles", "/org/freedesktop/UPower/PowerProfiles", "org.freedesktop.UPower.PowerProfiles", "ActiveProfile"); if (p.empty()) p = Ask(whole, "net.hadess.PowerProfiles", "/net/hadess/PowerProfiles", "net.hadess.PowerProfiles", "ActiveProfile"); core->Power(Ask(whole, "org.freedesktop.UPower", "/org/freedesktop/UPower", "org.freedesktop.UPower", "OnBattery") == "1", p == "power-saver"); }

/* ---------- the window, and the icon by the clock ---------- */
static int toWindow = -1; static GPid windowPid = 0; static std::function<void(std::string)> jsAnswer; static std::string coverJson;
static void Window_(const std::string& frame);
struct Tray { void* ind = nullptr; GtkWidget* menu = nullptr; std::string shown; void Make(); void Fill(); } static tray;
static bool HasTray() { if (Ask(user, "org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher", "IsStatusNotifierHostRegistered") == "1") return tray.ind; return tray.ind && x11 && !wayland && XGetSelectionOwner(dpy, A("_NET_SYSTEM_TRAY_S0")) != None; }

/* ---------- KDE: its window manager is asked, because it lets a wallpaper draw on behind a full-screen game ---------- */
static const char* kAskKwin = R"js(// Backdrop: which screens are covered by a window. Made anew at every start, gone when Backdrop ends.
const all = () => workspace.windowList ? workspace.windowList() : workspace.clientList(), known = new Set(); let last = null;
const here = w => w.onAllDesktops || (w.desktops ? !w.desktops.length || w.desktops.some(d => d.id === workspace.currentDesktop.id) : w.desktop === workspace.currentDesktop);
function look() {
  const o = [];
  for (const w of all()) {
    if (w.pid === OURS || w.minimized || w.desktopWindow || w.dock || w.opacity < .98 || !(w.normalWindow || w.fullScreen || w.dialog) || !here(w)) continue;
    const g = w.frameGeometry, a = workspace.clientArea(KWin.MaximizeArea, w), s = workspace.clientArea(KWin.ScreenArea, w);
    if (g.x <= a.x + 2 && g.y <= a.y + 2 && g.x + g.width >= a.x + a.width - 2 && g.y + g.height >= a.y + a.height - 2) o.push([s.x, s.y, s.width, s.height].map(Math.round).join(' '));
  }
  const s = o.join(';'); if (s !== last) callDBus('BACKDROP', '/Backdrop', 'io.github.muknan.Backdrop', 'Covered', last = s);
}
function add(w) { if (!w || known.has(w)) return; known.add(w); for (const n of ['frameGeometryChanged', 'minimizedChanged', 'fullScreenChanged', 'desktopsChanged', 'desktopChanged', 'opacityChanged', 'outputChanged']) if (w[n] && w[n].connect) w[n].connect(look); look(); }
for (const n of ['windowAdded', 'clientAdded']) if (workspace[n]) workspace[n].connect(add);
for (const n of ['windowRemoved', 'clientRemoved']) if (workspace[n]) workspace[n].connect(w => { known.delete(w); look(); });
for (const n of ['currentDesktopChanged', 'screensChanged']) if (workspace[n] && workspace[n].connect) workspace[n].connect(look);
all().forEach(add); look();
)js";
static std::string kwinFile;
static void Kwin(const char* what, GVariant* with, GCallback then = nullptr) { g_dbus_connection_call(user, "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", what, with, nullptr, G_DBUS_CALL_FLAGS_NO_AUTO_START, 3000, nullptr, (GAsyncReadyCallback)then, nullptr); }
static void AskKwin() {
  if (!user || !layered) return; static const char* face = "<node><interface name='io.github.muknan.Backdrop'><method name='Covered'><arg type='s' direction='in'/></method></interface></node>"; GDBusNodeInfo* n = g_dbus_node_info_new_for_xml(face, nullptr);
  static const GDBusInterfaceVTable v{[](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant* p, GDBusMethodInvocation* i, gpointer) {
    const gchar* s = ""; g_variant_get(p, "(&s)", &s); std::vector<GdkRectangle> full; for (auto& l : bd::Split(s, ';')) { GdkRectangle r{}; if (sscanf(l.c_str(), "%d %d %d %d", &r.x, &r.y, &r.width, &r.height) == 4) full.push_back(r); }
    for (auto& d : desks) d->hid = d->under = std::any_of(full.begin(), full.end(), [&](auto& r) { return abs(r.x - d->at.x) < 3 && abs(r.y - d->at.y) < 3 && abs(r.width - d->at.width) < 3 && abs(r.height - d->at.height) < 3; }); core->Look(); g_dbus_method_invocation_return_value(i, nullptr); }, nullptr, nullptr, {}};
  g_dbus_connection_register_object(user, "/Backdrop", n->interfaces[0], &v, nullptr, nullptr, nullptr); g_dbus_node_info_unref(n);
  // also when it starts again after a crash of its own
  g_bus_watch_name_on_connection(user, "org.kde.KWin", G_BUS_NAME_WATCHER_FLAGS_NONE, [](GDBusConnection*, const gchar*, const gchar*, gpointer) {
    std::string js = kAskKwin; js.replace(js.find("'BACKDROP'") + 1, 8, g_dbus_connection_get_unique_name(user)); js.replace(js.find("OURS"), 4, std::to_string(getpid())); kwinFile = std::string(g_get_user_runtime_dir()) + "/backdrop-kwin.js"; if (!g_file_set_contents(kwinFile.c_str(), js.data(), (gssize)js.size(), nullptr)) return;
    Kwin("unloadScript", g_variant_new("(s)", "backdrop")); Kwin("loadScript", g_variant_new("(ss)", kwinFile.c_str(), "backdrop"), G_CALLBACK(+[](GObject* c, GAsyncResult* r, gpointer) { if (GVariant* a = g_dbus_connection_call_finish(G_DBUS_CONNECTION(c), r, nullptr)) { g_variant_unref(a); Kwin("start", nullptr); } })); },
    [](GDBusConnection*, const gchar*, gpointer) { for (auto& d : desks) d->under = false; }, nullptr, nullptr);
}
static void LeaveKwin() { if (kwinFile.empty()) return; Kwin("unloadScript", g_variant_new("(s)", "backdrop")); g_dbus_connection_flush_sync(user, nullptr, nullptr); unlink(kwinFile.c_str()); }

/* ---------- what the shared part asks for ---------- */
struct Linux : bd::Os {
  guint timers[bd::T_COUNT]{}; SoupSession* net = nullptr; GThreadPool* stills = nullptr;
  std::string Name() override { return "linux"; }
  std::string Can() override { bool all = x11 && !wayland; return std::string("{\"front\":") + (all ? "true" : "false") + ",\"cover\":" + (all || layered ? "true" : "false") + ",\"tray\":" + (HasTray() ? "true" : "false") + "}"; }
  std::string System() override {
    std::string name = "Linux"; for (auto& l : bd::Split(bd::ReadAll("/etc/os-release"), '\n')) if (l.starts_with("PRETTY_NAME=")) { name = l.substr(12); std::erase(name, '"'); } std::string gpu; if (!desks.empty() && gtk_widget_get_realized(desks[0]->area) && desks[0]->Current()) gpu = std::string(", ") + (const char*)glGetString(GL_RENDERER);
    return name + ", " + bd::Env("XDG_CURRENT_DESKTOP", "unknown desktop") + (wayland ? " on Wayland" : " on X11") + (layered ? ", layer shell" : ", desktop window") + gpu;
  }
  struct Due { Linux* me; bd::Timer t; };
  void After(bd::Timer t, int ms) override { Never(t); timers[t] = g_timeout_add_full(G_PRIORITY_DEFAULT, (guint)ms, [](gpointer p) -> gboolean { auto* d = (Due*)p; d->me->timers[d->t] = 0; core->Tick(d->t); return G_SOURCE_REMOVE; }, new Due{this, t}, [](gpointer p) { delete (Due*)p; }); }
  void Never(bd::Timer t) override { if (timers[t]) { g_source_remove(timers[t]); timers[t] = 0; } }
  std::vector<bd::Screen> Screens() override { std::vector<bd::Screen> o; for (auto& d : desks) o.push_back({(int)d->W(), (int)d->H(), std::max(1, (gdk_monitor_get_refresh_rate(d->mon) + 500) / 1000), d->first, d->hid}); return o; }
  void Look() { desks.clear(); GdkDisplay* d = gdk_display_get_default(); int n = gdk_display_get_n_monitors(d); GdkMonitor* main = gdk_display_get_primary_monitor(d); if (!main && n) main = gdk_display_get_monitor(d, 0); for (int k = 0; k < 2; k++) for (int i = 0; i < n; i++) { GdkMonitor* m = gdk_display_get_monitor(d, i); if ((m == main) == !k) desks.push_back(std::make_unique<Desk>(m, m == main)); } }

  static Settings For(const Settings& d, bool first) { Settings o = d; if (!first) o["vol"] = "0"; return o; }          // sound comes from one screen only
  void Show(const std::string& f, const Settings& d) override { Drop(); coming = f; change = Of(d, "change", "fade"); waiting = (int)desks.size(); for (auto& k : desks) k->next = std::make_unique<Film>(*k, f, For(d, k->first)); }
  void Drop() override { turn++; coming.clear(); for (auto& k : desks) k->next.reset(); }
  void Dress(const Settings& d) override { for (auto& k : desks) if (Film* f = coming.empty() ? k->on.get() : k->next.get()) { f->Wear(For(d, k->first)); k->Redraw(); } }
  void Run(const std::vector<bool>& may) override { size_t i = 0; for (auto& k : desks) { k->may = i < may.size() && may[i]; i++; if (k->on && !k->out) k->on->Go(k->may); } }
  void Clear() override { turn++; coming.clear(); for (auto& k : desks) k->Clear(); }

  void Page(const std::string& j) override { if (toWindow >= 0) Window_(j); }
  bool Window(const std::string&, const std::string&) override { return false; }          // the other program did those itself
  void OpenWindow() override;
  std::string Looks() override {
    bool dark = false; std::string a, b; if (GVariant* v = Portal("color-scheme")) { if (g_variant_is_of_type(v, G_VARIANT_TYPE_UINT32)) dark = g_variant_get_uint32(v) == 1; g_variant_unref(v); } else { gboolean p = FALSE; gchar* n = nullptr; g_object_get(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", &p, "gtk-theme-name", &n, nullptr); dark = p || (n && Low(n).find("dark") != std::string::npos); g_free(n); }
    if (GVariant* v = Portal("accent-color")) { double r = -1, g = -1, l = -1; if (g_variant_is_of_type(v, G_VARIANT_TYPE("(ddd)"))) g_variant_get(v, "(ddd)", &r, &g, &l); g_variant_unref(v); if (r >= 0 && r <= 1 && g >= 0 && g <= 1 && l >= 0 && l <= 1) { char c[8]; auto mix = [&](double to, double k) { snprintf(c, sizeof c, "#%02x%02x%02x", (int)lround((r + (to - r) * k) * 255), (int)lround((g + (to - g) * k) * 255), (int)lround((l + (to - l) * k) * 255)); return std::string(c); }; a = mix(1, .35); b = mix(0, .12); } }
    return std::string("{\"dark\":") + (dark ? "true" : "false") + ",\"onDark\":\"" + a + "\",\"onLight\":\"" + b + "\"}";
  }
  void Changed() override { tray.Fill(); }
  void Quit() override { Soon([] { gtk_main_quit(); }, 30); }
  void Go(const std::string& u) override { GError* e = nullptr; if (!g_app_info_launch_default_for_uri(u.c_str(), nullptr, &e)) { core->Log(std::string("can't open a link: ") + (e ? e->message : "")); g_clear_error(&e); } }
  void Reveal(const std::string& f) override {
    std::string u = bd::FileUrl(f); const char* all[]{u.c_str(), nullptr}; GVariant* r = user ? g_dbus_connection_call_sync(user, "org.freedesktop.FileManager1", "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1", "ShowItems", g_variant_new("(^ass)", all, ""), nullptr, G_DBUS_CALL_FLAGS_NONE, 4000, nullptr, nullptr) : nullptr; if (r) g_variant_unref(r); else Go(bd::FileUrl(f.substr(0, f.rfind('/'))));
  }

  /* library pictures: drawn without the graphics chip, two at a time, each by a process of its own: a file that the codecs choke on can't take the wallpaper with it */
  struct Job { std::string from, to; std::function<void(bool)> done; };
  static bool Small(const std::string& from, const std::string& to) {                                   // mpv writes the one picture itself, into a folder made for it: GTK's own way to write a JPEG is missing on some systems
    mpv_handle* m = Player(); if (!m) return false; std::string in = to + ".d", made = in + "/00000001.jpg"; mkdir(in.c_str(), 0700); if (!bd::IsPicture(from)) lib::mpv_set_option_string(m, "start", "20%");
    for (auto [k, v] : std::initializer_list<std::pair<const char*, const char*>>{{"hwdec", "no"}, {"ao", "null"}, {"vo", "image"}, {"vo-image-format", "jpg"}, {"vo-image-jpeg-quality", "88"}, {"vo-image-outdir", in.c_str()}, {"frames", "1"}, {"pause", "no"}, {"vf", "lavfi=[scale=w='max(2,min(4096,round(min(480,ih)*dar/2)*2))':h='min(480,ih)',setsar=1]"}}) lib::mpv_set_option_string(m, k, v);
    if (lib::mpv_initialize(m) >= 0) { const char* cmd[]{"loadfile", from.c_str(), nullptr}; lib::mpv_command_async(m, 0, cmd); for (gint64 until = Now() + 15000; Now() < until;) if (lib::mpv_wait_event(m, .2)->event_id == MPV_EVENT_END_FILE) break; }
    lib::mpv_terminate_destroy(m); struct stat got{}; bool ok = !stat(made.c_str(), &got) && got.st_size > 0 && !rename(made.c_str(), to.c_str()); unlink(made.c_str()); rmdir(in.c_str()); return ok;
  }
  void Still(const std::string& from, const std::string& to, std::function<void(bool)> done) override { if (!stills) stills = g_thread_pool_new([](gpointer p, gpointer) { auto* j = (Job*)p; std::string me = Here() + "/backdrop"; const char* v[]{me.c_str(), "--small", j->from.c_str(), j->to.c_str(), nullptr}; int end = -1; bool ok = false; for (int i = 0; i < 2 && !ok && (!i || WIFSIGNALED(end)); i++) ok = g_spawn_sync(nullptr, (gchar**)v, nullptr, G_SPAWN_DEFAULT, [](gpointer) { prctl(PR_SET_PDEATHSIG, SIGKILL); setpriority(PRIO_PROCESS, 0, 10); alarm(40); }, nullptr, nullptr, nullptr, &end, nullptr) && !end; Soon([j, ok] { j->done(ok); delete j; }); }, nullptr, 2, FALSE, nullptr); g_thread_pool_push(stills, new Job{from, to, std::move(done)}, nullptr); }

  std::vector<bd::App> Apps() override { std::vector<bd::App> o; std::set<std::string> once; GList* all = g_app_info_get_all(); for (GList* l = all; l; l = l->next) { auto* a = (GAppInfo*)l->data; if (!g_app_info_should_show(a)) continue; std::string e = ExeOf(a); if (!e.empty() && e != "backdrop" && once.insert(e).second) o.push_back({e, g_app_info_get_display_name(a)}); } g_list_free_full(all, g_object_unref); return o; }
  std::set<std::string> Open() override { return Running(); }
  std::string Front() override {
    if (!x11 || wayland) return ""; gdk_x11_display_error_trap_push(gdk_display_get_default()); auto w = Prop(root, "_NET_ACTIVE_WINDOW"); std::string o; if (!w.empty() && w[0]) { auto kind = Prop(w[0], "_NET_WM_WINDOW_TYPE"), pid = Prop(w[0], "_NET_WM_PID"); if (std::find(kind.begin(), kind.end(), A("_NET_WM_WINDOW_TYPE_DESKTOP")) == kind.end() && !pid.empty() && (GPid)pid[0] != windowPid) { auto n = NamesOf(std::to_string(pid[0])); for (auto& s : n) if (s.starts_with("flatpak:")) o = s; if (o.empty()) { GList* all = g_app_info_get_all(); for (GList* l = all; l && o.empty(); l = l->next) if (std::string e = Low(ExeOf((GAppInfo*)l->data)); n.count(e)) o = e; g_list_free_full(all, g_object_unref); } if (o.empty() && !n.empty()) o = *n.begin(); } }
    gdk_x11_display_error_trap_pop_ignored(gdk_display_get_default()); return o;
  }
  std::set<std::string> Keys(const Settings&) override { return {}; }          // the desktop's own keyboard settings can run "backdrop next" and the others
  static std::string AtSignIn() { return std::string(g_get_user_config_dir()) + "/autostart/backdrop.desktop"; }
  bool Starts() override { return access(AtSignIn().c_str(), F_OK) == 0; }
  void Start(bool on) override { if (!on) { unlink(AtSignIn().c_str()); return; } g_mkdir_with_parents((std::string(g_get_user_config_dir()) + "/autostart").c_str(), 0700); std::string exe = Here() + "/backdrop"; bd::WriteAll(AtSignIn(), "[Desktop Entry]\nType=Application\nName=Backdrop\nComment=Brings your wallpaper back\nExec=\"" + exe + "\" start\nIcon=backdrop\nX-GNOME-Autostart-enabled=true\n"); }
  std::string Session() override { return bd::ReadAll("/proc/sys/kernel/random/boot_id").substr(0, 36) + "." + bd::Env("XDG_SESSION_ID"); }
  std::string Numbers() override {                                    // this program only: the window is another one and goes away when it is closed
    static uint64_t was = 0; static gint64 at = 0; std::string s = bd::ReadAll("/proc/self/stat"), m; s = s.substr(s.rfind(')') + 2); auto f = bd::Split(s, ' '); uint64_t now = f.size() > 13 ? std::stoull(f[11]) + std::stoull(f[12]) : 0; gint64 t = Now(); double cpu = at && t > at ? 100. * (double)(now - was) / (double)sysconf(_SC_CLK_TCK) / ((double)(t - at) / 1000) / (double)sysconf(_SC_NPROCESSORS_ONLN) : -1; was = now; at = t; double kb = 0;
    std::ifstream r("/proc/self/smaps_rollup"); while (std::getline(r, m)) if (m.starts_with("Pss:")) kb = atof(m.c_str() + 4); char b[120]; g_snprintf(b, sizeof b, "{\"t\":\"numbers\",\"cpu\":%.2f,\"dec\":0,\"mb\":%.0f}", cpu, kb / 1024); return b;
  }
  std::string LoadKey() override { std::string k = bd::ReadAll(core->Dir() + "/steam.key"); return k.size() >= 32 ? k.substr(0, 32) : ""; }
  bool KeepKey(const std::string& k) override { std::string f = core->Dir() + "/steam.key"; if (k.empty()) { unlink(f.c_str()); return true; } return bd::WriteAll(f, k, true); }
  struct Call { std::function<void(int, int, std::string)> done; SoupMessage* m; };
  void Fetch(const std::string& url, const std::string& k, std::function<void(int, int, std::string)> done) override {
    if (!net) net = soup_session_new_with_options("timeout", 20u, "user-agent", "Backdrop", nullptr); SoupMessage* m = soup_message_new("GET", url.c_str()); if (!m) return done(0, 0, ""); soup_message_add_flags(m, SOUP_MESSAGE_NO_REDIRECT); soup_message_headers_append(soup_message_get_request_headers(m), "x-webapi-key", k.c_str());
    soup_session_send_and_read_async(net, m, G_PRIORITY_DEFAULT, nullptr, [](GObject* s, GAsyncResult* r, gpointer p) { auto* c = (Call*)p; GBytes* b = soup_session_send_and_read_finish(SOUP_SESSION(s), r, nullptr); int code = b ? (int)soup_message_get_status(c->m) : 0; const char* e = soup_message_headers_get_one(soup_message_get_response_headers(c->m), "x-eresult"); gsize n = 0; auto* d = b ? (const char*)g_bytes_get_data(b, &n) : nullptr; c->done(n > 8u << 20 ? 503 : code, e ? atoi(e) : 1, d ? std::string(d, std::min<gsize>(n, 8u << 20)) : ""); if (b) g_bytes_unref(b); g_object_unref(c->m); delete c; }, new Call{std::move(done), m});
  }
};
static Linux os;

static void Window_(const std::string& s) { if (!frames::Write(toWindow, s)) core->Log("the window doesn't listen"); }
static void Say(const std::string& s) {                               // the window's program says something: the page's own words, or one of its own
  if (s.starts_with("!picked\n")) core->Picked(bd::Split(s.substr(8), '\n'));
  else if (s == "!focus") core->Focused();
  else if (s.starts_with("!js\n")) { if (jsAnswer) jsAnswer(s.substr(4)); jsAnswer = nullptr; }
  else if (s.starts_with("!report\n")) { core->Save(); bool ok = bd::WriteAll(s.substr(8), core->Report()); os.Page(std::string("{\"t\":\"report\",\"ok\":") + (ok ? "true" : "false") + "}"); }
  else core->OnPage(s);
}
void Linux::OpenWindow() {
  if (windowPid) return Window_("!show"); std::string exe = Here() + "/backdrop-window", ui = test && getenv("BACKDROP_PAGES") ? getenv("BACKDROP_PAGES") : Here() + "/ui", info = "window.BD={os:'linux',can:" + Can() + ",pics:" + bd::Quoted(bd::FileUrl(core->Pictures()) + "/") + "};"; std::string data = core->Dir() + "/window"; const gchar* a[]{exe.c_str(), ui.c_str(), info.c_str(), data.c_str(), nullptr}; gint in = -1, out = -1; GError* e = nullptr;
  if (!g_spawn_async_with_pipes(nullptr, (gchar**)a, nullptr, G_SPAWN_DO_NOT_REAP_CHILD, nullptr, nullptr, &windowPid, &in, &out, nullptr, &e)) { core->Log(std::string("the window doesn't start: ") + (e ? e->message : "")); g_clear_error(&e); windowPid = 0; return; } toWindow = in; fcntl(in, F_SETFD, FD_CLOEXEC); fcntl(out, F_SETFD, FD_CLOEXEC);
  auto* r = new frames::Reader{out}; g_unix_fd_add(out, (GIOCondition)(G_IO_IN | G_IO_HUP | G_IO_ERR), [](gint, GIOCondition, gpointer p) -> gboolean { auto* r = (frames::Reader*)p; bool more = r->Some(); std::string s; while (r->Next(s)) Say(s); if (more) return G_SOURCE_CONTINUE; close(r->fd); delete r; return G_SOURCE_REMOVE; }, r);
  g_child_watch_add(windowPid, [](GPid p, gint, gpointer) { g_spawn_close_pid(p); if (p == windowPid) { windowPid = 0; close(toWindow); toWindow = -1; jsAnswer = nullptr; } }, nullptr);
}

/* the icon by the clock, on desktops that have a place for one */
void Tray::Make() {
  void* h = nullptr; for (auto* n : {"libayatana-appindicator3.so.1", "libappindicator3.so.1"}) if ((h = dlopen(n, RTLD_NOW))) break; if (!h) return; auto make = (void* (*)(const char*, const char*, int))dlsym(h, "app_indicator_new"); auto status = (void (*)(void*, int))dlsym(h, "app_indicator_set_status"); auto title = (void (*)(void*, const char*))dlsym(h, "app_indicator_set_title"); auto set = (void (*)(void*, GtkMenu*))dlsym(h, "app_indicator_set_menu"); if (!make || !status || !set) return;
  std::string icon = Here() + "/tray.png"; ind = make("backdrop", access(icon.c_str(), R_OK) ? "backdrop" : icon.c_str(), 0); menu = gtk_menu_new(); Fill(); set(ind, GTK_MENU(menu)); if (title) title(ind, "Backdrop"); status(ind, 1);
}
void Tray::Fill() {
  if (!menu) return; struct Row { std::string text, order; int on = -1; bool dead = false; std::vector<Row> in; }; std::vector<Row> r; auto cut = [](const std::string& s) { if (g_utf8_strlen(s.c_str(), -1) <= 60) return s; return s.substr(0, (size_t)(g_utf8_offset_to_pointer(s.c_str(), 59) - s.c_str())) + "…"; }; bool has = core->Has(), on = core->On();
  if (has) { r.push_back({cut(core->Now().title), "", -1, true, {}}); r.push_back({cut(core->Said()), "", -1, true, {}}); r.push_back({}); } r.push_back({"Open Backdrop", "open", -1, false, {}}); if (has && on) { r.push_back({}); r.push_back({core->Plays() ? "Pause" : "Play", "toggle", -1, false, {}}); r.push_back({"Next wallpaper", "next", -1, false, {}}); r.push_back({"Previous wallpaper", "prev", -1, false, {}}); }
  if (!core->Lists().empty()) { Row s{"Playlists", "", -1, false, {}}; for (auto& l : core->Lists()) s.in.push_back({cut(l.name), "playlist\t" + l.id, on && core->Now().list == l.id, false, {}}); r.push_back(s); } r.push_back({}); if (has) r.push_back({on ? "Turn off" : "Turn on", on ? "off" : "on", -1, false, {}}); r.push_back({"Quit", "exit", -1, false, {}});
  std::string now; for (auto& x : r) { now += x.text + "|" + x.order + "\n"; for (auto& y : x.in) now += y.text + std::to_string(y.on) + "\n"; } if (now == shown) return; shown = now; gtk_container_foreach(GTK_CONTAINER(menu), [](GtkWidget* w, gpointer) { gtk_widget_destroy(w); }, nullptr);
  std::function<void(GtkWidget*, const std::vector<Row>&)> add = [&](GtkWidget* to, const std::vector<Row>& rows) {
    for (auto& x : rows) {
      GtkWidget* i = x.text.empty() ? gtk_separator_menu_item_new() : x.on >= 0 ? gtk_check_menu_item_new_with_label(x.text.c_str()) : gtk_menu_item_new_with_label(x.text.c_str()); if (x.on >= 0) { gtk_check_menu_item_set_draw_as_radio(GTK_CHECK_MENU_ITEM(i), TRUE); gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(i), x.on > 0); } if (x.dead) gtk_widget_set_sensitive(i, FALSE);
      if (!x.in.empty()) { GtkWidget* s = gtk_menu_new(); add(s, x.in); gtk_menu_item_set_submenu(GTK_MENU_ITEM(i), s); } else if (!x.order.empty()) g_signal_connect_data(i, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer p) { std::string o = *(std::string*)p; Soon([o] { core->Order(o); }); }), new std::string(x.order), [](gpointer p, GClosure*) { delete (std::string*)p; }, (GConnectFlags)0); gtk_menu_shell_append(GTK_MENU_SHELL(to), i);
    }
  };
  add(menu, r); gtk_widget_show_all(menu);
}

/* ---------- starting ---------- */
static std::string Films() {                                          // for the tests: what every screen and its player are doing
  std::string o; for (auto& d : desks) {
    char b[400]; snprintf(b, sizeof b, "screen %gx%g scale %d: drawn %d times, last %lld ms ago, waiting %lld, fading %d, hid %d, may %d, mapped %d, gl error %s\n", d->W(), d->H(), d->scale, d->draws, (long long)(Now() - d->drawn), d->seen ? (long long)(Now() - d->wait) : 0, d->fading, d->hid, d->may, gtk_widget_get_mapped(d->area), gtk_gl_area_get_error(GTK_GL_AREA(d->area)) ? gtk_gl_area_get_error(GTK_GL_AREA(d->area))->message : "none"); o += b;
    for (Film* f : {d->on.get(), d->next.get(), d->old.get()}) if (f) {
      unsigned char c[4]{}; if (d->Current() && f->fbo) { glBindFramebuffer(GL_FRAMEBUFFER, f->fbo); glReadPixels(f->tw / 2, f->th / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c); } GLenum e = glGetError();
      snprintf(b, sizeof b, "  %s: %dx%d in %dx%d, ready %d, fresh %d, going %d, rendered %d, middle %d %d %d %d, gl %x, %s %s\n", f == d->on.get() ? "on" : f == d->next.get() ? "next" : "old", (int)f->w, (int)f->h, f->tw, f->th, f->ready, f->fresh, f->going, f->drawn, c[0], c[1], c[2], c[3], e, glGetString(GL_VERSION), glGetString(GL_RENDERER)); o += b;
      if (f->m) for (auto* n : {"time-pos", "pause", "hwdec-current", "video-params/pixelformat", "frame-drop-count", "decoder-frame-drop-count", "estimated-vf-fps", "core-idle", "mpv-version"}) { char* v = lib::mpv_get_property_string(f->m, n); o += std::string("    ") + n + " " + (v ? v : "-") + "\n"; if (v) lib::mpv_free(v); }
    }
  }
  return o;
}
static void Order(int s, const std::string& text) {
  std::string o = text.empty() ? "open" : text == "start" ? "tell" : text;
  if (test && (o.starts_with("js ") || o.starts_with("click ")) && windowPid) { bool js = o[0] == 'j'; if (js) jsAnswer = [s](std::string a) { bd::Tell(s, a); close(s); }; Window_("!" + o); if (js) return; }
  else if (test && o.starts_with("hidden ")) core->Hidden("test", o.ends_with("1"));
  else if (test && o == "film") bd::Tell(s, Films());
  else if (test && o == "cover") { for (auto& d : desks) bd::Tell(s, d->hid ? "covered\n" : "free\n"); }
  else bd::Tell(s, core->Order(o)); close(s);
}
static bool LayerShell() {                                            // does the desktop know surfaces that belong behind the windows?
  wl_display* d = wl_display_connect(nullptr); if (!d) return false; wayland = true; bool has = false; wl_registry* r = wl_display_get_registry(d); static const wl_registry_listener l{[](void* p, wl_registry*, uint32_t, const char* n, uint32_t) { if (!strcmp(n, "zwlr_layer_shell_v1")) *(bool*)p = true; }, [](void*, wl_registry*, uint32_t) {}}; wl_registry_add_listener(r, &l, &has); wl_display_roundtrip(d); wl_registry_destroy(r); wl_display_disconnect(d); return has;
}
static int Sorry(const char* title, const char* text) { fprintf(stderr, "%s. %s\n", title, text); if (gdk_display_get_default()) { GtkWidget* m = gtk_message_dialog_new(nullptr, (GtkDialogFlags)0, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", title); gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(m), "%s", text); gtk_dialog_run(GTK_DIALOG(m)); gtk_widget_destroy(m); } return 1; }

int main(int n, char** a) {
  if (n == 4 && !strcmp(a[1], "--small")) return LoadMpv() && Linux::Small(a[2], a[3]) ? 0 : 1;
  std::string o = bd::Typed(n, a), answer; if (o == "--help" || o == "-h" || o == "help") { fputs(bd::kHelp, stdout); return 0; } if (o == "--version") { puts("Backdrop " VERSION); return 0; }
  std::string dir = bd::Env("BACKDROP_DIR"); if (dir.empty()) dir = std::string(g_get_user_data_dir()) + "/backdrop"; g_mkdir_with_parents(dir.c_str(), 0700); if (bd::Hand(dir + "/line", o, answer)) { if (!answer.empty()) puts(answer.c_str()); return 0; }
  if (o == "state" || o == "report" || o == "exit" || o == "pause" || o == "off") { fputs("Backdrop isn't running.\n", stderr); return 1; }
  signal(SIGPIPE, SIG_IGN); g_set_prgname("backdrop"); g_set_application_name("Backdrop"); layered = LayerShell(); if (!layered) gdk_set_allowed_backends("x11"); else gdk_set_allowed_backends("wayland"); if (!gtk_init_check(&n, &a)) return Sorry("Backdrop can't reach your desktop", "Start it from inside a desktop session. On Wayland it needs XWayland or a desktop with layer shell."); setlocale(LC_NUMERIC, "C");
  GdkDisplay* d = gdk_display_get_default(); x11 = GDK_IS_X11_DISPLAY(d); layered = layered && !x11 && gtk_layer_is_supported(); if (!LoadMpv()) return Sorry("Backdrop needs mpv's library", "Install the package libmpv2 (Debian, Ubuntu: libmpv2 or libmpv1, Fedora: mpv-libs, openSUSE: libmpv2, Arch: mpv) and start Backdrop again.");
  user = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr); whole = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, nullptr); std::string home = g_get_home_dir();
  core = std::make_unique<bd::Core>(os, dir, std::vector<std::string>{home + "/.steam/steam", home + "/.steam/root", home + "/.local/share/Steam", home + "/.var/app/com.valvesoftware.Steam/.local/share/Steam", home + "/snap/steam/common/.local/share/Steam"});
  if (x11) { dpy = gdk_x11_display_get_xdisplay(d); root = gdk_x11_get_default_root_xwindow(); gdk_window_add_filter(nullptr, Heard, nullptr); GdkWindow* r = gdk_screen_get_root_window(gdk_screen_get_default()); gdk_window_set_events(r, (GdkEventMask)(gdk_window_get_events(r) | GDK_PROPERTY_CHANGE_MASK)); }
  os.Look(); auto screens = +[] { static guint t = 0; if (t) g_source_remove(t); t = g_timeout_add(400, [](gpointer) -> gboolean { t = 0; os.Drop(); os.Look(); core->NewScreens(); return G_SOURCE_REMOVE; }, nullptr); }; g_signal_connect(d, "monitor-added", G_CALLBACK(screens), nullptr); g_signal_connect(d, "monitor-removed", G_CALLBACK(screens), nullptr); if (x11) g_signal_connect(gdk_screen_get_default(), "monitors-changed", G_CALLBACK(screens), nullptr);
  auto locked = [](const char* who) { return [who](GVariant* v) { gboolean on = FALSE; if (g_variant_is_of_type(v, G_VARIANT_TYPE("(b)"))) { g_variant_get(v, "(b)", &on); core->Hidden(who, on); } }; };
  for (auto* s : {"org.freedesktop.ScreenSaver", "org.gnome.ScreenSaver", "org.cinnamon.ScreenSaver", "org.mate.ScreenSaver", "org.xfce.ScreenSaver"}) Listen(user, nullptr, s, "ActiveChanged", locked("locked")); Listen(whole, "org.freedesktop.login1", "org.freedesktop.login1.Manager", "PrepareForSleep", locked("asleep"));
  std::string me = Ask(whole, "org.freedesktop.login1", "/org/freedesktop/login1/session/auto", "org.freedesktop.login1.Session", "Id"); if (!me.empty()) for (auto* s : {"Lock", "Unlock"}) { bool on = s[0] == 'L'; Listen(whole, "org.freedesktop.login1", "org.freedesktop.login1.Session", s, [on](GVariant*) { core->Hidden("session", on); }); }
  Listen(whole, nullptr, "org.freedesktop.DBus.Properties", "PropertiesChanged", [](GVariant* v) { const gchar* f = nullptr; if (g_variant_is_of_type(v, G_VARIANT_TYPE("(sa{sv}as)"))) { g_variant_get_child(v, 0, "&s", &f); if (f && strstr(f, "Power")) { static guint t = 0; if (!t) t = g_timeout_add(200, [](gpointer) -> gboolean { t = 0; PowerNow(); return G_SOURCE_REMOVE; }, nullptr); } } });
  Listen(user, nullptr, "org.freedesktop.portal.Settings", "SettingChanged", [](GVariant*) { static guint t = 0; if (!t) t = g_timeout_add(150, [](gpointer) -> gboolean { t = 0; core->Looks(); return G_SOURCE_REMOVE; }, nullptr); });
  if (int door = bd::Listen(dir + "/line"); door >= 0) g_unix_fd_add(door, G_IO_IN, [](gint at, GIOCondition, gpointer) -> gboolean { std::string t; int s = bd::Greet(at, t); if (s >= 0) Order(s, t); return G_SOURCE_CONTINUE; }, nullptr);
  core->Begin(); PowerNow(); tray.Make(); AskKwin(); if (os.Starts()) os.Start(true);          // it may have been moved since
  // what nobody reports: a layer-shell desktop stops asking for pictures when the wallpaper can't be seen, and X11 screens go dark without a word
  g_timeout_add(500, [](gpointer) -> gboolean { bool now = false; if (layered) for (auto& k : desks) now |= k->Lost(); if (now) core->Look(); return G_SOURCE_CONTINUE; }, nullptr);
  if (x11) g_timeout_add_seconds(10, [](gpointer) -> gboolean { static bool was = false; int a, b; CARD16 level = 0; BOOL on = False; bool dark = DPMSQueryExtension(dpy, &a, &b) && DPMSInfo(dpy, &level, &on) && on && level != DPMSModeOn; if (dark != was) core->Hidden("dark", was = dark); return G_SOURCE_CONTINUE; }, nullptr);
  for (int s : {SIGINT, SIGTERM, SIGHUP}) g_unix_signal_add(s, [](gpointer) -> gboolean { gtk_main_quit(); return G_SOURCE_CONTINUE; }, nullptr); if (o != "start") Soon([o] { core->Order(o.empty() ? "open" : o); });
  gtk_main(); LeaveKwin(); core->Save(); core->Log("ended"); unlink((dir + "/line").c_str()); if (toWindow >= 0) close(toWindow); desks.clear(); return 0;
}
