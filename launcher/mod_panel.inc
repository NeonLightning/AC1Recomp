// Shared by the Mods tab and Video so both views edit a single selection.
static ModFeature* find_feature(const char* id) {
    for (auto& f : g_mod_features)
        if (f.feature_id == id) return &f;
    return nullptr;
}

static void option_control(ModFeature& feature, ModOption& opt) {
    ImGui::PushID(opt.id.c_str());
    auto* blocker = feature.option(opt.disabled_by);
    const bool blocked = blocker && blocker->value == "true";
    ImGui::BeginDisabled(blocked);
    ImGui::TextWrapped("%s", opt.label.c_str());
    bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    ImGui::SetNextItemWidth(-FLT_MIN);
    std::string next = opt.value;
    if (opt.type == "choice") {
        const char* preview = opt.value.c_str();
        for (const auto& choice : opt.choices)
            if (choice.value == opt.value) preview = choice.label.c_str();
        if (ImGui::BeginCombo("##choice", preview, ImGuiComboFlags_HeightLarge)) {
            for (const auto& choice : opt.choices) {
                const bool selected = choice.value == opt.value;
                if (ImGui::Selectable(choice.label.c_str(), selected)) next = choice.value;
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    } else if (opt.type == "boolean") {
        bool value = opt.value == "true";
        if (ImGui::Checkbox("On", &value)) next = tf(value);
    } else if (opt.type == "integer") {
        int value = std::atoi(opt.value.c_str());
        if (ImGui::SliderInt("##number", &value, opt.minimum, opt.maximum, "%d", ImGuiSliderFlags_AlwaysClamp))
            next = std::to_string(value);
    } else if (opt.type == "decimal") {
        bool use_default = opt.value == "default";
        if (ImGui::Checkbox("Game default", &use_default))
            next = use_default ? "default" : std::to_string(opt.minimum);
        if (!use_default) {
            float value = (float)std::atof(next.c_str());
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::SliderFloat("##factor", &value, (float)opt.minimum, (float)opt.maximum,
                                   "%.2fx", ImGuiSliderFlags_AlwaysClamp)) {
                char text[24];
                std::snprintf(text, sizeof(text), "%.2f", value);
                next = text;
            }
        }
    }
    hovered |= ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    ImGui::EndDisabled();
    if (hovered && !opt.description.empty()) tooltip(opt.description.c_str());
    if (next != opt.value) {
        opt.value = next;
        opt.dirty = feature.dirty = true;
    }
    ImGui::Spacing();
    ImGui::PopID();
}

// Keep only the current artwork resident. Failed loads are cached until reselected.
static GLuint bezel_texture = 0;
static std::string bezel_path;

static void clear_bezel_preview() {
    if (bezel_texture) glDeleteTextures(1, &bezel_texture);
    bezel_texture = 0;
    bezel_path.clear();
}

static void bezel_preview(const std::string& path) {
    if (path != bezel_path || (path.empty() && bezel_texture)) {
        clear_bezel_preview();
        bezel_path = path;
        int w, h;
        if (!path.empty()) bezel_texture = load_texture(fs::path(path), &w, &h);
    }
    if (path.empty()) return;
    if (!bezel_texture) {
        ImGui::TextWrapped("Preview unavailable. Check the image file or choose another.");
        return;
    }
    // Match the renderer's full-window artwork with a centered 4:3 viewport.
    const float width = std::min(ImGui::GetContentRegionAvail().x, 384.f * g_ui);
    const float height = width * 9.f / 16.f;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Image((ImTextureID)(intptr_t)bezel_texture, ImVec2(width, height));
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 a(pos.x + width / 8, pos.y);
    const ImVec2 b(pos.x + width * 7 / 8, pos.y + height);
    draw->AddRectFilled(a, b, IM_COL32(16, 24, 32, 255));
    draw->AddRect(a, b, IM_COL32(54, 74, 88, 255));
    const char* label = "4:3 game area";
    const auto size = ImGui::CalcTextSize(label);
    if (size.x < b.x - a.x)
        draw->AddText(ImVec2(pos.x + (width - size.x) / 2, pos.y + (height - size.y) / 2),
                      IM_COL32(152, 174, 191, 255), label);
}

static void resource_control(ModFeature& feature, ModResource& res) {
    ImGui::PushID(&res);
    ImGui::TextWrapped("%s", res.label.c_str());
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) tooltip(res.description.c_str());
    const bool bezel = feature.feature_id == "bezel" && res.id == "artwork";
    bool browse = false;
    if (bezel) {
        struct Preset { const char* name; const char* file; };
        static constexpr Preset presets[] = {
            {"Raven - Armored Core", "raven.png"},
            {"Eclipse - Project Phantasma", "eclipse.png"},
            {"Crown - Master of Arena", "crown.png"},
        };
        const auto dir = feature.directory / "bezels";
        const char* preview = nullptr;
        for (const auto& item : presets)
            if ((dir / item.file).generic_string() == res.path) preview = item.name;
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##bezel", preview ? preview :
                (res.path.empty() ? "Select a bezel" : "Selected file..."))) {
            for (const auto& item : presets) {
                const auto file = dir / item.file;
                std::error_code ec;
                ImGui::BeginDisabled(!fs::is_regular_file(file, ec));
                if (ImGui::Selectable(item.name, preview == item.name)) {
                    clear_bezel_preview();
                    res.path = file.generic_string();
                    res.dirty = feature.dirty = true;
                }
                if (preview == item.name) ImGui::SetItemDefaultFocus();
                ImGui::EndDisabled();
            }
            browse = ImGui::Selectable("Selected file...", !preview && !res.path.empty());
            if (!preview && !res.path.empty()) ImGui::SetItemDefaultFocus();
            ImGui::EndCombo();
        }
        bezel_preview(res.path);
        if (!preview && !res.path.empty()) ImGui::TextWrapped("%s", res.path.c_str());
        ImGui::TextWrapped("Use OpenGL with a 4:3 game image on a 16:9 display to see both panels.");
    }
    if (!bezel && !res.path.empty()) ImGui::TextWrapped("%s", res.path.c_str());
    const bool folder = res.format == "directory";
    if (browse || (!bezel && ImGui::Button(folder ? "Choose folder" : "Choose file"))) {
        const std::string start = dialog_start(res.path.c_str());
        std::vector<std::string> patterns;
        for (size_t i = 0; i < res.patterns.size();) {
            const size_t end = res.patterns.find(',', i);
            patterns.push_back(res.patterns.substr(i, end - i));
            if (end == std::string::npos) break;
            i = end + 1;
        }
        std::vector<const char*> filters;
        for (const auto& pattern : patterns) filters.push_back(pattern.c_str());
        const char* path = folder ? tinyfd_selectFolderDialog(res.label.c_str(), start.c_str())
            : tinyfd_openFileDialog(res.label.c_str(), start.c_str(), (int)filters.size(),
                                    filters.data(), res.label.c_str(), 0);
        if (path && *path) {
            if (bezel) bezel_path.clear();
            res.path = path;
            res.dirty = feature.dirty = true;
        }
    }
    if (!res.path.empty()) {
        if (!bezel) ImGui::SameLine();
        if (ImGui::Button("Clear")) {
            if (bezel) bezel_path.clear();
            res.path.clear();
            res.dirty = feature.dirty = true;
        }
    }
    ImGui::Spacing();
    ImGui::PopID();
}

