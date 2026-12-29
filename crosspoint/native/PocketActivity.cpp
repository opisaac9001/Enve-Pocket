#include "PocketActivity.h"
#include "PocketBridge.h"
#include "network.hpp"
#include "WifiCredentialStore.h"
#include "fontIds.h"
#include "util/QrUtils.h"
#include "util/TaskWatchdog.h"
#include <WiFi.h>
#include <HalDisplay.h>
#include <LibraryBuilder.h>

namespace pocket {
static PocketActivity *current;

void PocketActivity::onEnter() {
    Activity::onEnter();
    current = this;
    requestUpdate();
}

void PocketActivity::onExit() {
    current = nullptr;
    Activity::onExit();
}

void PocketActivity::present(Screen next, Text heading, Text message, Text payload) {
    {
        RenderLock lock;
        screen = next;
        title = std::move(heading);
        detail = std::move(message);
        qr = std::move(payload);
    }
    requestUpdateAndWait();
}

void report(const Text &title, const Text &detail) {
    current->present(PocketActivity::Screen::Busy, title, detail);
}

void showSetup(const Text &name, const Text &key, bool joined) {
    current->present(PocketActivity::Screen::Pair, joined ? "Open Pocket" : "Join Pocket Wi-Fi",
                     joined ? "http://192.168.4.1/" : name,
                     joined ? "http://192.168.4.1/" : "WIFI:T:WPA;S:" + name + ";P:" + key + ";;");
}

bool cancelRequested() {
    resetTaskWatchdogIfSubscribed();
#ifdef CROSSPOINT_SERIAL_TEST_HOOKS
    if (Serial0.available()) {
        String command = Serial0.readStringUntil('\n');
        if (command == "CMD:CANCEL") current->cancelled = true;
        if (command == "CMD:SCREENSHOT") {
            RenderLock lock;
            Serial0.printf("SCREENSHOT_START:%u\n", unsigned(display.getBufferSize()));
            Serial0.write(display.getFrameBuffer(), display.getBufferSize());
            Serial0.print("SCREENSHOT_END\n");
        }
    }
#endif
    auto &input = current->mappedInput;
    input.update();
    int x, y;
    if (input.wasReleased(MappedInputManager::Button::Back) || input.wasHomeGesture() ||
        (input.wasScreenTapped(x, y) && y > current->renderer.getScreenHeight() - 95))
        current->cancelled = true;
    return current->cancelled;
}

bool downHeld() {
    return current->mappedInput.isPressed(MappedInputManager::Button::Down);
}

void PocketActivity::run(bool configure) {
    cancelled = false;
    int downloaded = 0;
    Text error;
    report("Enve Pocket", configure ? "Starting phone setup" : "Opening saved shelf");
    bool reconnect = WiFi.getAutoReconnect();
    if (!networking()) error = "Wi-Fi unavailable";
    Profile profile;
    if (error.empty()) {
        if (configure) {
            error = setup(profile);
            if (error.empty()) {
                if (!WIFI_STORE.addCredential(profile.ssid, profile.wifiKey))
                    error = "Could not save Wi-Fi";
                else
                    WIFI_STORE.setLastConnectedSsid(profile.ssid);
            }
        } else {
            profile = savedProfile();
            if (profile.account.empty()) error = "Use Phone setup first";
        }
    }
    if (error.empty()) error = connectWifi(profile);
    if (error.empty()) error = sync(profile, "/Enve", downloaded);
    if (downloaded) library::markLibraryIndexDirty();
    wifiOff();
    WiFi.mode(WIFI_OFF);
    WiFi.setAutoReconnect(reconnect);
    present(Screen::Result, error.empty() ? "Shelf synced" : "Enve Pocket",
            error.empty() ? std::to_string(downloaded) + (downloaded == 1 ? " new book" : " new books") : error);
}

void PocketActivity::loop() {
    using Button = MappedInputManager::Button;
    int x, y;
    bool tapped = mappedInput.wasScreenTapped(x, y);
    bool confirm = mappedInput.wasReleased(Button::Confirm);
    if (mappedInput.wasReleased(Button::Back) || mappedInput.wasBackGesture() ||
        (screen == Screen::Result && (confirm || tapped))) {
        onGoHome();
        return;
    }
    if (screen != Screen::Menu) return;
    int h = renderer.getScreenHeight();
    if (tapped && y >= h / 4 && y < h / 4 + 4 * (h / 8)) {
        selection = (y - h / 4) / (h / 8);
        confirm = true;
    }
    if (confirm) {
        if (selection < 2) run(selection == 0);
        else if (selection == 2) activityManager.goToFileTransfer();
        else onGoHome();
    } else if (mappedInput.wasReleased(Button::Down) || mappedInput.wasReleased(Button::Up)) {
        RenderLock lock;
        selection = (selection + (mappedInput.wasReleased(Button::Down) ? 1 : 3)) % 4;
        requestUpdate();
    }
}

void PocketActivity::render(RenderLock &&) {
    const int w = renderer.getScreenWidth(), h = renderer.getScreenHeight();
    renderer.clearScreen();
    auto center = [&](int y, const char *text) { renderer.drawCenteredText(UI_10_FONT_ID, y, text); };
    renderer.drawCenteredText(UI_10_FONT_ID, h / 12, "enve   /   Pocket", true, EpdFontFamily::BOLD);
    if (screen == Screen::Menu) {
        const char *actions[] = {"Phone setup", "Sync shelf", "File transfer", "Back to Hearth"};
        for (int i = 0; i < 4; ++i) {
            bool selected = int(selection) == i;
            int top = h / 4 + i * (h / 8);
            if (selected) renderer.fillRect(24, top, w - 48, h / 8);
            renderer.drawCenteredText(UI_10_FONT_ID, top + h / 16 - 13, actions[i], !selected,
                                      EpdFontFamily::BOLD);
        }
    } else {
        center(h / 5, title.c_str());
        if (!qr.empty()) {
            int side = std::min(w * 3 / 4, h * 2 / 5);
            QrUtils::drawQrCode(renderer, Rect((w - side) / 2, (h - side) / 2, side, side), qr);
        }
        auto lines = renderer.wrappedText(UI_10_FONT_ID, detail.c_str(), w - 48, 6);
        int y = qr.empty() ? h / 2 - int(lines.size()) * 16 : h * 3 / 4;
        for (const auto &line : lines) {
            center(y, line.c_str());
            y += 32;
        }
        center(h - 70, screen == Screen::Result ? "Back to Hearth" : "Cancel");
    }
    renderer.displayBuffer();
}
}
