#pragma once
#include "canvas.h"
#include "reader.hpp"

namespace pocket {
class Screen {
  public:
    explicit Screen(Canvas &canvas) : canvas(canvas) {}
    void hearth(const Book &book, size_t selected, size_t books, const Text &status,
                const Text &notice = {}, bool linked = false);
    void pairing(const Text &name, const Text &key, bool joined);
    void message(const Text &heading, const Text &detail, const Text &sub = {}, const Text &action = {});
    void read(const Book &book, const Text &notice = {});

  private:
    Canvas &canvas;
    void box(int x, int y, int w, int h, int radius, GrayLevel color = GrayLevel::Black);
    void bitmap(int x, int y, int w, int h, const uint8_t *bits, GrayLevel color);
    void text(int x, int y, const Text &value, Face face, int limit, GrayLevel color = GrayLevel::Black);
    void ribbon(const Book &book, int y);
};
} // namespace pocket
