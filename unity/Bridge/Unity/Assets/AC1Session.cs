using System;
using System.Diagnostics;
using System.IO;
using System.Threading;
using System.Runtime.InteropServices;

public sealed class AC1Session : IDisposable
{
    public const int Width = 960, Height = 540, Bytes = Width * Height * 4;
    [DllImport("libc")] static extern IntPtr shmat(int id, IntPtr address, int flags);
    [DllImport("libc")] static extern int shmdt(IntPtr address);
    IntPtr shared;
    int bank;
    bool sceneReady;
    bool active = true;
    public volatile string Transport;
    public volatile bool WantMesh;
    // Mirrors AC1Channel in offscreen.h. Both transports share the same layout.
    const int SceneBytes = 24 + 1024*512*2 + 49152*24*4;
    const int CombatOffset = 2*Bytes + 4 + 2*SceneBytes + 8 + 128*14;
    public int MovieFilter { get; private set; } = -1;
    public int FrameWidth { get; private set; } = Width;
    public int FrameHeight { get; private set; } = Height;

    // Legacy pixels, movie and scene descriptors stay at their original
    // offsets. Only a negotiated direct session may use the new banks.
    const int WindowOffset=16*1024*1024, WindowBytes=7680*4320*4;
    const int WindowFrame=-2;
    readonly bool windowChannel=Environment.GetEnvironmentVariable("AC1_WINDOW_CHANNEL")=="2";
    bool windowConfirmed;
    int windowRequest, sentWindow, menuViewport, sentViewport, menuState, sentMenuState;
    bool windowPixels;
    public static bool WindowValid(int w,int h) =>
        w>=64 && h>=64 && w<=8192 && h<=8192 && w*h<=WindowBytes/4;
    public void SetMenuViewport(int w,int h,int state) {
        if (!windowChannel || !WindowValid(w,h)) return;
        lock (gate) {
            menuViewport=w<<16 | h;
            // Screen.SetResolution is deferred. Keep the last confirmed mode
            // until the display reports the new one on a subsequent frame.
            if (state!=0) menuState=state;
            SendWindowSize();
        }
    }
    public void SetWindowSize(int w,int h) {
        if (!windowChannel || !WindowValid(w,h)) return;
        lock (gate) {
            windowRequest=w<<16 | h;
            SendWindowSize();
        }
    }
    void SendWindowSize() {
        // Publish each size as one aligned word. An output change in
        // fullscreen must leave the menu at the physical window size.
        if (!windowConfirmed || !LoadingMapped || !loadingChannel) return;
        if (menuViewport!=sentViewport) {
            Marshal.WriteInt32(shared,WindowOffset-8,menuViewport);
            sentViewport=menuViewport;
        }
        if (menuState!=sentMenuState) {
            Thread.MemoryBarrier();
            Marshal.WriteInt32(shared,WindowOffset-12,menuState);
            sentMenuState=menuState;
        }
        if (windowRequest==sentWindow) return;
        Marshal.WriteInt32(shared,WindowOffset-4,windowRequest);
        sentWindow=windowRequest;
    }
    IntPtr PixelBank(int index,bool window) =>
        IntPtr.Add(shared,window ? WindowOffset+index*WindowBytes : index*Bytes);

    // Read the scene header under the same bank lock as the pixel copy.
    bool ReadFrameFormat()
    {
        windowPixels=false;
        MovieFilter=-1;
        FrameWidth=Width;
        FrameHeight=Height;
        if (!sceneReady || shared==IntPtr.Zero) return true;
        var header=IntPtr.Add(shared,2*Bytes+4+bank*SceneBytes);
        int kind=Marshal.ReadInt32(header);
        if (kind>=0) return true;
        int width=Marshal.ReadInt32(header,12);
        int height=Marshal.ReadInt32(header,16);
        if (kind==WindowFrame) {
            if (!windowChannel || sentWindow==0 || !WindowValid(width,height)) return false;
            windowPixels=true;
        } else {
            if (kind!=-1 || width<=0 || width>Width || height<=0 || height>Height) return false;
            MovieFilter=Math.Max(0,Math.Min(3,Marshal.ReadInt32(header,4)));
        }
        FrameWidth=width;
        FrameHeight=height;
        return true;
    }