static void mod_controls(ModFeature& f, bool compact) {
    ImGui::PushID(f.package_id.c_str());
    if (compact) {
        if (ImGui::Checkbox(f.name.c_str(), &f.enabled)) f.dirty = true;
        if (ImGui::IsItemHovered()) tooltip(f.description.c_str());
    }
    if (!compact || f.enabled) {
        ImGui::BeginDisabled(!f.enabled);
        for (auto& opt : f.options) option_control(f, opt);
        for (auto& res : f.resources) resource_control(f, res);
        if (!compact && !f.options.empty() && ImGui::Button("Reset options")) {
            for (auto& opt : f.options) {
                opt.value = opt.initial;
                opt.dirty = f.dirty = true;
            }
        }
        ImGui::EndDisabled();
    }
    ImGui::PopID();
}

static fs::path undub_dir() { return g_exe_dir / "mods" / "undub"; }
static SDL_Process* undub_import = nullptr;

static GameDisc::Revision selected_ac_revision(bool refresh) {
    const auto& edits = g_state[0].edit;
    const std::string path = edits.empty() ? "" : edits[0].data();
    static std::string previous;
    static auto revision = GameDisc::Revision::Unknown;
    if (refresh || path != previous) {
        previous = path;
        revision = path.empty() ? GameDisc::Revision::Unknown : GameDisc::identifyAC(path);
    }
    return revision;
}

