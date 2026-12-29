#include "AutoSync.h"
#include <Epub.h>
#include <GfxRenderer.h>
#include <HalPowerManager.h>
#include <KOReaderCredentialStore.h>
#include <ProgressComparison.h>
#include <ProgressMapper.h>
#include <WiFi.h>
#include "WifiCredentialStore.h"
#include "fontIds.h"
#include "sync/SyncEngine.h"
#include "util/TaskWatchdog.h"

namespace pocket {
namespace {
const char *lastResult = "No automatic sync this session.";

class Connection {
    bool owned = false;
    bool reconnect = false;
  public:
    bool join(GfxRenderer &renderer) {
        uint16_t battery;
        if (powerManager.readBatteryPercentage(battery) && battery < 20) {
            lastResult = "Saved locally. Charge to 20% for automatic sync.";
            return false;
        }
        lastResult = "Offline. Your place is saved on the reader.";
        if (WiFi.status() == WL_CONNECTED) return true;
        WIFI_STORE.loadFromFile();
        auto network = WIFI_STORE.findCredential(WIFI_STORE.getLastConnectedSsid());
        if (!network && WIFI_STORE.getCredentialCount() == 1) network = WIFI_STORE.getCredentialAt(0);
        if (!network) return false;
        renderer.clearScreen();
        const int y = renderer.getScreenHeight() / 2;
        renderer.drawCenteredText(UI_12_FONT_ID, y - 46, "Enve Pocket", true, EpdFontFamily::BOLD);
        renderer.drawCenteredText(UI_10_FONT_ID, y + 8, "Checking reading position");
        renderer.displayBuffer();
        owned = true;
        reconnect = WiFi.getAutoReconnect();
        WiFi.persistent(false);
        WiFi.setAutoReconnect(false);
        WiFi.begin(network->ssid.c_str(), network->password.c_str());
        const auto start = millis();
        while (WiFi.status() != WL_CONNECTED) {
            if (millis() - start >= 7500) return false;
            resetTaskWatchdogIfSubscribed();
            delay(80);
        }
        return true;
    }

    ~Connection() {
        if (!owned) return;
        WiFi.mode(WIFI_OFF);
        WiFi.setAutoReconnect(reconnect);
    }
};
}

const char *AutoSync::status() { return lastResult; }

bool AutoSync::open(const std::shared_ptr<Epub> &book, GfxRenderer &renderer, CrossPointPosition &position) {
    if (!KOREADER_STORE.autoProgress || !KOREADER_STORE.hasCredentials()) return false;
    startSpine = position.spineIndex;
    startPage = position.pageNumber;
    document = syncEngine::documentId(book->getPath());
    Connection radio;
    if (document.empty() || !radio.join(renderer)) return false;
    KOReaderProgress remote{};
    auto result = KOReaderSyncClient::getProgress(document, remote);
    missing = result == KOReaderSyncClient::NOT_FOUND;
    available = missing || (result == KOReaderSyncClient::OK && remote.percentage >= 0 &&
                            remote.percentage <= 1 && !remote.progress.empty());
    if (!available) {
        lastResult = "Could not check progress. Use Sync Progress to retry.";
        return false;
    }
    if (missing) {
        lastResult = "No saved position on this server yet.";
        return false;
    }
    anchor = remote.progress;
    fraction = remote.percentage;
    GfxRenderer::FrameBufferLoan loan(renderer);
    const auto local = ProgressMapper::toSavedProgress(book, position);
    const auto mapped = ProgressMapper::toCrossPoint(book, {anchor, fraction}, renderer,
                                                      position.spineIndex, position.totalPages);
    auto order = compareProgress(position, local.percentage, mapped, fraction);
    if (order == ProgressComparison::Unknown || mapped.spineIndex < 0 ||
        mapped.spineIndex >= book->getSpineItemsCount() || mapped.pageNumber < 0) {
        available = false;
        lastResult = "Compare positions in Sync Progress.";
        return false;
    }
    lastResult = "Checked the saved position.";
    if (order != ProgressComparison::RemoteAhead) return false;
    position = mapped;
    startSpine = position.spineIndex;
    startPage = position.pageNumber;
    lastResult = "Resumed from the server.";
    return true;
}

void AutoSync::close(const std::shared_ptr<Epub> &book, GfxRenderer &renderer,
                     const CrossPointPosition &position) {
    if (!available || !KOREADER_STORE.autoProgress || !KOREADER_STORE.hasCredentials() ||
        position.spineIndex < 0 || position.spineIndex >= book->getSpineItemsCount()) return;
    if (position.spineIndex == startSpine && position.pageNumber == startPage) return;
    SavedProgressPosition saved;
    {
        GfxRenderer::FrameBufferLoan loan(renderer);
        saved = ProgressMapper::toSavedProgress(book, position);
    }
    if (saved.xpath.empty() || saved.xpath == anchor || saved.percentage <= fraction || saved.percentage > 1) return;
    Connection radio;
    if (!radio.join(renderer)) return;
    KOReaderProgress now{};
    const auto result = KOReaderSyncClient::getProgress(document, now);
    if (missing ? result != KOReaderSyncClient::NOT_FOUND :
        (result != KOReaderSyncClient::OK || now.progress != anchor || now.percentage != fraction)) {
        lastResult = "Upload skipped. Compare positions in Sync Progress.";
        return;
    }
    auto progress = syncEngine::localProgress(document, book->getPath(), book.get(), position, saved);
    lastResult = syncEngine::push(progress) == KOReaderSyncClient::OK ?
        "Sent reading position." : "Saved locally. Use Sync Progress to retry.";
}
}
