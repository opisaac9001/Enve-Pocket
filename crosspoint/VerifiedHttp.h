#pragma once

#include <esp_crt_bundle.h>
#include <TrustedTime.h>
#include <esp_http_client.h>
#include <cstring>
#include <functional>
#include <string>

namespace pocket {
class VerifiedHttp {
    using Sink = std::function<bool(const uint8_t *, size_t)>;
    esp_http_client_handle_t client = nullptr;
    std::string body, location;
    bool complete = false;
    bool valid = false;

    static esp_err_t event(esp_http_client_event_t *e) {
        if (e->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(e->header_key, "Location"))
            static_cast<VerifiedHttp *>(e->user_data)->location = e->header_value;
        return ESP_OK;
    }

  public:
    VerifiedHttp() = default;
    VerifiedHttp(const VerifiedHttp &) = delete;
    VerifiedHttp &operator=(const VerifiedHttp &) = delete;
    ~VerifiedHttp() { end(); }

    bool begin(const std::string &url) {
        end();
        complete = false;
        body.clear();
        location.clear();
        if (url.rfind("https://", 0) && url.rfind("http://", 0)) return false;
        if (!url.rfind("https://", 0) && !trustedtime::trustedNow() && !trustedtime::syncNow(6000)) return false;
        esp_http_client_config_t config{};
        config.url = url.c_str();
        config.crt_bundle_attach = esp_crt_bundle_attach;
        config.disable_auto_redirect = true;
        config.max_authorization_retries = -1;
        config.timeout_ms = 8000;
        config.buffer_size = 4096;
        config.buffer_size_tx = 4096;
        config.user_agent = "Enve-Pocket/0.3";
        config.event_handler = event;
        config.user_data = this;
        client = esp_http_client_init(&config);
        valid = client != nullptr;
        return valid;
    }

    void end() {
        if (client) esp_http_client_cleanup(client);
        client = nullptr;
    }

    void addHeader(const std::string &name, const std::string &value) {
        if (name.find_first_of("\r\n:") != std::string::npos ||
            value.find_first_of("\r\n") != std::string::npos ||
            esp_http_client_set_header(client, name.c_str(), value.c_str()) != ESP_OK) valid = false;
    }

    int sendRequest(const char *method, const uint8_t *bytes, size_t length, const Sink &sink) {
        if (!valid || !client) return -1;
        const auto verb = !strcmp(method, "PUT") ? HTTP_METHOD_PUT :
                          !strcmp(method, "POST") ? HTTP_METHOD_POST : HTTP_METHOD_GET;
        if (esp_http_client_set_method(client, verb) != ESP_OK ||
            esp_http_client_open(client, length) != ESP_OK) return -1;
        for (size_t written = 0; written < length;) {
            int n = esp_http_client_write(client, reinterpret_cast<const char *>(bytes + written), length - written);
            if (n <= 0) return -1;
            written += n;
        }
        if (esp_http_client_fetch_headers(client) < 0) return -1;
        int status = esp_http_client_get_status_code(client);
        if (status == 204) complete = true;
        if (status < 200 || status >= 300 || status == 204) return status;
        uint8_t data[1536];
        while (true) {
            int n = esp_http_client_read(client, reinterpret_cast<char *>(data), sizeof data);
            if (n < 0 || (n && !sink(data, n))) return -1;
            if (!n) break;
        }
        complete = esp_http_client_is_complete_data_received(client);
        return complete ? status : -1;
    }

    int sendRequest(const char *method, const std::string &payload) {
        return sendRequest(method, reinterpret_cast<const uint8_t *>(payload.data()), payload.size(),
                           [this](const uint8_t *data, size_t len) {
            if (body.size() + len > 32768) return false;
            body.append(reinterpret_cast<const char *>(data), len);
            return true;
        });
    }

    int GET() { return sendRequest("GET", {}); }
    bool responseComplete() const { return complete; }
    const std::string &getString() const { return body; }
    const std::string &redirect() const { return location; }
};
}
