#pragma once
#include "ac_pack_paths.hpp"
#include "music_decoder.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace Music {
namespace fs = std::filesystem;
// US XA extents (both AC revisions and both Arena discs). Eight interleaved
// stereo streams per bank. Live Undub removes only AC bank 1 padding.
struct Bank {
    unsigned start, count;
};
constexpr Bank banks[3][4] = {{{124, 22672}, {22796, 20960}},
                              {{128, 22672}, {22800, 20960}},
                              {{144, 24752}, {24896, 26536}, {51432, 30824}, {82256, 23392}}};
// Raven's Nest is sequenced on the SPU. Place it after the last XA bank
// so Arena keeps all 32 disc slots and their existing save-state indices.
constexpr int nest(int game) { return game == 2 ? 32 : 16; }
constexpr int slots(int game) { return nest(game) + 1; }
constexpr int maxSlots = slots(2);
inline std::string label(int slot) {
    char name[16];
    std::snprintf(name, sizeof name, "BGM%02d_%02d", slot / 8, slot % 8);
    return name;
}
inline std::string lower(std::string s) {
    for (char &c : s)
        c = char(std::tolower((unsigned char)c));
    return s;
}
inline std::vector<std::string> scan(const fs::path &dir) {
    std::vector<std::string> files;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const auto ext = lower(it->path().extension().u8string());
        if ((ext == ".wav" || ext == ".mp3" || ext == ".ogg" || ext == ".flac") && it->is_regular_file(ec))
            files.push_back(it->path().filename().u8string());
    }
    std::sort(files.begin(), files.end());
    return files;
}

struct Settings {
    bool seamless = true, normalize = false, finish = false, live = true;
    int fade = 0; // milliseconds
    std::array<std::string, maxSlots> title{};

    bool enabled = false, loop = true, shuffle = false, originals = false;
    int volume = 100;
    std::string folder;
    std::array<std::string, maxSlots> choice; // empty = auto, "-" = disc
    void read(const std::string &key, const std::string &value) {
        if (key == "normalize")
            normalize = value == "1";
        else if (key == "seamless")
            seamless = value == "1";
        else if (key == "finish")
            finish = value == "1";
        else if (key == "live")
            live = value == "1";
        else if (key == "fade")
            fade = std::clamp(std::atoi(value.c_str()), 0, 5000);
        else if (key == "enabled")
            enabled = value == "1";
        else if (key == "loop")
            loop = value == "1";
        else if (key == "originals")
            originals = value == "1";
        else if (key == "shuffle")
            shuffle = value == "1";
        else if (key == "volume")
            volume = std::clamp(std::atoi(value.c_str()), 0, 100);
        else if (key == "folder")
            folder = value;
        else
            for (int i = 0; i < maxSlots; ++i) {
                const auto id = label(i);
                if (key == id) choice[i] = value;
                if (key == "title." + id) title[i] = value;
            }
    }
    void save(std::ostream &out, const std::string &prefix) const {
        out << prefix << "normalize=" << normalize << '\n'
            << prefix << "seamless=" << seamless << '\n'
            << prefix << "live=" << live << '\n'
            << prefix << "finish=" << finish << '\n'
            << prefix << "fade=" << fade << '\n';
        out << prefix << "enabled=" << enabled << '\n'
            << prefix << "loop=" << loop << '\n'
            << prefix << "originals=" << originals << '\n'
            << prefix << "shuffle=" << shuffle << '\n'
            << prefix << "volume=" << volume << '\n'
            << prefix << "folder=" << folder << '\n';
        for (int i = 0; i < maxSlots; ++i) {
            if (!title[i].empty()) out << prefix << "title." << label(i) << '=' << title[i] << '\n';
            if (!choice[i].empty()) out << prefix << label(i) << '=' << choice[i] << '\n';
        }
    }
    std::string resolve(int slot, const std::vector<std::string> &files) const {
        const auto &pick = choice[slot];
        if (pick == "-") return {};
        if (!pick.empty()) return std::find(files.begin(), files.end(), pick) == files.end() ? "" : pick;
        const auto stem = lower(label(slot));
        for (auto &f : files)
            if (lower(fs::u8path(f).stem().u8string()) == stem) return f;
        return {};
    }
};

using Decoder = std::unique_ptr<void, decltype(&ac_music_close)>;
// Paths stay relative so the same assignment works in a moved installation.
inline std::vector<std::string> pool(const fs::path &root, const Settings &s, int slot) {
    if (!s.choice[slot].empty()) return {};
    auto entries = scan(root / label(slot));
    for (auto &e : entries)
        e = label(slot) + "/" + e;
    return entries;
}

