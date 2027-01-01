// Link VS runs separately from the normal game launcher. Both address lookup
// and the game bridge report progress through nonblocking SDL process pipes.
#if defined(__linux__) || defined(_WIN32)
namespace LinkVS {
struct Worker {
    SDL_Process* process = nullptr;
    std::string pending;
    bool start(std::vector<std::string> args) {
        const auto script = (g_root / "scripts/link_network.py").u8string();
#ifdef _WIN32
        const auto python = (g_exe_dir / "overlay_toolchain/python/python.exe").u8string();
#else
        const auto embedded = g_exe_dir / "overlay_toolchain/python/bin/python3";
        // Source builds can use system Python. A release always uses its own.
        const auto python = fs::exists(g_exe_dir / "setup-files.json") || fs::exists(embedded)
                                ? embedded.u8string() : std::string("python3");
#endif
        std::vector<const char*> cmd = {python.c_str(), "-I", "-B", "-u", script.c_str()};
        for (const auto& arg : args) cmd.push_back(arg.c_str());
        cmd.push_back(nullptr);
        pending.clear();
        process = SDL_CreateProcess(cmd.data(), true);
        return process != nullptr;
    }
    void close() {
        if (!process) return;
        SDL_KillProcess(process, false);
        int result;
        SDL_WaitProcess(process, true, &result);
        SDL_DestroyProcess(process);
        process = nullptr;
    }
};

static Worker lookup, session;
static int mode = -1;
static std::string lan, wan, status;
static bool error, connected, stopping;
static char address[64] = {};
static char port[16] = {};

static void update(Worker& job) {
    if (!job.process) return;
    auto* out = SDL_GetProcessOutput(job.process);
    int result = 0;
    bool finished = SDL_WaitProcess(job.process, false, &result);
    char buf[512];
    while (out) {
        size_t n = SDL_ReadIO(out, buf, sizeof buf);
        if (!n) break;
        job.pending.append(buf, n);
    }
    size_t end;
    while ((end = job.pending.find('\n')) != std::string::npos) {
        std::string line = trim(job.pending.substr(0, end));
        job.pending.erase(0, end + 1);
        const auto sep = line.find(' ');
        if (sep == std::string::npos) continue;
        auto kind = line.substr(0, sep), value = line.substr(sep + 1);
        if (kind == "LAN") lan = value;
        else if (kind == "WAN") wan = value;
        else if (kind == "CONNECTED" || kind == "STATUS" || kind == "ERROR") {
            connected = kind == "CONNECTED";
            error = kind == "ERROR";
            status = value;
        }
    }
    if (!finished) return;
    SDL_DestroyProcess(job.process);
    job.process = nullptr;
    if (&job == &lookup && lan.empty()) lan = "Unavailable";
    if (&job == &session) {
        connected = false;
        if (stopping) { status = "Stopped."; error = stopping = false; }
        else if (result && !error) { status = "Link helper exited unexpectedly."; error = true; }
    }
}

static void refresh() {
    if (lookup.process) return;
    lan.clear();
    wan.clear();
    if (!lookup.start({"addresses"})) lan = "Unavailable";
}

static void ip_row(const char* label, const std::string& ip) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kMuted, "%s", label);
    ImGui::SameLine(116 * g_ui);
    ImGui::TextUnformatted(ip.empty() ? (lookup.process ? "Looking up..." : "Unavailable") : ip.c_str());
    if (!ip.empty() && ip != "Unavailable") {
        ImGui::PushID(label);
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy")) SDL_SetClipboardText(ip.c_str());
        ImGui::PopID();
    }
}

static std::string selected_device() {
    if (g_device == "keyboard") return "keyboard";
    if (g_device == "auto") {
        if (g_pads.empty()) return "keyboard";
        return g_pads[mode == 1 && g_pads.size() > 1 ? 1 : 0].key;
    }
    const auto* pad = selected_pad();
    return pad ? pad->key : std::string();
}

