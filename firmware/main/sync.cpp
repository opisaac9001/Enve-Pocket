#include "sync.hpp"
#ifdef ENVE_CROSSPOINT
#include "PocketBridge.h"
#endif
#include <algorithm>
#include <cstring>
#include <sys/stat.h>
#include <cerrno>
#ifdef ESP_PLATFORM
#include "mbedtls/sha256.h"
#include "esp_log.h"
#else
#include <CommonCrypto/CommonDigest.h>
#endif

namespace pocket {
Text digest(const Text &data) {
    uint8_t hash[32];
#ifdef ESP_PLATFORM
    mbedtls_sha256(reinterpret_cast<const uint8_t *>(data.data()), data.size(), hash, 0);
#else
    CC_SHA256(data.data(), CC_LONG(data.size()), hash);
#endif
    char out[33];
    for (int i = 0; i < 16; i++)
        snprintf(out + 2 * i, 3, "%02x", hash[i]);
    return out;
}
Text encode(cJSON *obj) {
    char *p = cJSON_PrintUnformatted(obj);
    Text result = p ? p : "";
    cJSON_free(p);
    return result;
}

Text parseProfile(const Text &data, Profile &out, bool saved) {
    auto doc = json(cJSON_Parse(data.c_str()));
    auto p = doc.get();
    if (!p || data.find("\\u0000") != Text::npos)
        return "Invalid form";
    Profile next{value(p, "ssid"),     value(p, "wifiKey"),  value(p, "url"),
                 value(p, "username"), value(p, "password"), value(p, "shelf"),
                 value(p, "refresh"),  value(p, "account"),  value(p, "access")};
    if (next.ssid.empty() || next.ssid.size() > 32 || next.wifiKey.size() < 8 ||
        next.wifiKey.size() > 63)
        return "Check Wi-Fi name and password (8 to 63 bytes)";
    auto &url = next.url;
    while (!url.empty() && url.back() == '/')
        url.pop_back();
    if (url.size() >= 7 && url.compare(url.size() - 7, 7, "/api/v1") == 0)
        url.resize(url.size() - 7);
    bool tls = url.rfind("https://", 0) == 0;
    size_t start = tls ? 8 : 7;
    if ((!tls && url.rfind("http://", 0) != 0) || url.size() <= start || url.size() > 300 ||
        url[start] == '/' || url.find_first_of("@?#\\") != Text::npos ||
        std::any_of(url.begin(), url.end(), [](unsigned char c) { return c <= 32 || c >= 127; }))
        return "Use the Grimmory server root URL";
    if (saved) {
        auto shelfId = field(p, "shelfId");
        if (shelfId) {
            if (!cJSON_IsNumber(shelfId) || shelfId->valueint <= 0 ||
                shelfId->valueint != shelfId->valuedouble)
                return "Invalid shelf";
            next.shelfId = shelfId->valueint;
        }
        if (!next.shelfId && next.shelf.empty())
            return "Choose a shelf";
        next.password.clear();
        if (next.account.size() != 32 ||
            next.account.find_first_not_of("0123456789abcdef") != Text::npos || next.refresh.empty())
            return "Sign in again";
    } else {
        next.shelf.clear();
        next.account.clear();
        next.access.clear();
        next.refresh.clear();
        if (next.username.empty() || next.password.empty() || next.username.size() > 160 ||
            next.password.size() > 512)
            return "Check Grimmory login";
        if (!tls && !cJSON_IsTrue(field(p, "allowHttp")))
            return "Confirm trusted HTTP network";
    }
    out = std::move(next);
    return {};
}

Text profileData(const Profile &p) {
    auto data = json(cJSON_CreateObject());
    const std::pair<const char *, const Text *> items[] = {
        {"ssid", &p.ssid},     {"wifiKey", &p.wifiKey}, {"url", &p.url},        {"shelf", &p.shelf},
        {"access", &p.access}, {"refresh", &p.refresh}, {"account", &p.account}};
    for (auto pair : items)
        cJSON_AddStringToObject(data.get(), pair.first, pair.second->c_str());
    if (p.shelfId)
        cJSON_AddNumberToObject(data.get(), "shelfId", p.shelfId);
    return encode(data.get());
}

static int id(cJSON *obj) {
    auto n = field(obj, "id");
    return cJSON_IsNumber(n) && n->valueint > 0 && n->valuedouble == n->valueint ? n->valueint : 0;
}
static Text error(int code) {
    switch (code) {
    case 401:
        return "Sign in again from phone";
    case 403:
        return "Check book permissions";
    case 404:
        return "Check URL or book";
    case -2:
        return "Response too large";
    case -3:
        return "Check SD space";
    case -4:
        return "Request cancelled";
    case -5:
        return "Check time or certificate";
    default:
        return code > 0 ? "Server error " + std::to_string(code) : "Check server or Wi-Fi";
    }
}
class Session {
    Profile &p;
    Text token, root;
    int processed = 0, skipped = 0;
    Text call(Text path, Json &document, Text body = {}, Download *file = nullptr) {
        Text data;
        int code = request(p.url + "/api/v1/" + path, token, body, data, file);
        if (path == "auth/login") {
            if (code == 401)
                return "Grimmory rejected the username or password. Check both and try again.";
            if (code == 403)
                return "Grimmory blocked password sign-in. Check whether your server requires SSO.";
            if (code == 429)
                return "Too many sign-in attempts. Wait before trying again.";
            if (code == 404 || (code >= 300 && code < 400))
                return "Sign-in unavailable. Check the Grimmory server address.";
            if (code == -1)
                return "Could not reach Grimmory. Check the server address and Wi-Fi.";
        }
        if (code < 200 || code >= 300)
            return error(code);
        if (!file && !data.empty())
            document = json(cJSON_Parse(data.c_str()));
        if (!file && body.empty() && !document)
            return "Invalid server response";
        return {};
    }

