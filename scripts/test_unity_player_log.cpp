// Linux. Build with -std=c++17 -pthread -ldl -Wl,--wrap=write.
// Use only a new temporary directory. Neither Unity nor any game files are needed.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <fstream>
#include <iterator>
#include "../unity/Bridge/host.cpp"

static std::atomic<bool> hold{false}, inside{false};
static struct stat target{};
extern "C" ssize_t __real_write(int, const void*, size_t);

// Model a delayed filesystem write without relying on disk or scheduler speed.
extern "C" ssize_t __wrap_write(int fd, const void* data, size_t bytes) {
    struct stat out{};
    if (hold && fstat(fd,&out)==0 && out.st_dev==target.st_dev && out.st_ino==target.st_ino) {
        inside=true;
        while (hold) usleep(1000);
    }
    return __real_write(fd,data,bytes);
}

static std::string contents(const std::string& path) {
    std::ifstream stream(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>()};
}

int main() {
    alarm(12);
    char temp[]="/tmp/ac1-player-log.XXXXXX";
    assert(mkdtemp(temp));
    std::string dest=std::string(temp)+"/unity-player.log";
    std::string expected="early loading\n";
    unsetenv("AC1_SYNC_LOG");
    unsetenv("AC1_ASYNC_PLAYER_LOG");
    unsetenv("PSX_RUNTIME_PERF_DIAG");
    std::string normal=dest;
    { PlayerLog direct(normal); assert(normal==dest); }
    assert(access(dest.c_str(),F_OK)<0);
    setenv("PSX_RUNTIME_PERF_DIAG","0",1);
    { PlayerLog quiet(normal); assert(normal==dest); }
    setenv("PSX_RUNTIME_PERF_DIAG","1",1);
    setenv("AC1_ASYNC_PLAYER_LOG","0",1);
    { PlayerLog off(normal); assert(normal==dest); }
    unsetenv("AC1_ASYNC_PLAYER_LOG");
    setenv("AC1_SYNC_LOG","1",1);
    { PlayerLog force(normal); assert(normal==dest); }
    unsetenv("AC1_SYNC_LOG");
    assert(access(dest.c_str(),F_OK)<0);
    { std::ofstream old(dest); old<<std::string(500000,'x'); }
    assert(stat(dest.c_str(),&target)==0);
    std::string path=dest;
    {
        PlayerLog queue(path);
        assert(path.find("/proc/self/fd/")==0);
        auto* stream=fopen(path.c_str(),"wb");
        assert(stream);
        struct stat st{};
        assert(fstat(fileno(stream),&st)==0 && S_ISFIFO(st.st_mode));
        hold=true;
        assert(fputs(expected.c_str(),stream)>=0 && fflush(stream)==0);
        while (!inside) usleep(1000);
        // The sink is blocked. A second ordinary message still returns.
        const char* tick="frame timing\n";
        assert(fputs(tick,stream)>=0 && fflush(stream)==0);
        expected+=tick;
        assert(contents(dest).empty());
        hold=false;
        std::string chunk(40001,'X');
        for (unsigned i=0;i<6;++i) {
            chunk[0]=static_cast<char>('0'+i);
            expected+=chunk;
            assert(fwrite(chunk.data(),1,chunk.size(),stream)==chunk.size());
        }
        assert(fputs("shutdown\n",stream)>=0);
        expected+="shutdown\n";
        assert(fclose(stream)==0);
    }
    assert(contents(dest)==expected);
    assert(access(path.c_str(),F_OK)<0);
    path=dest;
    unsetenv("PSX_RUNTIME_PERF_DIAG");
    setenv("AC1_ASYNC_PLAYER_LOG","1",1);
    std::string forced=dest+".manual";
    { PlayerLog queue(forced); assert(forced.find("/proc/self/fd/")==0); }
    assert(unlink((dest+".manual").c_str())==0);
    setenv("AC1_SYNC_LOG","1",1);
    { PlayerLog direct(path); assert(path==dest); }
    unsetenv("AC1_SYNC_LOG");
    std::string link=dest+".symlink";
    assert(symlink(dest.c_str(),link.c_str())==0);
    path=link;
    { PlayerLog skip(path); assert(path==link); }
    assert(contents(dest)==expected);
    std::string missing=std::string(temp)+"/none/file";
    path=missing;
    { PlayerLog skip(path); assert(path==missing); }
    assert(unlink(link.c_str())==0);
    assert(unlink(dest.c_str())==0);
    assert(rmdir(temp)==0);
    puts("Player logging, bounded pipe, shutdown and fallback OK");
}
