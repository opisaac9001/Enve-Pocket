#include "OtaUpdater.h"
#include "FirmwareBoardTag.h"
#include "pocket/UpdatePolicy.h"
#include <ArduinoJson.h>
#include <HalPowerManager.h>
#include <VerifiedHttp.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>
#include <algorithm>

using namespace pocket;

const std::string& OtaUpdater::getLatestVersion() const { return latestVersion; }

bool OtaUpdater::isUpdateNewer() const {
    return updateAvailable && previewNumber(latestVersion) > preview;
}

OtaUpdater::OtaUpdaterError OtaUpdater::checkForUpdate() {
    updateAvailable = false;
    latestVersion.clear();
    VerifiedHttp http;
    if (!http.begin("https://api.github.com/repos/opisaac9001/Enve-Pocket/releases?per_page=4")) return HTTP_ERROR;
    std::string response;
    int code = http.sendRequest("GET", nullptr, 0, [&](const uint8_t *data, size_t length) {
        if (response.size() + length > 98304) return false;
        response.append(reinterpret_cast<const char *>(data), length);
        return true;
    });
    http.end();
    if (code != 200) return HTTP_ERROR;
    JsonDocument doc, filter;
    filter[0]["tag_name"] = true;
    filter[0]["draft"] = true;
    for (const char *field : {"name", "size", "digest"}) filter[0]["assets"][0][field] = true;
    if (deserializeJson(doc, response, DeserializationOption::Filter(filter)) || !doc.is<JsonArray>())
        return JSON_PARSE_ERROR;
    for (auto release : doc.as<JsonArray>()) {
        std::string tag = release["tag_name"] | "";
        if (release["draft"] | true) continue;
        if (previewNumber(tag) <= std::max(preview, previewNumber(latestVersion))) continue;
        for (auto file : release["assets"].as<JsonArray>()) {
            if (file["name"] != updateName) continue;
            size_t size = file["size"] | 0u;
            std::string digest = file["digest"] | "";
            if (size < 65536 || size > maxImage || !sha256Digest(digest)) return JSON_PARSE_ERROR;
            latestVersion = tag;
            otaUrl = "https://github.com/opisaac9001/Enve-Pocket/releases/download/" + tag + "/" + updateName;
            totalSize = size;
            expectedHash = digest.substr(7);
            updateAvailable = true;
        }
    }
    return updateAvailable ? OK : NO_UPDATE;
}

OtaUpdater::OtaUpdaterError OtaUpdater::installUpdate(ProgressCallback onProgress, void *ctx) {
    if (!isUpdateNewer()) return UPDATE_OLDER_ERROR;
    uint16_t battery;
    if (!powerManager.readBatteryPercentage(battery) || battery < 30) return INTERNAL_UPDATE_ERROR;
    const auto *partition = esp_ota_get_next_update_partition(nullptr);
    if (!partition || totalSize > partition->size) return INTERNAL_UPDATE_ERROR;
    esp_ota_handle_t handle;
    if (esp_ota_begin(partition, totalSize, &handle) != ESP_OK) return INTERNAL_UPDATE_ERROR;
    mbedtls_sha256_context hash;
    mbedtls_sha256_init(&hash);
    bool ok = mbedtls_sha256_starts(&hash, 0) == 0;
    processedSize = 0;
    unsigned previous = 0;
    board_tag::Scanner scanner;
    VerifiedHttp http;
    auto receive = [&](const uint8_t *data, size_t n) {
        if (n > totalSize - processedSize || (!processedSize && data[0] != 0xe9)) return false;
        scanner.feed(data, n);
        if (scanner.mismatch() || mbedtls_sha256_update(&hash, data, n) != 0 ||
            esp_ota_write(handle, data, n) != ESP_OK) return false;
        processedSize += n;
        unsigned percent = processedSize * 100 / totalSize;
        if (onProgress && percent >= previous + 5) {
            previous = percent;
            onProgress(ctx);
        }
        return true;
    };
    int code = ok && http.begin(otaUrl) ? http.sendRequest("GET", nullptr, 0, receive) : -1;
    if (code == 302 || code == 301 || code == 307 || code == 308) {
        const std::string url = http.redirect();
        code = releaseRedirect(url) && http.begin(url) ? http.sendRequest("GET", nullptr, 0, receive) : -1;
    }
    http.end();
    uint8_t bytes[32]{};
    ok = code == 200 && processedSize == totalSize && mbedtls_sha256_finish(&hash, bytes) == 0;
    mbedtls_sha256_free(&hash);
    char actual[65]{};
    for (unsigned i = 0; i < 32; ++i) snprintf(actual + 2 * i, 3, "%02x", bytes[i]);
    if (!ok || actual != expectedHash || !scanner.matched() || scanner.mismatch()) {
        esp_ota_abort(handle);
        return scanner.mismatch() || (ok && !scanner.matched()) ? WRONG_DEVICE_ERROR : HTTP_ERROR;
    }
    if (esp_ota_end(handle) != ESP_OK || esp_ota_set_boot_partition(partition) != ESP_OK)
        return INTERNAL_UPDATE_ERROR;
    return OK;
}
