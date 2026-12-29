#include "sync.hpp"
#include <cassert>
#include <curl/curl.h>
#include <iostream>
#include <map>

namespace pocket {
static std::map<Text, Progress> positions;
static Text profile;
static Choice choice = Choice::Skip;
static int conflicts = 0;
bool persist(const Profile &p) {
    profile = profileData(p);
    return true;
}
bool readProgress(const Text &path, Progress &p) {
    auto it = positions.find(path);
    if (it == positions.end())
        return false;
    p = it->second;
    return true;
}
bool writeProgress(const Text &path, const Progress &p) {
    positions[path] = p;
    return true;
}
Choice resolveConflict(const Text &, double, double) {
    conflicts++;
    return choice;
}
void report(const Text &title, const Text &detail) { std::cout << title << " " << detail << std::endl; }

static size_t receive(char *data, size_t a, size_t b, void *ptr) {
    static_cast<Text *>(ptr)->append(data, a * b);
    return a * b;
}
int request(const Text &url, const Text &token, const Text &body, Text &response, FILE *file) {
    auto client = curl_easy_init();
    auto headers = curl_slist_append(nullptr, "Content-Type: application/json");
    if (!token.empty())
        headers = curl_slist_append(headers, ("Authorization: Bearer " + token).c_str());
    curl_easy_setopt(client, CURLOPT_URL, url.c_str());
    curl_easy_setopt(client, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(client, CURLOPT_TIMEOUT, 35L);
    if (!body.empty())
        curl_easy_setopt(client, CURLOPT_POSTFIELDS, body.c_str());
    if (file)
        curl_easy_setopt(client, CURLOPT_WRITEDATA, file);
    else {
        curl_easy_setopt(client, CURLOPT_WRITEFUNCTION, receive);
        curl_easy_setopt(client, CURLOPT_WRITEDATA, &response);
    }
    auto result = curl_easy_perform(client);
    long code = 0;
    curl_easy_getinfo(client, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(client);
    curl_slist_free_all(headers);
    return result == CURLE_OK ? int(code) : -1;
}

void formTest() {
    Profile p;
    Text form =
        R"({"url":"http://example.test/sub/api/v1/","ssid":"Network","wifiKey":"test-123","username":"user","password":"discard","shelf":"Pocket"})";
    assert(!parseProfile(form, p, false).empty());
    form.pop_back();
    form += R"(,"allowHttp":true})";
    assert(parseProfile(form, p, false).empty());
    assert(p.url == "http://example.test/sub");
    assert(profileData(p).find("discard") == Text::npos);
    assert(!p.shelfId && p.shelf.empty());
    p.shelf = "Pocket";
    p.account = Text(32, 'a');
    p.refresh = "saved";
    assert(parseProfile(profileData(p), p, true).empty() && !p.shelfId && p.shelf == "Pocket");
    form.insert(form.find("example"), "user@");
    assert(!parseProfile(form, p, false).empty());
    assert(!parseProfile("{}", p, false).empty());
    std::cout << "Form validation passed" << std::endl;
}
} // namespace pocket

int main(int argc, char **argv) {
    using namespace pocket;
    formTest();
    if (argc < 2)
        return 0;
    Text config;
    std::getline(std::cin, config);
    Profile p;
    assert(parseProfile(config, p, false).empty());
    assert(p.username.rfind("pocketlab", 0) == 0);
    std::vector<Shelf> shelves;
    bool verified = false;
    auto signedIn = [&] { verified = true; };
    if (std::getenv("POCKET_TEST_LOGIN")) {
        assert(p.url.rfind("http://127.0.0.1:", 0) == 0);
        for (const char *expected : {"rejected the username or password", "blocked password sign-in",
                                     "Too many sign-in attempts", "server address", "Server error 503",
                                     "Could not verify sign-in"}) {
            Profile attempt = p;
            auto err = loadShelves(attempt, shelves, signedIn);
            assert(err.find(expected) != Text::npos);
            assert(!verified && profile.empty() && attempt.password.empty() && shelves.empty());
        }
        Profile attempt = p;
        assert(loadShelves(attempt, shelves, signedIn) == "Server error 503");
        assert(verified && profile.empty() && shelves.empty());
        verified = false;
    }
    auto err = loadShelves(p, shelves, signedIn);
    if (!err.empty())
        std::cerr << err << std::endl;
    assert(verified && err.empty() && !shelves.empty() && profile.empty() && p.password.empty());
    auto options = json(cJSON_Parse(shelfOptions(shelves).c_str()));
    assert(cJSON_GetArraySize(options.get()) == int(shelves.size()));
    assert(!selectShelf(p, shelves, 0));
    auto target = json(cJSON_Parse(config.c_str()));
    for (auto &s : shelves) {
        if (s.name == value(target.get(), "shelf")) {
            assert(selectShelf(p, shelves, s.id));
            break;
        }
    }
    assert(p.shelfId > 0 && persist(p));
    assert(parseProfile(profile, p, true).empty() && p.shelfId > 0);
    int count = 0;
    auto run = [&]() {
        auto err = pocket::sync(p, argv[1], count);
        if (!err.empty())
            std::cerr << err << std::endl;
        assert(err.empty());
        assert(parseProfile(profile, p, true).empty());
    };
    run();
    assert(count == 1 && positions.size() == 1);
    auto &[path, progress] = *positions.begin();
    Book book;
    assert(book.open(path.c_str(), nullptr, 0) && book.load(0, 1));
    int first = book.section;
    assert(book.turn(1));
    progress.section = book.section;
    progress.page = book.page;
    progress.dirty = 1;
    run();
    assert(count == 1 && !progress.dirty);
    std::cout << "uploaded " << book.cfi() << std::endl;
    Text line;
    std::getline(std::cin, line);
    assert(line == "next");
    run();
    assert(progress.section == first && progress.page == 0);
    std::cout << "pulled" << std::endl;
    progress.section = book.section;
    progress.page = book.page;
    progress.dirty = 1;
    std::getline(std::cin, line);
    assert(line == "conflict");
    choice = Choice::Server;
    run();
    assert(conflicts == 1 && !progress.dirty);
    if (std::getenv("POCKET_TEST_REFRESH")) {
        std::cout << "Waiting for refresh token activation" << std::endl;
        std::getline(std::cin, line);
        assert(line == "refresh");
        auto previous = p.refresh;
        p.access.clear();
        run();
        assert(p.refresh != previous);
        std::cout << "Rotated token and resumed" << std::endl;
    }
    std::cout << "Conflict kept server position. Download count " << count << std::endl;
}