inline void loadSettings(const fs::path &ini, int game, Settings &s) {
    std::ifstream in(ini);
    std::string line, prefix = "music." + std::to_string(game) + ".";
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto eq = line.find('=');
        if (line.rfind(prefix, 0) == 0 && eq != std::string::npos)
            s.read(line.substr(prefix.size(), eq - prefix.size()), line.substr(eq + 1));
    }
}

// Measure the loudest quarter-second RMS in a bounded intro sample. One
// constant gain per song keeps quiet passages and the game's own fades intact.
inline float gainFor(const fs::path &path) {
    Decoder d(ac_music_open(path.u8string().c_str()), ac_music_close);
    if (!d) return 1;
    int16_t buf[11025 * 2];
    double energy = 0;
    for (int i = 0; i < 48; ++i) {
        unsigned n = ac_music_read(d.get(), buf, 11025);
        if (!n) break;
        double sum = 0;
        for (unsigned j = 0; j < n * 2; ++j)
            sum += double(buf[j]) * buf[j];
        energy = std::max(energy, sum / (n * 2));
    }
    return energy > 1 ? float(std::clamp(4125.0 / std::sqrt(energy), 0.25, 3.0)) : 1.f;
}

struct Song {
    Decoder decoder{nullptr, ac_music_close};
    std::string name;
    fs::file_time_type modified{};
    uint64_t position = 0;
    unsigned cursor = 0;
    float gain = 1;
    bool end = false;
    std::vector<int16_t> buffer;

    unsigned available() const { return unsigned(buffer.size() / 2) - cursor; }
    const int16_t *data() const { return buffer.data() + 2 * cursor; }
    void consume(unsigned n) {
        cursor += n;
        position += n;
    }
    // Look ahead far enough to overlap a transition without decoding the
    // entire song or relying on unreliable compressed-file length estimates.
    void prepare(unsigned need, bool trim) {
        if (available() >= need || end) return;
        if (cursor) {
            buffer.erase(buffer.begin(), buffer.begin() + 2 * cursor);
            cursor = 0;
        }
        while (!end && available() < need) {
            size_t old = buffer.size();
            buffer.resize(old + 8192 * 2);
            unsigned n = ac_music_read(decoder.get(), buffer.data() + old, 8192);
            buffer.resize(old + 2 * n);
            if (!n) {
                end = true;
                if (trim) {
                    unsigned cut = 0;
                    while (available() > 1 && cut < 2048 && std::abs(int(buffer.back())) <= 2 &&
                           std::abs(int(buffer[buffer.size() - 2])) <= 2) {
                        buffer.resize(buffer.size() - 2);
                        ++cut;
                    }
                }
            }
        }
    }
    bool open(const fs::path &root, const std::string &file, const Settings &s) {
        if (file.empty()) return false;
        auto path = root / fs::u8path(file);
        std::error_code ec;
        modified = fs::last_write_time(path, ec);
        if (ec) return false;
        decoder.reset(ac_music_open(path.u8string().c_str()));
        if (!decoder) return false;
        name = file;
        prepare(8193, s.seamless);
        if (!available()) return false;
        if (s.seamless) {
            while (cursor < 2048 && available() > 1 && std::abs(int(data()[0])) <= 2 &&
                   std::abs(int(data()[1])) <= 2)
                ++cursor;
        }
        if (s.normalize) gain = gainFor(path);
        return true;
    }
    // Replaying decoded frames preserves the resampler history on every codec.
    bool skip(uint64_t frames, bool trim) {
        while (frames) {
            prepare(8192, trim);
            if (!available()) return false;
            auto n = unsigned(std::min<uint64_t>(frames, available()));
            consume(n);
            frames -= n;
        }
        return true;
    }
};

class Player {
    using Clock = std::chrono::steady_clock;
    Settings settings;
    void (*overrideSettings)(Settings&) = nullptr;
    int game = -1, active = -1, playing = -1;
    unsigned next = 0, fadeTotal = 0, fadeLeft = 0;
    bool eof = false, ended = false;
    fs::path folder, ini;
    Clock::time_point poll{};
    std::array<std::string, maxSlots> tracks, previous;
    std::array<std::vector<std::string>, maxSlots> pools;
    std::mt19937 rng;
    Song current, tail;

    unsigned fadeFrames() const { return unsigned(settings.fade) * 441 / 10; }

