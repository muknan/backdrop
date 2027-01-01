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
  PE_AT,          // answer to "where"; value: position in ms
  PE_SHOT,        // its picture is written, and it plays on
};
enum PlayerExit : int { PX_OK = 0, PX_BAD_FILE = 3, PX_NO_WINDOW = 4, PX_DEVICE_LOST = 5, PX_USAGE = 2, PX_ENOUGH = 6, PX_ENGINE_OPEN = 7, PX_NO_ENGINE = 8 };        // PX_ENOUGH: this video needs no lighter copy, or nothing moves in what was to be recorded
// What the copier tells whoever started it.
constexpr UINT WM_BD_COPY = WM_APP + 11;   // number of the job, percent done (or kSeen)
constexpr LPARAM kSeen = 1000;             // a recording's first picture is there, full size
constexpr UINT WM_BD_STILL = WM_APP + 12;  // number of the picture, whether it worked
// Between the controller and the window.
constexpr UINT WM_BD_CHANGED = WM_APP + 13;  // controller to window: something is different, ask "tell"
constexpr UINT WM_BD_SHOW = WM_APP + 14;     // controller to window: come to the front

inline std::string Narrow(std::wstring_view w) {
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr); return s;
}
inline std::wstring Widen(std::string_view a) {
  int n = MultiByteToWideChar(CP_UTF8, 0, a.data(), (int)a.size(), nullptr, 0);
  std::wstring s(n, 0); MultiByteToWideChar(CP_UTF8, 0, a.data(), (int)a.size(), s.data(), n); return s;
}

inline bool IsPicture(const std::wstring& f) {
  size_t d = f.rfind(L'.'); if (d == std::wstring::npos) return false;
  for (auto* k : {L".jpg", L".jpeg", L".png", L".bmp", L".webp", L".jxr", L".tif", L".tiff"}) if (!_wcsicmp(f.c_str() + d, k)) return true;
  return false;
}
// Drawn live by Wallpaper Engine (a scene or a web page): it is recorded once, and the recording is what plays.
inline bool IsLive(const std::wstring& f) { constexpr std::wstring_view n = L"\\project.json"; return f.size() > n.size() && !_wcsicmp(f.c_str() + f.size() - n.size(), n.data()); }
// A short name for a file, the same in every part of the app: lighter copies and library pictures are kept under it.
inline std::wstring Hash(std::wstring_view s) { unsigned long long h = 14695981039346656037ull; for (wchar_t c : s) { h ^= (unsigned long long)towlower(c); h *= 1099511628211ull; } wchar_t b[20]; swprintf_s(b, L"%016llx", h); return b; }
// Changes when the file itself does. Empty: there is no such file.
inline std::wstring Stamp(const std::wstring& f) {
  WIN32_FILE_ATTRIBUTE_DATA d; if (!GetFileAttributesEx(f.c_str(), GetFileExInfoStandard, &d) || (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return L"";
  wchar_t b[64]; swprintf_s(b, L"%lx.%lx.%lx.%lx", d.nFileSizeHigh, d.nFileSizeLow, d.ftLastWriteTime.dwHighDateTime, d.ftLastWriteTime.dwLowDateTime); return Hash(b).substr(0, 8);
}
// Takes the links out of the folder Wallpaper Engine is run from. Only the links: what they lead to is never touched.
inline void Unlink(const std::wstring& room) {
  WIN32_FIND_DATA d; HANDLE h = FindFirstFile((room + L"\\*").c_str(), &d); if (h == INVALID_HANDLE_VALUE) return;
  do if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) RemoveDirectory((room + L"\\" + d.cFileName).c_str()); while (FindNextFile(h, &d)); FindClose(h);
}
inline std::wstring Env(const wchar_t* n, const wchar_t* d) { wchar_t b[2048]; DWORD k = GetEnvironmentVariable(n, b, 2048); return k && k < 2048 ? b : d; }
// One of our own programs: they are all in the same folder.
inline std::wstring Ours(const wchar_t* name) { wchar_t exe[MAX_PATH * 2]; GetModuleFileName(nullptr, exe, _countof(exe)); std::wstring f = exe; return f.substr(0, f.rfind(L'\\') + 1) + name; }
// A text as JSON writes it.
inline std::string Quoted(std::string_view s) {
  std::string o = "\""; for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if ((unsigned char)c < 32) { char b[8]; sprintf_s(b, "\\u%04x", (unsigned char)c); o += b; } else o += c; } return o + "\"";
}
inline std::string Quoted(std::wstring_view s) { return Quoted(Narrow(s)); }

// Starts one of our own programs as part of a group (a job) from its very first moment, so nothing can be left behind if this one ends. It gets
// the one handle `in` to read from and no other. Without a job it goes on by itself.
inline HANDLE Spawn(const std::wstring& exe, std::wstring args, HANDLE job, HANDLE in = nullptr, DWORD flags = 0) {
  if (!job) { STARTUPINFO s{sizeof s}; s.dwFlags = STARTF_FORCEOFFFEEDBACK; PROCESS_INFORMATION p{}; if (!CreateProcess(exe.c_str(), args.data(), nullptr, nullptr, FALSE, flags, nullptr, nullptr, &s, &p)) return nullptr; CloseHandle(p.hThread); return p.hProcess; }
  SIZE_T n = 0; DWORD count = in ? 2 : 1; InitializeProcThreadAttributeList(nullptr, count, 0, &n); std::vector<BYTE> mem(n); auto list = (LPPROC_THREAD_ATTRIBUTE_LIST)mem.data(); if (!InitializeProcThreadAttributeList(list, count, 0, &n)) return nullptr;
  UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &job, sizeof job, nullptr, nullptr); if (in) UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &in, sizeof in, nullptr, nullptr);
  STARTUPINFOEX si{}; si.StartupInfo.cb = sizeof si; si.StartupInfo.dwFlags = STARTF_FORCEOFFFEEDBACK | (in ? STARTF_USESTDHANDLES : 0); si.StartupInfo.hStdInput = in; si.lpAttributeList = list; PROCESS_INFORMATION pi{};
  BOOL ok = CreateProcess(exe.c_str(), args.data(), nullptr, nullptr, in != nullptr, EXTENDED_STARTUPINFO_PRESENT | flags, nullptr, nullptr, &si.StartupInfo, &pi); DWORD err = GetLastError(); DeleteProcThreadAttributeList(list); if (!ok) { SetLastError(err); return nullptr; }
  CloseHandle(pi.hThread); return pi.hProcess;
}

// Low priority and efficient cores: a wallpaper never competes with the programs in use.
inline void BeGentle(bool last = true) {                                           // last: also behind everything else that wants the processor
  if (last) SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
  PROCESS_POWER_THROTTLING_STATE t{PROCESS_POWER_THROTTLING_CURRENT_VERSION, PROCESS_POWER_THROTTLING_EXECUTION_SPEED, PROCESS_POWER_THROTTLING_EXECUTION_SPEED};
  SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &t, sizeof t);
}
