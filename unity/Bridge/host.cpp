#include <sys/shm.h>
#include <sys/socket.h>
#include <climits>
#include <sys/stat.h>
#include <system_error>
#include <atomic>
#include <cerrno>
#include <poll.h>
#include <thread>
#include <cstdio>
#include <csignal>
#include <unistd.h>
#include <sched.h>
#include <sys/wait.h>
#include <sys/prctl.h>
#include <fcntl.h>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include "offscreen.h"
#include "frame-wait.h"

// One bounded pipe per game. Keep stdout/stderr ordered and drain pending
// lines at exit even when a compiler grandchild still has the pipe open.
struct LogDrain {
    std::atomic<bool> done{false};
    std::thread worker;
    void start(int input,int output) {
        worker=std::thread([this,input,output] {
            char data[16384];
            pollfd p{input,POLLIN,0};
            for (;;) {
                bool closing=done.load();
                int ready=poll(&p,1,closing ? 0 : 100);
                if (ready<0 && errno==EINTR) continue;
                if (ready<0 || (!ready && closing)) break;
                if (!ready) continue;
                ssize_t n=read(input,data,sizeof data);
                if (n<0 && errno==EINTR) continue;
                if (n<=0) break;
                for (ssize_t pos=0;pos<n;) {
                    ssize_t w=write(output,data+pos,n-pos);
                    if (w<0 && errno==EINTR) continue;
                    if (w<=0) break;
                    pos+=w;
                }
            }
            close(input);
            close(output);
        });
    }
    ~LogDrain() {
        done.store(true);
        if (worker.joinable()) worker.join();
    }
};

static int renderer_result(int status) {
    if (WIFEXITED(status) && WEXITSTATUS(status)==0) return 0;
    if (WIFSIGNALED(status))
        fprintf(stderr,"AC1 renderer terminated by signal %d\n",WTERMSIG(status));
    else
        fprintf(stderr,"AC1 renderer exited with status %d\n",WIFEXITED(status) ? WEXITSTATUS(status) : status);
    return 3;
}

// Let the game thread handle the same quit event as a native window close.
// Calling exit() from a SIGTERM handler can reenter the allocator, the
// overlay loader or the card writer while it is still using its own state.
static int close_renderer(pid_t game,AC1Channel *io) {
    ac_request_close(io);
    int status=0;
    // Stay inside AC1Session.Dispose's 3500 ms transport wait.
    for (int i=0;i<150;++i) {
        pid_t done=waitpid(game,&status,WNOHANG);
        if (done==game) return renderer_result(status);
        if (done<0 && errno!=EINTR) return 3;
        usleep(20000);
    }
    fprintf(stderr,"AC1 renderer did not close within 3 seconds\n");
    kill(game,SIGKILL);
    while (waitpid(game,nullptr,0)<0 && errno==EINTR) {}
    return 3;
}

// Only the simulation owns the local cable. A second copy left open in
// either supervisor would hide a lost peer until the entire player exits.
static void drop_parent_cable() {
    const char* value=getenv("PSX_SIO1_FD");
    if (!value) return;
    char* end=nullptr;
    long fd=strtol(value,&end,10);
    int type=0;
    socklen_t n=sizeof(type);
    if (fd>2 && fd<=INT_MAX && !*end &&
        !getsockopt(int(fd),SOL_SOCKET,SO_TYPE,&type,&n) && type==SOCK_SEQPACKET)
        close(int(fd));
    unsetenv("PSX_SIO1_FD");
}

