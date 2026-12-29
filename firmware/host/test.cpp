#include "display.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
using namespace pocket;

void capture(const Canvas &canvas, const Text &path) {
    std::ofstream image(path, std::ios::binary);
    image << "P4\n480 800\n";
    int ink = 0;
    for (int y = 0; y < 800; y++) {
        uint8_t bits = 0;
        for (int x = 0; x < 480; x++) {
            auto color = (canvas.data()[(479 - x) * canvas.stride() + y / 4] >> (6 - 2 * (y % 4))) & 3;
            assert(color == 0 || color == 3);
            ink += color == 0;
            bits = (bits << 1) | (color == 0);
            if (x % 8 == 7)
                image.put(bits);
        }
    }
    assert(ink > 4000 && ink < 190000 && image.good());
}

void traverse(Book &book) {
    const auto first = book.section;
    std::vector<Text> starts;
    do {
        auto &lines = book.pages.at(book.page);
        assert(!lines.empty());
        for (auto &line : lines) {
            int pixels = 0;
            for (unsigned char c : line.text)
                pixels += width(line.face, c);
            assert(pixels <= 414 && line.y >= 63 && line.y < 720);
        }
        starts.push_back(lines.front().text);
    } while (book.turn(1));
    std::cout << book.title << " - " << starts.size() << " pages, through section " << book.section + 1
              << " of " << book.count() << std::endl;
    assert(book.section + 1 == int(book.count()));
    do {
        assert(!starts.empty() && starts.back() == book.pages.at(book.page).front().text);
        starts.pop_back();
    } while (book.turn(-1));
    assert(starts.empty() && !book.page && book.section == first);
}

int main(int argc, char **argv) {
    Text dir = argv[1];
    std::ifstream file(dir + "sample.epub", std::ios::binary);
    std::vector<uint8_t> data(std::istreambuf_iterator<char>(file), {});
    Book book;
    assert(book.open(nullptr, data.data(), data.size()) && book.load(0, 1));
    assert(book.title == "The Last Light");
    uint8_t frame[96000];
    Canvas canvas(800, 480, frame, sizeof(frame));
    Screen screen(canvas);
    screen.hearth(book, 0, 1, "SD ready");
    capture(canvas, dir + "host/hearth.pbm");
    screen.read(book);
    capture(canvas, dir + "host/page.pbm");
    screen.pairing("Enve-Pocket-ABCD", "ABCD2345ABCDEFGH", false);
    capture(canvas, dir + "host/join.pbm");
    screen.pairing("Enve-Pocket-ABCD", "ABCD2345ABCDEFGH", true);
    capture(canvas, dir + "host/web.pbm");
    assert(book.turn(1));
    auto target = book.cfi();
    auto href = book.href();
    assert(book.turn(-1));
    assert(book.resume(target, href, 0) && book.page == 1);
    auto bang = target.find('!');
    auto range = target.substr(0, bang) + "[id.1]!/4," +
                 target.substr(bang + 3, target.size() - bang - 4) + ",/90/1:1)";
    assert(book.resume(range, "", 0) && book.page == 1);
    assert(book.turn(-1));
    traverse(book);
    assert(!book.open(nullptr, data.data(), 12) && book.pages.empty());
    for (int i = 2; i < argc; i++) {
        assert(book.open(argv[i], nullptr, 0) && book.load(0, 1));
        traverse(book);
    }
}
