// Built-in feature controls share one set of values across all launcher pages.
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
    const bool toggle = opt.type == "boolean";
    const char* label = feature.package_id == "psx.enhancement.internal-resolution" &&
                        opt.id == "resolution" ? "Render scale" : opt.label.c_str();
    float width = 184 * g_ui;
    if (opt.type == "choice") {
        for (const auto& choice : opt.choices)
            width = std::max(width, ImGui::CalcTextSize(choice.label.c_str()).x +
                                     ImGui::GetFrameHeight() + 2 * ImGui::GetStyle().FramePadding.x);
    }
    row_label(label, toggle ? ImGui::GetFrameHeight() : width);
    bool hovered = g_tip_label_hot;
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
        if (ImGui::Checkbox("##value", &value)) next = tf(value);
    } else if (opt.type == "integer") {
        const int64_t n = std::strtoll(opt.value.c_str(), nullptr, 10);
        const uint64_t span = uint64_t(opt.maximum) - uint64_t(opt.minimum);
        const uint64_t ticks = span / uint64_t(opt.step);
        // ImGui reserves half the signed range for slider arithmetic.
        if (opt.step == 1 && opt.display_divisor == 1 &&
            opt.minimum >= INT_MIN / 2 && opt.maximum <= INT_MAX / 2) {
            int v = int(n);
            if (ImGui::SliderInt("##number", &v, int(opt.minimum), int(opt.maximum), "%d", ImGuiSliderFlags_AlwaysClamp))
                next = std::to_string(v);
        } else if (ticks <= INT_MAX / 2 && span <= INT64_MAX) {
            int tick = int((n - opt.minimum) / opt.step);
            const auto display = opt.display_number();
            if (ImGui::SliderInt("##number", &tick, 0, int(ticks), display.c_str(),
                                 ImGuiSliderFlags_NoInput | ImGuiSliderFlags_AlwaysClamp))
                next = std::to_string(opt.minimum + int64_t(tick) * opt.step);
        } else {
            int64_t v = n;
            if (ImGui::InputScalar("##number", ImGuiDataType_S64, &v, nullptr, nullptr, nullptr,
                                   ImGuiInputTextFlags_EnterReturnsTrue)) next = std::to_string(v);
        }
    } else if (opt.type == "decimal") {
        bool use_default = opt.value == "default";
        const double low = double(std::max<int64_t>(0, opt.minimum)), high = double(opt.maximum);
        if (opt.initial == "default" && high >= low && ImGui::Checkbox("Game default", &use_default))
            next = use_default ? "default" : std::to_string(std::max<int64_t>(0, opt.minimum));
        if (!use_default) {
            double value = std::strtod(next.c_str(), nullptr);
            if (opt.initial == "default") ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::SliderScalar("##factor", ImGuiDataType_Double, &value, &low, &high,
                                    "%.2fx", ImGuiSliderFlags_AlwaysClamp)) {
                char text[40];
                std::snprintf(text, sizeof(text), "%.2f", value);
                next = text;
            }
        }
    } else if (opt.type == "binding") {
        char binding[80];
        std::snprintf(binding, sizeof(binding), "%s", opt.value.c_str());
        if (ImGui::InputText("##keys", binding, sizeof(binding), ImGuiInputTextFlags_EnterReturnsTrue))
            next = binding;
        if (ImGui::IsItemHovered()) tooltip("Enter up to three tokens such as key:44,mouse:1 or none. Press Enter to apply.");
    }
    hovered |= ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    ImGui::EndDisabled();
    if (hovered && !opt.description.empty()) tooltip(opt.description.c_str());
    if (next != opt.value && opt.accepts(next)) {
        opt.value = next;
        opt.dirty = feature.dirty = true;
    }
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

static void resource_control(std::vector<ModFeature>& catalog, ModFeature& feature, ModResource& res) {
    ImGui::PushID(&res);
    ImGui::TextWrapped("%s", res.label.c_str());
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) tooltip(res.description.c_str());
    const bool bezel = feature.package_id == "psx.presentation.bezel" && res.id == "artwork";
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
        ImGui::TextWrapped("Use a 4:3 image on a widescreen display with Vulkan or OpenGL.");
    }
    if (!bezel && !res.path.empty()) ImGui::TextWrapped("%s", res.path.c_str());
    const bool folder = res.format == "directory" || res.format == "folder";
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
            ModSettings::set_resource(catalog, feature, res, path);
        }
    }
    if (!res.path.empty()) {
        if (!bezel) ImGui::SameLine();
        if (ImGui::Button("Clear")) {
            if (bezel) bezel_path.clear();
            ModSettings::set_resource(catalog, feature, res, {});
        }
    }
    ImGui::Spacing();
    ImGui::PopID();
}