    // Older hosts and fallback transports must not access the loading slots.
#if UNITY_STANDALONE_WIN && !UNITY_EDITOR
    bool windowsLoading;
    bool LoadingMapped => windowsLoading && shared!=IntPtr.Zero && Transport=="Windows shared memory";
#else
    bool LoadingMapped => shared!=IntPtr.Zero && Transport=="shared memory";
#endif
    readonly bool loadingChannel=Environment.GetEnvironmentVariable("AC1_LOADING_CHANNEL")=="1";
    const int LoadingOffset=CombatOffset+4;
    readonly bool returnChannel=Environment.GetEnvironmentVariable("AC1_LOADING_RETURN")=="1";
    public ulong ReadLoading(out uint hintId) {
        hintId=0;
        if (!loadingChannel) return 0;
        lock (gate) {
            if (!LoadingMapped) return 0;
            ulong word=unchecked((ulong)Marshal.ReadInt64(shared,LoadingOffset));
            if (word!=0 || !moduleChannel || !returnChannel) return word;
            // Native visits always have a nonzero high word. Only accept
            // recognised presentation tags in an otherwise idle module slot.
            ulong hint=unchecked((ulong)Marshal.ReadInt64(shared,LoadingOffset+16));
            bool reverse=(hint>>16)==0x5243ul;
            if (!reverse && (hint>>16)!=0x4d53ul && (hint>>16)!=0x4d41ul && (hint>>16)!=0x4d54ul &&
                (hint>>16)!=0x4d52ul && (hint>>16)!=0x4d4eul && (hint>>16)!=0x4d58ul &&
                hint!=0x4c560001ul) return 0;
            Thread.MemoryBarrier();
            word=unchecked((ulong)Marshal.ReadInt64(shared,LoadingOffset));
            if (word==0 && unchecked((ulong)Marshal.ReadInt64(shared,LoadingOffset+16))==hint)
                hintId=reverse ? (uint)(hint&65535) : (uint)hint;
            return word;
        }
    }
    public ulong LoadingState {
        get { uint unused; return ReadLoading(out unused); }
    }

    readonly bool moduleChannel=Environment.GetEnvironmentVariable("AC1_LOADING_MODULES")=="1";
    public uint LoadingModules(uint visit) {
        if (!loadingChannel || !moduleChannel || visit==0) return 0;
        lock (gate) {
            if (!LoadingMapped) return 0;
            ulong value=unchecked((ulong)Marshal.ReadInt64(shared,LoadingOffset+16));
            return (uint)(value>>32)==visit ? (uint)value : 0;
        }
    }

    public void PresentedLoading(uint visit) {
        if (!loadingChannel) return;
        lock (gate) {
            if (LoadingMapped)
                Marshal.WriteInt32(shared,LoadingOffset+12,unchecked((int)visit));
        }
    }

    public bool ShowLoading(uint visit) {
        if (!loadingChannel) return false;
        lock (gate) {
            if (!LoadingMapped) return false;
            if (visit!=0) Marshal.WriteInt32(shared,LoadingOffset+12,0);
            Marshal.WriteInt32(shared,LoadingOffset+8,unchecked((int)visit));
            if (visit==0) return true;
            // A native handoff that raced selection wins before rendering.
            Thread.MemoryBarrier();
            if (unchecked((uint)(Marshal.ReadInt64(shared,LoadingOffset)>>32))==visit) return true;
            Marshal.WriteInt32(shared,LoadingOffset+8,0);
            return false;
        }
    }

    public bool CombatActive {
        get {
            lock (gate) {
                return shared!=IntPtr.Zero &&
                       (Transport=="shared memory" || Transport=="Windows shared memory") &&
                       Marshal.ReadInt32(shared,CombatOffset)!=0;
            }
        }
    }
    readonly Process host;
    int child, channel=-1;
    [DllImport("libc")] static extern int close(int fd);
    [DllImport("libc")] static extern int shutdown(int fd,int how);
    [DllImport("libc")] static extern int waitpid(int pid,out int status,int flags);
    [DllImport("libc", SetLastError=true)] static extern IntPtr recv(int fd,IntPtr data,UIntPtr size,int flags);
    [DllImport("libc", SetLastError=true)] static extern IntPtr send(int fd,IntPtr data,UIntPtr size,int flags);