    Text login() {
        bool first = p.refresh.empty();
        auto user = json(nullptr);
        token = p.access;
        if (!first && !token.empty()) {
            Text data;
            int status = request(p.url + "/api/v1/users/me", token, {}, data, nullptr);
            if (status == 200) {
                user = json(cJSON_Parse(data.c_str()));
                if (!user)
                    return "Invalid server response";
            } else if (status != 401)
                return error(status);
        }
        if (!user) {
            token.clear();
            auto auth = json(cJSON_CreateObject());
            if (first) {
                cJSON_AddStringToObject(auth.get(), "username", p.username.c_str());
                cJSON_AddStringToObject(auth.get(), "password", p.password.c_str());
            } else
                cJSON_AddStringToObject(auth.get(), "refreshToken", p.refresh.c_str());
            auto reply = json(nullptr);
            auto err = call(first ? "auth/login" : "auth/refresh", reply, encode(auth.get()));
            p.password.clear();
            if (!err.empty())
                return err;
            token = value(reply.get(), "accessToken");
            auto refresh = value(reply.get(), "refreshToken");
            if (token.empty() || token.find_first_of("\r\n") != Text::npos || (first && refresh.empty()))
                return first ? "Could not verify sign-in. Check the server address and password login settings."
                             : "Sign in again from phone";
            p.access = token;
            if (!refresh.empty())
                p.refresh = refresh;
            if (!first && !persist(p))
                return "Cannot save sign-in";
            err = call("users/me", user);
            if (!err.empty())
                return err;
        }
        if (!id(user.get()))
            return "Unknown account";
        auto key = digest(p.url + "#" + std::to_string(id(user.get())));
        if (!first && p.account != key)
            return "Account changed, reconnect";
        p.account = key;
        return {};
    }

    Text fetch(const Text &path, const Text &url) {
#ifdef ENVE_CROSSPOINT
        if (Storage.exists(path.c_str()))
            return {};
        auto part = path + ".part";
        HalFile file;
        if (!Storage.openFileForWrite("Pocket", part.c_str(), file))
            return "Cannot write to SD";
        auto empty = json(nullptr);
        auto err = call(url + "/download", empty, {}, &file);
        if (!file.close())
            err = "SD write failed";
        if (err.empty() && !isEpub(part))
            err = "Unsupported EPUB";
        if (err.empty() && !Storage.rename(part.c_str(), path.c_str()))
            err = "Cannot save EPUB";
        if (!err.empty())
            Storage.remove(part.c_str());
#else
        struct stat info{};
        if (stat(path.c_str(), &info) == 0)
            return {};
        auto part = path + ".part";
        FILE *file = fopen(part.c_str(), "wb");
        if (!file)
            return "Cannot write to SD";
        auto empty = json(nullptr);
        auto err = call(url + "/download", empty, {}, file);
        if (fclose(file) != 0)
            err = "SD write failed";
        if (err.empty()) {
            Book test;
            if (!test.open(part.c_str(), nullptr, 0) || !test.load(0, 1))
                err = "Unsupported EPUB";
        }
        if (err.empty() && rename(part.c_str(), path.c_str()) != 0)
            err = "Cannot save EPUB";
        if (!err.empty())
            remove(part.c_str());
#endif
        else
            ++downloaded;
        return err;
    }