template<class SaveProfile>
static void panel(int selected, SaveProfile save_profile) {
    heading("VS", "LINK CABLE");
    // Selecting another title in the hub must not relabel a running session.
    static int game = -1, boot = 1;
    if (!session.process) {
        if (game != selected) { status.clear(); error = false; }
        game = selected;
        const auto& state = g_state[game];
        boot = state.edit.empty() ? 0 : std::clamp(state.boot, 1, (int)state.edit.size());
    }
    ImGui::TextColored(kCyan, "%s", kGames[game].title);
    if (g_state[game].multi() && boot) {
        ImGui::SameLine();
        ImGui::TextColored(kMuted, "Disc %d", boot);
    }
    static bool seeded = false;
    if (!seeded) {
        std::snprintf(port, sizeof port, "%d", g_link_port);
        seeded = true;
    }
    ImGui::BeginDisabled(session.process != nullptr);
    if (ImGui::RadioButton("Host", mode == 0)) {
        mode = 0;
        status.clear();
        refresh();
    }
    ImGui::SameLine(145 * g_ui);
    if (ImGui::RadioButton("Client", mode == 1)) {
        mode = 1;
        status.clear();
    }
    ImGui::EndDisabled();
    ImGui::Spacing();
    if (mode == 0) {
        ip_row("LAN IP", lan);
        if (!wan.empty()) {
            ip_row("WAN IP", wan);
        } else {
            ImGui::BeginDisabled(lookup.process != nullptr);
            if (ImGui::Button("Look up WAN IP")) {
                if (!lookup.start({"wan"})) wan = "Unavailable";
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextColored(kMuted, "Uses api.ipify.org");
        }
    }
    ImGui::BeginDisabled(session.process != nullptr);
    if (mode == 1) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Host IP");
        ImGui::SameLine(116 * g_ui);
        ImGui::SetNextItemWidth(255 * g_ui);
        ImGui::InputTextWithHint("##hostip", "192.168.1.10", address, sizeof address);
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("TCP port");
    ImGui::SameLine(116 * g_ui);
    ImGui::SetNextItemWidth(145 * g_ui);
    ImGui::InputText("##linkport", port, sizeof port, ImGuiInputTextFlags_CharsDecimal);
    const long number = std::strtol(port, nullptr, 10);
    const bool valid = std::strspn(port, "0123456789") == std::strlen(port)
        && number >= 1 && number <= 65535;
    if (valid) g_link_port = static_cast<int>(number);
    else ImGui::TextColored(kBad, "Enter a port from 1 to 65535.");
    const auto device = selected_device();
    if (device.empty())
        ImGui::TextColored(kBad, "Reconnect the controller or change Controls > Scheme.");
    ImGui::EndDisabled();
    ImGui::Spacing();
    if (session.process) {
        ImGui::BeginDisabled(stopping);
        if (ImGui::Button(connected ? "Disconnect" : "Stop", ImVec2(165*g_ui, 0))) {
            stopping = true;
            status = "Stopping...";
            SDL_KillProcess(session.process, false);
        }
        ImGui::EndDisabled();
    } else if (mode >= 0) {
        ImGui::BeginDisabled(device.empty() || !valid || (mode == 1 && trim(address).empty()));
        if (ImGui::Button(mode ? "Connect" : "Serve", ImVec2(165*g_ui, 0))) {
            error = connected = false;
            const std::string disc = boot ? g_state[game].edit[boot - 1].data() : "";
            std::error_code ec;
            if (disc.empty() || !fs::is_regular_file(fs::u8path(disc), ec)) {
                status = "Select a valid disc on the Game tab first.";
                error = true;
            } else {
                status = mode ? "Connecting..." : "Starting server...";
                const auto cards = save_profile();
                std::vector<std::string> args = {
                    mode ? "client" : "host", std::to_string(g_link_port),
                    mode ? trim(address) : "-", g_exe_dir.u8string(), disc,
                    "--controller", device, "--game", kGames[game].id,
                    "--disc-index", std::to_string(boot)
                };
                if (!cards.empty()) args.insert(args.end(), {"--memcard-dir", cards});
                if (!session.start(args)) {
                    status = SDL_GetError();
                    error = true;
                }
            }
        }
        ImGui::EndDisabled();
    }
    if (!status.empty()) {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, error ? kBad : connected ? kGood : kCyan);
        ImGui::TextWrapped("%s", status.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (mode < 0) note("Choose Host to see your LAN IP. Choose Client to join a host.");
    if (mode == 0) note("Share the LAN IP on your own network. WAN lookup is optional for internet play. Incoming TCP connections must reach this port. Only serve for a trusted player.");
    if (mode == 1) note("Enter the host's IPv4 address and matching port. The host must click Serve first.");
    note("Choose the same game on both PCs. Keep the launcher open. Once connected, select VS Mode (Link) and then VS Start.");
}
}
#endif
