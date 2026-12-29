#pragma once
#include <esp_http_server.h>
#include <string>

namespace pocket {
bool downHeld();
bool isEpub(const std::string &path);
esp_err_t manageReader(httpd_req_t *req);
}
