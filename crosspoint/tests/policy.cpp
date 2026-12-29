#include "../native/UpdatePolicy.h"
#include <cassert>

int main() {
    using namespace pocket;
    assert(previewNumber("v0.3.0-preview.1") == 1);
    assert(previewNumber("v0.3.0-preview.12") == 12);
    for (auto version : {"", "v0.4.0", "v0.3.0-preview.", "v0.3.0-preview.03",
                         "v0.3.0-preview.-1", "v0.3.0-preview.123456", "v0.3.0-preview.3/path"})
        assert(!previewNumber(version));
    const std::string hash = "sha256:" + std::string(64, 'b');
    assert(sha256Digest(hash));
    assert(!sha256Digest(hash.substr(1)));
    assert(!sha256Digest(hash.substr(0, 70) + "g"));
    assert(releaseRedirect("https://release-assets.githubusercontent.com/asset"));
    assert(releaseRedirect("https://objects.githubusercontent.com/asset"));
    assert(!releaseRedirect("http://release-assets.githubusercontent.com/asset"));
    assert(!releaseRedirect("https://objects.githubusercontent.com.example.org/asset"));
    assert(!releaseRedirect("https://objects.githubusercontent.com@example.org/asset"));
}