static int transport(char **args){
    unsigned char packet[14];
    if (fread(packet,sizeof(packet),1,stdin)!=1) return 1;
    int shmid=shmget(IPC_PRIVATE,ac_channel_size(),IPC_CREAT|0600);
    if(shmid<0) return 2;
    void* ptr=shmat(shmid,nullptr,0);
    shmctl(shmid,IPC_RMID,nullptr);
    if(ptr==(void*)-1) return 2;
    auto* io=static_cast<AC1Channel*>(ptr);
    auto* direct=&io->frames;
    ac_offer_frame_wake(io);
    char id[32];
    snprintf(id,sizeof(id),"%d",shmid);
    setenv("AC1_FRAME_ID",id,1);
    // Diagnostic output shares the simulation thread. Keep filesystem
    // latency out of that thread, including on NTFS cluster allocation.
    int log=open("logs/unity-game.log",
                 O_CREAT|O_WRONLY|O_TRUNC|O_CLOEXEC,0600);
    if (log<0) return 1;
    int channel[2];
    bool queued=!getenv("AC1_SYNC_LOG") && pipe2(channel,O_CLOEXEC)==0;
    auto parent=getpid();
    pid_t game=fork();
    if(game<0) return 1;
    if(!game){
        prctl(PR_SET_PDEATHSIG,SIGKILL);
        if(getppid()!=parent) _exit(1);
        if (queued) close(channel[0]);
        int sink=queued ? channel[1] : log;
        if (dup2(sink,1)<0 || dup2(sink,2)<0) _exit(1);
        close(sink);
        dup2(open("/dev/null",O_RDONLY),0);
        unsetenv("AC1_UNITY_TRANSPORT");
        setenv("AC1_UNITY_RENDER_CHILD","1",1);
        execv("/proc/self/exe",args);
        _exit(127);
    }
    drop_parent_cable();
    LogDrain drain;
    if (queued) {
        close(channel[1]);
        drain.start(channel[0],log);
    } else close(log);
    signal(SIGPIPE,SIG_IGN);
    const char *core=getenv("AC1_SIM_CORE");
    int status=0;
    const bool window=ac_window_enabled();
    unsigned char previous[14]={};
    do {
        if(waitpid(game,&status,WNOHANG)==game) return renderer_result(status);
        // Old offscreen clients always set both 0x80 and 0x08. Only
        // acknowledge the extension to clients that ask for it explicitly.
        bool negotiate=window && (packet[12]&0x88)==8;
        int bank=(packet[12]>>2)&1;
        bool wantsMesh=packet[12]&16;
        packet[12]&=0x63;
        if (memcmp(previous,packet,13) || packet[13] || ac_relative_motion(packet)) {
            unsigned head=__atomic_load_n(&io->head,__ATOMIC_RELAXED);
            if (head-__atomic_load_n(&io->tail,__ATOMIC_ACQUIRE)<AC1_QUEUE_SIZE) {
                memcpy(io->input[head%AC1_QUEUE_SIZE],packet,14);
                __atomic_store_n(&io->head,head+1,__ATOMIC_RELEASE);
                memcpy(previous,packet,13);
            }
        }
        {
            if(core) {
                char* end=nullptr;
                long index=strtol(core,&end,10);
                if (*core && !*end && index>=0 && index<CPU_SETSIZE) {
                    cpu_set_t cpus;
                    CPU_ZERO(&cpus);
                    CPU_SET(index,&cpus);
                    if(!sched_setaffinity(game,sizeof(cpus),&cpus))
                        fprintf(stderr,"AC1 simulation CPU %ld\n",index);
                }
                core=nullptr;
            }
            int expected=AC1_IDLE;
            __atomic_compare_exchange_n(&direct->state,&expected,(wantsMesh ? AC1_MESH0 : AC1_WRITE0)+bank,
                                        false,__ATOMIC_RELEASE,__ATOMIC_RELAXED);
            // Keep forwarding controls even while a paused game produces no frames.
            ac_wait_frame(io);
            int reply=__atomic_load_n(&direct->state,__ATOMIC_ACQUIRE);
            bool fresh=reply==AC1_READY;
            int tag=fresh ? (negotiate ? -4 : -3) : -2;
            if (fresh || reply==AC1_REPEAT) __atomic_store_n(&direct->state,AC1_IDLE,__ATOMIC_RELEASE);
            if (fwrite(&tag,4,1,stdout)!=1 ||
                (fresh && fwrite(&shmid,4,1,stdout)!=1) || fflush(stdout)) break;
            continue;
        }
    } while(fread(packet,sizeof(packet),1,stdin)==1);
    return close_renderer(game,io);
}

