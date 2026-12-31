// Linux. Build with -std=c++17 -pthread -ldl. Uses only a temporary profile.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <fstream>
#include "../unity/Bridge/host.cpp"

int main() {
    char tmp[]="ac1-profile-XXXXXX";
    assert(mkdtemp(tmp));
    auto root=fs::absolute(tmp);
    fs::current_path(root);
    unsetenv("HOME");
    unsetenv("XDG_CACHE_HOME");
    unsetenv("__GL_SHADER_DISK_CACHE");
    unsetenv("__GL_SHADER_DISK_CACHE_PATH");
    prepare_gpu_cache_home();
    assert(fs::is_empty(root));
    setenv("HOME","relative",1);
    fs::create_directory("relative");
    prepare_gpu_cache_home();
    assert(fs::is_empty("relative"));
    setenv("HOME",root.c_str(),1);
    setenv("__GL_SHADER_DISK_CACHE","0",1);
    prepare_gpu_cache_home();
    assert(!fs::exists(".cache"));
    unsetenv("__GL_SHADER_DISK_CACHE");
    setenv("__GL_SHADER_DISK_CACHE_PATH",(root/"explicit").c_str(),1);
    prepare_gpu_cache_home();
    assert(!fs::exists(".cache") && !fs::exists("explicit"));
    unsetenv("__GL_SHADER_DISK_CACHE_PATH");
    setenv("XDG_CACHE_HOME","relative/xdg",1);
    prepare_gpu_cache_home();
    assert(fs::is_empty("relative") && !fs::exists(".cache"));
    setenv("XDG_CACHE_HOME",(root/"missing"/"xdg").c_str(),1);
    prepare_gpu_cache_home();
    assert(!fs::exists("missing") && !fs::exists(".cache"));
    setenv("XDG_CACHE_HOME",(root/"xdg").c_str(),1);
    prepare_gpu_cache_home();
    struct stat info{};
    assert(!stat("xdg",&info) && S_ISDIR(info.st_mode) && !(info.st_mode&0077));
    assert(!fs::exists(".cache"));
    std::ofstream("xdg/keep")<<"ok";
    assert(!chmod("xdg",0750));
    prepare_gpu_cache_home();
    assert(!stat("xdg",&info) && (info.st_mode&0777)==0750 && fs::file_size("xdg/keep")==2);
    setenv("XDG_CACHE_HOME","",1);
    prepare_gpu_cache_home();
    assert(!stat(".cache",&info) && S_ISDIR(info.st_mode) && !(info.st_mode&0077));
    fs::remove(".cache");
    std::ofstream(".cache")<<"regular";
    unsetenv("XDG_CACHE_HOME");
    prepare_gpu_cache_home();
    assert(fs::is_regular_file(".cache") && fs::file_size(".cache")==7);
    assert(!getenv("XDG_CACHE_HOME") && !getenv("__GL_SHADER_DISK_CACHE") &&
           !getenv("__GL_SHADER_DISK_CACHE_PATH"));
    fs::current_path(root.parent_path());
    fs::remove_all(root);
    puts("Linux driver cache profile checks passed");
}
