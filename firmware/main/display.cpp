#include "display.hpp"
#include "qrcodegen.h"
#include <algorithm>
#include <cstdio>

namespace pocket {
struct Glyph {
    unsigned offset;
    uint8_t width;
    int8_t left;
    uint8_t advance;
};
struct Font {
    const Glyph *glyphs;
    const uint8_t *bits;
    int height;
};
#include "fonts.inc"
constexpr auto black = GrayLevel::Black;
constexpr auto white = GrayLevel::White;

int width(Face face, unsigned char code) {
    return fonts[face].glyphs[std::max(32, int(code)) - 32].advance;
}

static int measure(Face face, const Text &text) {
    int result = 0;
    for (unsigned char ch : text)
        result += width(face, ch);
    return result;
}

void Screen::box(int x, int y, int w, int h, int radius, GrayLevel color) {
    for (int row = 0; row < h; row++) {
        int d = std::max(0, radius - std::min(row, h - 1 - row));
        int edge = 0;
        while (edge < radius && (radius - edge) * (radius - edge) + d * d > radius * radius)
            edge++;
        canvas.draw_line(y + row, 479 - x - edge, y + row, 480 - x - w + edge, color);
    }
}

void Screen::bitmap(int x, int y, int w, int h, const uint8_t *bits, GrayLevel color) {
    for (int i = 0; i < w * h; i++) {
        if (bits[i / 8] & (128 >> (i % 8)))
            canvas.draw_pixel(y + i / w, 479 - x - i % w, color);
    }
}

void Screen::text(int x, int y, const Text &value, Face face, int limit, GrayLevel color) {
    const Font &f = fonts[face];
    Text label = value;
    if (measure(face, label) > limit) {
        int available = limit - measure(face, "...");
        size_t end = 0;
        while (end < label.size() && (available -= width(face, label[end])) >= 0)
            end++;
        label.resize(end);
        label += "...";
    }
    for (unsigned char code : label) {
        const Glyph &g = f.glyphs[std::max(32, int(code)) - 32];
        bitmap(x + g.left, y, g.width, f.height, f.bits + g.offset, color);
        x += g.advance;
    }
}

void Screen::ribbon(const Book &book, int y) {
    const double fraction = (book.section + double(book.page) / book.pages.size()) / book.count();
    const bool last = book.section + 1 == int(book.count()) && book.page + 1 == book.pages.size();
    box(32, y, 416, 8, 0);
    box(34, y + 2, 412, 4, 0, white);
    int used = last ? 412 : int(412 * fraction);
    if (used > 0)
        box(34, y + 2, used, 4, 0);
    for (size_t i = 1; i < book.count(); i += (book.count() + 23) / 24) {
        int x = 34 + 412 * i / book.count();
        box(x, y, 2, 8, 0, x < 34 + used ? white : black);
    }
}

void Screen::hearth(const Book &book, size_t selected, size_t books, const Text &status,
                    const Text &notice, bool linked) {
    canvas.clear();
    text(30, 26, "ENVE POCKET", Label, 250);
    text(30, 58, "Hearth", Heading, 300);
    text(301, 73, status, Label, 152);
    box(28, 134, 424, 392, 26);
    box(30, 136, 420, 388, 24, white);
    if (selected == 0)
        bitmap(52, 165, 132, 190, jacket, black);
    else {
        box(52, 165, 132, 190, 8);
        box(62, 175, 112, 170, 4, white);
        box(67, 180, 102, 160, 2);
        text(86, 245, "EPUB", Label, 88, white);
    }
    Text title = book.title;
    for (int line = 0; line < 3 && !title.empty(); line++) {
        auto end = title.size();
        if (line < 2 && measure(Heading, title) > 225) {
            end = 0;
            int left = 224;
            while (end < title.size() && (left -= width(Heading, title[end])) >= 0)
                end++;
            auto space = title.rfind(' ', end);
            if (space != Text::npos && space > 0)
                end = space;
        }
        text(204, 159 + line * 42, title.substr(0, end), Heading, 225);
        title.erase(0, end);
        if (!title.empty() && title.front() == ' ')
            title.erase(0, 1);
    }
    text(205, 296, book.author, Label, 220);
    text(205, 327, selected ? "MicroSD" : "Built in", Label, 220);
    char line[96];
    if (!book.pages.empty()) {
        std::snprintf(line, sizeof(line), "Section %d of %u    /    Page %u of %u", book.section + 1,
                      unsigned(book.count()), unsigned(book.page + 1), unsigned(book.pages.size()));
        text(52, 381, line, Label, 380);
        box(50, 431, 380, 66, 32);
        Text label = book.page || book.section ? "Continue reading" : "Start reading";
        text((480 - measure(Body, label)) / 2, 444, label, Body, 340, white);
    } else
        text(52, 411, "Cannot read this EPUB", Body, 375);
    if (books > 1) {
        std::snprintf(line, sizeof(line), "<     Book %u of %u     >", unsigned(selected + 1),
                      unsigned(books));
        text((480 - measure(Label, line)) / 2, 544, line, Label, 415);
    } else
        text(32, 544, "Read offline or sync a Grimmory shelf", Label, 420);
    text(32, 592, notice.empty() ? (linked ? "Grimmory linked" : "Set up from your phone") : notice,
         Label, 417);
    box(30, 633, 198, 62, 22);
    box(32, 635, 194, 58, 20, white);
    text(69, 650, "Phone setup", Label, 150);
    box(252, 633, 198, 62, 22);
    text(307, 650, "Sync now", Label, 150, white);
    text(32, 717, "Hold Up   Setup        Hold Down   Sync", Label, 420);
    text(32, 751, "AI   Read / Home       Hold AI   Sleep", Label, 420);
}

void Screen::pairing(const Text &name, const Text &key, bool joined) {
    canvas.clear();
    text(32, 30, "ENVE POCKET     /     PHONE SETUP", Label, 420);
    text(32, 84, joined ? "2. Open setup" : "1. Join Pocket Wi-Fi", Heading, 420);
    text(32, 150, joined ? "Scan again or open this address." : "Scan with your phone camera.", Label,
         425);
    auto payload = joined ? Text("http://192.168.4.1/") : "WIFI:T:WPA;S:" + name + ";P:" + key + ";;";
    uint8_t tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(6)], qr[sizeof(tmp)];
    if (qrcodegen_encodeText(payload.c_str(), tmp, qr, qrcodegen_Ecc_MEDIUM, 1, 6, qrcodegen_Mask_AUTO,
                             true)) {
        int n = qrcodegen_getSize(qr), size = 310 / n;
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++)
                if (qrcodegen_getModule(qr, x, y))
                    box(240 - size * n / 2 + x * size, 380 - size * n / 2 + y * size, size, size, 0);
    }
    if (joined) {
        text(32, 573, "http://192.168.4.1", Body, 420);
        text(32, 622, "Stay connected without internet.", Label, 420);
    } else {
        text(32, 573, name, Body, 420);
        text(32, 622, "Password   " + key, Label, 420);
    }
    text(32, 699, "AI   Cancel      /      Closes in 10 minutes", Label, 420);
    text(32, 741, "Hold Down 4s to forget saved sign-in", Label, 420);
}

void Screen::message(const Text &heading, const Text &detail, const Text &sub, const Text &action) {
    canvas.clear();
    text(32, 30, "ENVE POCKET     /     GRIMMORY", Label, 420);
    box(32, 260, 74, 7, 0);
    text(32, 300, heading, Heading, 415);
    text(32, 378, detail, Body, 415);
    text(32, 454, sub, Label, 416);
    text(32, 714, action.empty() ? "AI   Cancel" : action, Label, 420);
}

void Screen::read(const Book &book, const Text &notice) {
    canvas.clear();
    text(30, 15, "<   " + book.title, Label, 420);
    for (auto &line : book.pages[book.page])
        text(32, line.y, line.text, line.face, 416);
    ribbon(book, 733);
    char footer[80];
    std::snprintf(footer, sizeof(footer), "Section %d / %u", book.section + 1, unsigned(book.count()));
    text(32, 752, notice.empty() ? Text(footer) : notice, Label, 240);
    std::snprintf(footer, sizeof(footer), "Page %u / %u", unsigned(book.page + 1),
                  unsigned(book.pages.size()));
    text(448 - measure(Label, footer), 752, footer, Label, 180);
}
} // namespace pocket