    int Transfer(byte[] data,bool write)
    {
        var pin=GCHandle.Alloc(data,GCHandleType.Pinned);
        int offset=0;
        try {
            while (offset<data.Length) {
                var ptr=IntPtr.Add(pin.AddrOfPinnedObject(),offset);
                var size=(UIntPtr)(data.Length-offset);
                int n=(int)(write ? send(channel,ptr,size,0x4000) : recv(channel,ptr,size,0));
                if (n<0 && Marshal.GetLastWin32Error()==4) continue; // EINTR
                if (n<=0) return 0;
                offset+=n;
            }
            return offset;
        } finally { pin.Free(); }
    }

    bool Wait(int timeout)
    {
        if (host!=null) return host.WaitForExit(timeout) && host.ExitCode==0;
        var timer=Stopwatch.StartNew();
        while (child>0 && timer.ElapsedMilliseconds<timeout) {
            int result=waitpid(child,out int status,1);
            if (result!=0) { child=0; return result>0 && status==0; }
            Thread.Sleep(10);
        }
        return false;
    }
    readonly Thread worker;
    readonly object gate = new object();
    byte[] pending;
    bool ready;
    long readyAt;
    public double FrameArrival { get; private set; }
    public static double Clock => (double)Stopwatch.GetTimestamp()/Stopwatch.Frequency;
    int overwritten;
    bool pace, moviePace, combatPace, waiting;

    // Both raw banks are immutable under gate until the next request.
    // A 30 Hz reader can miss a whole change during a short producer burst.
    // Save at most one image. Ordinary frames do no pixel comparisons.
    long savedAt;
    bool savedMovie;
    int savedWidth, savedHeight;
    byte[] savedPixels;

    void DropSaved() {
        if (savedAt==0) return;
        savedAt=0;
        ++overwritten;
    }

#if UNITY_STANDALONE_LINUX && !UNITY_EDITOR
    [DllImport("libc",EntryPoint="memcmp")]
    static extern int ComparePixels(IntPtr a,IntPtr b,UIntPtr count);
    int MatchingBytes(int next,long arrived,out int kind) {
        kind=0;
        if ((!moviePace && !combatPace) || pace || !active || !sceneReady ||
            shared==IntPtr.Zero || Transport!="shared memory" || next==bank ||
            readyAt==0 || arrived<readyAt || arrived-readyAt>Stopwatch.Frequency/20 ||
            LoadingState!=0) return 0;
        var a=IntPtr.Add(shared,2*Bytes+4+bank*SceneBytes);
        var b=IntPtr.Add(shared,2*Bytes+4+next*SceneBytes);
        kind=Marshal.ReadInt32(a);
        if (kind!=Marshal.ReadInt32(b)) return 0;
        if (kind==0) return combatPace && CombatActive ? Bytes : 0;
        int w=Marshal.ReadInt32(a,12), h=Marshal.ReadInt32(a,16);
        if (w!=Marshal.ReadInt32(b,12) || h!=Marshal.ReadInt32(b,16)) return 0;
        if (kind==WindowFrame) {
            if (!windowChannel || sentWindow==0 || !combatPace || !CombatActive || !WindowValid(w,h)) return 0;
        } else if (kind!=-1 || !moviePace || w<=0 || w>Width || h<=0 || h>Height ||
                   Marshal.ReadInt32(a,4)!=Marshal.ReadInt32(b,4)) return 0;
        return w*h*4;
    }