    void catalog(bool initial) {
        const char* dir = std::getenv("AC1_MUSIC_DIR");
        static const char *ids[] = {"armored-core-1.0", "project-phantasma", "master-of-arena"};
        if (!settings.folder.empty()) folder = fs::u8path(settings.folder);
        else if (dir && *dir) folder = fs::u8path(dir);
        else folder = AcPacks::media(ini.parent_path()) / ids[game] / "music";
        auto files = scan(folder);
        if (settings.shuffle) {
            // Stable assignments when polling the same directory.
            auto order = std::mt19937(shuffleSeed);
            std::shuffle(files.begin(), files.end(), order);
        }
        unsigned pick = 0;
        for (int i = 0; i < slots(game); ++i) {
            tracks[i] = settings.shuffle && settings.choice[i].empty() && !files.empty()
                            ? files[pick++ % files.size()]
                            : settings.resolve(i, files);
            if (initial || i == active || i == playing) pools[i] = pool(folder, settings, i);
        }
    }
    unsigned shuffleSeed = 0;

    bool includeOriginal(int slot) const {
        return settings.originals && settings.choice[slot].empty() &&
               (!pools[slot].empty() || !tracks[slot].empty());
    }

    Song select(int slot) {
        auto options = pools[slot];
        // "-" represents the game's live mix, never a filename or a decoder.
        if (includeOriginal(slot)) {
            if (options.empty()) options.push_back(tracks[slot]);
            options.emplace_back("-");
        }
        std::shuffle(options.begin(), options.end(), rng);
        if (options.size() > 1 && options.front() == previous[slot])
            std::swap(options.front(), options.back());
        if (!tracks[slot].empty() && (!pools[slot].empty() || options.empty()))
            options.push_back(tracks[slot]);
        for (auto &file : options) {
            Song song;
            if (file == "-") song.name = file;
            if (file == "-" || song.open(folder, file, settings)) {
                previous[slot] = file;
                std::fprintf(stderr, "Soundtrack: %s -> %s\n", label(slot).c_str(),
                             file == "-" ? "original" : file.c_str());
                return song;
            }
        }
        return {};
    }
    void change(int slot, Song song, unsigned duration) {
        tail = {};
        fadeTotal = fadeLeft = 0;
        if (current.decoder && song.decoder && !ended && duration) {
            current.prepare(duration + 1, settings.seamless);
            song.prepare(duration + 1, settings.seamless);
            duration = std::min(duration, std::min(current.available(), song.available() / 2));
            if (duration) {
                tail = std::move(current);
                fadeTotal = fadeLeft = duration;
            }
        }
        current = std::move(song);
        ended = false;
        playing = slot;
    }

    // Poll only during music. An unrelated edit must not restart the song.
    void refresh(bool force) {
        if (!settings.live) return;
        auto now = Clock::now();
        if (!force && now < poll) return;
        poll = now + std::chrono::seconds(1);
        auto oldRoot = folder;
        bool oldNormalize = settings.normalize;
        Settings fresh;
        loadSettings(ini, game, fresh);
        if (overrideSettings) overrideSettings(fresh);
        if (fresh.enabled) settings = std::move(fresh);
        catalog(false);
        if (active < 0 || playing != active) return;
        auto &list = pools[active];
        bool match = list.empty() ? tracks[active] == current.name
                                  : std::find(list.begin(), list.end(), current.name) != list.end();
        std::error_code ec;
        if (current.name == "-")
            match = includeOriginal(active);
        else if (match && !current.name.empty())
            match = fs::last_write_time(folder / fs::u8path(current.name), ec) == current.modified && !ec;
        if (!match || folder != oldRoot || oldNormalize != settings.normalize)
            change(active, select(active), fadeFrames());
    }

