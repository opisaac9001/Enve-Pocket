#pragma once
#include <CrossPointPosition.h>
#include <memory>
#include <string>

class Epub;
class GfxRenderer;

namespace pocket {
class AutoSync {
    bool available = false;
    bool missing = false;
    std::string document, anchor;
    int startSpine = -1, startPage = -1;
    float fraction = 0;

  public:
    bool open(const std::shared_ptr<Epub> &book, GfxRenderer &renderer, CrossPointPosition &position);
    void close(const std::shared_ptr<Epub> &book, GfxRenderer &renderer, const CrossPointPosition &position);
    void cancel() { available = false; }
    static const char *status();
};
}
