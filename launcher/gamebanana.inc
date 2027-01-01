// On-demand store for standalone launchers. The RecompLauncher plugin owns
// managed downloads, updates and removal. Never run this worker at startup.
struct GameBanana {
    enum class Screen { Local, Catalog, Files };
    struct Entry {
        std::string id, name, author, version, status;
    };
    Screen screen = Screen::Local;
    std::vector<Entry> mods, files;
    Entry selected;
    int page = 1;
    bool more = false, failed = false, installing = false, downloading = false;
    SDL_Process* process = nullptr;
    Uint64 started = 0;
    std::string output, message, rating;

    void close() {
        if (process) {
            SDL_KillProcess(process, true);
            SDL_WaitProcess(process, true, nullptr);
            SDL_DestroyProcess(process);
            process = nullptr;
        }
    }

    void start(std::vector<std::string> args, const char* progress, bool write = false) {
        if (process) return;
        const bool packaged = fs::is_regular_file(g_exe_dir / "setup-files.json");
        const auto script = ((packaged ? g_exe_dir : g_root) / "scripts/gamebanana.py").u8string();
#ifdef _WIN32
        const auto embedded = g_exe_dir / "overlay_toolchain/python/python.exe";
        const auto python = packaged || fs::exists(embedded) ? embedded.u8string() : std::string("python.exe");
#else
        const auto embedded = g_exe_dir / "overlay_toolchain/python/bin/python3";
        const auto python = packaged || fs::exists(embedded) ? embedded.u8string() : std::string("python3");
#endif
        std::vector<const char*> cmd = {python.c_str(), "-I", "-B", "-u", script.c_str()};
        for (const auto& arg : args) cmd.push_back(arg.c_str());
        cmd.push_back(nullptr);
        output.clear();
        process = SDL_CreateProcess(cmd.data(), true);
        started = SDL_GetTicks();
        failed = !process;
        installing = write && process;
        downloading = installing && args.front() == "install";
        message = process ? progress : "Could not start the mod installer. Check the runtime folder.";
    }

    void catalog(int number) {
        page = number;
        screen = Screen::Catalog;
        mods.clear();
        more = false;
        start({"list", std::to_string(page)}, "Contacting GameBanana...");
    }

    void details(const Entry& entry) {
        selected = entry;
        screen = Screen::Files;
        files.clear();
        rating.clear();
        start({"files", selected.id}, "Checking files and scan results...");
    }

    static bool numeric(const std::string& text) {
        return !text.empty() && text.size() <= 10 && text.find_first_not_of("0123456789") == std::string::npos;
    }

    void result(const std::string& line) {
        std::vector<std::string> field;
        size_t pos = 0;
        while (true) {
            auto next = line.find('\t', pos);
            field.push_back(line.substr(pos, next - pos));
            if (next == std::string::npos) break;
            pos = next + 1;
        }
        if (field.size() == 2) {
            if (field[0] == "more") more = true;
            if (field[0] == "rating") rating = field[1];
            if (field[0] == "error" || field[0] == "ok") {
                message = field[1];
                failed = field[0] == "error";
            }
        } else if (field.size() == 5 && numeric(field[1])) {
            if (field[0] == "mod") mods.push_back({field[1], field[2], field[3], field[4], {}});
            if (field[0] == "file") files.push_back({field[1], field[2], {}, field[3], field[4]});
        }
    }

    // SDL's process pipe is nonblocking. Never block drawing on a network request.
    bool poll() {
        if (!process) return false;
        int code = 0;
        const bool done = SDL_WaitProcess(process, false, &code);
        auto* pipe = SDL_GetProcessOutput(process);
        char data[1024];
        while (pipe && output.size() <= 65536) {
            const size_t n = SDL_ReadIO(pipe, data, sizeof data);
            if (!n) break;
            output.append(data, n);
            // Consume complete worker updates as they arrive, retaining any
            // split line and the eventual result. A slow transfer can produce
            // more than 64 KiB of status text over its lifetime.
            while (downloading && (!output.compare(0, 9, "progress\t") ||
                                   !output.compare(0, 9, "checking\t"))) {
                const auto end = output.find('\n');
                if (end == std::string::npos) break;
                downloading = output[0] == 'p';
                message = output.substr(9, end - 9);
                output.erase(0, end + 1);
                started = SDL_GetTicks();
            }
        }
        if (!done && SDL_GetTicks() - started < (installing ? 900000u : 60000u) && output.size() <= 65536) return false;
        if (!done) close();
        else {
            SDL_DestroyProcess(process);
            process = nullptr;
        }
        failed = code != 0 || !done;
        message.clear();
        if (done) {
            size_t pos = 0, end;
            while ((end = output.find('\n', pos)) != std::string::npos) {
                result(output.substr(pos, end - pos));
                pos = end + 1;
            }
        }
        const bool installed = installing && done && !code && !failed && !message.empty();
        if (installing && !installed) failed = true;
        installing = downloading = false;
        if (failed && message.empty())
            message = done ? "Could not read the mod installer response." : "Request timed out. Refresh to try again.";
        if (installed) screen = Screen::Local;
        return installed;
    }

