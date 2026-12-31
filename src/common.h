// Shared by the controller and the player.
#pragma once
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <string>
#include <string_view>
#include <vector>
#include <cmath>
#include <algorithm>

// What a player tells the controller: PostMessage(controller, WM_BD_PLAYER, MAKEWPARAM(event, player id), value).
constexpr UINT WM_BD_PLAYER = WM_APP + 10;
enum PlayerEvent : WORD {
  PE_WINDOW = 1,  // value: its window
  PE_SHOWN,       // first picture is on screen; value: how long the entrance takes, in ms
  PE_STILL,       // the still picture is written; value: position in ms
  PE_FAILED,      // this file can't be played; value: HRESULT
};
enum PlayerExit : int { PX_OK = 0, PX_BAD_FILE = 3, PX_NO_WINDOW = 4, PX_DEVICE_LOST = 5, PX_USAGE = 2 };

inline std::string Narrow(std::wstring_view w) {
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr); return s;
}
inline std::wstring Widen(std::string_view a) {
  int n = MultiByteToWideChar(CP_UTF8, 0, a.data(), (int)a.size(), nullptr, 0);
  std::wstring s(n, 0); MultiByteToWideChar(CP_UTF8, 0, a.data(), (int)a.size(), s.data(), n); return s;
}

// Low priority and efficient cores: a wallpaper never competes with the programs in use.
inline void BeGentle() {
  SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
  PROCESS_POWER_THROTTLING_STATE t{PROCESS_POWER_THROTTLING_CURRENT_VERSION, PROCESS_POWER_THROTTLING_EXECUTION_SPEED, PROCESS_POWER_THROTTLING_EXECUTION_SPEED};
  SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &t, sizeof t);
}
