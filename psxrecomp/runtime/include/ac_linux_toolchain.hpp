#pragma once
#ifdef __linux__
#include <cstdlib>
#include <filesystem>
#include <string>

// The AppImage gets its environment from AppRun. Extracted Linux releases
// keep the same SDK next to the setup hosts and outside managed profiles.
inline void ac_linux_toolchain(const std::filesystem::path& runtime) {
    const auto sdk = runtime / "toolchain";
    std::error_code ec;
    if (!std::filesystem::is_regular_file(sdk / "retcomm-toolchain.json", ec)) return;
    const char *active = std::getenv("RETCOMM_TOOLCHAIN_DIR");
    if (active && sdk == active && std::getenv("AC1_LINUX_SDK_READY")) return;
    for (auto name : {"CFLAGS","CXXFLAGS","CPPFLAGS","LDFLAGS","CPATH",
                      "C_INCLUDE_PATH","CPLUS_INCLUDE_PATH","LIBRARY_PATH","PYTHONHOME",
                      "PYTHONPATH","CMAKE_GENERATOR","CMAKE_GENERATOR_PLATFORM",
                      "CMAKE_GENERATOR_TOOLSET","PSXRECOMP_TOOLCHAIN_DIR","ZLIB_ROOT",
                      "SDL3_DIR","CMAKE_TOOLCHAIN_FILE","CMAKE_PREFIX_PATH","PKG_CONFIG_PATH"})
        unsetenv(name);
    auto prepend = [](const char *name, std::string value) {
        const char *old = std::getenv(name);
        if (old && *old) value += std::string(":") + old;
        setenv(name, value.c_str(), 1);
    };
    prepend("PATH", (sdk / "bin").string() + ":" + (sdk / "python/bin").string());
    prepend("LD_LIBRARY_PATH", (sdk / "lib").string());
    setenv("RETCOMM_TOOLCHAIN_DIR", sdk.c_str(), 1);
    setenv("RETCOMM_PYTHON", (sdk / "python/bin/python3").c_str(), 1);
    setenv("CC", (sdk / "bin/clang").c_str(), 1);
    setenv("CXX", (sdk / "bin/clang++").c_str(), 1);
    setenv("AR", (sdk / "bin/llvm-ar").c_str(), 1);
    setenv("RANLIB", (sdk / "bin/llvm-ranlib").c_str(), 1);
    setenv("CMAKE", (sdk / "bin/cmake").c_str(), 1);
    setenv("PKG_CONFIG_LIBDIR", (sdk / "deps/lib/pkgconfig").c_str(), 1);
    setenv("AC1_LINUX_SDK_READY", "1", 1);
}
#endif