    void SaveUnread(int next,long arrived) {
        int count=MatchingBytes(next,arrived,out int kind);
        if (count==0) { DropSaved(); return; }
        IntPtr first=PixelBank(bank,kind==WindowFrame);
        IntPtr second=PixelBank(next,kind==WindowFrame);
        if (ComparePixels(first,second,new UIntPtr((uint)count))==0) return;
        DropSaved();
        if (savedPixels==null || savedPixels.Length!=count) savedPixels=new byte[count];
        Marshal.Copy(first,savedPixels,0,count);
        savedAt=readyAt;
        savedMovie=kind==-1;
        var header=IntPtr.Add(shared,2*Bytes+4+bank*SceneBytes);
        savedWidth=kind==0 ? Width : Marshal.ReadInt32(header,12);
        savedHeight=kind==0 ? Height : Marshal.ReadInt32(header,16);
        ready=false;
    }
#endif
    // Count complete frames replaced before Unity consumed them. Timeouts and
    // explicit repeats from the host do not publish a bank.
    void PublishBank(bool direct, ref int next)
    {
        if (direct) SendWindowSize();
        long arrived=Stopwatch.GetTimestamp();
        // Both banks are complete. Give the main thread a short chance to
        // take the earlier one in Update or OnPreCull before recycling it.
        // Monitor.Wait releases the gate so input and pickup can proceed.
#if UNITY_STANDALONE_LINUX && !UNITY_EDITOR
        if (ready && direct && !closing) SaveUnread(next,arrived);
        else DropSaved();
#endif
        if (ready && direct && !closing && pace) {
            waiting=true;
            Monitor.Wait(gate,8);
            waiting=false;
        }
        if (ready) ++overwritten;
        sceneReady=direct;
        readyAt=arrived;
        bank=next;
        next^=1;
        ready = true;
    }

    public int TakeOverwritten()
    {
        lock (gate) {
            int count = overwritten;
            overwritten = 0;
            return count;
        }
    }
    volatile bool closing;
    public volatile bool Exited;
    ulong held, pressed;
    int pointerX, pointerY, clicks, heldMouse, scroll;
    int mouseDeltaX,mouseDeltaY;
    bool relativePointer;

    public void SetInput(ulong keys, int x, int y, int mouse, int wheel, bool focused = true,
                         bool relative = false,int dx = 0,int dy = 0,bool keepPointer = false)
    {
        lock (gate) {
            active = focused;
            if (!focused) DropSaved();
            if (!focused) { pressed = 0; clicks = 0; scroll = 0; }
            pressed |= keys & ~held;
            held = keys;
            if (!keepPointer || mouse!=heldMouse || wheel!=0 || relative) {
                pointerX = x;
                pointerY = y;
            }
            relativePointer=focused && relative;
            if (relativePointer) {
                mouseDeltaX=Math.Clamp(mouseDeltaX+dx,-16384,16383);
                mouseDeltaY=Math.Clamp(mouseDeltaY+dy,-32768,32767);
            } else mouseDeltaX=mouseDeltaY=0;
            clicks |= mouse & ~heldMouse;
            heldMouse = mouse;
            scroll += wheel;
        }
    }

    // Little-endian key bits, pointer coordinates, mouse buttons and wheel.
    void Pack(byte[] packet)
    {
        lock (gate) {
            ulong keys = held | pressed;
            for (int i = 0; i < 8; i++) packet[i] = (byte)(keys >> (8*i));
            // Absolute coordinates fit in 10 bits. The high bit of X
            // identifies signed relative deltas without enlarging the packet.
            int x=relativePointer ? 0x8000|(mouseDeltaX&0x7fff) : pointerX;
            int y=relativePointer ? mouseDeltaY : pointerY;
            packet[8] = (byte)x;
            packet[9] = (byte)(x >> 8);
            packet[10] = (byte)y;
            packet[11] = (byte)(y >> 8);
            mouseDeltaX=mouseDeltaY=0;
            packet[12] = (byte)(heldMouse | clicks | (active ? 0 : 64));
            packet[13] = (byte)Math.Sign(scroll);
            scroll -= Math.Sign(scroll);
            clicks = 0;
            pressed = 0;
        }
    }
    public volatile string Error;

#if UNITY_STANDALONE_WIN && !UNITY_EDITOR
    [DllImport("AC1Frontend", CallingConvention=CallingConvention.Cdecl)]
    static extern IntPtr ac_channel();
    [DllImport("AC1Frontend", CallingConvention=CallingConvention.Cdecl)]
    static extern int ac_loading_channel(IntPtr view, int offset, int bytes);
    [DllImport("AC1Frontend", CallingConvention=CallingConvention.Cdecl)]
    static extern int ac_window_channel(IntPtr view, int start, int stride);
    [DllImport("AC1Frontend", CallingConvention=CallingConvention.Cdecl)]
    static extern int ac_exchange(byte[] input, int bank, int mesh);

