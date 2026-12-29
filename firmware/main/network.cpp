#include "bootloader_random.h"
#include "network.hpp"
#include "esp_wifi.h"
#include "driver/gpio.h"
#ifdef ENVE_CROSSPOINT
#include "PocketBridge.h"
#include "WiFi.h"
#else
#include "pin_config.h"
#endif
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "lwip/dhcp.h"
#include "lwip/prot/dhcp.h"
#include "lwip/sockets.h"
#include <atomic>
#include <algorithm>
#include <cstring>
#include <ctime>

#ifdef ENVE_CROSSPOINT
#include "PocketPage.h"
#else
extern const char phonePage[] asm("_binary_setup_html_start");
#endif

namespace pocket {
namespace {
nvs_handle_t store = 0;
EventGroupHandle_t events;
esp_netif_t *station = nullptr;
constexpr int joined = 1, submitted = 2, online = 4, failed = 8;
bool started = false;
std::atomic<uint8_t> disconnectReason{0};
void wifiEvent(void *, esp_event_base_t base, int32_t id, void *data) {
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP)
        xEventGroupSetBits(events, online);
    if (base != WIFI_EVENT)
        return;
    if (id == WIFI_EVENT_AP_STACONNECTED)
        xEventGroupSetBits(events, joined);
    if (id == WIFI_EVENT_AP_STADISCONNECTED)
        xEventGroupClearBits(events, joined);
    if (id == WIFI_EVENT_STA_DISCONNECTED) {
        disconnectReason = static_cast<wifi_event_sta_disconnected_t *>(data)->reason;
        xEventGroupSetBits(events, failed);
    }
}

Text scanNetworks() {
    wifi_scan_config_t scan{};
    scan.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    scan.scan_time.active.max = 90;
    scan.home_chan_dwell_time = 50;
    uint16_t count = 64;
#ifndef ENVE_CROSSPOINT
    scan.max_scan_ap_num = count;
#endif
    if (esp_wifi_scan_start(&scan, true) != ESP_OK)
        return {};
    std::vector<wifi_ap_record_t> records(count);
    if (esp_wifi_scan_get_ap_records(&count, records.data()) != ESP_OK) {
        esp_wifi_clear_ap_list();
        return {};
    }

    // ESP-IDF returns the strongest access point first for each mesh network.
    std::vector<Text> names;
    auto list = json(cJSON_CreateArray());
    for (uint16_t i = 0; i < count; ++i) {
        const auto &ap = records[i];
        if (ap.authmode != WIFI_AUTH_WPA2_PSK && ap.authmode != WIFI_AUTH_WPA_WPA2_PSK &&
            ap.authmode != WIFI_AUTH_WPA3_PSK && ap.authmode != WIFI_AUTH_WPA2_WPA3_PSK)
            continue;
        Text name(reinterpret_cast<const char *>(ap.ssid),
                  strnlen(reinterpret_cast<const char *>(ap.ssid), 32));
        if (name.empty() || std::find(names.begin(), names.end(), name) != names.end())
            continue;
        names.push_back(name);
        cJSON_AddItemToArray(list.get(), cJSON_CreateString(name.c_str()));
    }
    return encode(list.get());
}

enum class Step { Idle, Requested, Joining, SigningIn, SignedIn, Ready, Failed };
bool connecting(Step step) {
    return step == Step::Requested || step == Step::Joining || step == Step::SigningIn ||
           step == Step::SignedIn;
}
struct Pairing {
    Profile &candidate;
    Text networks, ticket, result;
    std::vector<Shelf> shelves;
    std::atomic<Step> step{Step::Idle};
    explicit Pairing(Profile &profile) : candidate(profile) {}
};

esp_err_t reject(httpd_req_t *req, const Text &reason) {
    httpd_resp_set_status(req, "400 Bad Request");
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(req, reason.c_str());
}

esp_err_t handle(httpd_req_t *req) {
    auto &pair = *static_cast<Pairing *>(req->user_ctx);
    char host[48]{};
    if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK ||
        strcmp(host, "192.168.4.1"))
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Invalid host");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Content-Security-Policy",
                       "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
                       "connect-src 'self'; frame-ancestors 'none'; form-action 'none'");
