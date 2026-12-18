#pragma once
#include <SDL3/SDL.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

// Bounded metadata reads, independent of the decoder. Missing, unsupported or
// truncated tags fall back to the file name. No artwork is decoded.
namespace SongTags {
using View = std::string_view;
inline unsigned number(View data, bool little = false, bool sync = false) {
    unsigned v = 0;
    for (size_t i = 0; i < data.size(); ++i) {
        auto b = static_cast<unsigned char>(data[little ? data.size() - 1 - i : i]);
        v = sync ? (v << 7) | (b & 127) : (v << 8) | b;
    }
    return v;
}
inline std::string text(View s) {
    if (s.empty()) return {};
    unsigned encoding = s.front();
    s.remove_prefix(1);
    if (encoding == 3) return std::string(s);
    const char *from = "ISO-8859-1";
    if (encoding == 1 || encoding == 2) {
        from = "UTF-16BE";
        if (s.substr(0, 2) == "\xff\xfe") {
            from = "UTF-16LE";
            s.remove_prefix(2);
        } else if (s.substr(0, 2) == "\xfe\xff")
            s.remove_prefix(2);
    }
    char *utf = SDL_iconv_string("UTF-8", from, s.data(), s.size());
    std::string result = utf ? utf : "";
    SDL_free(utf);
    return result;
}
struct Tags {
    std::string title, artist;
    void id3(View data) {
        if (data.size() < 10 || (data[3] != 3 && data[3] != 4)) return;
        bool sync = data[3] == 4;
        data = data.substr(10, number(data.substr(6, 4), false, true));
        while (data.size() >= 10 && data[0]) {
            auto key = data.substr(0, 4);
            auto size = number(data.substr(4, 4), false, sync);
            data.remove_prefix(10);
            if (size > data.size()) break;
            if (key == "TIT2") title = text(data.substr(0, size));
            if (key == "TPE1") artist = text(data.substr(0, size));
            data.remove_prefix(size);
        }
    }
    void vorbis(View data) {
        if (data.size() < 8) return;
        auto vendor = number(data.substr(0, 4), true);
        if (vendor > data.size() - 8) return;
        data.remove_prefix(4 + vendor);
        auto count = number(data.substr(0, 4), true);
        data.remove_prefix(4);
        for (unsigned i = 0; i < count && data.size() >= 4; ++i) {
            auto n = number(data.substr(0, 4), true);
            data.remove_prefix(4);
            if (n > data.size()) return;
            auto item = data.substr(0, n);
            if (item.size() >= 6 && SDL_strncasecmp(item.data(), "title=", 6) == 0) title = item.substr(6);
            if (item.size() >= 7 && SDL_strncasecmp(item.data(), "artist=", 7) == 0)
                artist = item.substr(7);
            data.remove_prefix(n);
        }
    }
    void read(View data) {
        if (data.substr(0, 3) == "ID3") id3(data);
        if (data.substr(0, 4) == "OggS") {
            auto pos = data.find("\x03vorbis");
            if (pos != View::npos) vorbis(data.substr(pos + 7));
        }
        if (data.substr(0, 4) == "fLaC") {
            data.remove_prefix(4);
            while (data.size() >= 4) {
                unsigned type = (unsigned char)data.front(), n = number(data.substr(1, 3));
                data.remove_prefix(4);
                if ((type & 127) == 4) {
                    vorbis(data.substr(0, n));
                    break;
                }
                if (type >= 128 || n > data.size()) break;
                data.remove_prefix(n);
            }
        }
        if (data.substr(0, 4) == "RIFF" && data.size() >= 12 && data.substr(8, 4) == "WAVE") {
            data.remove_prefix(12);
            while (data.size() >= 8) {
                auto key = data.substr(0, 4);
                auto n = number(data.substr(4, 4), true);
                data.remove_prefix(8);
                if (n > data.size()) break;
                if (key == "LIST" && n >= 4 && data.substr(0, 4) == "INFO") {
                    data = data.substr(4, n - 4);
                    continue;
                }
                if (key == "INAM") title = data.substr(0, n);
                if (key == "IART") artist = data.substr(0, n);
                data.remove_prefix(n);
                if ((n & 1) && !data.empty()) data.remove_prefix(1);
            }
        }
    }
};
inline std::string display(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    std::string bytes(65536, '\0');
    input.read(bytes.data(), bytes.size());
    bytes.resize(input.gcount());
    Tags tags;
    tags.read(bytes);
    if (tags.title.empty() && input) {
        input.seekg(-128, std::ios::end);
        char tag[128];
        if (input.read(tag, sizeof tag) && View(tag, 3) == "TAG") {
            tags.title = text(std::string(1, 0) + std::string(tag + 3, 30));
            tags.artist = text(std::string(1, 0) + std::string(tag + 33, 30));
        }
    }
    for (auto s : {&tags.title, &tags.artist}) {
        s->resize(s->find('\0') == std::string::npos ? s->size() : s->find('\0'));
        for (auto &c : *s)
            if ((unsigned char)c < 32) c = ' ';
        while (!s->empty() && s->back() == ' ')
            s->pop_back();
    }
    auto file = path.filename().u8string();
    if (tags.title.empty()) return file;
    return file + "  -  " + (tags.artist.empty() ? "" : tags.artist + " - ") + tags.title;
}
} // namespace SongTags
