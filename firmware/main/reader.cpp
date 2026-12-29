#include "reader.hpp"
#include "tinyxml2.h"
#include <algorithm>
#include <cstring>
#include <map>

using namespace tinyxml2;
namespace pocket {
static Text convert(const char *s, std::vector<int> *offsets) {
    int offset = 0;
    Text out;
    const auto *p = reinterpret_cast<const unsigned char *>(s);
    while (*p) {
        unsigned c = *p++;
        if (c >= 128) {
            int n = c >= 240 ? 3 : c >= 224 ? 2 : 1;
            c &= (1u << (6 - n)) - 1;
            while (n-- > 0 && (*p & 192) == 128)
                c = (c << 6) | (*p++ & 63);
        }
        if (offsets && c != 0xad && c != 0xfeff)
            offsets->insert(offsets->end(), c == 0x2026 ? 3 : 1, offset);
        offset += c > 0xffff ? 2 : 1;
        if (c == 0x2018 || c == 0x2019)
            c = '\'';
        if (c == 0x201c || c == 0x201d)
            c = '"';
        if (c == 0x2013 || c == 0x2014)
            c = '-';
        if (c == 0x2026) {
            out += "...";
            continue;
        }
        if (c == 0xad || c == 0xfeff)
            continue;
        if (c < 32 || (c >= 127 && c <= 160))
            c = ' ';
        out += char(c <= 255 ? c : '?');
    }
    if (offsets)
        offsets->push_back(offset);
    return out;
}

Text latin(const char *s) { return convert(s, nullptr); }

static Text step(const XMLElement *el) {
    int index = 2;
    while ((el = el->PreviousSiblingElement()))
        index += 2;
    return "/" + std::to_string(index);
}

static const char *tag(const XMLElement *el) {
    const char *colon = std::strchr(el->Name(), ':');
    return colon ? colon + 1 : el->Name();
}

static const XMLElement *find(const XMLNode *node, const char *name) {
    for (auto el = node->FirstChildElement(); el; el = el->NextSiblingElement()) {
        if (!std::strcmp(tag(el), name))
            return el;
        if (auto match = find(el, name))
            return match;
    }
    return nullptr;
}

static Text resolve(const Text &opf, const char *href) {
    Text path = opf.substr(0, opf.rfind('/') + 1) + href;
    Text out;
    for (size_t i = 0; i < path.size() && path[i] != '#'; i++) {
        if (path[i] == '%' && i + 2 < path.size()) {
            unsigned v;
            if (std::sscanf(path.c_str() + i + 1, "%2x", &v) == 1) {
                out += char(v);
                i += 2;
                continue;
            }
        }
        out += path[i];
    }
    Text result;
    for (size_t start = 0; start < out.size();) {
        const auto end = out.find('/', start);
        auto segment = out.substr(start, end - start);
        if (segment == "..")
            result.erase(result.rfind('/') == Text::npos ? 0 : result.rfind('/'));
        else if (!segment.empty() && segment != ".") {
            if (!result.empty())
                result += '/';
            result += segment;
        }
        if (end == Text::npos)
            break;
        start = end + 1;
    }
    return result;
}

Book::~Book() { mz_zip_reader_end(&archive); }

bool Book::extract(const Text &name, Text &out) {
    int index = mz_zip_reader_locate_file(&archive, name.c_str(), nullptr, MZ_ZIP_FLAG_CASE_SENSITIVE);
    mz_zip_archive_file_stat info{};
    if (index < 0 || !mz_zip_reader_file_stat(&archive, index, &info) || info.m_is_encrypted ||
        !info.m_uncomp_size || info.m_uncomp_size > 384 * 1024)
        return false;
    out.resize(static_cast<size_t>(info.m_uncomp_size));
    return mz_zip_reader_extract_to_mem(&archive, index, out.data(), out.size(), 0);
}

bool Book::open(const char *path, const uint8_t *sample, size_t length) {
    if (archive.m_pState)
        mz_zip_reader_end(&archive);
    archive = {};
    section = 0;
    page = 0;
    pages.clear();
    spine.clear();
    prefixes.clear();
    anchors.clear();
    title.clear();
    author.clear();
    if (path ? !mz_zip_reader_init_file(&archive, path, 0)
             : !mz_zip_reader_init_mem(&archive, sample, length, 0))
        return false;
    Text data;
    XMLDocument doc;
    if (!extract("META-INF/container.xml", data) || doc.Parse(data.c_str()) != XML_SUCCESS)
        return false;
    auto root = find(&doc, "rootfile");
    if (!root || !root->Attribute("full-path"))
        return false;
    Text opf = root->Attribute("full-path");
    if (!extract(opf, data) || doc.Parse(data.c_str()) != XML_SUCCESS)
        return false;
    const auto *manifest = find(&doc, "manifest"), *order = find(&doc, "spine");
    if (!manifest || !order)
        return false;
    if (auto t = find(&doc, "title"); t && t->GetText())
        title = latin(t->GetText());
    if (auto a = find(&doc, "creator"); a && a->GetText())
        author = latin(a->GetText());
    if (title.empty())
        title = "Untitled";
    std::map<Text, Text> entries;
    for (auto el = manifest->FirstChildElement(); el; el = el->NextSiblingElement()) {
        auto type = el->Attribute("media-type"), id = el->Attribute("id"), href = el->Attribute("href");
        if (id && href && type && std::strstr(type, "html"))
            entries.emplace(id, resolve(opf, href));
    }
    Text base = step(order);
    int itemIndex = 0;
    for (auto el = order->FirstChildElement(); el; el = el->NextSiblingElement()) {
        itemIndex += 2;
        auto id = el->Attribute("idref");
        if (!id || el->Attribute("linear", "no"))
            continue;
        auto item = entries.find(id);
        if (item != entries.end()) {
            spine.push_back(item->second);
            prefixes.push_back(base + "/" + std::to_string(itemIndex) + "!");
        }
    }
    return !spine.empty();
}

class Layout {
    Text line, word, lineStart;
    struct Span {
        size_t start;
        Text path;
        int offset;
    };
    std::vector<Span> spans;
    int x = 0, y = 0;
    Face face = Body;
    void flush() {
        if (line.empty())
            return;
        const int h = face == Body ? 35 : 46;
        if (output.empty() || y + h > 654) {
            anchors.push_back(lineStart);
            output.emplace_back();
            y = 0;
        }
        output.back().push_back({std::move(line), y + 63, face});
        line.clear();
        y += h;
        x = 0;
    }
    void space() {
        if (word.empty())
            return;
        int w = 0;
        for (unsigned char c : word)
            w += width(face, c);
        const int gap = width(face, ' ');
        if (x + gap + w > 414)
            flush();
        if (x) {
            line += ' ';
            x += gap;
        }
        size_t span = 0, i = 0;
        for (unsigned char c : word) {
            if (span + 1 < spans.size() && spans[span + 1].start == i)
                span++;
            if (x + width(face, c) > 414)
                flush();
            if (line.empty())
                lineStart =
                    spans[span].path + ":" + std::to_string(spans[span].offset + i - spans[span].start);
            i++;
            line += c;
            x += width(face, c);
        }
        word.clear();
        spans.clear();
    }