    bool render(int16_t *out, unsigned frames) {
        // The game continues playing underneath replacements. Unmute its
        // current position for one bank cycle. The SPU sequence has no EOF.
        if (current.name == "-") {
            const uint64_t duration = active == nest(game) ? 120ull * 44100
                : uint64_t(banks[game][active / 8].count / 8) * 2352;
            if (!settings.loop || current.position < duration) {
                current.position = std::min(duration, current.position + frames);
                return false;
            }
            change(active, select(active), 0);
        }
        if (!current.decoder) return false;
        while (frames) {
            if (ended) {
                std::fill_n(out, frames * 2, 0);
                return true;
            }
            bool pending = active != playing;
            bool rotate = !pools[active].empty() || includeOriginal(active);
            unsigned overlap = (pending || rotate) ? fadeFrames() : 0;
            if (settings.seamless) overlap = std::max(overlap, 220u);
            if (!pending && !settings.loop) overlap = 0;
            current.prepare(frames + overlap + 2049, settings.seamless);
            unsigned left = current.available();
            if (current.end) overlap = std::min<unsigned>(overlap, unsigned((current.position + left) / 2));
            if (!fadeLeft && current.end && left <= overlap) {
                if (!pending && !settings.loop) {
                    ended = true;
                    continue;
                }
                // Never leave a one-frame song spinning without producing audio.
                auto incoming = select(active);
                if (!incoming.decoder) {
                    change(active, std::move(incoming), 0);
                    return false;
                }
                change(active, std::move(incoming), left);
                continue;
            }
            unsigned count = std::min(frames, left);
            if (fadeLeft)
                count = std::min(count, fadeLeft);
            else if (current.end)
                count = std::min(count, left - overlap);
            if (!count) return false;
            for (unsigned i = 0; i < count; ++i) {
                float old = fadeLeft ? float(fadeLeft - i) / fadeTotal : 0.f;
                for (unsigned c = 0; c < 2; ++c) {
                    unsigned j = i * 2 + c;
                    float sample = current.data()[j] * current.gain * (1 - old);
                    if (fadeLeft) sample += tail.data()[j] * tail.gain * old;
                    out[j] = int16_t(std::clamp(sample, -32768.f, 32767.f));
                }
            }
            if (fadeLeft) {
                tail.consume(count);
                fadeLeft -= count;
                if (!fadeLeft) tail = {};
            }
            current.consume(count);
            frames -= count;
            out += 2 * count;
        }
        return true;
    }

    void start(int slot, unsigned offset, bool transition) {
        active = slot;
        if (settings.live) pools[slot] = pool(folder, settings, slot);
        if (transition && settings.finish && current.decoder && !ended &&
            (!pools[slot].empty() || !tracks[slot].empty()))
            return;
        change(slot, select(slot), transition ? fadeFrames() : 0);
        if (!current.decoder || !offset) return;
        // Legacy save without a music sidecar. Use the XA sector as a cue.
        int16_t discard[4704];
        for (unsigned i = 0; i < offset && !ended; ++i)
            if (!render(discard, 2352)) break;
    }

    // State files contain relative identities only, never paths to open directly.
    bool restoreSong(std::istream &in, Song &song) {
        std::string name;
        uint64_t frame;
        if (!(in >> std::quoted(name) >> frame) || frame > uint64_t(44100) * 86400) return false;
        if (name.empty()) return true;
        if (name == "-") {
            song.name = name;
            song.position = frame;
            return true;
        }
        auto path = fs::u8path(name);
        if (path.is_absolute() || path.has_root_name() || path.filename().empty()) return false;
        auto parent = path.parent_path();
        if (!parent.empty()) {
            int i = 0;
            while (i < slots(game) && parent != label(i))
                ++i;
            if (i == slots(game)) return false;
        }
        auto files = scan(folder / parent);
        if (std::find(files.begin(), files.end(), path.filename().u8string()) == files.end()) return false;
        return song.open(folder, name, settings) && song.skip(frame, settings.seamless);
    }

  public:
    const Settings& options() const { return settings; }
    void updateOptions() {
        if (!overrideSettings) return;
        bool oldShuffle = settings.shuffle;
        overrideSettings(settings);
        if (game >= 0 && oldShuffle != settings.shuffle) catalog(true);
    }
    void init(void (*apply)(Settings&) = nullptr) {
        overrideSettings = apply;
        const char *env = std::getenv("AC1_MUSIC");
        if (!env || *env < '0' || *env > '2' || env[1] != '|') return;
        ini = fs::u8path(env + 2);
        int index = env[0] - '0';
        loadSettings(ini, index, settings);
        if (overrideSettings) overrideSettings(settings);
        if (const char* enabled = std::getenv("AC1_RL_MUSIC"); enabled && std::getenv("RECOMPLAUNCHER_DATA"))
            settings.enabled = std::string_view(enabled) == "on";
        if (!settings.enabled) return;
        rng.seed(unsigned(Clock::now().time_since_epoch().count()));
        shuffleSeed = rng();
        game = index;
        catalog(true);
        poll = Clock::now() + std::chrono::seconds(1);
    }
    bool menuEnabled() const { return game >= 0; }

