#pragma once
#ifdef ENVE_CROSSPOINT
#include <HalStorage.h>
#include <string>
#include <vector>
namespace pocket {
using Text = std::string;
using Download = HalFile;
}
#else
#include "reader.hpp"
namespace pocket { using Download = FILE; }
#endif
#include "cJSON.h"
#include <functional>
#include <memory>

namespace pocket {
struct Profile {
    Text ssid, wifiKey, url, username, password, shelf, refresh, account, access;
    int shelfId = 0;
    Text folder() const { return account.empty() ? Text{} : "/sdcard/Enve/" + account; }
};
struct Shelf {
    int id;
    Text name;
    int books;
};
struct Progress {
    uint32_t section = 0, page = 0;
    char baseline[33]{};
    uint8_t dirty = 0;
};
using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;
inline Json json(cJSON *node) { return Json(node, cJSON_Delete); }
inline cJSON *field(cJSON *node, const char *key) { return cJSON_GetObjectItemCaseSensitive(node, key); }
inline Text value(cJSON *node, const char *key) {
    auto s = cJSON_GetStringValue(field(node, key));
    return s ? s : "";
}
Text encode(cJSON *node);
Text parseProfile(const Text &data, Profile &out, bool saved);
Text profileData(const Profile &profile);
Text digest(const Text &data);
bool persist(const Profile &profile);
bool readProgress(const Text &path, Progress &progress);
bool writeProgress(const Text &path, const Progress &progress);
enum class Choice { Local, Server, Skip };
Choice resolveConflict(const Text &title, double local, double remote);
void report(const Text &title, const Text &detail);
int request(const Text &url, const Text &token, const Text &body, Text &response, Download *file);
Text loadShelves(Profile &profile, std::vector<Shelf> &shelves,
                 const std::function<void()> &signedIn = {});
Text shelfOptions(const std::vector<Shelf> &shelves);
bool selectShelf(Profile &profile, const std::vector<Shelf> &shelves, int shelfId);
Text sync(Profile &profile, const Text &root, int &downloaded);
} // namespace pocket