#include <dlfcn.h>
#include <filesystem>
#include <string>
#include <vector>
#include <sys/socket.h>
namespace fs=std::filesystem;

// Detailed Unity timings are emitted on the main thread. As for the game log, a
// synchronous allocation on a slow filesystem can stall the sampled frame.
// Give Unity a path it can open normally, backed by a bounded Linux pipe.
// Keep the direct log path if a pipe or /proc is unavailable.
class PlayerLog {
    LogDrain drain;
    int writer=-1;
public:
    explicit PlayerLog(std::string& path) {
        // Queue the half-second diagnostic stream. The normal FPS counter
        // doesn't emit it, so leave the ordinary player log alone.
        if (getenv("AC1_SYNC_LOG")) return;
        const char *mode=getenv("AC1_ASYNC_PLAYER_LOG");
        if (!mode) mode=getenv("PSX_RUNTIME_PERF_DIAG");
        if (!mode || std::strcmp(mode,"1")) return;
        int pipefd[2];
        if (pipe2(pipefd,O_CLOEXEC)<0) return;
        const auto release=[&] { close(pipefd[0]); close(pipefd[1]); };
        std::string queue="/proc/self/fd/"+std::to_string(pipefd[1]);
        if (access(queue.c_str(),W_OK)!=0) { release(); return; }
        int out=open(path.c_str(),O_WRONLY|O_CREAT|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0600);
        if (out<0) { release(); return; }
        struct stat st{};
        if (fstat(out,&st)<0 || !S_ISREG(st.st_mode) || ftruncate(out,0)<0) {
            close(out);
            release();
            return;
        }
        try { drain.start(pipefd[0],out); }
        catch (const std::system_error&) {
            close(out);
            release();
            return;
        }
        writer=pipefd[1];
        path.swap(queue);
    }
    ~PlayerLog() {
        if (writer>=0) close(writer);
    }
};

// Some Linux drivers disable their disk cache when the user cache root
// is missing at context creation. In a fresh profile this put the first
// expensive textured draw on the audio-critical path. Make only the user
// cache root, before either renderer starts. Keep explicit driver choices
// and existing permissions intact. A read-only profile must still launch.
static void prepare_gpu_cache_home() {
    if (getenv("__GL_SHADER_DISK_CACHE_PATH")) return;
    const char* enabled=getenv("__GL_SHADER_DISK_CACHE");
    if (enabled && !strcmp(enabled,"0")) return;
    const char* cache=getenv("XDG_CACHE_HOME");
    if (cache && *cache) {
        if (cache[0]=='/') (void)mkdir(cache,0700);
        return;
    }
    const char* home=getenv("HOME");
    if (home && home[0]=='/' && home[1])
        (void)mkdir((fs::path(home)/".cache").c_str(),0700);
}