    void local(const fs::path& folder, const char* serial) {
        static const char* const patterns[] = {"*.zip", "*.ZIP"};
        auto start_dir = dialog_start("");
        if (const char* file = tinyfd_openFileDialog("Install AC1Recomp mod", start_dir.c_str(),
                                                     2, patterns, "Mod ZIP", 0))
            start({"local", file, folder.u8string(), serial}, "Checking local ZIP...", true);
    }

    bool back() {
        if (installing) return true;
        close();
        if (screen == Screen::Local) return false;
        screen = screen == Screen::Files ? Screen::Catalog : Screen::Local;
        message.clear();
        failed = false;
        return true;
    }

    void status() const {
        if (message.empty()) return;
        ImGui::PushStyleColor(ImGuiCol_Text, failed ? kBad : process ? kAmber : kGood);
        ImGui::TextWrapped("%s", message.c_str());
        ImGui::PopStyleColor();
    }

    void browse(const fs::path& folder, const char* serial) {
        const bool page_of_files = screen == Screen::Files;
        ImGui::BeginDisabled(installing);
        if (ImGui::Button(page_of_files ? "Back to catalog" : "Back to installed")) {
            back();
            ImGui::EndDisabled();
            return;
        }
        ImGui::SameLine();
        const std::string url = page_of_files ? "https://gamebanana.com/mods/" + selected.id
                                             : "https://gamebanana.com/games/26866";
        if (ImGui::Button(page_of_files ? "View mod page" : "Open game page")) SDL_OpenURL(url.c_str());
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(process);
        if (ImGui::Button("Refresh")) {
            if (page_of_files) details(selected);
            else catalog(page);
        }
        ImGui::EndDisabled();
        if (page_of_files) {
            ImGui::TextWrapped("%s  /  %s", selected.name.c_str(), selected.author.c_str());
            if (!rating.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, kAmber);
                ImGui::TextWrapped("Content warning: %s", rating.c_str());
                ImGui::PopStyleColor();
            }
            note("Install adds the selected ZIP to Local Mods immediately. Only install mods from creators you trust.");
        } else {
            note("Armored Core community mods. Check the mod page for supported games and installation notes.");
        }
        if (downloading && ImGui::Button("Cancel download")) {
            close();
            downloading = installing = failed = false;
            message = "Download canceled.";
            output.clear();
        }
        if (downloading) ImGui::SameLine();
        status();
        ImGui::BeginChild("store_rows", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()),
                          ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
        const auto& entries = page_of_files ? files : mods;
        if (!process && !failed && entries.empty())
            note(page_of_files ? "No active files. Check the mod page." : "No public mods on this page.");
        ImGui::BeginDisabled(process);
        for (const auto& entry : entries) {
            ImGui::PushID(entry.id.c_str());
            if (page_of_files) {
                const bool ready = entry.status == "ready";
                ImGui::BeginDisabled(!ready);
                if (ImGui::Button("Install"))
                    start({"install", "--progress", selected.id, entry.id, folder.u8string(), serial}, "Downloading and checking ZIP...", true);
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::TextWrapped("%s  /  %s", entry.name.c_str(), entry.version.c_str());
                if (!ready) ImGui::TextColored(kAmber, "%s", entry.status.c_str());
            } else {
                if (ImGui::Button("Files")) details(entry);
                ImGui::SameLine();
                ImGui::TextWrapped("%s  /  %s  /  %s", entry.name.c_str(), entry.version.c_str(), entry.author.c_str());
            }
            ImGui::Separator();
            ImGui::PopID();
        }
        ImGui::EndDisabled();
        ImGui::EndChild();
        if (!page_of_files) {
            ImGui::BeginDisabled(process || page <= 1);
            if (ImGui::Button("Previous")) catalog(page - 1);
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::Text("Page %d", page);
            ImGui::SameLine();
            ImGui::BeginDisabled(process || !more);
            if (ImGui::Button("Next")) catalog(page + 1);
            ImGui::EndDisabled();
        }
    }
};