static const char* undub_problem(GameDisc::Revision rev) {
    using Rev = GameDisc::Revision;
    if (rev == Rev::Unknown)
        return "Cannot verify the selected disc. Select a US Armored Core disc (v1.0 or v1.1) or turn off Undub.";
    std::error_code ec;
    if (rev != Rev::Patched && !fs::is_regular_file(undub_dir() / "ac.acu", ec))
        return "Import the Armored Core Xdelta in Mods > Undub or turn off Undub.";
    return nullptr;
}

static void undub_disc_status() {
    if (!g_undub[0]) return;
    using Rev = GameDisc::Revision;
    const auto rev = selected_ac_revision(false);
    if (rev == Rev::Patched) ImGui::TextColored(kGood, "US v1.1 (SLUS-01323) - already patched");
    else if (rev == Rev::Original) ImGui::TextColored(kGood, "US v1.0 (SCUS-94182) - live Undub compatible");
    else if (rev == Rev::Rerelease) ImGui::TextColored(kGood, "US v1.1 (SLUS-01323) - compatible");
    else {
        ImGui::PushStyleColor(ImGuiCol_Text, kAmber);
        ImGui::TextWrapped("%s", undub_problem(rev));
        ImGui::PopStyleColor();
    }
}

static bool undub_ready(int game) {
    if (game != 0 || !g_undub[0]) return true;
    const char* error = undub_problem(selected_ac_revision(true));
    if (!error) return true;
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Undub unavailable", error, SDL_GetKeyboardFocus());
    return false;
}

static void undub_controls(int game) {
    ImGui::TextColored(kCyan, "Japanese voices (Undub)");
    ImGui::TextWrapped("Use your original US disc. Import swosho's v1.1-beta Xdelta once, enable this mod and start the game. The original image stays unchanged.");
    if (game == 0) undub_disc_status();
    if (game == 2) ImGui::TextWrapped("Import both patches separately for disc swaps.");
    static const char* files[] = {"ac.acu", "pp.acu", "m1.acu", "m2.acu"};
    for (int i = game; i <= game + (game == 2); ++i) {
        std::error_code ec;
        bool ready = fs::is_regular_file(undub_dir() / files[i], ec);
        ImGui::Text("Disc %d: %s", i-game+1, ready ? "Imported" : "Missing patch");
    }
    static const char* status = "";
    int result = 1;
    if (undub_import && SDL_WaitProcess(undub_import, false, &result)) {
        SDL_DestroyProcess(undub_import);
        undub_import = nullptr;
        status = result == 0 ? "Import complete. Check the matching game's disc list."
                             : "Import failed. Check the patch version and available disk space.";
    }
    if (undub_import) {
        ImGui::TextWrapped("Indexing patch. Wait for import to finish before playing.");
        if (ImGui::Button("Cancel import")) {
            SDL_KillProcess(undub_import, true);
            SDL_DestroyProcess(undub_import);
            undub_import = nullptr;
            status = "Import canceled.";
        }
    } else if (ImGui::Button("Import Xdelta...")) {
        const char* patterns[] = {"*.xdelta", "*.vcdiff"};
        const char* file = tinyfd_openFileDialog("Choose Undub patch", "", 2, patterns, "Xdelta patch", 0);
        if (file) {
#ifdef _WIN32
            const auto python = g_exe_dir / "overlay_toolchain/python/python.exe";
#else
            const auto python = g_exe_dir / "overlay_toolchain/python/bin/python3";
#endif
            const auto interpreter = python.u8string();
            const auto script = (g_root / "scripts/undub.py").u8string();
            const auto dest = undub_dir().u8string();
            const char* args[] = {interpreter.c_str(), "-I", "-B", script.c_str(), file, dest.c_str(), nullptr};
            undub_import = SDL_CreateProcess(args, false);
            status = undub_import ? "" : "Could not start the bundled Python interpreter.";
        }
    }
    if (*status) ImGui::TextWrapped("%s", status);
}