static void feature_controls(ModFeature& f, std::vector<ModFeature>& catalog = g_mod_features,
                             const char* caption = nullptr) {
    ImGui::PushID(f.package_id.c_str());
    ImGui::PushID(f.feature_id.c_str());
    row_label(caption ? caption : f.name.c_str(), ImGui::GetFrameHeight());
    if (ImGui::Checkbox("##enabled", &f.enabled)) f.dirty = true;
    row_tip(f.description.c_str());
    if (f.enabled) {
        bool changed = false;
        for (auto& opt : f.options) {
            option_control(f, opt);
            changed |= opt.value != opt.initial;
        }
        for (auto& res : f.resources) resource_control(catalog, f, res);
        if (changed && ImGui::SmallButton("Reset options")) {
            for (auto& opt : f.options) {
                opt.value = opt.initial;
                opt.dirty = f.dirty = true;
            }
        }
    }
    ImGui::PopID();
    ImGui::PopID();
}

static void feature_controls(const char* id) {
    if (auto* f = find_feature(id)) feature_controls(*f);
    else ImGui::TextDisabled("Missing feature: %s", id);
}

static fs::path undub_dir() { return g_exe_dir / "undub"; }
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
        return "Import the Armored Core Xdelta in System > Undub or turn off Undub.";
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
    heading("JP", "JAPANESE VOICES");
    ImGui::Checkbox("Undub", &g_undub[game]);
    ImGui::TextWrapped("%s", kGames[game].title);
    note(game == 0 ? "The US v1.1 Undub patch also works on US v1.0. Import the Xdelta once and keep your original disc."
                   : "Import the Xdelta for this game. The original disc stays unchanged.");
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
    heading("AC", "SINGLE PLAYER");
    ImGui::TextUnformatted(kGames[game].title);
    ImGui::CheckboxFlags("Enable cheats", &flags, Enabled);
    ImGui::PushStyleColor(ImGuiCol_Text, kAmber);
    ImGui::TextWrapped("Active cheats disable RetroAchievements.");
    ImGui::PopStyleColor();
    note("Only this game's cheats will change. Use a separate save slot to keep your original credits and parts.");
    ImGui::Spacing();
    if (ImGui::Button("Clear cheats")) flags = 0;
}

static void cheat_options(int game) {
    using namespace AcCheats;
    unsigned& flags = g_cheats[game];
    heading("FX", "CHEATS");
    if (!(flags & Enabled)) note("Enable cheats to edit these options.");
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
}

static fs::path game_pack_folder(int game) {
    const auto rev = game == 0 ? selected_ac_revision(false) : GameDisc::Revision::Unknown;
    const bool newer = rev == GameDisc::Revision::Rerelease || rev == GameDisc::Revision::Patched;
    return AcPacks::media(g_exe_dir) / AcPacks::name(AcCheats::profiles[game].serial, newer);
}

static void folder_button(const char* label, const fs::path& path) {
    if (ImGui::Button(label)) {
        std::error_code ec;
        fs::create_directories(path, ec);
        auto uri = path.generic_u8string();
        if (uri.empty() || uri.front() != '/') uri.insert(0, "/");
        if (ec || !SDL_OpenURL(("file://" + uri).c_str()))
            ImGui::SetClipboardText(path.u8string().c_str());
    }
}

static void pack_folder(const char* label, const fs::path& path) {
    folder_button(label, path);
    ImGui::TextWrapped("%s", path.lexically_relative(AcPacks::user_dir(g_exe_dir)).generic_u8string().c_str());
}

// The editor temporarily replaces both tab bars. Retain the entry point
// until ImGui has submitted that button again, including on a delayed tab switch.
enum class ModEntry { None, Game, Textures, Movies, Manage, Catalog, Install };

static bool mod_entry_button(const char* label, ModEntry entry, ModEntry& return_to) {
    const bool opened = ImGui::Button(label);
    if (return_to == entry) {
        focus_menu_item();
        return_to = ModEntry::None;
    }
    if (opened) return_to = entry;
    return opened;
}

static bool texture_controls(int game, ModEntry& return_to) {
    heading("HD", "TEXTURES");
    note("Install and enable HD texture packs in Local Mods. Vulkan and OpenGL use the same packs.");
    if (mod_entry_button("Manage texture mods", ModEntry::Textures, return_to)) return true;
    ImGui::Spacing();
    if (auto* f = find_feature("hd-textures")) {
        if (auto* opt = f->option("dump")) {
            int dump = f->enabled && opt->value == "true";
            const int before = dump;
            check_row("Dump textures", &dump, "Save original textures while playing. Exit the game to finish writing PNG files.");
            if (dump != before) {
                opt->value = dump ? "true" : "false";
                f->enabled = dump != 0;
                opt->dirty = f->dirty = true;
            }
        }
    }
    pack_folder("Open captures", AcPacks::dumps(game_pack_folder(game)));
    return false;
}