    void PumpWindows()
    {
        try {
            var mapping = ac_channel();
            if (mapping == IntPtr.Zero) throw new IOException("Windows frame mapping unavailable");
            bool matched = false;
            if (loadingChannel && IntPtr.Size==8) {
                try { matched = ac_loading_channel(mapping,LoadingOffset,LoadingOffset+24)==1; }
                catch (EntryPointNotFoundException) { /* Legacy Windows host. */ }
            }
            lock (gate) {
                shared = mapping;
                if (windowChannel && matched) {
                    try { windowConfirmed=ac_window_channel(mapping,WindowOffset,WindowBytes)==1; }
                    catch (EntryPointNotFoundException) { /* Legacy mapping, keep original banks. */ }
                }
                windowsLoading = matched;
                Transport = "Windows shared memory";
            }
            var packet = new byte[14];
            int next = 0;
            while (!closing) {
                Pack(packet);
                int result = ac_exchange(packet, next, WantMesh ? 1 : 0);
                if (result < 0) {
                    if (result == -1) Exited = true;
                    else Error = "Renderer stopped. Check logs/unity-game.log";
                    break;
                }
                if (result == 0) continue;
                lock (gate) PublishBank(true,ref next);
            }
        } catch (Exception ex) { Error = ex.Message; }
        finally {
            lock (gate) {
                if (LoadingMapped) {
                    Marshal.WriteInt32(shared,LoadingOffset+8,0);
                    Marshal.WriteInt32(shared,LoadingOffset+12,0);
                    windowsLoading = false;
                }
            }
        }
    }
#endif
    public AC1Session(string root)
    {
#if UNITY_STANDALONE_WIN && !UNITY_EDITOR
        worker = new Thread(PumpWindows) { IsBackground = true };
#else
        var boot=Environment.GetEnvironmentVariable("AC1_BOOT_CHANNEL")?.Split(',');
        if (boot!=null && boot.Length==2 && int.TryParse(boot[0],out child) && child>0 &&
            int.TryParse(boot[1],out int fd) && fd>=3) {
            channel=fd;
            Environment.SetEnvironmentVariable("AC1_BOOT_CHANNEL",null);
        } else host = Process.Start(new ProcessStartInfo("/bin/bash", "Bridge/run.sh") {
            WorkingDirectory = root, UseShellExecute = false,
            RedirectStandardInput = true, RedirectStandardOutput = true
        });
        worker = new Thread(Pump) { IsBackground = true };
#endif
        worker.Start();
    }

    void Pump()
    {
        try {
            var input = host?.StandardInput.BaseStream;
            var output = host?.StandardOutput.BaseStream;
            bool primed=channel>=0;
            bool requestShared = Environment.GetEnvironmentVariable("AC1_PIPE") != "1";
            bool offscreen = requestShared && Environment.GetEnvironmentVariable("AC1_DISPLAY_CAPTURE") != "1";
            var header = new byte[4];
            byte[] frame = null;
            int next = 0;
            var request = new byte[14];
            var clock = Stopwatch.StartNew();
            while (!closing) {
                clock.Restart();
                if (!primed) {
                    Pack(request);
                    if (requestShared) request[12] |= (byte)(128 | next << 2 | (offscreen ? 8 : 0) | (WantMesh ? 16 : 0));
                    // Request explicit acknowledgement on a direct transport.
                    // A stale environment flag never grants memory access.
                    if (channel>=0 && offscreen && windowChannel && !windowConfirmed) request[12]&=0x7f;
                    if (channel>=0) {
                        if (Transfer(request,true)==0 && !closing) throw new IOException("AC1 host disconnected. Check .local/game.log");
                    } else {
                        input.Write(request, 0, request.Length);
                        input.Flush();
                    }
                }
                primed=false;
                int id = -1;
                if (requestShared) {
                    if (!Read(output,header)) return;
                    id = BitConverter.ToInt32(header,0);
                }
                if (id == -2) continue; // No new offscreen frame yet.
                bool confirmed=id==-4 && channel>=0 && offscreen && windowChannel;
                bool direct = id == -3 || confirmed;
                if (direct) {
                    if (!Read(output,header)) return;
                    id = BitConverter.ToInt32(header,0);
                }
                if (id >= 0) {
                    if (shared == IntPtr.Zero) {
                        // The new direct channel also carries a Unity-owned
                        // acknowledgement. Other frame sources are read-only.
                        int flags=direct && loadingChannel ? 0 : 0x1000; // SHM_RDONLY
                        var address = shmat(id,IntPtr.Zero,flags);
                        if (address == new IntPtr(-1)) throw new IOException("Shared image attach failed.");
                        shared = address;
                    }
                    Transport = direct ? "shared memory" : "MIT-SHM";
                    // Publish only complete images. The reader holds gate until
                    // Texture2D has copied its bank, before the host reuses it.
                    lock (gate) {
                        if (confirmed) windowConfirmed=true;
                        PublishBank(direct,ref next);
                    }
                } else {
                    if (frame == null) {
                        frame = new byte[Bytes];
                        pending = new byte[Bytes];
                        Transport = "pipe";
                    }
                    if (!Read(output,frame)) return;
                    lock (gate) {
                        var temp = pending;
                        pending = frame;
                        frame = temp;
                        DropSaved();
                        if (ready) ++overwritten;
                        readyAt=Stopwatch.GetTimestamp();
                        ready=true;
                    }
                }
                if (direct) continue;
                int delay = 16 - (int)clock.ElapsedMilliseconds;
                if (delay > 0) Thread.Sleep(delay);
            }
        } catch (Exception ex) { Error = ex.Message; }
        finally { if (channel>=0) shutdown(channel,2); else host.StandardInput.Close(); }
    }

