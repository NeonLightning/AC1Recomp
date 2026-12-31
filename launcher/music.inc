#include "music_titles.hpp"
#include <map>
// Only seed the built-in folders. A custom folder may be a shared music library.
static fs::path game_pack_folder(int game);
static void ensure_music_guides() {
    for (int index = 0; index <= kGameCount; ++index) {
        const int game = index == kGameCount ? 0 : index;
        const auto dir = AcPacks::media(g_exe_dir) / AcPacks::name(AcCheats::profiles[game].serial,
                                                            index == kGameCount) / "music";
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (ec) continue;
        for (int i = 0; i < Music::slots(game); ++i)
            fs::create_directories(dir / Music::label(i), ec);
        const auto path = dir / "TRACKS.txt";
        if (fs::exists(path, ec) || ec) continue;
        std::ofstream out(path);
        if (!out) continue;
        out << kGames[game].title << " - Custom Soundtrack\n\n"
            << "For automatic matching, put your songs in this folder. Use a matching filename for one "
               "song.\n"
            << "For random songs, put files in the matching slot folder, such as BGM00_00/.\n"
            << "You can replace .mp3 with .flac, .ogg (Vorbis) or .wav.\n"
            << "Leave a slot empty to keep the original music. Turn off shuffle for filename matching.\n"
            << "Use Audio > Custom Soundtrack > Preview original to identify a slot.\n";
        if (game == 2) out << "Both discs use this list.\n";
        for (int slot = 0; slot < Music::slots(game); ++slot) {
            if (slot % 8 == 0) out << '\n';
            if (slot == Music::nest(game)) out << "Raven's Nest main menu and garage\n";
            out << Music::label(slot) << ".mp3\n";
        }
    }
}

// Preview a bounded clip on the launcher device. Never open the game's mixer.
#include "../psxrecomp/runtime/src/music_xa.h"
static SDL_AudioStream *music_stream = nullptr;
static std::string music_status;

static void music_stop() {
    if (music_stream) SDL_DestroyAudioStream(music_stream);
    music_stream = nullptr;
    music_status.clear();
}

static void music_preview(int game, int slot, const fs::path &replacement) {
    music_stop();
    const bool original = replacement.empty();
    SDL_AudioSpec spec{SDL_AUDIO_S16, 2, original ? 37800 : 44100};
    std::vector<int16_t> samples;
    if (original) {
        auto &state = g_state[game];
        const int disc = std::max(0, state.boot - 1);
        PS1::ISOReader image;
        if (disc >= int(state.edit.size()) || !image.Open(state.edit[disc].data())) {
            music_status = "Select a readable disc on the Game tab first.";
            return;
        }
        auto bank = Music::banks[game][slot / 8];
        int32_t left[2]{}, right[2]{};
        uint8_t raw[2352];
        int16_t pcm[2016 * 2];
        for (unsigned i = slot % 8; i < bank.count && samples.size() < 37800 * 2 * 15; i += 8) {
            if (!image.ReadRawSector(bank.start + i, raw) || raw[16] != 1 || raw[17] != slot % 8 ||
                !(raw[18] & 4) || raw[19] != 1)
                break;
            int n = ac_xa_stereo(left, right, raw + 24, pcm);
            samples.insert(samples.end(), pcm, pcm + n * 2);
            if (raw[18] & 128) break;
        }
    } else {
        Music::Decoder decoder(ac_music_open(replacement.u8string().c_str()), ac_music_close);
        samples.resize(44100 * 2 * 15);
        samples.resize(ac_music_read(decoder.get(), samples.data(), 44100 * 15) * 2);
    }
    if (!original && g_music[game].normalize && !samples.empty()) {
        float gain = Music::gainFor(replacement);
        for (auto &sample : samples)
            sample = int16_t(std::clamp(sample * gain, -32768.f, 32767.f));
    }
    if (samples.empty()) {
        music_status = "No playable audio found for this selection.";
        return;
    }
    if (SDL_WasInit(SDL_INIT_AUDIO) || SDL_InitSubSystem(SDL_INIT_AUDIO))
        music_stream =
            SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!music_stream || !SDL_PutAudioStreamData(music_stream, samples.data(), int(samples.size() * 2)) ||
        !SDL_FlushAudioStream(music_stream) || !SDL_ResumeAudioStreamDevice(music_stream)) {
        std::string error = SDL_GetError();
        music_stop();
        music_status = "Preview unavailable. " + error;
        return;
    }
    SDL_SetAudioStreamGain(music_stream, g_music[game].volume / 100.f);
    music_status = original ? "Playing disc audio" : "Playing " + SongTags::display(replacement);
}

