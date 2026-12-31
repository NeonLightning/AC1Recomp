#include <filesystem>
#ifdef _WIN32
static std::filesystem::path ac_current_exe(std::error_code& ec) {
    wchar_t name[32768];
    DWORD n=GetModuleFileNameW(nullptr,name,32768);
    if (!n || n>=32768) {
        ec=std::error_code(GetLastError(),std::system_category());
        return {};
    }
    return name;
}
#else
#include <dlfcn.h>
static std::filesystem::path ac_current_exe(std::error_code& ec) {
    return std::filesystem::read_symlink("/proc/self/exe",ec);
}
#endif
int ac_title_launcher(int argc, char** argv, const std::filesystem::path& exe);
int main(int argc, char** argv) {
#if !defined(PSX_GAME_SETUP_HOST)
    // Only interactive launches use the title-specific hub. Keep scripted and
    // managed sessions, native tools and Unity renderer children on their own paths.
    bool interactive = argc == 1 && !getenv("PSX_NO_LAUNCHER");
    for (int i = 1; i < argc; ++i)
        if (!strcmp(argv[i], "--launcher")) interactive = true;
    if (interactive && !getenv("AC1_DISC_TOOLS") && !getenv("PSX_SIO1_FD") && !getenv("PSX_SIO1_PORT") &&
        !getenv("PSX_HEADLESS") && !getenv("AC1_NATIVE") && !getenv("AC1_UNITY_RENDER_CHILD") &&
        !getenv("AC1_UNITY_TRANSPORT") && !getenv("RECOMPLAUNCHER_DATA")) {
        std::error_code ec;
        auto exe = ac_current_exe(ec);
        if (!ec && argc == 1) {
            const auto us = PSXRecompV4::load_user_settings(exe.parent_path() / "settings.toml");
            if (us.has_skip_launcher && us.skip_launcher) interactive = false;
        }
        if (!ec && interactive) {
            const int result = ac_title_launcher(argc, argv, exe);
            if (result >= 0) return result;
        }
    }
    bool present = false, skip = false;
    for (int i=1; i<argc; ++i) {
        if (!strcmp(argv[i],"--no-launcher")) present=true;
        if (!strncmp(argv[i],"--headless",10) || !strcmp(argv[i],"--hidden-window") || !strcmp(argv[i],"--launcher")) skip=true;
    }
    if (present && !skip && !getenv("PSX_SIO1_FD") && !getenv("PSX_SIO1_PORT") && !getenv("AC1_NATIVE") &&
        !getenv("PSX_HEADLESS") && !getenv("AC1_UNITY_RENDER_CHILD")) {
        std::error_code ec;
        auto exe=ac_current_exe(ec);
        if (!ec) {
            auto root=exe.parent_path();
            if (root.filename()=="build-release") root=root.parent_path();
#ifdef _WIN32
            auto module=root/L"unity-player/AC1Frontend.dll";
            auto lib=LoadLibraryExW(module.c_str(),nullptr,LOAD_WITH_ALTERED_SEARCH_PATH);
            auto start=lib ? reinterpret_cast<int(*)(int,char**)>(GetProcAddress(lib,"ac_start")) : nullptr;
            if (start) return start(argc,argv);
            fprintf(stderr,"Windows Unity frontend unavailable (%lu)\n",GetLastError());
            return 2;
#else
            auto module=root/"unity-player/libAC1Frontend.so";
            if (std::filesystem::is_regular_file(module,ec)) {
                void *lib=dlopen(module.c_str(),RTLD_NOW|RTLD_LOCAL);
                auto start=lib ? reinterpret_cast<int(*)(int,char**)>(dlsym(lib,"ac_start")) : nullptr;
                if (start) return start(argc,argv);
                fprintf(stderr,"Unity unavailable: %s. Running native.\n",dlerror());
            }
#endif
        }
    }
#endif
