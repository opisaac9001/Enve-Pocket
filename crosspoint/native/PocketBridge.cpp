#include "PocketBridge.h"
#include "AutoSync.h"
#include "PocketApps.h"
#include "RecentBooksStore.h"
#include "CrossPointSettings.h"
#include "KOReaderCredentialStore.h"
#include "util/HomeApps.h"
#include "util/PluginLocations.h"
#include <HalStorage.h>
#include <HalPowerManager.h>
#include <ArduinoJson.h>
#include <ZipFile.h>
#include <LibraryBuilder.h>
#include <algorithm>

namespace pocket {
using std::string;

static bool saveNew(const string &path, const uint8_t *bytes, size_t length) {
    if (Storage.exists(path.c_str())) return false;
    HalFile f;
    const auto part = path + ".part";
    if (Storage.exists(part.c_str()) || !Storage.openFileForWrite("Pocket", part, f)) return false;
    bool ok = f.write(bytes, length) == length;
    if (f.close() && ok && Storage.rename(part.c_str(), path.c_str())) return true;
    Storage.remove(part.c_str());
    return false;
}

static bool restoreApps(bool upgrade) {
    if (!Storage.ensureDirectoryExists("/.crosspoint") || !Storage.ensureDirectoryExists("/plugins")) return false;
    for (const auto &entry : bundle) {
        if (upgrade && strcmp(entry.name, "enve-library")) continue;
        string folder = string("/plugins/") + entry.name;
        if (!Storage.ensureDirectoryExists(folder.c_str())) return false;
        string image = folder + "/app.bin", manifest = folder + "/manifest.json";
        if (!Storage.exists(image.c_str()) && !saveNew(image, entry.image, entry.length)) return false;
        if (!Storage.exists(manifest.c_str()) &&
            !saveNew(manifest, reinterpret_cast<const uint8_t *>(entry.manifest), strlen(entry.manifest))) return false;
    }
    return true;
}

void installApps() {
    const char *marker = "/.crosspoint/enve-installed-2";
    const char *sample = "/Books/The Last Light.epub";
    if (Storage.exists(marker)) return;
    const bool fresh = !Storage.exists(SETTINGS.getFilePath()) && !PluginLocations::anyPluginInstalledOnDisk();
    const bool upgrade = Storage.exists("/.crosspoint/enve-installed");
    if (!restoreApps(upgrade)) return;
    if (fresh) {
        SETTINGS.pluginsEnabled = 1;
        strlcpy(SETTINGS.customHomeApp, "/plugins/enve-hearth/app.bin", sizeof SETTINGS.customHomeApp);
        SETTINGS.statusBarProgressBar = CrossPointSettings::BOOK_PROGRESS;
        SETTINGS.statusBarProgressBarThickness = CrossPointSettings::PROGRESS_BAR_THIN;
        SETTINGS.statusBarBattery = 0;
        if (!SETTINGS.saveToFile()) return;
    }
    if (!upgrade && Storage.ensureDirectoryExists("/Books") && saveNew(sample, sampleBook, sizeof sampleBook) &&
        !RECENT_BOOKS.getCount()) RECENT_BOOKS.addBook(sample, "The Last Light", "Enve Originals", "");
    Storage.writeFile(marker, "1");
}

static esp_err_t reply(httpd_req_t *req, const char *message, bool ok = false) {
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    if (!ok) httpd_resp_set_status(req, "400 Bad Request");
    return httpd_resp_sendstr(req, message);
}

static bool header(httpd_req_t *req, const char *name, const char *expected) {
    char value[80]{};
    return httpd_req_get_hdr_value_str(req, name, value, sizeof value) == ESP_OK && !strcmp(value, expected);
}

bool isEpub(const string &path) {
    size_t size = 0;
    return ZipFile(path).getInflatedFileSize("META-INF/container.xml", &size) && size;
}

static esp_err_t upload(httpd_req_t *req) {
    char name[100]{};
    if (httpd_req_get_hdr_value_str(req, "X-Book", name, sizeof name) != ESP_OK ||
        !*name || strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != strlen(name) ||
        req->content_len < 22 || req->content_len > 64 * 1024 * 1024)
        return reply(req, "Use an EPUB up to 64 MiB.");
    string path = string("/Books/") + name + ".epub";
    string part = path + ".part";
    if (Storage.exists(path.c_str()) || Storage.exists(part.c_str())) return reply(req, "Choose a different filename.");
    HalFile out;
    if (!Storage.ensureDirectoryExists("/Books") || !Storage.openFileForWrite("Pocket", part, out))
        return reply(req, "Check the SD card.");
    uint8_t chunk[2048];
    size_t left = req->content_len;
    while (left) {
        int n = httpd_req_recv(req, reinterpret_cast<char *>(chunk), std::min(left, sizeof chunk));
        if (n <= 0 || out.write(chunk, n) != size_t(n)) break;
        left -= n;
    }
    if (out.close() && !left && isEpub(part) && Storage.rename(part.c_str(), path.c_str())) {
        library::markLibraryIndexDirty();
        return reply(req, "Saved to Books.", true);
    }
    Storage.remove(part.c_str());
    return reply(req, "Transfer interrupted or invalid EPUB.");
}

static esp_err_t provider(httpd_req_t *req, JsonDocument &doc) {
    auto mode = doc["provider"].as<string>();
    string url, username, password;
    if (mode != "off") {
        if (mode != "kosync" && mode != "crosspoint") return reply(req, "Choose a progress provider.");
        url = doc["url"] | "";
        username = doc["username"] | "";
        password = doc["password"] | "";
        while (!url.empty() && url.back() == '/') url.pop_back();
        bool https = url.rfind("https://", 0) == 0;
        size_t host = https ? 8 : 7;
        if ((!https && (url.rfind("http://", 0) || !doc["allowHttp"].as<bool>())) ||
            url.size() <= host || url.size() > 300 || url[host] == '/' ||
            url.find_first_of("@?#\\") != string::npos ||
            std::any_of(url.begin(), url.end(), [](unsigned char c){ return c <= 32 || c >= 127; }) ||
            username.empty() || username.size() > 160 || password.empty() || password.size() > 512 ||
            username.find_first_of("\r\n") != string::npos)
            return reply(req, "Check the sync URL and credentials.");
    }
    KOREADER_STORE.setCredentials(username, password);
    KOREADER_STORE.setServerUrl(url);
    KOREADER_STORE.setServerType(mode == "crosspoint" ? KOReaderServerType::CROSSPOINT : KOReaderServerType::KOSYNC);
    KOREADER_STORE.setMatchMethod(DocumentMatchMethod::BINARY);
    KOREADER_STORE.setSyncBehavior(KOReaderSyncBehavior::ASK_EVERY_TIME);
    KOREADER_STORE.setSendMetadata(false);
    KOREADER_STORE.setSyncClippings(false);
    KOREADER_STORE.setSyncOnSleep(false);
    for (size_t i = 0; i < KOREADER_STORE.MAX_CUSTOM_HEADERS; i++) KOREADER_STORE.setCustomHeader(i, "", "");
    KOREADER_STORE.autoProgress = mode != "off" && doc["automatic"].as<bool>();
    if (!KOREADER_STORE.saveToFile()) return reply(req, "Could not save to the card.");
    return reply(req, mode == "off" ? "Progress stays on this reader." :
                 KOREADER_STORE.autoProgress ? "Saved. Open a book to check progress." :
                 "Saved. Open a book and choose Sync Progress to check the account.", true);
}

esp_err_t manageReader(httpd_req_t *req) {
    JsonDocument doc;
    if (req->method == HTTP_GET) {
        doc["battery"] = powerManager.getBatteryPercentage();
        doc["capacity"] = Storage.sdTotalBytes();
        uint64_t used;
        if (Storage.sdUsedBytes(used)) doc["used"] = used;
        doc["automatic"] = KOREADER_STORE.autoProgress;
        doc["syncStatus"] = AutoSync::status();
        doc["sleep"] = SETTINGS.sleepTimeoutMinutes;
        auto recent = doc["recent"].to<JsonArray>();
        for (const auto &book : RECENT_BOOKS.getBooks()) recent.add(book.title);
        doc["size"] = SETTINGS.fontPointSize;
        doc["bar"] = SETTINGS.statusBarProgressBar == CrossPointSettings::BOOK_PROGRESS;
        doc["home"] = SETTINGS.customHomeApp;
        auto apps = doc["apps"].to<JsonArray>();
        for (const auto &app : scanHomeApps()) {
            auto item = apps.add<JsonObject>();
            item["title"] = app.title;
            item["path"] = app.appPath;
        }
        auto installed = doc["installed"].to<JsonArray>();
        for (const auto &plugin : PluginLocations::scanPlugins())
            if (Storage.exists((plugin.dir + "/app.bin").c_str())) installed.add(plugin.name);
        doc["provider"] = !KOREADER_STORE.hasCredentials() ? "off" :
            KOREADER_STORE.getServerType() == KOReaderServerType::CROSSPOINT ? "crosspoint" : "kosync";
        string data;
        serializeJson(doc, data);
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_send(req, data.data(), data.size());
    }
    if (!header(req, "Origin", "http://192.168.4.1") || !header(req, "X-Pocket", "1"))
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Reopen setup.");
    if (header(req, "Content-Type", "application/epub+zip")) return upload(req);
    if (!req->content_len || req->content_len > 3072) return reply(req, "Invalid reader settings.");
    string data(req->content_len, '\0');
    for (size_t used = 0; used < data.size();) {
        int n = httpd_req_recv(req, data.data() + used, data.size() - used);
        if (n <= 0) return ESP_FAIL;
        used += n;
    }
    if (data.find("\\u0000") != string::npos || deserializeJson(doc, data))
        return reply(req, "Check your settings.");
    if (doc["provider"].is<const char *>()) return provider(req, doc);
    if (doc["restore"].as<bool>()) {
        if (!restoreApps(false)) return reply(req, "Check the SD card.");
        return reply(req, "Restored missing apps.", true);
    }
    if (doc["remove"].is<int>()) {
        int index = doc["remove"].as<int>();
        if (index < 0 || index >= RECENT_BOOKS.getCount() ||
            RECENT_BOOKS.getBooks()[index].title != (doc["title"] | ""))
            return reply(req, "Recent books changed. Reopen setup.");
        auto path = RECENT_BOOKS.getBooks()[index].path;
        if (!RECENT_BOOKS.removeByPath(path) || !RECENT_BOOKS.saveToFile())
            return reply(req, "Could not save recent books.");
        return reply(req, "Removed from recent books. File kept.", true);
    }
    int sleep = doc["sleep"] | int(SETTINGS.sleepTimeoutMinutes);
    if (sleep < 1 || sleep > CrossPointSettings::MAX_SLEEP_TIMEOUT_MINUTES) return reply(req, "Choose a sleep timer.");
    int size = doc["size"] | 0;
    if ((size != 12 && size != 14 && size != 16 && size != 18) || !doc["home"].is<const char *>() ||
        !doc["bar"].is<bool>()) return reply(req, "Choose a built-in text size and home screen.");
    string home = doc["home"].as<string>();
    bool allowed = home.empty();
    for (const auto &app : scanHomeApps()) if (app.appPath == home) allowed = true;
    if (!allowed || home.size() >= sizeof SETTINGS.customHomeApp) return reply(req, "Launcher unavailable.");
    strlcpy(SETTINGS.customHomeApp, home.c_str(), sizeof SETTINGS.customHomeApp);
    SETTINGS.sleepTimeoutMinutes = sleep;
    SETTINGS.fontPointSize = size;
    SETTINGS.sdFontFamilyName[0] = 0;
    SETTINGS.statusBarProgressBar = doc["bar"].as<bool>() ? CrossPointSettings::BOOK_PROGRESS :
                                                          CrossPointSettings::HIDE_PROGRESS;
    if (!SETTINGS.saveToFile()) return reply(req, "Could not save to the card.");
    return reply(req, "Saved. Return to Hearth to apply.", true);
}
}