    bool menu(int16_t *pcm, unsigned frames) {
        if (!menuEnabled()) return false;
        bool entering = active != nest(game);
        refresh(entering);
        if (entering) start(nest(game), 0, false);
        if (!render(pcm, frames)) return false;
        for (unsigned i = 0; i < frames * 2; ++i)
            pcm[i] = int16_t(pcm[i] * settings.volume / 100);
        return true;
    }

    void leaveMenu() {
        if (menuEnabled() && active == nest(game)) {
            change(-1, {}, 0);
            active = -1;
        }
    }

    void mix(unsigned lba, unsigned ch, bool last, int16_t *pcm, unsigned frames) {
        if (game < 0 || ch >= 8 || frames != 2352) return;
        for (int b = 0; b < nest(game) / 8; ++b) {
            auto bank = banks[game][b];
            unsigned rel = lba - bank.start;
            if (rel >= bank.count || rel % 8 != ch) continue;
            int slot = b * 8 + int(ch);
            leaveMenu();
            bool changed = slot != active;
            refresh(changed);
            if (changed || (lba != next && !(eof && rel < 8))) start(slot, rel / 8, changed && active >= 0);
            next = lba + 8;
            eof = last;
            int16_t temp[4704];
            if (render(temp, frames)) std::copy_n(temp, frames * 2, pcm);
            if (settings.volume != 100)
                for (unsigned i = 0; i < frames * 2; ++i)
                    pcm[i] = int16_t(pcm[i] * settings.volume / 100);
            return;
        }
    }

    // Bind the sidecar to this specific save even when another save of the
    // same size is later copied over it. This is a mismatch check only.
    static uint64_t stateId(const fs::path &path) {
        std::ifstream in(path, std::ios::binary);
        uint64_t hash = 14695981039346656037ULL;
        char buf[16384];
        while (in) {
            in.read(buf, sizeof buf);
            for (std::streamsize i = 0; i < in.gcount(); ++i)
                hash = (hash ^ static_cast<unsigned char>(buf[i])) * 1099511628211ULL;
        }
        return in.eof() ? hash : 0;
    }
    void state(const char *path, bool save) {
        if (!path || !*path) return;
        auto side = fs::u8path(path);
        side += ".music";
        std::error_code ec;
        if (save) fs::remove(side, ec);
        if (game < 0) return;
        if (save && (active < 0 || (!current.decoder && current.name != "-"))) return;
        auto id = stateId(fs::u8path(path));
        if (!id) return;
        if (save) {
            std::ofstream out(side);
            out << "ACM1 " << game << ' ' << id << ' ' << active << ' ' << playing << ' ' << next << ' '
                << eof << ' ' << ended << ' ' << fadeTotal << ' ' << fadeLeft << ' ' << shuffleSeed << '\n'
                << std::quoted(current.name) << ' ' << current.position << '\n'
                << std::quoted(tail.name) << ' ' << tail.position << '\n'
                << rng << '\n';
            if (!out.flush()) std::fprintf(stderr, "Soundtrack: failed to save playback position\n");
            return;
        }
        active = playing = -1;
        current = {};
        tail = {};
        fadeLeft = fadeTotal = 0;
        ended = eof = false;
        if (fs::file_size(side, ec) > 32768 || ec) return;
        std::ifstream in(side);
        int g, a, p;
        unsigned n, total, left, seed;
        bool last, done;
        uintmax_t stored;
        std::string magic;
        Song song, old;
        std::mt19937 generator;
        if (!(in >> magic >> g >> stored >> a >> p >> n >> last >> done >> total >> left >> seed) ||
            magic != "ACM1" || stored != id || g != game || a < 0 || a >= slots(game) || p < 0 ||
            p >= slots(game) || total > 220500 || left > total || !restoreSong(in, song) ||
            (!song.decoder && (song.name != "-" || a != p || left || !includeOriginal(a))) ||
            !restoreSong(in, old) || !(in >> generator))
            return;
        if (left) {
            if (!old.decoder) return;
            old.prepare(left, settings.seamless);
            song.prepare(left, settings.seamless);
            if (old.available() < left || song.available() < left) return;
        }
        shuffleSeed = seed;
        rng = generator;
        catalog(true);
        active = a;
        playing = p;
        next = n;
        eof = last;
        ended = done;
        fadeTotal = total;
        fadeLeft = left;
        previous[p] = song.name;
        current = std::move(song);
        tail = std::move(old);
        std::fprintf(stderr, "Soundtrack: restored %s at frame %llu\n", current.name.c_str(),
                     (unsigned long long)current.position);
    }
};
} // namespace Music
