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
int main(int argc, char** argv) {
#if !defined(PSX_GAME_SETUP_HOST)
    // Unity handles direct Play first. The common runtime entry handles the
    // title launcher once for both generated games and packaged setup hosts.
    bool present = false, skip = false;
    for (int i=1; i<argc; ++i) {
        if (!strcmp(argv[i],"--no-launcher")) present=true;
        if (!strncmp(argv[i],"--headless",10) || !strcmp(argv[i],"--hidden-window") || !strcmp(argv[i],"--launcher")) skip=true;
    }
    // Staged Link roles have private settings and share the installed player.
    // A standalone SIO harness with no player retains the native entry.
    const bool cable=getenv("PSX_SIO1_FD") || getenv("PSX_SIO1_PORT");
    if (present && !skip && (!cable || getenv("AC1_LINK_PLAYER")) && !getenv("AC1_NATIVE") &&
        !getenv("PSX_HEADLESS") && !getenv("AC1_UNITY_RENDER_CHILD")) {
        std::error_code ec;
        auto exe=ac_current_exe(ec);
        if (!ec) {
            auto root=exe.parent_path();
            if (root.filename()=="build-release") root=root.parent_path();
#ifdef _WIN32
            const auto* shared=cable ? _wgetenv(L"AC1_LINK_PLAYER") : nullptr;
            auto player=shared ? std::filesystem::path(shared) : root/L"unity-player";
            auto module=player/L"AC1Frontend.dll";
            auto lib=LoadLibraryExW(module.c_str(),nullptr,LOAD_WITH_ALTERED_SEARCH_PATH);
            auto start=lib ? reinterpret_cast<int(*)(int,char**)>(GetProcAddress(lib,"ac_start_window")) : nullptr;
            if (start) return start(argc,argv);
            fprintf(stderr,"Windows Unity frontend unavailable (%lu). Install matching files and run Set Up.\n",GetLastError());
            return 2;
#else
            const auto* shared=cable ? getenv("AC1_LINK_PLAYER") : nullptr;
            auto player=shared ? std::filesystem::path(shared) : root/"unity-player";
            auto module=player/"libAC1Frontend.so";
            if (std::filesystem::is_regular_file(module,ec)) {
                void *lib=dlopen(module.c_str(),RTLD_NOW|RTLD_LOCAL);
                auto start=lib ? reinterpret_cast<int(*)(int,char**)>(dlsym(lib,"ac_start_window")) : nullptr;
                if (start) return start(argc,argv);
                fprintf(stderr,"Unity unavailable: %s. Install matching files and run Set Up.\n",dlerror());
                return 2;
            }
#endif
        }
    }
#endif
