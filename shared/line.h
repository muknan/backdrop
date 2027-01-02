// One Backdrop at a time: a second start, or an order from a script, is handed to the one that runs already, through a socket in Backdrop's own folder.
#pragma once
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>

namespace bd {
inline bool Address(const std::string& file, sockaddr_un& a) { a = {}; a.sun_family = AF_UNIX; if (file.size() >= sizeof a.sun_path) return false; memcpy(a.sun_path, file.c_str(), file.size() + 1); return true; }
inline std::string Hear(int s) { std::string t; char b[4096]; for (ssize_t n; (n = read(s, b, sizeof b)) > 0 && t.size() < 1 << 20;) t.append(b, (size_t)n); return t; }
inline void Tell(int s, const std::string& t) {
#ifdef MSG_NOSIGNAL
  const int how = MSG_NOSIGNAL;
#else
  const int how = 0; int on = 1; setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
  for (size_t at = 0; at < t.size();) { ssize_t n = send(s, t.data() + at, t.size() - at, how); if (n <= 0) break; at += (size_t)n; }
}
inline void Patience(int s, int seconds) { timeval t{seconds, 0}; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t); setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t); }

// Hands it to the one that runs. False: nobody is there.
inline bool Hand(const std::string& file, const std::string& order, std::string& answer) {
  sockaddr_un a; if (!Address(file, a)) return false; int s = socket(AF_UNIX, SOCK_STREAM, 0); if (s < 0) return false;
  if (connect(s, (sockaddr*)&a, sizeof a)) { close(s); return false; }
  Patience(s, 20); Tell(s, order); shutdown(s, SHUT_WR); answer = Hear(s); close(s); return true;
}
// Waits for others. -1: it couldn't.
inline int Listen(const std::string& file) {
  sockaddr_un a; if (!Address(file, a)) return -1; int s = socket(AF_UNIX, SOCK_STREAM, 0); if (s < 0) return -1;
  unlink(file.c_str()); fcntl(s, F_SETFD, FD_CLOEXEC); if (bind(s, (sockaddr*)&a, sizeof a) || listen(s, 8)) { close(s); return -1; } chmod(file.c_str(), 0600); return s;
}
// One of them came: what it says. Answer with Tell and close.
inline int Greet(int at, std::string& order) { int s = accept(at, nullptr, nullptr); if (s < 0) return -1; fcntl(s, F_SETFD, FD_CLOEXEC); Patience(s, 2); order = Hear(s); return s; }

// "backdrop play film.mp4" typed in some folder: the one that runs is in another
inline std::string Typed(int n, char** a) {
  std::string o; for (int i = 1; i < n; i++) o += (i > 1 ? " " : "") + std::string(a[i]);
  if (n > 2 && !strcmp(a[1], "play") && a[2][0] != '/') { char here[4096]; if (getcwd(here, sizeof here)) o = "play " + std::string(here) + "/" + o.substr(5); }
  return o;
}
constexpr const char* kHelp =
  "Backdrop plays a video or picture as your desktop background.\n\n"
  "  backdrop                       open the window\n"
  "  backdrop start                 start without the window, as at sign-in\n"
  "  backdrop play <file>           a video or picture\n"
  "  backdrop playlist <name>\n"
  "  backdrop next | prev | pause | resume | toggle | off | on | exit\n"
  "  backdrop set <what> <value>    fit fill|all|stretch, zoom, x, y, flip, look, speed, vol, sound, volume\n"
  "  backdrop state | report\n";
}  // namespace bd