// Run the existing transport and the native renderer as modes of the
// selected game. Only Unity presents a visible window.
static int ac_run(int argc,char **argv,bool window) {
    if (window ? setenv("AC1_WINDOW_CHANNEL","2",1) : unsetenv("AC1_WINDOW_CHANNEL")) return 2;
    if (getenv("AC1_UNITY_TRANSPORT")) return transport(argv);
    const auto exe=fs::read_symlink("/proc/self/exe");
    const auto bin=exe.parent_path();
    const auto root=bin.filename()=="build-release" ? bin.parent_path() : bin;
    const char* shared=getenv("PSX_SIO1_FD") ? getenv("AC1_LINK_PLAYER") : nullptr;
    const auto player=shared ? fs::path(shared) : root/"unity-player";
    const auto data=bin/(exe.filename().string()+"_Data");
    std::error_code ec;
    fs::create_directory_symlink((player/"AC1Unity_Data").lexically_relative(bin),data,ec);
    if (!fs::equivalent(data,player/"AC1Unity_Data",ec)) {
        fprintf(stderr,"Cannot open Unity data at %s\n",data.c_str());
        return 2;
    }
    prepare_gpu_cache_home();
    // Child X clients use the private virtual screen. Unity keeps the desktop display.
    auto lib=dlopen((player/"UnityPlayer.so").c_str(),RTLD_NOW|RTLD_GLOBAL);
    auto play=lib ? reinterpret_cast<int(*)(int,char**)>(dlsym(lib,"_Z10PlayerMainiPPc")) : nullptr;
    if (!play) { fprintf(stderr,"Cannot load Unity: %s\n",dlerror()); return 2; }
    fs::create_directories(root/"logs");
    char ui[]="/tmp/ac1-ui-XXXXXX";
    if (!mkdtemp(ui)) return 2;
    unsetenv("AC1_PIPE");
    unsetenv("AC1_DISPLAY_CAPTURE");
    setenv("AC1_UI_DIR",ui,1);
    setenv("AC1_LOADING_CHANNEL","1",1);
    setenv("AC1_LOADING_MODULES","1",1);
    setenv("AC1_LOADING_RETURN","1",1);
    // Preview only. Let an explicit diagnostic override disable any path.
    if (exe.filename()=="AC1" || exe.filename()=="ArmoredCoreProjectPhantasma") {
        setenv("AC1_MOVIE_HANDOFF","1",0);
        setenv("AC1_VK_HD_COPY","1",0);
        setenv("AC1_VK_EARLY_RECYCLE","1",0);
    }
    setenv("AC1_DATA",root.c_str(),1);
    setenv("AC1_RETURN_FILE",(fs::path(ui)/"return").c_str(),1);
    setenv("AC1_TITLE",exe.filename()=="AC1" ? "armored-core" :
           exe.filename()=="ArmoredCoreProjectPhantasma" ? "project-phantasma" : "master-of-arena",1);
    int fd[2];
    if (socketpair(AF_UNIX,SOCK_STREAM,0,fd)) return 2;
    std::vector<const char*> cmd={exe.c_str()};
    for(int i=1;i<argc;i++) cmd.push_back(argv[i]);
    cmd.push_back(nullptr);
    pid_t pid=fork();
    if (pid<0) return 2;
    if (!pid) {
        close(fd[0]);
        if (dup2(fd[1],0)<0 || dup2(fd[1],1)<0) _exit(1);
        close(fd[1]);
        setenv("AC1_UNITY_TRANSPORT","1",1);
        prctl(PR_SET_PDEATHSIG,SIGTERM);
        execv(cmd[0],const_cast<char**>(cmd.data()));
        _exit(127);
    }
    drop_parent_cable();
    close(fd[1]);
    unsigned char packet[14]={};
    packet[12]=0x88;
    if (send(fd[0],packet,sizeof(packet),MSG_NOSIGNAL)!=sizeof(packet)) return 2;
    const auto channel=std::to_string(pid)+","+std::to_string(fd[0]);
    setenv("AC1_BOOT_CHANNEL",channel.c_str(),1);
    std::string path=exe.string(), log=(root/"logs/unity-player.log").string();
    char vulkan[]="-force-vulkan", logFlag[]="-logFile";
    // Avoid restoring Unity's previous fullscreen swapchain before AC1Display
    // applies the actual profile. Start with the bridge's native dimensions.
    char mode[]="-screen-fullscreen", windowed[]="0";
    char width[]="-screen-width", w[]="960", height[]="-screen-height", h[]="540";
    int status;
    {
        PlayerLog logging(log);
        char *args[]={path.data(),vulkan,logFlag,log.data(),mode,windowed,width,w,height,h,nullptr};
        status=play(10,args);
    }
    unsetenv("AC1_WINDOW_CHANNEL");
    bool back=fs::exists(fs::path(ui)/"return");
    fs::remove_all(ui,ec);
    if (back && !getenv("RECOMPLAUNCHER_DATA")) {
        auto launcher=root/"ArmoredCoreLauncher";
        if (!fs::is_regular_file(launcher)) launcher=root.parent_path()/"ArmoredCoreLauncher";
        execl(launcher.c_str(),launcher.c_str(),nullptr);
    }
    return status;
}
// An older generated game still transfers the original 960x540 banks.
extern "C" int ac_start(int argc,char **argv) { return ac_run(argc,argv,false); }
extern "C" int ac_start_window(int argc,char **argv) { return ac_run(argc,argv,true); }
