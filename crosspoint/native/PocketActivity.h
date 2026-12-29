#pragma once
#include "activities/Activity.h"

namespace pocket {
class PocketActivity final : public Activity {
    enum class Screen { Menu, Busy, Pair, Result };
    Screen screen = Screen::Menu;
    std::string title, detail, qr;
    unsigned selection = 0;
    bool cancelled = false;

    void run(bool configure);
    void present(Screen next, std::string heading, std::string message, std::string payload = {});
    friend void report(const std::string &, const std::string &);
    friend void showSetup(const std::string &, const std::string &, bool);
    friend bool cancelRequested();
    friend bool downHeld();

  public:
    PocketActivity(GfxRenderer &screen, MappedInputManager &input) : Activity("Enve Pocket", screen, input) {}
    void onEnter() override;
    void onExit() override;
    void loop() override;
    void render(RenderLock &&) override;
    bool preventAutoSleep() override { return screen == Screen::Busy || screen == Screen::Pair; }
};
}