#ifdef ENVE_CROSSPOINT
    if (!strncmp(req->uri, "/reader", 7)) {
        if (connecting(pair.step.load()) || (xEventGroupGetBits(events) & submitted))
            return reject(req, "Wait for setup to finish.");
        return manageReader(req);
    }
#endif
    if (req->method == HTTP_GET && !strncmp(req->uri, "/networks", 9)) {
        auto &networks = pair.networks;
        if (networks.empty() || httpd_req_get_url_query_len(req)) {
            auto state = pair.step.load();
            if (connecting(state))
                return reject(req, "Connecting to Wi-Fi");
            auto result = scanNetworks();
            if (result.empty())
                return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Wi-Fi scan failed");
            networks = std::move(result);
        }
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, networks.c_str());
    }
    if (req->method == HTTP_GET && !strcmp(req->uri, "/linked")) {
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, savedProfile().account.empty() ? "false" : "true");
    }
    if (req->method == HTTP_GET) {
        httpd_resp_set_type(req, "text/html; charset=utf-8");
        return httpd_resp_sendstr(req, phonePage);
    }
    char marker[8]{}, origin[48]{};
    if (httpd_req_get_hdr_value_str(req, "X-Pocket", marker, sizeof(marker)) != ESP_OK ||
        strcmp(marker, "1") ||
        httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof(origin)) != ESP_OK ||
        strcmp(origin, "http://192.168.4.1") || !req->content_len || req->content_len > 3072 ||
        (xEventGroupGetBits(events) & submitted))
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Reopen setup");
    Text data(req->content_len, '\0');
    for (size_t i = 0; i < data.size();) {
        int count = httpd_req_recv(req, data.data() + i, data.size() - i);
        if (count <= 0)
            return ESP_FAIL;
        i += count;
    }
    auto body = json(cJSON_Parse(data.c_str()));
    auto ticket = value(body.get(), "ticket");
    if (ticket.size() != 32 || ticket.find_first_not_of("0123456789abcdef") != Text::npos)
        return reject(req, "Reopen phone setup.");
    auto step = pair.step.load();
    bool busy = connecting(step);
    if (!strcmp(req->uri, "/shelves")) {
        if (busy)
            return reject(req, "A connection is in progress. Try again shortly.");
        Profile next;
        if (cJSON_IsTrue(field(body.get(), "saved"))) {
            next = savedProfile();
            if (next.account.empty())
                return reject(req, "Enter the connection details.");
        } else {
            auto problem = parseProfile(data, next, false);
            if (!problem.empty())
                return reject(req, problem);
        }
        pair.candidate = std::move(next);
        pair.ticket = ticket;
        pair.result.clear();
        pair.shelves.clear();
        pair.step = Step::Requested;
        ESP_LOGI("pocket", "Phone requested shelf lookup");
        httpd_resp_set_status(req, "202 Accepted");
        return httpd_resp_sendstr(req, "Connecting");
    }
    if (ticket != pair.ticket)
        return reject(req, "Session changed. Load shelves again.");
    if (!strcmp(req->uri, "/shelves/status")) {
        if (busy) {
            httpd_resp_set_status(req, "202 Accepted");
            if (step == Step::SigningIn)
                return httpd_resp_sendstr(req, "Signing in to Grimmory…");
            if (step == Step::SignedIn)
                return httpd_resp_sendstr(req, "Signed in to Grimmory. Loading shelves…");
            return httpd_resp_sendstr(req, "Joining home Wi-Fi…");
        }
        if (step == Step::Failed)
            return reject(req, pair.result);
        if (step != Step::Ready)
            return reject(req, "Load shelves again.");
        httpd_resp_set_type(req, "application/json");
        auto response = "{\"shelves\":" + pair.result +
                        ",\"selected\":" + std::to_string(pair.candidate.shelfId) + "}";
        return httpd_resp_sendstr(req, response.c_str());
    }
    auto id = field(body.get(), "shelfId");
    if (step != Step::Ready || !cJSON_IsNumber(id) || id->valuedouble != id->valueint ||
        !selectShelf(pair.candidate, pair.shelves, id->valueint))
        return reject(req, "Select an available shelf.");
    if (!persist(pair.candidate))
        return reject(req, "Cannot save this connection.");
    ESP_LOGI("pocket", "Selected Grimmory shelf saved");
    auto result = httpd_resp_sendstr(req, "Received");
    if (result == ESP_OK)
        xEventGroupSetBits(events, submitted);
    return result;
}
} // namespace

