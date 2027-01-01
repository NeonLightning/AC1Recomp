#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <filesystem>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include "offscreen.h"

namespace fs=std::filesystem;
static AC1Channel *channel;
static DWORD channelBytes;
extern "C" __declspec(dllexport) int ac_window_channel(const AC1Channel *view,int start,int stride) {
    return channel && view==channel && channelBytes==sizeof(AC1WindowChannel) &&
           start==AC1_WINDOW_OFFSET && stride==AC1_WINDOW_BYTES;
}
static HANDLE game;

extern "C" __declspec(dllexport) AC1Channel *ac_channel() { return channel; }

// The managed player must never read beyond an older host's mapping.
static_assert(sizeof(AC1Channel)==offsetof(AC1Channel,loading)+24,
              "Windows channel must end with the loading module count");
extern "C" __declspec(dllexport) int ac_loading_channel(const AC1Channel* view,int offset,int bytes) {
    return channel && view==channel && offset==int(offsetof(AC1Channel,loading)) &&
           bytes==int(sizeof(AC1Channel));
}

// The managed worker holds a bank until Texture2D has consumed its contents.
// Polling has a deadline so input still reaches a paused game.
extern "C" __declspec(dllexport) int ac_exchange(const unsigned char *packet,int bank,int mesh) {
    if (!channel || !game || unsigned(bank)>1) return -2;
    static unsigned char previous[14]={};
    if (memcmp(previous,packet,13) || packet[13] || ac_relative_motion(packet)) {
        unsigned head=__atomic_load_n(&channel->head,__ATOMIC_RELAXED);
        if (head-__atomic_load_n(&channel->tail,__ATOMIC_ACQUIRE)<AC1_QUEUE_SIZE) {
            memcpy(channel->input[head%AC1_QUEUE_SIZE],packet,14);
            __atomic_store_n(&channel->head,head+1,__ATOMIC_RELEASE);
            memcpy(previous,packet,13);
        }
    }
    auto &state=channel->frames.state;
    int idle=AC1_IDLE;
    __atomic_compare_exchange_n(&state,&idle,(mesh ? AC1_MESH0 : AC1_WRITE0)+bank,
                                false,__ATOMIC_RELEASE,__ATOMIC_RELAXED);
    for (int i=0;i<12;++i) {
        int current=__atomic_load_n(&state,__ATOMIC_ACQUIRE);
        if (current==AC1_READY || current==AC1_REPEAT) {
            __atomic_store_n(&state,AC1_IDLE,__ATOMIC_RELEASE);
            return current==AC1_READY;
        }
        if (WaitForSingleObject(game,1)!=WAIT_TIMEOUT) {
            DWORD status=1;
            return GetExitCodeProcess(game,&status) && status==0 ? -1 : -2;
        }
    }
    return 0;
}

// Unity discovers data by the name of the current executable. Hard links
// work on NTFS without developer mode. Use copies on exFAT.
static void mirror(const fs::path &src,const fs::path &dst) {
    for (const auto &entry:fs::recursive_directory_iterator(src)) {
        if (!entry.is_regular_file()) continue;
        auto target=dst/entry.path().lexically_relative(src);
        fs::create_directories(target.parent_path());
        std::error_code ec;
        if (fs::equivalent(entry.path(),target,ec)) continue;
        auto temp=target;
        temp+=L".ac1-"+std::to_wstring(GetCurrentProcessId());
        fs::create_hard_link(entry.path(),temp,ec);
        if (ec) fs::copy_file(entry.path(),temp);
        if (!MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING)) {
            fs::remove(temp);
            throw std::runtime_error("Cannot replace Unity data");
        }
    }
}