static void cheat_controls(int game) {
    using namespace AcCheats;
    unsigned& flags = g_cheats[game];
    ImGui::TextColored(kCyan, "Cheats");
    bool assist = g_common.hard_lock != 0;
    if (ImGui::Checkbox("Target Assist (all games)", &assist)) g_common.hard_lock = assist;
    ImGui::TextWrapped("Independent of Enable cheats. Press R3 or middle mouse to lock or release. Flick the right stick or move the mouse to switch enemies, or pull back to cancel. Pauses achievements.");
    ImGui::Separator();
    ImGui::TextWrapped("%s only. Changes apply next launch.", kGames[game].title);
    ImGui::TextWrapped("Single player only. Active cheats pause RetroAchievements. Save to a separate slot to keep your original credits and parts.");
    ImGui::Separator();
    ImGui::BeginDisabled(!(flags & Enabled));
    ImGui::CheckboxFlags("Max credits", &flags, Credits);
    ImGui::CheckboxFlags("Infinite AP", &flags, Armor);
    ImGui::CheckboxFlags("Infinite energy", &flags, Energy);
    ImGui::CheckboxFlags("Infinite ammo", &flags, Ammo);
    ImGui::CheckboxFlags("Unlock parts", &flags, Parts);
    if (profiles[game].allowed & Plus) ImGui::CheckboxFlags("Human Plus", &flags, Plus);
    if (profiles[game].allowed & Time) ImGui::CheckboxFlags("Unlimited mission time", &flags, Time);
    if (profiles[game].allowed & Weak)
        ImGui::CheckboxFlags(game == 0 ? "Weak enemies" : "Weak arena opponent", &flags, Weak);
    ImGui::EndDisabled();
    if (ImGui::Button("Clear cheats")) { flags = 0; g_common.hard_lock = 0; }
}

static fs::path game_mod_folder(int game) {
    const auto rev = game == 0 ? selected_ac_revision(false) : GameDisc::Revision::Unknown;
    const bool newer = rev == GameDisc::Revision::Rerelease || rev == GameDisc::Revision::Patched;
    return g_exe_dir / "mods" / AcPacks::name(AcCheats::profiles[game].serial, newer);
}

static SDL_Process* fmv_dump = nullptr;
static fs::path dump_log;
static int dumping_game = -1;
static std::string dump_message[kGameCount];