  public:
    std::vector<Page> output;
    std::vector<Text> anchors;
    void read(const XMLElement *parent, const Text &path) {
        int index = 0, offset = 0;
        for (auto n = parent->FirstChild(); n; n = n->NextSibling()) {
            if (auto text = n->ToText()) {
                std::vector<int> offsets;
                auto run = convert(text->Value(), &offsets);
                auto key = path + "/" + std::to_string(index + 1);
                for (size_t i = 0; i < run.size(); i++) {
                    if (run[i] == ' ')
                        space();
                    else {
                        if (word.empty() || i == 0 || offsets[i] != offsets[i - 1] + 1)
                            spans.push_back({word.size(), key, offset + offsets[i]});
                        word += run[i];
                    }
                }
                offset += offsets.back();
            } else if (auto e = n->ToElement()) {
                index += 2;
                offset = 0;
                Text name = tag(e);
                if (name == "script" || name == "style" || name == "svg" || e->Attribute("hidden"))
                    continue;
                bool heading = name.size() == 2 && name[0] == 'h' && name[1] >= '1' && name[1] <= '6';
                bool block = heading || name == "p" || name == "br" || name == "div" || name == "li" ||
                             name == "blockquote" || name == "section" || name == "hr";
                Face old = face;
                if (block)
                    finish();
                if (heading)
                    face = Heading;
                read(e, path + "/" + std::to_string(index));
                if (block)
                    finish();
                face = old;
            }
        }
    }
    void finish() {
        space();
        if (!line.empty()) {
            flush();
            y += 12;
        }
    }
};

bool Book::load(int index, int direction, bool last) {
    for (int i = index; i >= 0 && i < int(spine.size()); i += direction) {
        Text xml;
        if (!extract(spine[i], xml))
            return false;
        for (size_t p = 0; (p = xml.find("&nbsp;", p)) != Text::npos; p += 6)
            xml.replace(p, 6, "&#160;");
        XMLDocument doc;
        if (doc.Parse(xml.c_str()) != XML_SUCCESS)
            return false;
        auto body = find(&doc, "body");
        if (!body)
            return false;
        Layout layout;
        layout.read(body, prefixes[i] + step(body));
        layout.finish();
        if (layout.output.empty())
            continue;
        pages = std::move(layout.output);
        anchors = std::move(layout.anchors);
        section = i;
        page = last ? pages.size() - 1 : 0;
        return true;
    }
    return false;
}

static std::vector<int> steps(const Text &value) {
    std::vector<int> parts;
    const char *p = value.c_str();
    while (*p == '/' || *p == ':') {
        char *end;
        long number = strtol(++p, &end, 10);
        if (p == end || number < 0 || number > INT32_MAX)
            return {};
        parts.push_back(int(number));
        p = end;
    }
    if (!parts.empty() && value.find(':') == Text::npos)
        parts.push_back(0);
    return parts;
}

bool Book::resume(Text location, const Text &link, double percent) {
    // Grimmory ranges share a prefix. Resolve the start of the visible passage.
    for (auto i = location.find('['); i != Text::npos; i = location.find('[')) {
        auto end = location.find(']', i);
        if (end == Text::npos)
            return false;
        location.erase(i, end - i + 1);
    }
    auto bang = location.find('!');
    auto begin = location.find('/');
    Text prefix = bang != Text::npos && begin < bang ? location.substr(begin, bang - begin + 1) : "";
    Text target = bang == Text::npos ? "" : location.substr(bang + 1);
    auto comma = target.find(',');
    if (comma != Text::npos)
        target.erase(comma, 1);
    auto path = steps(target);
    auto name = link.substr(0, link.find('#'));
    int chapter = -1;
    for (size_t i = 0; i < spine.size(); i++) {
        if (prefixes[i] == prefix) {
            chapter = i;
            break;
        }
        if (!name.empty() && (spine[i] == name || (spine[i].size() > name.size() &&
                                                   spine[i].compare(spine[i].size() - name.size() - 1,
                                                                    Text::npos, "/" + name) == 0)))
            chapter = i;
    }
    double progress = std::clamp(percent, 0., 100.) * count() / 100.;
    if (chapter < 0)
        chapter = std::min(int(count()) - 1, int(progress));
    if (!load(chapter, 1))
        return false;
    if (!path.empty() && section == chapter) {
        for (size_t i = 1; i < anchors.size(); i++) {
            if (steps(anchors[i].substr(prefixes[section].size())) > path)
                break;
            page = i;
        }
    } else if (prefix.empty() && name.empty())
        page = std::min(pages.size() - 1, size_t(std::max(0., progress - section) * pages.size()));
    return true;
}

bool Book::turn(int delta) {
    if (delta > 0 && page + 1 < pages.size())
        ++page;
    else if (delta < 0 && page > 0)
        --page;
    else
        return load(section + delta, delta, delta < 0);
    return true;
}
} // namespace pocket