    bool Read(Stream output, byte[] data)
    {
        for (int offset=0; offset<data.Length;) {
            int n=channel>=0 ? Transfer(data,false) : output.Read(data,offset,data.Length-offset);
            if (n == 0 && Wait(1500)) {
                Exited = true;
                return false;
            }
            if (n == 0) throw new EndOfStreamException("AC1 stopped. Check .local/game.log");
            offset += n;
        }
        return true;
    }

    public bool Take(Action<IntPtr,int> upload, Action<byte[]> fallback, Func<IntPtr,int,bool> scene, bool paceFrames,
                     bool paceMovies=false, bool paceCombat=false)
    {
        lock (gate) {
            pace=paceFrames;
            moviePace=paceMovies;
            combatPace=paceCombat;
            if (!ready) return false;
            if (!ReadFrameFormat()) {
                ready=false;
                DropSaved();
                Error="Invalid Unity frame dimensions. Check the installed player files.";
                if (waiting) Monitor.Pulse(gate);
                return false;
            }
            if (savedAt!=0) {
                long age=Stopwatch.GetTimestamp()-savedAt;
                if (!closing && sceneReady && scene==null && shared!=IntPtr.Zero &&
                    Transport=="shared memory" && active && !pace && LoadingState==0 &&
                    age>=0 && age<=Stopwatch.Frequency/15 &&
                    (savedMovie ? moviePace && MovieFilter>=0 :
                                  combatPace && MovieFilter<0 && CombatActive) &&
                    savedWidth==FrameWidth && savedHeight==FrameHeight &&
                    savedPixels.Length==FrameWidth*FrameHeight*4) {
                    FrameArrival=(double)savedAt/Stopwatch.Frequency;
                    savedAt=0;
                    fallback(savedPixels);
                    // The bank selected above remains ready for the next poll.
                    return true;
                }
                DropSaved();
            }
            FrameArrival=(double)readyAt/Stopwatch.Frequency;
            if (shared == IntPtr.Zero) fallback(pending);
            else if (!sceneReady || scene==null || !scene(shared,bank))
                upload(PixelBank(bank,windowPixels),FrameWidth*FrameHeight*4);
            ready = false;
            if (waiting) Monitor.Pulse(gate);
            return true;
        }
    }

    public void Dispose()
    {
        closing = true;
#if UNITY_STANDALONE_WIN && !UNITY_EDITOR
        worker.Join();
#else
        if (channel>=0) shutdown(channel,2);
        if (!worker.Join(1000)) {
            host?.StandardInput.Close();
            if (!worker.Join(3000)) return;
        }
        Wait(3500);
        if (channel>=0) close(channel);
        host?.Dispose();
        if (shared != IntPtr.Zero) shmdt(shared);
#endif
    }
}
