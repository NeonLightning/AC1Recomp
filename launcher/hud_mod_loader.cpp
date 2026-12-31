// The committed mod plan selects presenters. Only data crosses into Unity.
// No downloaded assembly, library, script, filename or command is executed.
#include "mod_plugins.h"
#include "mod_runtime.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace {
namespace fs = std::filesystem;
constexpr unsigned kMaxPresenters = 16;
constexpr unsigned kMaxOptions = 32;
constexpr unsigned kMaxDocument = 16384;

fs::path session_directory() {
#ifdef _WIN32
    const auto* dir = _wgetenv(L"AC1_UI_DIR");
#else
    const auto* dir = std::getenv("AC1_UI_DIR");
#endif
    return dir && *dir ? fs::path(dir) : fs::path{};
}

unsigned count;
fs::path request_path(const fs::path& dir, unsigned index) {
    return dir / ("hud-" + std::to_string(index) + ".data");
}

void reset_presenters() {
    const auto dir = session_directory();
    if (!dir.empty()) {
        std::error_code ec;
        for (unsigned i = 0; i < count; ++i)
            fs::remove(request_path(dir, i), ec);
    }
    count = 0;
}

bool write_presenter(const PSXRecompV4::ModPackage& owner, const std::string& feature,
                     const fs::path& dir) {
    if (count >= kMaxPresenters) return false;
    const auto source = owner.root / "hud.json";
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(source, ec)) || ec) return false;
    const auto bytes = fs::file_size(source, ec);
    if (ec || !bytes || bytes > kMaxDocument) return false;
    std::string payload(static_cast<size_t>(bytes), '\0');
    std::ifstream file(source, std::ios::binary);
    if (!file.read(payload.data(), static_cast<std::streamsize>(bytes)) ||
        file.peek() != std::char_traits<char>::eof() ||
        payload.find('\0') != std::string::npos) return false;

    // Package and option ids have already passed the manifest id grammar.
    // Keep the committed scalar values separate from the JSON document.
    std::string header = owner.id + "\n" + feature + "\n";
    unsigned options = 0;
    for (const auto& option : owner.options) {
        if (option.feature_id != feature) continue;
        if (++options > kMaxOptions || option.id.size() > 128) return false;
        // The manifest guarantees a boolean sibling in this same feature.
        // Mask the exported value only, keeping the saved choice for re-enable.
        char blocker[sizeof("false")]{};
        if (!option.disabled_by.empty() &&
            !psx_mod_current_option_value(option.disabled_by.c_str(), blocker, sizeof blocker))
            return false;
        const bool disabled = std::string_view(blocker) == "true";
        char selected[257]{};
        if (!disabled && !psx_mod_current_option_value(option.id.c_str(), selected, sizeof selected))
            continue;
        const std::string_view value = disabled ? std::string_view(option.default_value)
                                                : std::string_view(selected);
        if (value.size() >= sizeof selected || value.find_first_of("\r\n\0", 0, 3) != std::string_view::npos)
            return false;
        header += option.id + "=";
        header += value;
        header += '\n';
    }
    if (header.size() > 16384) return false;
    const fs::path path = request_path(dir, count);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << header << '\n' << payload;
    out.close();
    if (!out) {
        fs::remove(path, ec);
        return false;
    }
    ++count;
    return true;
}

void activate_presenter() {
    const auto dir = session_directory();
    if (dir.empty()) return;
    std::string feature;
    const auto* owner = PSXRecompV4::mod_runtime_active_owner(feature);
    if (!owner || owner->origin != PSXRecompV4::ModPackageOrigin::Installed) return;
    if (!write_presenter(*owner, feature, dir))
        std::fprintf(stderr, "HUD mod %s/%s: invalid, missing or oversized hud.json or options\n",
                     owner->id.c_str(), feature.c_str());
}
} // namespace

PSX_MOD_CONSTRUCTOR(register_hud_mod_loader) {
    using namespace PSXRecompV4;
    mod_register_session_reset_plugin("ac.hud.v1", reset_presenters);
    mod_register_activation_plugin("ac.hud.v1", activate_presenter, true);
}