bool networking() {
#ifdef ENVE_CROSSPOINT
    if (!store && (nvs_flash_init_partition("pocket") != ESP_OK ||
                   nvs_open_from_partition("pocket", "library", NVS_READWRITE, &store) != ESP_OK))
        return false;
    WiFi.persistent(false);
    WiFi.setAutoReconnect(false);
    static bool registered = false;
    constexpr int radioReady = 16;
    if (!events) events = xEventGroupCreate();
    if (!events) return false;
    if (!registered) {
        // CrossPoint applies the board's radio power limit in the preceding start callback.
        WiFi.onEvent([](arduino_event_id_t) { xEventGroupSetBits(events, radioReady); },
                     ARDUINO_EVENT_WIFI_STA_START);
        registered = true;
    }
    bool running = WiFi.STA.started();
    xEventGroupClearBits(events, radioReady);
    if (!WiFi.mode(WIFI_STA) ||
        (!running && !(xEventGroupWaitBits(events, radioReady, pdTRUE, pdFALSE, pdMS_TO_TICKS(2000)) & radioReady)) ||
        esp_wifi_stop() != ESP_OK)
        return false;
    station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!station) return false;
    static bool listening = false;
    if (listening) return true;
    if (esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifiEvent, nullptr) != ESP_OK)
        return false;
    if (esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifiEvent, nullptr) != ESP_OK) {
        esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, wifiEvent);
        return false;
    }
    listening = true;
    return true;
#else
    esp_err_t result = nvs_flash_init_partition("pocket");
    if (result == ESP_ERR_NVS_NO_FREE_PAGES && nvs_flash_erase_partition("pocket") == ESP_OK)
        result = nvs_flash_init_partition("pocket");
    if (result != ESP_OK ||
        nvs_open_from_partition("pocket", "library", NVS_READWRITE, &store) != ESP_OK)
        return false;
    esp_log_level_set("wifi", ESP_LOG_ERROR);
    esp_log_level_set("esp_netif_handlers", ESP_LOG_ERROR);
    esp_log_level_set("HTTP_CLIENT", ESP_LOG_NONE);
    events = xEventGroupCreate();
    if (!events || esp_netif_init() != ESP_OK || esp_event_loop_create_default() != ESP_OK ||
        !esp_netif_create_default_wifi_ap())
        return false;
    station = esp_netif_create_default_wifi_sta();
    if (!station)
        return false;
    esp_netif_set_hostname(station, "enve-pocket");
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    cfg.nvs_enable = 0;
    return esp_wifi_init(&cfg) == ESP_OK && esp_wifi_set_storage(WIFI_STORAGE_RAM) == ESP_OK &&
           esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifiEvent, nullptr) == ESP_OK &&
           esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifiEvent, nullptr) == ESP_OK;
#endif
}

bool persist(const Profile &p) {
    auto data = profileData(p);
    return store && !data.empty() &&
           nvs_set_blob(store, "profile", data.data(), data.size()) == ESP_OK &&
           nvs_commit(store) == ESP_OK;
}

Profile savedProfile() {
    Profile p;
    size_t len = 0;
    if (store && nvs_get_blob(store, "profile", nullptr, &len) == ESP_OK && len && len <= 16384) {
        Text data(len, '\0');
        if (nvs_get_blob(store, "profile", data.data(), &len) == ESP_OK)
            parseProfile(data, p, true);
    }
    return p;
}

bool forget() {
    auto err = nvs_erase_key(store, "profile");
    return (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) && nvs_commit(store) == ESP_OK;
}

