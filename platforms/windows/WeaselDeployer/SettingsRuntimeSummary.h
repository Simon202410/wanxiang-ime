#pragma once

#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <string>

namespace settings_summary {

struct InputSummary {
  std::wstring label;
  std::string key;
};

// The runtime page owns the cache. 'original' is the acknowledged value;
// 'selected' may still be an unsaved or rejected draft.
template <typename RuntimePage>
InputSummary InputType(const RuntimePage& runtime) {
  if (!runtime.loaded) return {};
  for (const auto& group : runtime.groups) {
    if (group.id != "input_types") continue;
    InputSummary result;
    std::size_t count = 0;
    for (const auto& value : group.values) {
      if (!value.original) continue;
      if (count++ == 0) {
        result.label = value.label;
        result.key = value.value;
      }
    }
    if (count > 1 && !result.label.empty())
      result.label += L" +" + std::to_wstring(count - 1);
    return result;
  }
  return {};
}

struct Tone {
  COLORREF background, foreground;
};

// A stable, subdued palette for input types, not schema order or labels.
// In high contrast use system colors. Unknown IDs share the same palette.
inline Tone Colors(const std::string& key, bool dark, bool high_contrast) {
  if (high_contrast)
    return {GetSysColor(COLOR_WINDOW), GetSysColor(COLOR_WINDOWTEXT)};
  constexpr Tone light[] = {
      {RGB(222, 237, 230), RGB(47, 91, 67)},
      {RGB(223, 235, 248), RGB(45, 82, 123)},
      {RGB(237, 226, 245), RGB(88, 59, 117)},
      {RGB(249, 235, 214), RGB(117, 76, 38)},
      {RGB(246, 226, 233), RGB(119, 58, 82)}};
  constexpr Tone night[] = {
      {RGB(47, 75, 58), RGB(187, 226, 201)},
      {RGB(44, 65, 91), RGB(187, 212, 246)},
      {RGB(67, 53, 85), RGB(221, 199, 242)},
      {RGB(81, 61, 39), RGB(246, 216, 176)},
      {RGB(83, 49, 66), RGB(244, 200, 219)}};
  unsigned index = 0;
  if (key == "pinyin") index = 0;
  else if (key == "zrm") index = 1;
  else if (key == "flypy") index = 2;
  else if (key == "t9") index = 3;
  else {
    std::uint32_t hash = 2166136261u;
    for (unsigned char c : key) hash = (hash ^ c) * 16777619u;
    index = hash % 5u;
  }
  return dark ? night[index] : light[index];
}

}  // namespace settings_summary