    Text book(cJSON *item) {
        const auto file = field(item, "primaryFile");
        int bookId = id(item), fileId = id(file);
        if (!bookId || !fileId || value(file, "bookType") != "EPUB") {
            ++skipped;
            return {};
        }
        auto url = "books/" + std::to_string(bookId);
        auto path = root + "/" + std::to_string(bookId) + "-" + std::to_string(fileId) + ".epub";
        auto err = fetch(path, url);
        if (!err.empty())
            return err;
#ifdef ENVE_CROSSPOINT
        // CrossPoint owns progress via KOSync. Never write a second CFI from a shelf refresh.
        return {};
#else
        Progress pos;
        bool known = readProgress(path, pos);
        auto detail = json(nullptr);
        err = call(url, detail);
        if (!err.empty())
            return err;
        if (id(detail.get()) != bookId || id(field(detail.get(), "primaryFile")) != fileId)
            return "Edition changed, retry";
        auto remote = field(detail.get(), "epubProgress");
        auto cfi = value(remote, "cfi"), href = value(remote, "href");
        auto number = field(remote, "percentage");
        double percent = cJSON_IsNumber(number) ? std::clamp(number->valuedouble, 0., 100.) : 0;
        if (remote && !cJSON_IsNull(remote) && cfi.empty() && href.empty() && !cJSON_IsNumber(number))
            return "Unknown reading position";
        auto baseline = digest(!cfi.empty() ? cfi : href + "#" + std::to_string(percent));
        bool changed = baseline != pos.baseline;
        if (known && !changed && !pos.dirty)
            return {};
        Book b;
        if (!b.open(path.c_str(), nullptr, 0))
            return "Cannot open SD book";
        if (pos.dirty) {
            if (!b.load(pos.section, 1) || b.section != int(pos.section) || pos.page >= b.pages.size())
                return "Check local edition";
            b.page = pos.page;
            auto local = b.cfi();
            double chapter = 100. * b.page / b.pages.size();
            double overall = (100. * b.section + chapter) / b.count();
            if (b.section + 1 == int(b.count()) && b.page + 1 == b.pages.size())
                overall = 100.;
            Choice choice = Choice::Local;
            if (changed && cfi != local) {
                choice = resolveConflict(b.title, overall, percent);
                if (choice == Choice::Skip) {
                    ++skipped;
                    return {};
                }
                auto check = json(nullptr);
                err = call(url, check);
                if (!err.empty())
                    return err;
                auto latest = field(check.get(), "epubProgress");
                if (id(field(check.get(), "primaryFile")) != fileId ||
                    ((remote || latest) && !cJSON_Compare(remote, latest, true)))
                    return "Position changed, retry";
            }
            if (choice == Choice::Local && cfi != local) {
                auto body = json(cJSON_CreateObject());
                cJSON_AddNumberToObject(body.get(), "bookId", bookId);
                auto data = cJSON_AddObjectToObject(body.get(), "fileProgress");
                cJSON_AddNumberToObject(data, "bookFileId", fileId);
                cJSON_AddStringToObject(data, "positionData", local.c_str());
                cJSON_AddStringToObject(data, "positionHref", b.href().c_str());
                cJSON_AddNumberToObject(data, "progressPercent", overall);
                cJSON_AddNumberToObject(data, "contentSourceProgressPercent", chapter);
                auto result = json(nullptr);
                err = call("books/progress", result, encode(body.get()));
                if (!err.empty())
                    return err;
                auto verified = json(nullptr);
                err = call(url, verified);
                if (!err.empty())
                    return err;
                if (id(field(verified.get(), "primaryFile")) != fileId ||
                    value(field(verified.get(), "epubProgress"), "cfi") != local)
                    return "Position unconfirmed, retry";
#ifdef ESP_PLATFORM
                ESP_LOGI("pocket", "Grimmory position upload verified");
#endif
                baseline = digest(local);
            }
            changed = choice == Choice::Server;
        }
        if (changed) {
            if (!b.resume(cfi, href, percent))
                return "Cannot open section";
            pos.section = b.section;
            pos.page = b.page;
#ifdef ESP_PLATFORM
            if (!cfi.empty())
                ESP_LOGI("pocket", "Applied Grimmory reading position");
#endif
        }
        pos.dirty = 0;
        memcpy(pos.baseline, baseline.c_str(), 33);
        if (!writeProgress(path, pos))
            return "Position save failed";
        return {};
#endif
    }

  public:
    int downloaded = 0;
    explicit Session(Profile &profile) : p(profile) {}