bool readProgress(const Text &path, Progress &progress) {
    size_t len = sizeof(progress);
    return store &&
           nvs_get_blob(store, ("p" + digest(path).substr(0, 14)).c_str(), &progress, &len) == ESP_OK &&
           len == sizeof(progress);
}
bool writeProgress(const Text &path, const Progress &progress) {
    return store &&
           nvs_set_blob(store, ("p" + digest(path).substr(0, 14)).c_str(), &progress,
                        sizeof(progress)) == ESP_OK &&
           nvs_commit(store) == ESP_OK;
}

void wifiOff() {
    if (started) {
        esp_wifi_stop();
        started = false;
    }
}

Text setup(Profile &p) {
    wifi_config_t cfg{};
    cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
    cfg.ap.max_connection = 1;
    cfg.ap.channel = 6;
    if (esp_wifi_set_mode(WIFI_MODE_APSTA) != ESP_OK)
        return "Hotspot unavailable";
    // Enable the hardware entropy source before generating the one-use network key.
    bootloader_random_enable();
    uint8_t bytes[20];
    esp_fill_random(bytes, sizeof(bytes));
    bootloader_random_disable();
    Text name = "Enve-Pocket-", key;
    const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    for (size_t i = 0; i < sizeof(bytes); i++)
        (i < 4 ? name : key) += alphabet[bytes[i] & 31];
    memcpy(cfg.ap.ssid, name.data(), name.size());
    memcpy(cfg.ap.password, key.data(), key.size());
    cfg.ap.ssid_len = name.size();
    xEventGroupClearBits(events, joined | submitted);
    if (esp_wifi_set_config(WIFI_IF_AP, &cfg) != ESP_OK || esp_wifi_start() != ESP_OK)
        return "Hotspot unavailable";
    started = true;
    httpd_config_t options = HTTPD_DEFAULT_CONFIG();
    options.stack_size = 12288;
    // Keep setup off the home LAN while the station fetches shelves.
    options.open_fn = [](httpd_handle_t, int sock) -> esp_err_t {
        sockaddr_storage addr{};
        socklen_t size = sizeof(addr);
        if (getsockname(sock, reinterpret_cast<sockaddr *>(&addr), &size) != 0)
            return ESP_FAIL;
        if (addr.ss_family == AF_INET)
            return reinterpret_cast<sockaddr_in *>(&addr)->sin_addr.s_addr == inet_addr("192.168.4.1")
                       ? ESP_OK
                       : ESP_FAIL;
        if (addr.ss_family == AF_INET6) {
            auto &ip = reinterpret_cast<sockaddr_in6 *>(&addr)->sin6_addr;
            if (IN6_IS_ADDR_V4MAPPED(&ip) && !memcmp(ip.s6_addr + 12, "\xc0\xa8\x04\x01", 4))
                return ESP_OK;
        }
        return ESP_FAIL;
    };
    options.max_open_sockets = 4;
    options.lru_purge_enable = true;
    options.recv_wait_timeout = 4;
    httpd_handle_t server = nullptr;
    if (httpd_start(&server, &options) != ESP_OK) {
        wifiOff();
        return "Setup unavailable";
    }
    Pairing pair(p);
    auto add = [&](const char *uri, httpd_method_t method) {
        httpd_uri_t route{};
        route.uri = uri;
        route.handler = handle;
        route.user_ctx = &pair;
        route.method = method;
        return httpd_register_uri_handler(server, &route) == ESP_OK;
    };
#ifdef ENVE_CROSSPOINT
    if (!add("/reader", HTTP_GET) || !add("/reader", HTTP_POST)) {
        httpd_stop(server);
        wifiOff();
        return "Companion unavailable";
    }
#endif
    if (!add("/", HTTP_GET) || !add("/", HTTP_POST) || !add("/networks", HTTP_GET) ||
        !add("/linked", HTTP_GET) || !add("/shelves", HTTP_POST) || !add("/shelves/status", HTTP_POST)) {
        httpd_stop(server);
        wifiOff();
        return "Setup unavailable";
    }
    showSetup(name, key, false);
    bool displayingUrl = false;
    auto until = esp_timer_get_time() + 600000000;
    Text message = "Setup timed out";
    int64_t downSince = 0;
    while (esp_timer_get_time() < until) {
        auto state = xEventGroupWaitBits(events, submitted, pdFALSE, pdFALSE, pdMS_TO_TICKS(100));
        if (state & submitted) {
            message.clear();
            vTaskDelay(pdMS_TO_TICKS(900));
            break;
        }
        if (pair.step == Step::Requested) {
            pair.step = Step::Joining;
            vTaskDelay(pdMS_TO_TICKS(450));
            auto problem = connectWifi(p, true);
            if (problem.empty()) {
                pair.step = Step::SigningIn;
                problem = loadShelves(p, pair.shelves, [&] {
                    pair.step = Step::SignedIn;
                    ESP_LOGI("pocket", "Grimmory sign-in verified");
                });
                if (!problem.empty() && pair.step == Step::SignedIn)
                    problem = "Signed in to Grimmory, but shelves could not load. " + problem;
            } else {
                problem += ". Grimmory sign-in was not checked.";
            }
            p.password.clear();
            if (problem.empty()) {
                if (!p.shelfId && !p.shelf.empty()) {
                    for (const auto &option : pair.shelves) {
                        if (option.name == p.shelf) {
                            p.shelfId = option.id;
                            break;
                        }
                    }
                }
                pair.result = shelfOptions(pair.shelves);
                ESP_LOGI("pocket", "Grimmory shelf lookup ready: %u choices",
                         unsigned(pair.shelves.size()));
            } else {
                pair.result = problem;
                ESP_LOGW("pocket", "Shelf lookup: %s", problem.c_str());
            }
            esp_wifi_disconnect();
            pair.step = problem.empty() ? Step::Ready : Step::Failed;
            continue;
        }
        if (cancelRequested()) {
            message = "Setup cancelled";
            break;
        }
#ifdef ENVE_CROSSPOINT
        if (!downHeld())
#else
        if (gpio_get_level(gpio_num_t(PIN_BTN_DOWN)))
#endif
            downSince = 0;
        else if (!downSince)
            downSince = esp_timer_get_time();
        else if (esp_timer_get_time() - downSince > 4000000) {
            message = forget() ? "Sign-in forgotten" : "Could not forget";
            break;
        }
        if (bool(state & joined) != displayingUrl) {
            displayingUrl = !displayingUrl;
            showSetup(name, key, displayingUrl);
        }
    }
    httpd_stop(server);
    wifiOff();
    return message;
}

