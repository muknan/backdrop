// Subscribing to a Workshop wallpaper and removing one, through the Steam program that runs on this PC and his own sign-in there. Steam's small
// library for that (made and signed by Valve) comes with Wallpaper Engine; nothing of it is kept here. Steam counts Wallpaper Engine as running
// for as long as the library is in use, so this happens in a process of its own that ends as soon as the work is done:
//   "Backdrop Window.exe" steam <window to tell> +<id to subscribe to> -<id to remove> ...
#pragma once
#include "common.h"
#include <shellapi.h>

constexpr UINT WM_BD_STEAM = WM_APP + 15;                                            // what, number ; id
enum SteamStep : WORD { SS_STARTING = 1, SS_LOADING = 2, SS_ENDED = 9 };             // Steam is being started; number: percent downloaded; the process has ended
enum SteamExit : int { SX_OK = 0, SX_NO_LIBRARY = 10, SX_NO_STEAM = 11, SX_REFUSED = 12, SX_NO_ANSWER = 13 };

struct SteamLib {
  HMODULE dll = nullptr; int pipe = 0; void* ugc = nullptr;
  struct Note { int user, id; BYTE* data; int size; };                               // CallbackMsg_t
  struct Done { unsigned long long call; int id; unsigned size; };                   // SteamAPICallCompleted_t
  template <class F> F Get(const char* name) { return (F)GetProcAddress(dll, name); }
  bool Load(const std::wstring& engine) {
    SetEnvironmentVariable(L"SteamAppId", L"431960"); SetEnvironmentVariable(L"SteamGameId", L"431960");
    dll = LoadLibraryEx((engine + L"\\bin\\steam_api64.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH); if (!dll) return false;
    for (auto* n : {"SteamAPI_IsSteamRunning", "SteamAPI_InitFlat", "SteamAPI_Shutdown", "SteamAPI_GetHSteamPipe", "SteamAPI_ManualDispatch_Init", "SteamAPI_ManualDispatch_RunFrame", "SteamAPI_ManualDispatch_GetNextCallback", "SteamAPI_ManualDispatch_FreeLastCallback",
                    "SteamAPI_ManualDispatch_GetAPICallResult", "SteamAPI_ISteamUGC_SubscribeItem", "SteamAPI_ISteamUGC_UnsubscribeItem", "SteamAPI_ISteamUGC_DownloadItem", "SteamAPI_ISteamUGC_GetItemState", "SteamAPI_ISteamUGC_GetItemDownloadInfo"}) if (!GetProcAddress(dll, n)) return false;
    return true;
  }
  bool Running() { return Get<bool (*)()>("SteamAPI_IsSteamRunning")(); }
  bool Init() {
    char why[1024]{}; if (Get<int (*)(char*)>("SteamAPI_InitFlat")(why)) return false; Get<void (*)()>("SteamAPI_ManualDispatch_Init")(); pipe = Get<int (*)()>("SteamAPI_GetHSteamPipe")();
    for (int v = 15; v < 60 && !ugc; v++) { char n[40]; sprintf_s(n, "SteamAPI_SteamUGC_v%03d", v); if (auto f = Get<void* (*)()>(n)) ugc = f(); } return ugc != nullptr;          // its name carries the library's own version
  }
  // Lets Steam's answers in. call: the one being waited for; true once it is here, result: what Steam said (1 = fine)
  bool Pump(unsigned long long call, int& result) {
    bool got = false; Get<void (*)(int)>("SteamAPI_ManualDispatch_RunFrame")(pipe); Note n{};
    while (Get<bool (*)(int, Note*)>("SteamAPI_ManualDispatch_GetNextCallback")(pipe, &n)) {
      if (n.id == 703 && n.size >= (int)sizeof(Done)) { Done d; memcpy(&d, n.data, sizeof d); if (d.call == call) { std::vector<BYTE> b(std::max(8u, d.size)); bool bad = false; got = true; result = Get<bool (*)(int, unsigned long long, void*, int, int, bool*)>("SteamAPI_ManualDispatch_GetAPICallResult")(pipe, d.call, b.data(), (int)d.size, d.id, &bad) && !bad ? *(int*)b.data() : 0; } }
      Get<void (*)(int)>("SteamAPI_ManualDispatch_FreeLastCallback")(pipe);
    }
    return got;
  }
  int Ask(const char* what, unsigned long long id) { unsigned long long call = Get<unsigned long long (*)(void*, unsigned long long)>(what)(ugc, id); if (!call) return 0; int r = -1; for (int i = 0; i < 300; i++) { if (Pump(call, r)) return r; Sleep(100); } return -1; }
};

inline int SteamWork(const std::wstring& engine, const std::wstring& steam, const std::vector<std::wstring>& todo) {
  HWND to = (HWND)(ULONG_PTR)_wcstoui64(todo.empty() ? L"" : todo[0].c_str(), nullptr, 10); SteamLib s; int out = SX_OK; if (engine.empty() || !s.Load(engine)) return SX_NO_LIBRARY;
  auto tell = [&](WORD step, WORD n, unsigned long long id) { PostMessage(to, WM_BD_STEAM, MAKEWPARAM(step, n), (LPARAM)id); }; auto idOf = [](const std::wstring& t) { return _wcstoui64(t.c_str() + 1, nullptr, 10); };
  if (!s.Running()) {                                                                // in the tray, without its window
    for (size_t i = 1; i < todo.size(); i++) tell(SS_STARTING, 0, idOf(todo[i])); std::wstring exe = steam + L"\\steam.exe"; if (GetFileAttributes(exe.c_str()) == INVALID_FILE_ATTRIBUTES || (INT_PTR)ShellExecute(nullptr, L"open", exe.c_str(), L"-silent", steam.c_str(), SW_SHOWNOACTIVATE) <= 32) return SX_NO_STEAM;
  }
  bool up = false; for (int i = 0; i < 240 && !(up = s.Running() && s.Init()); i++) Sleep(500); if (!up) return SX_NO_STEAM;
  auto state = s.Get<unsigned (*)(void*, unsigned long long)>("SteamAPI_ISteamUGC_GetItemState"); auto info = s.Get<bool (*)(void*, unsigned long long, unsigned long long*, unsigned long long*)>("SteamAPI_ISteamUGC_GetItemDownloadInfo");
  for (size_t i = 1; i < todo.size(); i++) {
    bool add = todo[i][0] == L'+'; unsigned long long id = idOf(todo[i]); int r = s.Ask(add ? "SteamAPI_ISteamUGC_SubscribeItem" : "SteamAPI_ISteamUGC_UnsubscribeItem", id); if (r != 1) { out = r < 0 || r == 3 ? SX_NO_ANSWER : SX_REFUSED; continue; } if (!add) continue;
    s.Get<bool (*)(void*, unsigned long long, bool)>("SteamAPI_ISteamUGC_DownloadItem")(s.ugc, id, true); int last = -1, none = 0; ULONGLONG moved = GetTickCount64();          // stays to say how far it is; should it stop, Steam carries on by itself
    while (IsWindow(to) && GetTickCount64() - moved < 600000) {
      s.Pump(0, r); unsigned st = state(s.ugc, id); if ((st & 4) && !(st & (8 | 16 | 32))) break; if (!(st & 1) && ++none > 20) break; unsigned long long have = 0, all = 0; info(s.ugc, id, &have, &all);
      int pct = all ? (int)std::min<unsigned long long>(99, have * 100 / all) : 0; if (pct != last) { last = pct; moved = GetTickCount64(); tell(SS_LOADING, (WORD)pct, id); } Sleep(300);
    }
  }
  s.Get<void (*)()>("SteamAPI_Shutdown")(); return out;
}