static void fmv_controls(int game) {
    const auto pack = game_mod_folder(game);
    const auto replacements = pack / "replacement/fmv";
    const auto dumps = pack / "dump/fmv";
    auto& message = dump_message[game];
    ImGui::TextColored(kCyan, "FMV replacements");
    bool load = g_common.movies != 0;
    if (ImGui::Checkbox("Load replacement FMVs", &load)) g_common.movies = load;
    bool lock30 = g_common.lock_30fps != 0;
    if (ImGui::Checkbox("Lock to 30 FPS", &lock30)) g_common.lock_30fps = lock30;
    ImGui::TextWrapped("Shared with Video. Limits gameplay and movies to 30 FPS without changing playback speed.");
    ImGui::TextWrapped("Shared with Video > Custom movies. MP4 and WebM use FFmpeg and keep the original game audio.");
    if (g_common.renderer == 0 || g_common.skipfmv) {
        ImGui::TextColored(kAmber, "Playback unavailable");
        if (ImGui::Button(g_common.renderer == 0 ? "Use OpenGL and disable Skip FMVs" : "Disable Skip FMVs")) {
            if (g_common.renderer == 0) g_common.renderer = 1;
            g_common.skipfmv = 0;
        }
    }
    auto folder = [&](const char* label, const fs::path& path) {
        if (ImGui::Button(label)) {
            std::error_code ec;
            fs::create_directories(path, ec);
            auto uri = path.generic_u8string();
            if (uri.empty() || uri.front() != '/') uri.insert(0, "/");
            if (ec || !SDL_OpenURL(("file://" + uri).c_str()))
                ImGui::SetClipboardText(path.u8string().c_str());
        }
        ImGui::TextWrapped("%s", path.lexically_relative(g_exe_dir).generic_u8string().c_str());
    };
    folder("Open FMV folder", replacements);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(kCyan, "Dump FMVs from disc");
    const auto& state = g_state[game];
    const int index = state.edit.empty() ? 0 : std::clamp(state.boot, 1, (int)state.edit.size())-1;
    const std::string image = state.edit.empty() ? "" : state.edit[index].data();
    ImGui::TextWrapped("%s", image.empty() ? "Choose a BIN or CUE in the game setup first." :
                       fs::u8path(image).filename().u8string().c_str());
    static bool raw = false;
    ImGui::Checkbox("Original STR instead of MP4", &raw);
    ImGui::TextWrapped("MP4 is video only. Existing files are skipped.");
    int result = 0;
    if (fmv_dump && SDL_WaitProcess(fmv_dump, false, &result)) {
        SDL_DestroyProcess(fmv_dump);
        fmv_dump = nullptr;
        auto& status = dump_message[dumping_game];
        std::ifstream log(dump_log);
        if (!std::getline(log, status) || status.empty() || (result != 0 && result != 3))
            status = "Dump failed. Check the selected BIN or CUE and FFmpeg installation.";
    }
    ImGui::BeginDisabled(fmv_dump || image.empty());
    if (ImGui::Button("Dump FMVs")) {
#ifdef _WIN32
        const auto python = g_exe_dir / "overlay_toolchain/python/python.exe";
#else
        const auto python = g_exe_dir / "overlay_toolchain/python/bin/python3";
#endif
        const auto interpreter = python.u8string();
        const auto script = (g_root / "scripts/dump_fmvs.py").u8string();
        const auto dest = dumps.u8string();
        const auto source = (g_root / fs::u8path(image)).u8string();
        const char* args[] = {interpreter.c_str(), "-I", "-B", script.c_str(), kGames[game].id,
                              "--bin", source.c_str(), "--launcher-output", dest.c_str(),
                              raw ? "--raw" : nullptr, nullptr};
        fmv_dump = SDL_CreateProcess(args, false);
        dump_log = dumps / "export.log";
        dumping_game = game;
        message = fmv_dump ? "" : "Could not start the bundled Python interpreter.";
    }
    ImGui::EndDisabled();
    if (ImGui::GetContentRegionAvail().x > 270 * g_ui) ImGui::SameLine();
    folder("Open dumps", dumps);
    if (fmv_dump) {
        ImGui::TextWrapped("Dumping FMVs for %s...", kGames[dumping_game].title);
    } else if (!message.empty()) ImGui::TextWrapped("%s", message.c_str());
}

