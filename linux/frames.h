// What the two programs say to each other, through a pipe each way: four bytes of length, then the text.
#pragma once
#include <poll.h>
#include <unistd.h>
#include <cstdint>
#include <cstring>
#include <string>

namespace frames {
constexpr uint32_t kMost = 64u << 20;
inline bool Write(int fd, const std::string& s) {
  uint32_t n = (uint32_t)s.size(); if (s.size() > kMost) return false; std::string all((const char*)&n, 4); all += s;
  for (size_t at = 0; at < all.size();) { ssize_t k = write(fd, all.data() + at, all.size() - at); if (k < 0 && errno == EINTR) continue; if (k <= 0) return false; at += (size_t)k; } return true;
}
struct Reader {
  int fd; std::string got;
  bool Some() { char b[65536]; ssize_t k = read(fd, b, sizeof b); if (k > 0) got.append(b, (size_t)k); return k > 0 || (k < 0 && (errno == EINTR || errno == EAGAIN)); }          // false: the other side is gone
  bool Next(std::string& s) { uint32_t n; if (got.size() < 4) return false; memcpy(&n, got.data(), 4); if (n > kMost) { got.clear(); return false; } if (got.size() < 4 + (size_t)n) return false; s = got.substr(4, n); got.erase(0, 4 + (size_t)n); return true; }
};
}  // namespace frames
