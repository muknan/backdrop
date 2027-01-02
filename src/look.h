// Colour steps, written the way the interface writes them: "saturate(1.45) contrast(1.08)", "warm". Shared by what plays a wallpaper and what shows a small picture of it.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>
struct Step { float m[12]; };
inline std::vector<Step> ParseLook(const std::string& s) {
  std::vector<Step> out; size_t i = 0;
  while (i < s.size() && out.size() < 8) {
    while (i < s.size() && s[i] == ' ') i++;
    size_t a = i; while (i < s.size() && s[i] != '(' && s[i] != ' ') i++;
    std::string n = s.substr(a, i - a); float v = 1;
    if (i < s.size() && s[i] == '(') { v = (float)atof(s.c_str() + i + 1); i = s.find(')', i); if (i == std::string::npos) break; i++; }
    if (n.empty()) break;
    auto add = [&](std::initializer_list<float> m) { Step t{}; std::copy(m.begin(), m.end(), t.m); out.push_back(t); };
    if (n == "brightness") add({v, 0, 0, 0, 0, v, 0, 0, 0, 0, v, 0});
    else if (n == "contrast") { float o = (1 - v) / 2; add({v, 0, 0, o, 0, v, 0, o, 0, 0, v, o}); }
    else if (n == "saturate" || n == "grayscale") {
      float q = n == "saturate" ? v : 1 - std::min(v, 1.f), r = .2126f, g = .7152f, b = .0722f;
      add({r + (1 - r) * q, g - g * q, b - b * q, 0, r - r * q, g + (1 - g) * q, b - b * q, 0, r - r * q, g - g * q, b + (1 - b) * q, 0});
    } else if (n == "sepia") {
      float q = 1 - std::min(v, 1.f);
      add({.393f + .607f * q, .769f - .769f * q, .189f - .189f * q, 0, .349f - .349f * q, .686f + .314f * q, .168f - .168f * q, 0, .272f - .272f * q, .534f - .534f * q, .131f + .869f * q, 0});
    } else if (n == "hue-rotate") {
      float c = cosf(v * 3.14159265f / 180), k = sinf(v * 3.14159265f / 180);
      add({.213f + c * .787f - k * .213f, .715f - c * .715f - k * .715f, .072f - c * .072f + k * .928f, 0,
           .213f - c * .213f + k * .143f, .715f + c * .285f + k * .140f, .072f - c * .072f - k * .283f, 0,
           .213f - c * .213f - k * .787f, .715f - c * .715f + k * .715f, .072f + c * .928f + k * .072f, 0});
    } else if (n == "warm") add({1.1f, .05f, 0, .02f, 0, 1, 0, .005f, 0, 0, .78f, 0});
    else if (n == "cool") add({.84f, 0, 0, 0, 0, .97f, .03f, 0, 0, .06f, 1.1f, .03f});
    else if (n == "night") add({.5f, .05f, 0, 0, 0, .55f, .05f, .005f, 0, .08f, .78f, .03f});
    else for (auto& [name, steps] : {std::pair{"vivid", "saturate(1.45) contrast(1.08)"}, {"soft", "contrast(.86) brightness(1.07) saturate(.9)"}, {"faded", "sepia(.4) contrast(.88) brightness(1.06)"}, {"mono", "grayscale(1)"}})
      if (n == name) for (auto& t : ParseLook(steps)) out.push_back(t);
  }
  if (out.size() > 8) out.resize(8);
  return out;
}