Text connectWifi(const Profile &p, bool pairing) {
    if (!pairing)
        report("Connecting", "Joining Wi-Fi");
    wifi_config_t cfg{};
    memcpy(cfg.sta.ssid, p.ssid.data(), p.ssid.size());
    memcpy(cfg.sta.password, p.wifiKey.data(), p.wifiKey.size());
    cfg.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    cfg.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    cfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    cfg.sta.pmf_cfg.capable = true;
    cfg.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    if ((!pairing && esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK) ||
        esp_wifi_set_config(WIFI_IF_STA, &cfg) != ESP_OK || (!pairing && esp_wifi_start() != ESP_OK))
        return "Wi-Fi unavailable";
    started = true;
    for (int attempt = 0; attempt < 2; attempt++) {
        xEventGroupClearBits(events, online | failed);
        if (esp_wifi_connect() != ESP_OK)
            return "Check Wi-Fi settings";
        auto bits = xEventGroupWaitBits(events, online | failed, pdTRUE, pdFALSE, pdMS_TO_TICKS(17000));
        if (bits & online) {
            ESP_LOGI("pocket", "Wi-Fi connected");
            if (p.url.rfind("https://", 0) == 0 && time(nullptr) < 1735689600) {
                esp_sntp_config_t ntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
                if (esp_netif_sntp_init(&ntp) != ESP_OK)
                    return "Clock unavailable";
                auto status = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(15000));
                esp_netif_sntp_deinit();
                if (status != ESP_OK)
                    return "Check internet for clock";
            }
            return {};
        }
        if (!(bits & failed)) {
            wifi_ap_record_t ap{};
            if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK)
                return "Wi-Fi connection timed out";
            // lwIP backs off after declining a lease that failed its address conflict check.
            auto conflict = esp_netif_tcpip_exec([](void *) -> esp_err_t {
                auto *iface = netif_get_by_index(esp_netif_get_netif_impl_index(station));
                auto *lease = iface ? netif_dhcp_data(iface) : nullptr;
                return lease && lease->state == DHCP_STATE_BACKING_OFF ? ESP_OK : ESP_FAIL;
            }, nullptr);
            if (conflict == ESP_OK)
                return pairing ? "Wi-Fi connected, but the IP address is in use. Reserve a different address for enve-pocket in your router"
                               : "Wi-Fi address conflict";
            return pairing ? "Wi-Fi connected, but Pocket did not receive an IP address. Check DHCP on your router"
                           : "No IP address";
        }
        ESP_LOGW("pocket", "Wi-Fi join failed, reason %u", unsigned(disconnectReason.load()));
    }
    if (pairing) {
        switch (disconnectReason.load()) {
        case WIFI_REASON_AUTH_FAIL:
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_HANDSHAKE_TIMEOUT:
            return "Wi-Fi authentication failed. Check your home Wi-Fi password";
        case WIFI_REASON_NO_AP_FOUND:
        case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
            return "Home Wi-Fi out of range or unavailable. Rescan for a 2.4 GHz network";
        case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
            return "Incompatible Wi-Fi security. Choose a WPA2 or WPA3 personal network";
        default:
            return "Could not join home Wi-Fi. Check the 2.4 GHz network and Wi-Fi password";
        }
    }
    return "Check 2.4 GHz Wi-Fi";
}