static int run(bool window) {
    wchar_t path[32768];
    if (!GetModuleFileNameW(nullptr,path,32768)) return 2;
    fs::path exe(path), bin=exe.parent_path();
    auto root=bin.filename()=="build-release" ? bin.parent_path() : bin;
    const auto* shared=GetEnvironmentVariableW(L"PSX_SIO1_PORT",nullptr,0) ? _wgetenv(L"AC1_LINK_PLAYER") : nullptr;
    auto player=shared ? fs::path(shared) : root/L"unity-player";
    mirror(player/L"AC1Unity_Data",bin/(exe.stem().wstring()+L"_Data"));
    mirror(player/L"MonoBleedingEdge",bin/L"MonoBleedingEdge");
    fs::create_directories(root/L"logs");
    auto ui=root/L"logs"/("unity-ui-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    if (!fs::create_directory(ui)) return 2;
    SetEnvironmentVariableW(L"AC1_UI_DIR",ui.c_str());
    SetEnvironmentVariableW(L"AC1_RETURN_FILE",(ui/L"return").c_str());
    SetEnvironmentVariableW(L"AC1_DATA",root.c_str());
    SetEnvironmentVariableW(L"AC1_TITLE",exe.stem()=="AC1" ? L"armored-core" :
        exe.stem()=="ArmoredCoreProjectPhantasma" ? L"project-phantasma" : L"master-of-arena");
    SECURITY_ATTRIBUTES sa={sizeof(sa),nullptr,TRUE};
    if (!SetEnvironmentVariableW(L"AC1_WINDOW_CHANNEL",window ? L"2" : L"0")) return 2;
    const DWORD size=window ? sizeof(AC1WindowChannel) : sizeof(AC1Channel);
    auto mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE|(window ? SEC_RESERVE : 0),0,size,nullptr);
    channel=(AC1Channel*)MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,size);
    if (window && (!channel || !VirtualAlloc(channel,AC1_WINDOW_OFFSET,MEM_COMMIT,PAGE_READWRITE))) return 2;
    if (!channel) return 2;
    channelBytes=size;
    if (!SetEnvironmentVariableW(L"AC1_LOADING_CHANNEL",L"1") ||
        !SetEnvironmentVariableW(L"AC1_LOADING_MODULES",L"1") ||
        !SetEnvironmentVariableW(L"AC1_LOADING_RETURN",L"1")) return 2;
    auto job=CreateJobObjectW(nullptr,nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof(limits))) return 2;
    auto log=CreateFileW((root/L"logs/unity-game.log").c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                         &sa,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (log==INVALID_HANDLE_VALUE) return 2;
    STARTUPINFOW si{};
    si.cb=sizeof(si);
    si.dwFlags=STARTF_USESTDHANDLES;
    si.hStdOutput=si.hStdError=log;
    si.hStdInput=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr);
    PROCESS_INFORMATION pi{};
    SetEnvironmentVariableW(L"AC1_FRAME_ID",std::to_wstring((uintptr_t)mapping).c_str());
    SetEnvironmentVariableW(L"AC1_UNITY_RENDER_CHILD",L"1");
    std::wstring cmd=GetCommandLineW();
    BOOL ok=CreateProcessW(path,cmd.data(),nullptr,nullptr,TRUE,CREATE_SUSPENDED|CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi);
    SetEnvironmentVariableW(L"AC1_UNITY_RENDER_CHILD",nullptr);
    SetEnvironmentVariableW(L"AC1_FRAME_ID",nullptr);
    CloseHandle(log);
    CloseHandle(si.hStdInput);
    CloseHandle(mapping);
    if (!ok) return 2;
    game=pi.hProcess;
    if (!AssignProcessToJobObject(job,game) || ResumeThread(pi.hThread)==DWORD(-1)) {
        TerminateProcess(game,2);
        return 2;
    }
    CloseHandle(pi.hThread);
    auto dll=LoadLibraryExW((player/L"UnityPlayer.dll").c_str(),nullptr,LOAD_WITH_ALTERED_SEARCH_PATH);
    using Main=int(WINAPI*)(HINSTANCE,HINSTANCE,LPWSTR,int);
    auto play=dll ? (Main)GetProcAddress(dll,"UnityMain") : nullptr;
    std::wstring args=L"-logFile \""+(root/L"logs/unity-player.log").wstring()+L"\"";
    int status=play ? play(GetModuleHandleW(nullptr),nullptr,args.data(),SW_SHOWDEFAULT) : 2;
    CloseHandle(job);
    WaitForSingleObject(game,3000);
    CloseHandle(game);
    UnmapViewOfFile(channel);
    channel=nullptr;
    channelBytes=0;
    SetEnvironmentVariableW(L"AC1_WINDOW_CHANNEL",nullptr);
    SetEnvironmentVariableW(L"AC1_LOADING_CHANNEL",nullptr);
    SetEnvironmentVariableW(L"AC1_LOADING_MODULES",nullptr);
    SetEnvironmentVariableW(L"AC1_LOADING_RETURN",nullptr);
    bool back=fs::exists(ui/L"return");
    fs::remove_all(ui);
    if (back && !GetEnvironmentVariableW(L"RECOMPLAUNCHER_DATA",nullptr,0)) {
        auto launcher=root/L"ArmoredCoreLauncher.exe";
        if (!fs::exists(launcher)) launcher=root.parent_path()/launcher.filename();
        STARTUPINFOW start{};
        start.cb=sizeof(start);
        if (CreateProcessW(launcher.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,nullptr,&start,&pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    return status;
}
static int ac_run(bool window) {
    try { return run(window); }
    catch (const std::exception &error) { fprintf(stderr,"Unity: %s\n",error.what()); return 2; }
}
extern "C" __declspec(dllexport) int ac_start(int,char**) { return ac_run(false); }
extern "C" __declspec(dllexport) int ac_start_window(int,char**) { return ac_run(true); }
