#include "filmix_ui.h"
#include <cassert>

using namespace esphome::filmix::layout;

int main() {
  // A portrait card has its own margins and header. Also test narrower and unscaled rooms.
  for (int w : {320, 428, 454, 480}) {
    const Rect panel{0, 0, w, 680};
    for (int count : {7, 9, 10, 11, 12}) {
      const auto keys = panel.row(2, 4, 9);
      for (int i = 0; i < count; ++i) {
        const auto key = keys.column(i, count, 4);
        assert(key.w > 0 && key.contains(key.x, key.y));
        assert(key.contains(key.x + key.w - 1, key.y + key.h - 1));
        assert(!key.contains(key.x - 1, key.y));
        assert(!key.contains(key.x, key.y - 1));
        assert(!key.contains(key.x + key.w, key.y));
        assert(!key.contains(key.x, key.y + key.h));
        if (i) {
          const auto prev = keys.column(i - 1, count, 4);
          assert(prev.x + prev.w + 4 == key.x);
        }
        if (i == count - 1) assert(key.x + key.w == w);
      }
    }
    const Rect list{0, 70, w, 282};
    assert(!list.row(0, 6, 6).contains(30, 55));
    for (int i = 0; i < 6; ++i) {
      auto r = list.row(i, 6, 6);
      assert(r.y == 70 + 48 * i && r.h == 42);
      assert(!r.contains(30, 115));
    }
    const Rect play{0, 190, w, 44};
    assert(!play.contains(30, 460));
    assert(!play.contains(30, 5));
  }
  std::string mixed = "юёA";
  erase_last(mixed);
  assert(characters(mixed) == 2);
  erase_last(mixed);
  assert(mixed == "ю");
  assert(trimmed("  " + mixed + "  ") == mixed && trimmed("   ").empty());
  assert(first_page(11, 6) == 6 && first_page(12, 6) == 12);
  assert(after_discovery(false, 1, true) == Discovery::NONE);
  assert(after_discovery(true, 0, false) == Discovery::EMPTY);
  assert(after_discovery(true, 1, false) == Discovery::PLAY);
  assert(after_discovery(true, 2, false) == Discovery::SELECT);
  assert(after_discovery(true, 2, true) == Discovery::PLAY);
}