int request(const Text &url, const Text &token, const Text &body, Text &response, Download *file) {
    if (cancelRequested())
        return -4;
    esp_http_client_config_t cfg{};
    cfg.url = url.c_str();
    cfg.timeout_ms = 15000;
    cfg.disable_auto_redirect = true;
    cfg.max_authorization_retries = -1;
    cfg.buffer_size = 4096;
    cfg.buffer_size_tx = 4096;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    auto client = esp_http_client_init(&cfg);
    if (!client)
        return -1;
    auto perform = [&]() -> int {
        if (!token.empty() &&
            esp_http_client_set_header(client, "Authorization", ("Bearer " + token).c_str()) != ESP_OK)
            return -1;
        esp_http_client_set_header(client, "Accept-Encoding", "identity");
        if (!body.empty()) {
            esp_http_client_set_method(client, HTTP_METHOD_POST);
            esp_http_client_set_header(client, "Content-Type", "application/json");
        }
        if (esp_http_client_open(client, body.size()) != ESP_OK) {
            int code = 0, flags = 0;
            esp_http_client_get_and_clear_last_tls_error(client, &code, &flags);
            return flags ? -5 : -1;
        }
        if (!body.empty() && esp_http_client_write(client, body.data(), body.size()) != int(body.size()))
            return -1;
        auto size = esp_http_client_fetch_headers(client);
        int status = esp_http_client_get_status_code(client);
        if (size < 0)
            return -1;
        if (status < 200 || status >= 300 || status == 204)
            return status;
        size_t cap = file ? 64 * 1024 * 1024 : 512 * 1024;
        if (size > int64_t(cap))
            return -2;
        char buffer[4096];
        auto limit = esp_timer_get_time() + 240000000;
        size_t total = 0;
        for (;;) {
            if (cancelRequested())
                return -4;
            if (esp_timer_get_time() > limit)
                return -1;
            int n = esp_http_client_read(client, buffer, sizeof(buffer));
            if (n < 0)
                return -1;
            if (!n)
                break;
            total += n;
            if (total > cap)
                return -2;
            if (!file)
                response.append(buffer, n);
#ifdef ENVE_CROSSPOINT
            else if (file->write(buffer, n) != size_t(n))
#else
            else if (fwrite(buffer, 1, n, file) != size_t(n))
#endif
                return -3;
        }
        if (!esp_http_client_is_complete_data_received(client))
            return -1;
        return status;
    };
    int status = perform();
    if (status < 200 || status >= 300)
        ESP_LOGW("pocket", "HTTP request failed: %d", status);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return status;
}
} // namespace pocket