static void bezel_controls() {
    heading("ART", "BEZELS");
    feature_controls("bezel");
    if (g_common.aspect != 0)
        note("Choose 4:3 in Video > Display to make room for the side panels.");
}

static SDL_Process* fmv_dump = nullptr;
static fs::path dump_log;
static int dumping_game = -1;
static std::string dump_message[kGameCount];

static bool fmv_controls(int game, ModEntry& return_to) {
    heading("FMV", "MOVIE MODS");
    ImGui::TextWrapped("%s", kGames[game].title);
    note("Enable video packs in Local Mods. FFmpeg supplies the picture. The game keeps its audio, timing and skip controls.");
    if (mod_entry_button("Manage movie mods", ModEntry::Movies, return_to)) return true;
    if (g_common.renderer == 0 || g_common.skipfmv) {
        ImGui::TextColored(kAmber, "Playback unavailable");
        if (ImGui::Button(g_common.renderer == 0 ? "Use Vulkan and disable Skip FMVs" : "Disable Skip FMVs")) {
            if (g_common.renderer == 0) g_common.renderer = 2;
            g_common.skipfmv = 0;
        }
    }
    return false;
}

static void fmv_dump_controls(int game) {
    const auto dumps = game_pack_folder(game) / "dump/fmv";
    auto& message = dump_message[game];
    heading("DISC", "DUMP FMVS");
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
    pack_folder("Open dumps", dumps);
    if (fmv_dump) {
        ImGui::TextWrapped("Dumping FMVs for %s...", kGames[dumping_game].title);
    } else if (!message.empty()) ImGui::TextWrapped("%s", message.c_str());
}

#include "gamebanana.inc"

// The hub, individual launchers and RecompLauncher's optional pre-play
// editor all operate on the same installed folders and feature state.
struct LocalModMenu {
    enum class Result { Editing, Cancel, Saved, Play };
    std::vector<ModFeature> items;
    bool failed = false;
    fs::path runtime;
    GameBanana store;
    bool managed = false, can_play = false;
    std::string focus_package;
    int focus_direction = 0;
    fs::path folder() const { return AcPacks::user_dir(runtime) / "mods/installed"; }
    fs::path state() const { return runtime / "features/state.toml"; }

    void load(int game) {
        items = ModSettings::load(folder(), state(), AcCheats::profiles[game].serial);
        focus_package.clear();
        failed = false;
    }

    // Positions count packages, including disabled ones, never individual switches.
    int package_controls(const ModFeature& item) {
        ImGui::PushID(item.package_id.c_str());
        ImGui::PushID("mod_order");
        const bool top = item.position == 1;
        const bool bottom = item.position == items.back().position;
        const auto label = std::to_string(item.position) + ". " + item.package_name;
        const auto& style = ImGui::GetStyle();
        const float width = ImGui::CalcTextSize("Move Up").x + ImGui::CalcTextSize("Move Down").x
                          + style.FramePadding.x * 4 + style.ItemSpacing.x;
        row_label(label.c_str(), width);
        int direction = 0;
        auto move_button = [&](const char* text, int step, bool disabled) {
            ImGui::BeginDisabled(disabled);
            if (ImGui::Button(text)) direction = step;
            ImGui::EndDisabled();
            if (focus_package == item.package_id && !disabled && (focus_direction == step || top || bottom)) {
                // The earlier position may now be outside the scrolling child.
                focus_menu_item();
                if (!ImGui::IsItemVisible()) ImGui::SetScrollHereY(.5f);
                focus_package.clear();
            }
        };
        move_button("Move Up", -1, top);
        ImGui::SameLine();
        move_button("Move Down", 1, bottom);
        ImGui::PopID();
        ImGui::PopID();
        return direction;
    }