static void music_controls(int game) {
    auto &s = g_music[game];
    static int slot = 0, previous = -1;
    static std::vector<std::string> files;
    static fs::path scanned;
    static std::map<std::string, std::string> titles;
    static std::array<std::vector<std::string>, Music::maxSlots> pools;
    static std::string folderError;
    static Uint64 nextScan = 0;
    const auto folder =
        s.folder.empty() ? game_pack_folder(game) / "music" : fs::u8path(s.folder);
    if (previous != game || folder != scanned) {
        music_stop();
        if (previous != game) slot = 0;
        previous = game;
        scanned = folder;
        titles.clear();
        folderError.clear();
        nextScan = 0;
    }
    if (SDL_GetTicks() >= nextScan) {
        nextScan = SDL_GetTicks() + 2000;
        files = Music::scan(folder);
        for (int i = 0; i < Music::slots(game); ++i)
            pools[i] = Music::pool(folder, Music::Settings{}, i);
    }
    auto title = [&](const std::string &file) -> const std::string & {
        auto [it, added] = titles.emplace(file, "");
        if (added) it->second = SongTags::display(folder / fs::u8path(file));
        return it->second;
    };
    heading("BGM", "SOUNDTRACK");
    ImGui::Checkbox("Custom Soundtrack", &s.enabled);
    ImGui::TextWrapped("%s", kGames[game].title);
    if (!s.enabled) note("Preview tracks here. Enable Custom Soundtrack to play them in game.");
    if (ImGui::Button("Choose folder")) {
        auto start = folder.u8string();
        const char *path = tinyfd_selectFolderDialog("Choose music folder", start.c_str());
        if (path && *path) s.folder = path;
    }
    ImGui::SameLine();
    if (ImGui::Button("Refresh")) scanned.clear();
    if (!s.folder.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("Default")) s.folder.clear();
    }
    ImGui::TextWrapped("%s", folder.u8string().c_str());
    ImGui::TextWrapped("%d files found (MP3, FLAC, Ogg Vorbis, WAV)", int(files.size()));
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderInt("##music_volume", &s.volume, 0, 100, "Music volume  %d%%") && music_stream)
        SDL_SetAudioStreamGain(music_stream, s.volume / 100.f);
    ImGui::Checkbox("Loop replacements", &s.loop);
    ImGui::Checkbox("Seamless loops", &s.seamless);
    if (ImGui::IsItemHovered()) tooltip("Trim short silent padding and blend the end into the start.");
    ImGui::Checkbox("Normalize volume", &s.normalize);
    if (ImGui::IsItemHovered())
        tooltip("Match replacement levels using the first 12 seconds of each song.");
    ImGui::Checkbox("Finish song before switching", &s.finish);
    if (ImGui::IsItemHovered())
        tooltip(
            "Wait for this song's ending before switching replacements. The game can still stop music.");
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderInt("##music_fade", &s.fade, 0, 5000, "Crossfade  %d ms");
    ImGui::Checkbox("Live reload", &s.live);
    if (ImGui::IsItemHovered())
        tooltip("Watch the music folder during playback. Replacing the current file restarts it.");
    if (ImGui::Checkbox("Shuffle automatic slots", &s.shuffle)) music_stop();
    ImGui::Checkbox("Include original tracks in rotation", &s.originals);
    if (ImGui::IsItemHovered())
        tooltip("Automatic slots can play their original music alongside your songs. Manual choices stay fixed.");
    ImGui::Separator();
    ImGui::TextUnformatted("Original track");
    auto slotName = [&](int i) {
        auto name = Music::label(i);
        if (i == Music::nest(game)) name += "  -  Raven's Nest (main menu / garage)";
        if (!s.title[i].empty()) name += "  -  " + s.title[i];
        if (s.choice[i].empty() && !pools[i].empty())
            return name + "  (" + std::to_string(pools[i].size()) + " in pool)";
        if (s.shuffle && s.choice[i].empty()) return name + "  (shuffle)";
        auto file = s.resolve(i, files);
        if (!file.empty()) {
            auto text = title(file);
            auto pos = text.find("  -  ");
            name += "  /  " + (pos == std::string::npos ? text : text.substr(pos + 5));
        }
        return name;
    };
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##music_slot", slotName(slot).c_str())) {
        for (int i = 0; i < Music::slots(game); ++i) {
            ImGui::PushID(i);
            if (ImGui::Selectable(slotName(i).c_str(), slot == i)) {
                slot = i;
                music_stop();
            }
            if (slot == i) ImGui::SetItemDefaultFocus();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    char custom[kPathCap];
    set_buf(custom, s.title[slot]);
    ImGui::SetNextItemWidth(-1);
    ImGui::PushID(game * Music::maxSlots + slot);
    if (ImGui::InputTextWithHint("##track_name", "Original title (optional)", custom, sizeof custom))
        s.title[slot] = custom;
    ImGui::PopID();
    auto &pick = s.choice[slot];
    ImGui::TextUnformatted("Replacement");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##music_file", pick.empty()  ? "Automatic"
                                          : pick == "-" ? "Original disc"
                                                        : pick.c_str())) {
        if (ImGui::Selectable("Automatic", pick.empty())) {
            pick.clear();
            music_stop();
        }
        if (ImGui::Selectable("Original disc", pick == "-")) {
            pick = "-";
            music_stop();
        }
        ImGuiListClipper clip;
        clip.Begin(int(files.size()));
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                auto &file = files[i];
                ImGui::PushID(i);
                if (ImGui::Selectable(title(file).c_str(), pick == file)) {
                    pick = file;
                    music_stop();
                }
                ImGui::PopID();
            }
        ImGui::EndCombo();
    }
    const auto &pool = pools[slot];
    bool pooled = pick.empty() && !pool.empty();
    bool shuffle = pick.empty() && s.shuffle && !files.empty() && !pooled;
    auto resolved = s.resolve(slot, files);
    ImGui::TextWrapped("%s", pooled    ? "Random from this slot's pool"
                             : shuffle ? "Random at launch"
                             : !resolved.empty()
                                 ? title(resolved).c_str()
                                 : (!pick.empty() && pick != "-" ? "File missing. Using disc audio."
                                                                 : "Using disc audio"));
    if (s.originals && pick.empty() && (pooled || shuffle || !resolved.empty()))
        ImGui::TextDisabled("Original music included in rotation");
    if (slot == Music::nest(game))
        ImGui::TextWrapped("The original is played by the game and can only be heard in-game.");
    else if (ImGui::Button("Preview original")) music_preview(game, slot, {});
    if (ImGui::GetContentRegionAvail().x > 340 * g_ui) ImGui::SameLine();
    bool random = pooled || shuffle;
    ImGui::BeginDisabled(!random && resolved.empty());
    if (ImGui::Button(random ? "Preview random" : "Preview replacement")) {
        auto &options = pooled ? pool : files;
        auto file = random ? options[SDL_rand(int(options.size()))] : resolved;
        music_preview(game, slot, folder / fs::u8path(file));
    }
    ImGui::EndDisabled();
    if (music_stream && ImGui::Button("Stop preview")) music_stop();
    if (!music_status.empty()) ImGui::TextWrapped("%s", music_status.c_str());
    ImGui::Separator();
    auto dir = folder / Music::label(slot);
    ImGui::TextColored(kCyan, "Song pool (%d)", int(pool.size()));
    ImGui::TextWrapped(
        "Put songs with any filenames here. Automatic uses this pool before shuffle or a matching file.");
    ImGui::TextWrapped("%s", dir.u8string().c_str());
    std::error_code ec;
    if (!fs::is_directory(dir, ec) && ImGui::Button("Create slot folder")) {
        fs::create_directories(dir, ec);
        folderError = ec ? ec.message() : "";
        nextScan = 0;
    }
    if (!folderError.empty()) ImGui::TextWrapped("%s", folderError.c_str());
    if (!pick.empty() && !pool.empty() && ImGui::Button("Use pool")) {
        pick.clear();
        music_stop();
    }
    if (!pool.empty()) ImGui::TextDisabled("Select a song to preview");
    ImGuiListClipper clip;
    clip.Begin(int(pool.size()));
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
            ImGui::PushID(i);
            if (ImGui::Selectable(title(pool[i]).c_str()))
                music_preview(game, slot, folder / fs::u8path(pool[i]));
            ImGui::PopID();
        }
}
