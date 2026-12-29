#pragma once
#include <cstring>
#include <string>

namespace pocket {
constexpr unsigned preview = 2;
constexpr char updateName[] = "Enve-Pocket-Sticky.update.bin";
constexpr size_t maxImage = 0x640000;

inline unsigned previewNumber(const std::string &tag) {
    constexpr char prefix[] = "v0.3.0-preview.";
    if (tag.rfind(prefix, 0) || tag.size() <= strlen(prefix) ||
        tag.size() > strlen(prefix) + 5 || tag[strlen(prefix)] == '0') return 0;
    unsigned number = 0;
    for (size_t i = strlen(prefix); i < tag.size(); ++i) {
        if (tag[i] < '0' || tag[i] > '9') return 0;
        number = 10 * number + (tag[i] - '0');
    }
    return number;
}

inline bool releaseRedirect(const std::string &location) {
    return !location.rfind("https://release-assets.githubusercontent.com/", 0) ||
           !location.rfind("https://objects.githubusercontent.com/", 0);
}

inline bool sha256Digest(const std::string &digest) {
    return digest.size() == 71 && !digest.rfind("sha256:", 0) &&
           digest.find_first_not_of("0123456789abcdef", 7) == std::string::npos;
}
}