static void panel_mods(int game) {
    heading("MOD", "MODS");
    if (g_mod_features.empty()) {
        ImGui::TextWrapped("No mod catalog found. Rebuild once to stage the built-in mods.");
        return;
    }
    ImGui::TextWrapped("Select a mod to edit it. Cheats, Undub and Custom Soundtrack apply to the selected game. Other mods are shared.");
    ImGui::Spacing();
    static size_t selected = []() -> size_t {
        auto* resolution = find_feature("internal-resolution");
        return resolution ? resolution - g_mod_features.data() : 0;
    }();
    const float width = ImGui::GetContentRegionAvail().x;
    const bool stack = width < 490 * g_ui;
    ImGui::BeginChild("mod_list", ImVec2(stack ? 0 : std::min(width * .46f, 295 * g_ui),
                      stack ? ImGui::GetFrameHeightWithSpacing() * 5 : 0), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
    const size_t cheats = g_mod_features.size();
    const size_t undub = cheats + 1;
    if (ImGui::Checkbox("##enable_undub", &g_undub[game])) selected = undub;
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (ImGui::Selectable("Undub", selected == undub)) selected = undub;
    const size_t music = undub + 1;
    if (ImGui::Checkbox("##enable_music", &g_music[game].enabled)) selected = music;
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (ImGui::Selectable("Custom Soundtrack", selected == music)) selected = music;
    const size_t movies = music + 1;
    bool load_movies = g_common.movies != 0;
    if (ImGui::Checkbox("##enable_movies", &load_movies)) {
        g_common.movies = load_movies;
        selected = movies;
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (ImGui::Selectable("Custom FMVs", selected == movies)) selected = movies;
    if (ImGui::CheckboxFlags("##enable_cheats", &g_cheats[game], AcCheats::Enabled)) selected = cheats;
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (ImGui::Selectable("Cheats", selected == cheats)) selected = cheats;
    if (ImGui::IsItemHovered()) tooltip("Configure single-player cheats for the selected title.");
    for (size_t i = 0; i < g_mod_features.size(); ++i) {
        auto& f = g_mod_features[i];
        ImGui::PushID((int)i);
        if (ImGui::Checkbox("##enabled", &f.enabled)) {
            f.dirty = true;
            selected = i;
        }
        bool hot = ImGui::IsItemHovered();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        if (ImGui::Selectable(f.name.c_str(), selected == i)) selected = i;
        if (hot || ImGui::IsItemHovered()) tooltip(f.description.c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (!stack) ImGui::SameLine();
    ImGui::BeginChild("mod_options", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
    if (selected == movies) {
        fmv_controls(game);
        ImGui::EndChild();
        return;
    }
    if (selected == music) {
        music_controls(game);
        ImGui::EndChild();
        return;
    }
    if (selected == undub) {
        undub_controls(game);
        ImGui::EndChild();
        return;
    }
    if (selected == cheats) {
        cheat_controls(game);
        ImGui::EndChild();
        return;
    }
    auto& f = g_mod_features[selected];
    ImGui::TextColored(kCyan, "%s", f.name.c_str());
    ImGui::TextWrapped("%s", f.description.c_str());
    ImGui::Spacing();
    if (f.options.empty() && f.resources.empty()) ImGui::TextDisabled("This mod has no additional settings.");
    else if (!f.enabled) ImGui::TextColored(kAmber, "Enable this mod to edit its settings.");
    ImGui::Separator();
    if (f.feature_id == "hd-textures") {
        const auto folder = game_mod_folder(game).lexically_relative(g_exe_dir).generic_u8string();
        ImGui::TextWrapped("Default folder: %s", folder.c_str());
        ImGui::TextWrapped("Use replacement/textures for artwork and dump/textures for captures.");
    }
    mod_controls(f, false);
    ImGui::EndChild();
}