    // Only change the selected feature. Saving the whole list could reset
    // stale options in a different package without first showing a warning.
    void installed() {
        heading("MOD", "INSTALLED");
        if (items.empty()) {
            note(managed ? "No mods for this game. Install a package in RecompLauncher and refresh." :
                           "No mods for this game. Browse GameBanana or install a local ZIP.");
            return;
        }
        const auto enabled = std::count_if(items.begin(), items.end(),
            [](const auto& item) { return item.enabled; });
        ImGui::Text("%d of %d enabled", int(enabled), int(items.size()));
        note("Switches save immediately. Change the load order in Local Mods. The top package wins.");
        if (failed) ImGui::TextColored(kBad, "Could not save. Check the runtime folder.");
        ImGui::Separator();
        for (size_t i = 0; i < items.size(); ++i) {
            auto& item = items[i];
            if (!i || item.position != items[i - 1].position) {
                const auto label = std::to_string(item.position) + ". " + item.package_name;
                ImGui::PushStyleColor(ImGuiCol_Text, kCyan);
                ImGui::TextWrapped("%s", label.c_str());
                ImGui::PopStyleColor();
            }
            ImGui::PushID(item.package_id.c_str());
            ImGui::PushID(item.feature_id.c_str());
            const bool stale = std::any_of(item.options.begin(), item.options.end(),
                [](const auto& option) { return option.stale; });
            bool next = item.enabled;
            ImGui::BeginDisabled(stale && !next);
            if (ImGui::Checkbox("##enabled", &next)) {
                std::vector<ModFeature> changed{item};
                changed.front().enabled = next;
                changed.front().dirty = true;
                failed = !ModSettings::save(state(), changed);
                if (!failed) item = std::move(changed.front());
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextWrapped("%s", item.name == item.package_name ? "Enabled" : item.name.c_str());
            if (!item.description.empty()) row_tip(item.description.c_str());
            if (stale) note("Review updated options in Local Mods before enabling.");
            ImGui::PopID();
            ImGui::PopID();
        }
    }

    Result draw(int game) {
        if (store.poll()) load(game);
        const bool browsing = store.screen != GameBanana::Screen::Local;
        heading("MOD", browsing ? "GAMEBANANA" : "LOCAL MODS");
        ImGui::TextUnformatted(kGames[game].title);
        const auto serial = AcCheats::profiles[game].serial;
        if (browsing) {
            store.browse(folder(), serial);
            return Result::Editing;
        }
        if (managed) note("Use RecompLauncher to add, update or remove GameBanana mods.");
        else note("Install model, HUD, movie or texture mods from GameBanana or a ZIP. Files stay in mods/installed.");
        store.status();
        const bool busy = store.process != nullptr;
        ImGui::BeginDisabled(busy);
        folder_button("Open Mods Folder", folder());
        ImGui::SameLine();
        const bool reordering = std::any_of(items.begin(), items.end(),
            [](const auto& f) { return f.order_changed(); });
        const bool dirty = reordering || std::any_of(items.begin(), items.end(),
            [](const auto& f) { return f.dirty; });
        ImGui::BeginDisabled(dirty);
        if (ImGui::Button("Refresh")) {
            store.message.clear();
            load(game);
        }
        if (!managed) {
            if (ImGui::GetContentRegionAvail().x > 525 * g_ui) ImGui::SameLine();
            if (ImGui::Button("GameBanana")) store.catalog(1);
            ImGui::SameLine();
            if (ImGui::Button("Install ZIP...")) store.local(folder(), serial);
        }
        ImGui::EndDisabled();
        if (dirty) {
            ImGui::SameLine();
            ImGui::TextColored(kAmber, "Unsaved changes");
        }
        const float footer = ImGui::GetFrameHeightWithSpacing() * 2;
        ImGui::BeginChild("local_packages", ImVec2(0, -footer), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
        if (items.empty()) note("No local mods found for this game. Add a package and choose Refresh.");
        else {
            note("Load order runs from top to bottom. The top package wins when two replace the same asset.");
            ImGui::Separator();
        }
        int move = 0;
        std::string moving;
        for (size_t i = 0; i < items.size(); ++i) {
            auto& item = items[i];
            if (!i || item.position != items[i - 1].position) {
                if (i) ImGui::Separator();
                if (int step = package_controls(item)) {
                    moving = item.package_id;
                    move = step;
                }
            }
            feature_controls(item, items, item.name == item.package_name ? "Enabled" : nullptr);
            if (item.needs_reset())
                note(reordering && !item.dirty ? "A saved option is out of date. Edit this feature to reset it."
                                               : "This mod changed. Saving replaces unsupported choices with the values shown.");
            if (!item.description.empty()) note(item.description.c_str());
        }
        // Rotate after rendering so a single press cannot edit a second package.
        if (move && ModSettings::move_package(items, moving, move)) {
            focus_package = std::move(moving);
            focus_direction = move;
        }
        ImGui::EndChild();
        if (failed) ImGui::TextColored(kBad, "Could not save local mods. Check the runtime folder.");
        else note("Save to apply settings. Esc discards edits and keeps installed files.");
        const bool cancel = ImGui::Button("Cancel");
        ImGui::SameLine();
        const bool close = ImGui::Button("Save & Close");
        if (can_play) ImGui::SameLine();
        const bool play = can_play && ImGui::Button("Save & Play");
        ImGui::EndDisabled();
        if (cancel) return Result::Cancel;
        if (close || play) {
            if (ModSettings::save(state(), items)) return play ? Result::Play : Result::Saved;
            failed = true;
        }
        return Result::Editing;
    }
};
