#pragma once

#include <algorithm>
#include <cstddef>
#include <string>

namespace esphome::filmix::layout {

struct Rect {
  int x, y, w, h;

  bool contains(int px, int py) const {
    return px >= x && py >= y && px < x + w && py < y + h;
  }

  // Divide by edges so the remainder is distributed and the last edge stays exact.
  Rect column(int index, int count, int gap) const {
    const int left = (w + gap) * index / count;
    const int right = (w + gap) * (index + 1) / count - gap;
    return {x + left, y, right - left, h};
  }
  Rect row(int index, int count, int gap) const {
    const int top = (h + gap) * index / count;
    const int bottom = (h + gap) * (index + 1) / count - gap;
    return {x, y + top, w, bottom - top};
  }
};

inline size_t characters(const std::string &text) {
  size_t count = 0;
  for (unsigned char c : text) if ((c & 0xC0) != 0x80) ++count;
  return count;
}

inline void erase_last(std::string &text) {
  if (text.empty()) return;
  size_t pos = text.size() - 1;
  while (pos && (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80) --pos;
  text.erase(pos);
}

inline std::string trimmed(const std::string &text) {
  const size_t start = text.find_first_not_of(' ');
  return start == std::string::npos ? "" : text.substr(start, text.find_last_not_of(' ') - start + 1);
}

inline size_t first_page(size_t selected, size_t per_page) {
  return selected - selected % per_page;
}

enum class Discovery { NONE, EMPTY, SELECT, PLAY };
inline Discovery after_discovery(bool waiting, size_t count, bool still_selected) {
  if (!waiting) return Discovery::NONE;
  if (!count) return Discovery::EMPTY;
  if (still_selected || count == 1) return Discovery::PLAY;
  return Discovery::SELECT;
}

}  // namespace esphome::filmix::layout
