// The window on Linux: the library and the settings, the same pages as on Windows, in the system's WebKitGTK. Started by Backdrop (main.cpp)
// with the folder of the pages, what this desktop can do, and a folder for the web engine's own files. What the page says goes
// on to Backdrop through the output, what Backdrop says comes in through the input; when either ends, so does this program.
#include <glib-unix.h>
#include <gtk/gtk.h>
#include <jsc/jsc.h>
#include <signal.h>
#include <webkit2/webkit2.h>
#include <cerrno>
#include <cstdlib>
#include <string>
#include "frames.h"

static GtkWidget* win; static WebKitWebView* web; static GdkEventButton pressed; static std::string dropped;
static void Tell(const std::string& s) { if (!frames::Write(1, s)) gtk_main_quit(); }
static void Run(const std::string& js) { webkit_web_view_evaluate_javascript(web, js.c_str(), (gssize)js.size(), nullptr, nullptr, nullptr, nullptr, nullptr); }
static std::string Files(GSList* l) { std::string o; for (GSList* i = l; i; i = i->next) { if (!o.empty()) o += '\n'; o += (const char*)i->data; } g_slist_free_full(l, g_free); return o; }

static void Add() {
  // a file chooser takes files or folders, not both: folders can be dropped on the window
  GtkFileChooserNative* c = gtk_file_chooser_native_new("Add videos and pictures", GTK_WINDOW(win), GTK_FILE_CHOOSER_ACTION_OPEN, "Add", nullptr); gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(c), TRUE); GtkFileFilter* f = gtk_file_filter_new(); gtk_file_filter_set_name(f, "Videos and pictures"); gtk_file_filter_add_mime_type(f, "video/*"); gtk_file_filter_add_mime_type(f, "image/*"); gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(c), f);
  if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(c)) == GTK_RESPONSE_ACCEPT) if (std::string s = Files(gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(c))); !s.empty()) Tell("!picked\n" + s); g_object_unref(c);
}
static void Report() {
  GtkFileChooserNative* c = gtk_file_chooser_native_new("Save the problem report", GTK_WINDOW(win), GTK_FILE_CHOOSER_ACTION_SAVE, "Save", nullptr); gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(c), TRUE); gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(c), "Backdrop report.txt");
  if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(c)) == GTK_RESPONSE_ACCEPT) if (gchar* f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(c))) { Tell(std::string("!report\n") + f); g_free(f); } g_object_unref(c);
}
static void Theme(const std::string& t) { if (t != "windows") g_object_set(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", t == "dark", nullptr); }
static void Said(WebKitUserContentManager*, WebKitJavascriptResult* r, gpointer) {
  JSCValue* v = webkit_javascript_result_get_js_value(r); if (!jsc_value_is_string(v)) return; gchar* c = jsc_value_to_string(v); std::string s = c; g_free(c); size_t a = s.find('\n'), b = a == std::string::npos ? a : s.find('\n', a + 1); if (a == std::string::npos) return; std::string w = s.substr(a + 1, b == std::string::npos ? b : b - a - 1), rest = b == std::string::npos ? "" : s.substr(b + 1); GtkWindow* g = GTK_WINDOW(win);
  if (w == "min") gtk_window_iconify(g);
  else if (w == "max") { if (gtk_window_is_maximized(g)) gtk_window_unmaximize(g); else gtk_window_maximize(g); }
  else if (w == "close") gtk_window_close(g);
  else if (w == "drag") { if (pressed.time) gtk_window_begin_move_drag(g, (gint)pressed.button, (gint)pressed.x_root, (gint)pressed.y_root, pressed.time); }
  else if (w == "add") Add();
  else if (w == "report") Report();
  else if (w == "theme") Theme(rest);
  else if (w == "drop") { if (!dropped.empty()) Tell("!picked\n" + dropped); dropped.clear(); }
  else if (w != "maxrect") Tell(s);
}
static void Hear(const std::string& s) {                              // from Backdrop: an answer for the page, or an order for this window
  if (s[0] != '!') return Run("window.__bd && __bd(" + s + ")"); if (s == "!show") return gtk_window_present_with_time(GTK_WINDOW(win), GDK_CURRENT_TIME);
  if (s.starts_with("!js ")) return webkit_web_view_evaluate_javascript(web, s.c_str() + 4, -1, nullptr, nullptr, nullptr, [](GObject* o, GAsyncResult* r, gpointer) { GError* e = nullptr; JSCValue* v = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(o), r, &e); gchar* t = v ? jsc_value_to_string(v) : nullptr; Tell(std::string("!js\n") + (t ? t : e ? std::string("error: ") + e->message : "null")); g_free(t); g_clear_error(&e); if (v) g_object_unref(v); }, nullptr);
}

int main(int n, char** a) {
  if (n < 4) return 2; signal(SIGPIPE, SIG_IGN); g_set_prgname("backdrop"); g_set_application_name("Backdrop"); if (!access("/proc/driver/nvidia/version", F_OK)) setenv("WEBKIT_DISABLE_DMABUF_RENDERER", "1", 0);          // its own fast path often shows nothing at all with NVIDIA's driver
  gtk_init(&n, &a); win = gtk_window_new(GTK_WINDOW_TOPLEVEL); GtkWindow* g = GTK_WINDOW(win); gtk_window_set_title(g, "Backdrop"); gtk_window_set_icon_name(g, "backdrop"); gtk_window_set_default_size(g, 1180, 760); gtk_widget_set_size_request(win, 480, 420); GtkWidget* none = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0); gtk_window_set_titlebar(g, none); gtk_widget_show(none); gtk_widget_set_no_show_all(none, TRUE); gtk_widget_hide(none);          // the page has its own bar; the desktop still gives the window its shadow and its edges
  GtkCssProvider* css = gtk_css_provider_new(); gtk_css_provider_load_from_data(css, "window.backdrop { background: #202020; } window.backdrop decoration { border-radius: 8px; }", -1, nullptr); gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION); gtk_style_context_add_class(gtk_widget_get_style_context(win), "backdrop");
  std::string data = a[3]; WebKitWebsiteDataManager* dm = webkit_website_data_manager_new("base-data-directory", data.c_str(), "base-cache-directory", (data + "/cache").c_str(), nullptr); WebKitWebContext* cx = webkit_web_context_new_with_website_data_manager(dm); webkit_web_context_set_cache_model(cx, WEBKIT_CACHE_MODEL_DOCUMENT_VIEWER);
  WebKitUserContentManager* m = webkit_user_content_manager_new(); webkit_user_content_manager_register_script_message_handler(m, "bd"); g_signal_connect(m, "script-message-received::bd", G_CALLBACK(Said), nullptr); WebKitUserScript* us = webkit_user_script_new(a[2], WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr); webkit_user_content_manager_add_script(m, us);
  web = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "web-context", cx, "user-content-manager", m, nullptr)); WebKitSettings* s = webkit_web_view_get_settings(web); g_object_set(s, "allow-file-access-from-file-urls", TRUE, "enable-developer-extras", FALSE, "enable-back-forward-navigation-gestures", FALSE, "media-playback-requires-user-gesture", FALSE, "enable-write-console-messages-to-stdout", FALSE, "enable-smooth-scrolling", TRUE, nullptr);
  GdkRGBA dark{.125, .125, .125, 1}; webkit_web_view_set_background_color(web, &dark); gtk_container_add(GTK_CONTAINER(win), GTK_WIDGET(web));
  g_signal_connect(web, "button-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventButton* e) -> gboolean { if (e->type == GDK_BUTTON_PRESS) pressed = *e; return FALSE; }), nullptr);
  g_signal_connect(web, "drag-data-received", G_CALLBACK(+[](GtkWidget*, GdkDragContext*, gint, gint, GtkSelectionData* d, guint, guint, gpointer) { if (gchar** u = gtk_selection_data_get_uris(d)) { dropped.clear(); for (int i = 0; u[i]; i++) if (gchar* f = g_filename_from_uri(u[i], nullptr, nullptr)) { if (!dropped.empty()) dropped += '\n'; dropped += f; g_free(f); } g_strfreev(u); } }), nullptr);
  g_signal_connect(web, "context-menu", G_CALLBACK(+[](WebKitWebView*) -> gboolean { return FALSE; }), nullptr);
  g_signal_connect(web, "decide-policy", G_CALLBACK(+[](WebKitWebView*, WebKitPolicyDecision* d, WebKitPolicyDecisionType t) -> gboolean { if (t != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION && t != WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) return FALSE; const gchar* u = webkit_uri_request_get_uri(webkit_navigation_action_get_request(webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(d)))); if (t == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION && g_str_has_prefix(u, "file://")) return FALSE; webkit_policy_decision_ignore(d); return TRUE; }), nullptr);          // the page never leaves itself
  g_signal_connect(web, "web-process-terminated", G_CALLBACK(+[](WebKitWebView* w) { webkit_web_view_reload(w); }), nullptr);
  g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), nullptr); g_signal_connect(win, "focus-in-event", G_CALLBACK(+[](GtkWidget*) -> gboolean { Tell("!focus"); return FALSE; }), nullptr);
  g_signal_connect(win, "window-state-event", G_CALLBACK(+[](GtkWidget*, GdkEventWindowState* e) -> gboolean { if (e->changed_mask & GDK_WINDOW_STATE_MAXIMIZED) Run(std::string("window.__bd && __bd({t:'max',on:") + (e->new_window_state & GDK_WINDOW_STATE_MAXIMIZED ? "true" : "false") + "})"); return FALSE; }), nullptr);
  auto* in = new frames::Reader{0, {}}; g_unix_fd_add(0, (GIOCondition)(G_IO_IN | G_IO_HUP | G_IO_ERR), [](gint, GIOCondition, gpointer p) -> gboolean { auto* r = (frames::Reader*)p; bool more = r->Some(); std::string t; while (r->Next(t)) if (!t.empty()) Hear(t); if (more) return G_SOURCE_CONTINUE; gtk_main_quit(); return G_SOURCE_REMOVE; }, in);
  gchar* u = g_filename_to_uri((std::string(a[1]) + "/index.html").c_str(), nullptr, nullptr); webkit_web_view_load_uri(web, u); g_free(u); gtk_widget_show_all(win); gtk_window_present(g); gtk_main(); return 0;
}
