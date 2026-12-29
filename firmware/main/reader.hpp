#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "miniz.h"

namespace pocket {
using Text = std::string;
Text latin(const char *utf8);
enum Face { Body, Heading, Label };
int width(Face face, unsigned char code);

struct Line {
    Text text;
    int y;
    Face face;
};
using Page = std::vector<Line>;

class Book {
  public:
    bool open(const char *path, const uint8_t *sample, size_t length);
    bool load(int index, int direction, bool last = false);
    bool turn(int delta);
    Text cfi() const { return "epubcfi(" + anchors[page] + ")"; }
    const Text &href() const { return spine[section]; }
    bool resume(Text cfi, const Text &href, double percent);
    ~Book();
    Text title, author;
    int section = 0;
    size_t page = 0;
    std::vector<Page> pages;
    size_t count() const { return spine.size(); }

  private:
    mz_zip_archive archive{};
    std::vector<Text> spine, prefixes, anchors;
    bool extract(const Text &name, Text &out);
};
} // namespace pocket