    Text shelves(std::vector<Shelf> &out, const std::function<void()> &signedIn = {}) {
        auto err = login();
        if (!err.empty())
            return err;
        if (signedIn)
            signedIn();
        auto list = json(nullptr);
        err = call("shelves", list);
        if (!err.empty())
            return err;
        if (!cJSON_IsArray(list.get()))
            return "Invalid shelf list";
        out.clear();
        cJSON *item;
        cJSON_ArrayForEach(item, list.get()) {
            auto name = value(item, "name");
            if (!id(item) || name.empty())
                continue;
            auto count = field(item, "bookCount");
            out.push_back({id(item), name, cJSON_IsNumber(count) ? count->valueint : -1});
        }
        return {};
    }

    Text run(const Text &dir) {
        report("Grimmory", "Signing in");
        std::vector<Shelf> options;
        auto err = shelves(options);
        if (!err.empty())
            return err;
        auto selected = std::find_if(options.begin(), options.end(), [&](const Shelf &item) {
            return p.shelfId ? item.id == p.shelfId : item.name == p.shelf;
        });
        if (selected == options.end())
            return "Shelf missing, reopen setup";
        const int shelf = selected->id;
        if (!p.shelfId || p.shelf != selected->name) {
            p.shelfId = shelf;
            p.shelf = selected->name;
            if (!persist(p))
                return "Cannot save shelf";
        }
        root = dir;
#ifdef ENVE_CROSSPOINT
        if (!Storage.exists(root.c_str()) && !Storage.mkdir(root.c_str()))
            return "Check SD card";
        root += "/" + p.account;
        if (!Storage.exists(root.c_str()) && !Storage.mkdir(root.c_str()))
            return "Cannot open library";
#else
        if (mkdir(root.c_str(), 0775) != 0 && errno != EEXIST)
            return "Check SD card";
        root += "/" + p.account;
        if (mkdir(root.c_str(), 0775) != 0 && errno != EEXIST)
            return "Cannot open library";
#endif
        cJSON *item;
        Text cursor;
        do {
            auto page = json(nullptr);
            auto query =
                "books/page?size=6&facet=file_type%3AEPUB&facet=shelf%3A" + std::to_string(shelf);
            if (!cursor.empty())
                query += "&cursor=" + cursor;
            err = call(query, page);
            if (!err.empty())
                return err;
            auto content = field(page.get(), "content");
            if (!cJSON_IsArray(content))
                return "Check Grimmory version";
            cJSON_ArrayForEach(item, content) {
                if (++processed > 150)
                    return "Shelf exceeds 150 books";
                if (processed == 1 || processed % 5 == 0)
                    report("Syncing shelf", "Book " + std::to_string(processed));
                err = book(item);
                if (err == "Unsupported EPUB") {
                    ++skipped;
                    continue;
                }
                if (!err.empty())
                    return err;
            }
            Text next;
            cJSON_ArrayForEach(item, field(page.get(), "links")) {
                if (value(item, "rel") != "next")
                    continue;
                auto link = value(item, "href");
                auto start = link.find("cursor=");
                if (start == Text::npos)
                    return "Invalid shelf cursor";
                start += 7;
                next = link.substr(start, link.find_first_of("&#", start) - start);
                if (next.empty() || next == cursor || next.size() > 2048 ||
                    next.find_first_not_of(
                        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789%_-.~=+") !=
                        Text::npos)
                    return "Invalid shelf cursor";
            }
            cursor = next;
        } while (!cursor.empty());
        if (!processed)
            return "No EPUBs on shelf";
        if (skipped)
            return std::to_string(skipped) + " skipped";
        return {};
    }
};

Text loadShelves(Profile &profile, std::vector<Shelf> &options, const std::function<void()> &signedIn) {
    return Session(profile).shelves(options, signedIn);
}

Text shelfOptions(const std::vector<Shelf> &shelves) {
    auto list = json(cJSON_CreateArray());
    for (const auto &shelf : shelves) {
        auto item = cJSON_CreateObject();
        cJSON_AddNumberToObject(item, "id", shelf.id);
        cJSON_AddStringToObject(item, "name", shelf.name.c_str());
        if (shelf.books >= 0)
            cJSON_AddNumberToObject(item, "bookCount", shelf.books);
        cJSON_AddItemToArray(list.get(), item);
    }
    return encode(list.get());
}

bool selectShelf(Profile &profile, const std::vector<Shelf> &shelves, int shelfId) {
    for (const auto &item : shelves) {
        if (item.id == shelfId) {
            profile.shelfId = item.id;
            profile.shelf = item.name;
            return true;
        }
    }
    return false;
}

Text sync(Profile &p, const Text &root, int &count) {
    Session session(p);
    auto err = session.run(root);
    count += session.downloaded;
    return err;
}
} // namespace pocket
