using UnityEngine;
using System.IO;

public sealed class AC1Player : MonoBehaviour
{
    static readonly KeyCode[] Keys = {
        KeyCode.UpArrow, KeyCode.DownArrow, KeyCode.LeftArrow, KeyCode.RightArrow,
        KeyCode.A, KeyCode.S, KeyCode.X, KeyCode.Z, KeyCode.Q, KeyCode.E,
        KeyCode.W, KeyCode.R, KeyCode.T, KeyCode.Y, KeyCode.Return, KeyCode.RightShift,
        KeyCode.Escape, KeyCode.Backspace, KeyCode.Space, KeyCode.Tab,
        KeyCode.LeftShift, KeyCode.LeftControl, KeyCode.LeftAlt, KeyCode.RightControl,
        KeyCode.F1, KeyCode.F2, KeyCode.F3, KeyCode.F4, KeyCode.F5, KeyCode.F6,
        KeyCode.F7, KeyCode.F8, KeyCode.F9, KeyCode.Period, KeyCode.F11, KeyCode.F12,
        KeyCode.B, KeyCode.C, KeyCode.D, KeyCode.F, KeyCode.G, KeyCode.H, KeyCode.I,
        KeyCode.J, KeyCode.K, KeyCode.L, KeyCode.M, KeyCode.N, KeyCode.O, KeyCode.P,
        KeyCode.U, KeyCode.V, KeyCode.Alpha0, KeyCode.Alpha1, KeyCode.Alpha2,
        KeyCode.Alpha3, KeyCode.Alpha4, KeyCode.Alpha5, KeyCode.Alpha6, KeyCode.Alpha7,
        KeyCode.Alpha8, KeyCode.Alpha9, KeyCode.Minus, KeyCode.Equals
    };
    // The native menu treats Escape and F10 alike. Share their existing
    // Escape bit to fit the IPv4 separator in the 64-bit key mask.
    static readonly (KeyCode key, int index)[] AlternateKeys = {
        (KeyCode.F10,16), (KeyCode.KeypadEnter,14), (KeyCode.KeypadPeriod,33),
        (KeyCode.Keypad0,52), (KeyCode.Keypad1,53), (KeyCode.Keypad2,54),
        (KeyCode.Keypad3,55), (KeyCode.Keypad4,56), (KeyCode.Keypad5,57),
        (KeyCode.Keypad6,58), (KeyCode.Keypad7,59), (KeyCode.Keypad8,60), (KeyCode.Keypad9,61)
    };
    Texture2D screen, previous;
    int movieFilter=-1;
    static bool CanSaveUnread() {
#if UNITY_STANDALONE_LINUX && !UNITY_EDITOR
        var title=System.Environment.GetEnvironmentVariable("AC1_TITLE");
        return (title=="armored-core" || title=="project-phantasma" || title=="master-of-arena") &&
               System.Environment.GetEnvironmentVariable("AC1_PRESERVE_UNREAD")!="0";
#else
        return false;
#endif
    }
    readonly bool saveUnread=CanSaveUnread();
    readonly bool paceMovies=System.Environment.GetEnvironmentVariable("AC1_PP_MOVIE_GRACE")!="0";
    bool blendReady, blendLogged, mouseCaptured;
    float mouseRemainderX, mouseRemainderY;
    double lastFrameTime, frameInterval, firstDraw;
    AC1Loading mission;
    bool BlendFrames => display.Interpolate && !mission.Opening && !mission.Visible && !menu.Visible && (geometry==null || !geometry.Visible);

    Material present;
    bool filter;
    public Texture2D Display => screen;
    AC1Session session;
    System.Action<System.IntPtr,int> upload;
    System.Action<byte[]> fallback;
    string logged;
    AC1Display display;
    AC1Menu menu;
    AC1HudMods hudMods;
    AC1Geometry geometry;
    System.Func<System.IntPtr,int,bool> receive;
    bool hasFrame;
    GUIStyle loading;
    Font hudFont;
    int lastWidth,lastHeight,outputWidth,outputHeight,lastMenuState;
    int remapPointerUntil=-1;
    Vector3 remappedPointer;
    bool waitForPointerMotion;
    float resizeAt;
    bool sizePending, sentSize, uploadFailed;
    int failedWidth,failedHeight;
    float retryTextureAt;
    FullScreenMode lastMode;


    [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.AfterSceneLoad)]
    static void Boot()
    {
        var player = new GameObject("AC1Unity");
        DontDestroyOnLoad(player);
        player.AddComponent<AC1Player>();
    }

    void OnEnable()
    {
        screen = new Texture2D(AC1Session.Width, AC1Session.Height, TextureFormat.BGRA32, false);
        upload = (pixels,bytes) => {
            if (!BeginUpload()) return;
            screen.LoadRawTextureData(pixels,bytes);
        };
        fallback = pixels => {
            if (!BeginUpload()) return;
            screen.LoadRawTextureData(pixels);
        };
        screen.wrapMode = TextureWrapMode.Clamp;
        present = new Material(Resources.Load<Shader>("AC1Present"));
        present.SetTexture("_Game", screen);
        filter = PlayerPrefs.GetInt("AC1EdgeFilter", 1) != 0;
        var camera = gameObject.AddComponent<Camera>();
        camera.cullingMask = 0;
        camera.clearFlags = CameraClearFlags.SolidColor;
        camera.backgroundColor = new Color32(12,17,24,255);
        camera.depth = 100;
        Application.targetFrameRate = 30;
        var root = Directory.GetParent(Application.dataPath);
        string path=Application.isEditor ? root.Parent.Parent.FullName : root.Parent.FullName;
        display=new AC1Display(path);
        menu=new AC1Menu();
        mission=new AC1Loading();
        mission.BeginOpening();
        if (System.Environment.GetEnvironmentVariable("AC1_MESH")=="1") {
            geometry=new AC1Geometry();
            receive=geometry.Receive;
        }
        session = new AC1Session(path);
    }

    bool BeginUpload()
    {
        uploadFailed=!SetFrameFormat();
        if (uploadFailed) return false;
        double interval=session.FrameArrival-lastFrameTime;
        blendReady=BlendFrames && lastFrameTime>0 && interval>=.006 && interval<=.05;
        if (!blendReady) return true;

        // Upload into the older texture. Both stay CPU-writable, and the
        // just-displayed texture is already the correct history on the GPU.
        var next=previous;
        if (!next) {
            next=new Texture2D(screen.width,screen.height,TextureFormat.BGRA32,false);
            next.wrapMode=TextureWrapMode.Clamp;
            next.filterMode=screen.filterMode;
        }
        previous=screen;
        screen=next;
        present.SetTexture("_Game",screen);
        present.SetTexture("_Previous",previous);
        frameInterval=interval;
        firstDraw=0;
        return true;
    }

    bool SetFrameFormat()
    {
        int mode=session.MovieFilter;
        int width=session.FrameWidth, height=session.FrameHeight;
        if (mode==movieFilter && width==screen.width && height==screen.height) return true;
        if (width!=screen.width || height!=screen.height) {
            if (width==failedWidth && height==failedHeight && Time.unscaledTime<retryTextureAt) return false;
            // A rejected texture must never receive the differently sized bank.
            // Keep the last good picture bound until the replacement exists.
            Texture2D next=null;
            if (width<=SystemInfo.maxTextureSize && height<=SystemInfo.maxTextureSize) {
                try { next=new Texture2D(width,height,TextureFormat.BGRA32,false); }
                catch (UnityException ex) { Debug.LogWarning(ex.Message); }
            }
            if (!next || next.width!=width || next.height!=height) {
                if (next) Destroy(next);
                if (width!=failedWidth || height!=failedHeight)
                    Debug.LogWarning($"Cannot allocate {width}x{height} output. Keeping the last frame.");
                failedWidth=width; failedHeight=height;
                retryTextureAt=Time.unscaledTime+1;
                return false;
            }
            failedWidth=failedHeight=0;
            next.wrapMode=TextureWrapMode.Clamp;
            present.SetTexture("_Game",next);
            Destroy(screen);
            screen=next;
        }
        // Never blend the last gameplay frame into a movie or across a mode change.
        lastFrameTime=0;
        blendReady=false;
        if (previous) {
            Destroy(previous);
            previous=null;
        }
        movieFilter=mode;
        if (mode>=0) {
            present.EnableKeyword("AC1_MOVIE");
            present.SetFloat("_MovieFilter",mode);
            Debug.Log($"AC1 Unity FMV {width}x{height} filter={mode}");
        } else present.DisableKeyword("AC1_MOVIE");
        screen.filterMode=Sampling;
        return true;
    }

    FilterMode Sampling => (movieFilter>=0 ? movieFilter!=0 : display.Smooth)
        ? FilterMode.Bilinear : FilterMode.Point;

    void Update()
    {
        double begin=Time.realtimeSinceStartupAsDouble;
        pendingCamera=false;
        if (session.Error!=null && session.Error!=logged) {
            logged=session.Error;
            Debug.LogError(logged);
            // A preconnected helper owns our process and the other seat is
            // waiting for a cable. Report fatal errors to it immediately.
            if (!Application.isEditor && !string.IsNullOrEmpty(System.Environment.GetEnvironmentVariable("AC1_LINK_PLAYER"))) {
                Application.Quit(2);
                return;
            }
        }
        if (session.Exited && !Application.isEditor) {
            string signal=System.Environment.GetEnvironmentVariable("AC1_RETURN_FILE");
            if (File.Exists(signal)) {
                File.Delete(signal);
                if (!string.IsNullOrEmpty(System.Environment.GetEnvironmentVariable("AC1_DATA"))) { Application.Quit(); return; }
                var options=new System.Diagnostics.ProcessStartInfo("/bin/bash","AC1Settings.sh") {
                    WorkingDirectory=Directory.GetParent(Application.dataPath).Parent.FullName,
                    UseShellExecute=false
                };
                options.EnvironmentVariables.Remove("AC1_BOOT_CHANNEL");
                options.EnvironmentVariables.Remove("AC1_RETURN_FILE");
                System.Diagnostics.Process.Start(options);
            }
            Application.Quit();
            return;
        }
        if (Input.GetKeyDown(KeyCode.Insert)) {
            filter = !filter;
            PlayerPrefs.SetInt("AC1EdgeFilter", filter ? 1 : 0);
        }
        display.Refresh();
        screen.filterMode=Sampling;
        if (previous) previous.filterMode=screen.filterMode;
        if (!BlendFrames) { blendReady=false; lastFrameTime=0; }
        bool surfaceChanged=Screen.width!=lastWidth || Screen.height!=lastHeight || Screen.fullScreenMode!=lastMode;
        if (surfaceChanged) {
            lastWidth=Screen.width; lastHeight=Screen.height; lastMode=Screen.fullScreenMode;
            remapPointerUntil=Time.frameCount+2;
            Debug.Log($"AC1 Unity window {lastWidth}x{lastHeight} {lastMode}");
        }
        int menuState=display.MenuState;
        if (surfaceChanged || menuState!=lastMenuState) {
            session.SetMenuViewport(lastWidth,lastHeight,menuState);
            lastMenuState=menuState;
        }
        // In a window the drawable may change while dragging an edge. In
        // fullscreen its size belongs to the display, not to the game output.
        int targetWidth=Screen.fullScreen ? display.OutputWidth : lastWidth;
        int targetHeight=Screen.fullScreen ? display.OutputHeight : lastHeight;
        if (targetWidth!=outputWidth || targetHeight!=outputHeight) {
            outputWidth=targetWidth;
            outputHeight=targetHeight;
            sizePending=AC1Session.WindowValid(targetWidth,targetHeight);
            resizeAt=Time.unscaledTime+(sentSize ? .12f : .035f);
        } else if (sizePending && Time.unscaledTime>=resizeAt) {
            session.SetWindowSize(outputWidth,outputHeight);
            Debug.Log($"AC1 Unity output {outputWidth}x{outputHeight}");
            sizePending=false;
            sentSize=true;
        }
        if (geometry!=null && Input.GetKeyDown(KeyCode.Home)) geometry.Enabled=!geometry.Enabled;
        session.WantMesh=geometry!=null && geometry.Enabled;
        bool alt=Input.GetKey(KeyCode.LeftAlt)||Input.GetKey(KeyCode.RightAlt);
        bool ctrl=Input.GetKey(KeyCode.LeftControl)||Input.GetKey(KeyCode.RightControl);
        if ((alt && Input.GetKeyDown(KeyCode.Return)) || (ctrl && Input.GetKeyDown(KeyCode.F))) {
            remapPointerUntil=Time.frameCount+2;
            display.ToggleFullscreen();
        }
        ulong buttons = 0;
        int mouse = 0;
        if (Application.isFocused) {
            for (int i = 0; i < Keys.Length; i++)
                if (!(alt && Keys[i]==KeyCode.Return) && !(ctrl && Keys[i]==KeyCode.F) && (Input.GetKey(Keys[i]) || Input.GetKeyDown(Keys[i]))) buttons |= 1UL << i;
            foreach (var alias in AlternateKeys)
                if (Input.GetKey(alias.key) || Input.GetKeyDown(alias.key)) buttons |= 1UL << alias.index;
            if (Input.GetMouseButton(0)) mouse |= 1;
            if (Input.GetMouseButton(1)) mouse |= 2;
            if (Input.GetMouseButton(2)) mouse |= 32;
        }
        float fit=display.Inset*Mathf.Max((float)screen.width/Screen.width,(float)screen.height/Screen.height);
        int x=Mathf.RoundToInt((Input.mousePosition.x-Screen.width/2f)*fit*960f/screen.width+480);
        int y=Mathf.RoundToInt((Screen.height/2f-Input.mousePosition.y)*fit*540f/screen.height+270);
        // A window mode change can warp the cursor to the centre. Wait for
        // actual motion or a click before allowing hover to retake focus.
        if (!menu.Visible || !Application.isFocused || mouse!=0 || Input.mouseScrollDelta.y!=0)
            waitForPointerMotion=false;
        else if (Time.frameCount<=remapPointerUntil) {
            remappedPointer=Input.mousePosition;
            waitForPointerMotion=true;
        } else if (Input.mousePosition!=remappedPointer) waitForPointerMotion=false;
        if (menu.Visible) {
            x=Mathf.RoundToInt(Input.mousePosition.x*960f/Screen.width);
            y=Mathf.RoundToInt((Screen.height-Input.mousePosition.y)*540f/Screen.height);
        }
        bool direct=session.Transport=="shared memory" || session.Transport=="Windows shared memory";
        bool aim=display.MouseAim && direct && hasFrame && Application.isFocused &&
                 !menu.Visible && session.CombatActive;
        int dx=0,dy=0;
        if (aim && mouseCaptured) {
            float mouseX=Input.GetAxisRaw("Mouse X")*10f*display.MouseAimSensitivity+mouseRemainderX;
            float mouseY=-Input.GetAxisRaw("Mouse Y")*10f*display.MouseAimSensitivity+mouseRemainderY;
            dx=Mathf.RoundToInt(mouseX);
            dy=Mathf.RoundToInt(mouseY);
            mouseRemainderX=mouseX-dx;
            mouseRemainderY=mouseY-dy;
        } else {
            mouseRemainderX=0f;
            mouseRemainderY=0f;
        }
        if (aim!=mouseCaptured) {
            mouseRemainderX=0f;
            mouseRemainderY=0f;
            mouseCaptured=aim;
            Cursor.lockState=aim?CursorLockMode.Locked:CursorLockMode.None;
            Cursor.visible=!aim;
        }
        session.SetInput(buttons, Mathf.Clamp(x, 0, 959), Mathf.Clamp(y, 0, 539),
            mouse, Application.isFocused ? (int)Mathf.Sign(Input.mouseScrollDelta.y) *
            (Input.mouseScrollDelta.y == 0 ? 0 : 1) : 0, Application.isFocused,aim,dx,dy,waitForPointerMotion);
        // Unity can wait a refresh interval between Update and the camera.
        // Keep the input send early. Pick the latest completed bank just
        // before rendering instead of holding an older image across the wait.
        // If the camera stopped rendering, keep polling the transport
        // from Update until rendering resumes.
        if (lastCullFrame==Time.frameCount-1 && hasFrame && direct &&
            geometry==null && !menu.Visible && !mission.Visible &&
            (movieFilter<0 ? session.CombatActive :
                             saveUnread && paceMovies && Application.isFocused) &&
            session.LoadingState==0) {
            cameraBegin=begin;
            pendingCamera=true;
            return;
        }
        ReceiveFrame(begin);
    }

    int lastCullFrame=-2;
    bool pendingCamera;
    double cameraBegin;
    void OnPreCull() {
        lastCullFrame=Time.frameCount;
        if (!pendingCamera) return;
        pendingCamera=false;
        ReceiveFrame(cameraBegin);
    }

    void ReceiveFrame(double begin) {
        float dt=Time.unscaledDeltaTime;
        double take=AC1Performance.Detail ? Time.realtimeSinceStartupAsDouble : 0;
        // The worker verifies both bank headers and the live combat flag.
        // Leave interpolation and frame rates outside this cadence alone.
        bool keep=saveUnread && hasFrame && display.Lock30 && !display.Interpolate &&
                  geometry==null && Application.isFocused && !menu.Visible && !mission.Visible &&
                  session.LoadingState==0;
        bool moviePace=keep && paceMovies && movieFilter>=0 && dt>=.027f && dt<=.040f;
        bool combatPace=keep && movieFilter<0 && dt>=.025f && dt<=.042f && session.CombatActive;
        uploadFailed=false;
        bool fresh=session.Take(upload,fallback,receive,hasFrame && dt>=.013f && dt<=.021f,
                                moviePace,combatPace) && !uploadFailed;
        double taken=AC1Performance.Detail ? Time.realtimeSinceStartupAsDouble : 0;
        bool scene=geometry!=null && geometry.Visible;
        bool presentable=hasFrame || scene || (fresh && HasContent());
        if (mission.Opening) {
            presentable=mission.UpdateOpening(screen,fresh,!scene && !menu.Visible &&
                session.Error==null && session.LoadingState==0 && !session.CombatActive,
                movieFilter>=0,presentable);
            // No history from the original caption may bleed into the movie.
            lastFrameTime=0;
            blendReady=false;
        }
        bool wasLoading=mission.Visible;
        if (mission.Update(session,screen,fresh,!scene && movieFilter<0 && (presentable || !mission.Opening) &&
                           !menu.Visible && session.Error==null)) {
            lastFrameTime=0;
            blendReady=false;
        }
        if (wasLoading && !mission.Visible) menu.Performance?.LoadingEnded();
        if (hasFrame) menu.Performance?.Sample(session,fresh,begin,take,taken);
        if (fresh) {
            if (logged != session.Transport) { logged = session.Transport; Debug.Log("AC1 frame transport: " + logged); }
            bool mesh=geometry!=null && geometry.Visible;
            if (mesh && movieFilter>=0) SetFrameFormat();
            if (!hasFrame) {
                if (!presentable) return;
                hasFrame=true;
                hudMods=AC1HudMods.Open();
                Debug.Log("AC1 first frame");
            }
            if (!mesh) {
                double apply=AC1Performance.Detail ? Time.realtimeSinceStartupAsDouble : 0;
                screen.Apply(false,false);
                if (AC1Performance.Detail) menu.Performance?.Applied(screen,apply,movieFilter>=0);
                lastFrameTime=BlendFrames ? session.FrameArrival : 0;
            } else { blendReady=false; lastFrameTime=0; }
        }
    }

    // Ignore the empty X display and blank scanout during device setup.
    bool HasContent()
    {
        var pixels=screen.GetRawTextureData<Color32>();
        int lit=0, dark=0;
        // A fixed linear stride aliases entire columns after a resize.
        // Sample the centres of distinct cells even at the smallest size.
        int w=screen.width,h=screen.height;
        int cols=Mathf.Min(48,w),rows=Mathf.Min(27,h);
        for (int row=0; row<rows; ++row) {
            int start=((2*row+1)*h/(2*rows))*w;
            for (int col=0; col<cols; ++col) {
                var c=pixels[start+(2*col+1)*w/(2*cols)];
                if (c.r>36 || c.g>36 || c.b>36) lit++;
                else dark++;
                if (lit>=8 && dark>=8) return true;
            }
        }
        return false;
    }

    void OnApplicationFocus(bool focused)
    {
        if (!focused) {
            if (session!=null) session.SetInput(0,0,0,0,0,false);
            mouseRemainderX=0f;
            mouseRemainderY=0f;
            mouseCaptured=false;
            Cursor.lockState=CursorLockMode.None;
            Cursor.visible=true;
        }
    }

#if UNITY_STANDALONE_LINUX && !UNITY_EDITOR
    // Request the movie variant while the native session is still starting.
    // Use a short-lived target so no placeholder ever reaches the camera.
    bool preparedMovie;
    void PrepareMovie(RenderTexture source)
    {
        preparedMovie = true;
        var title=System.Environment.GetEnvironmentVariable("AC1_TITLE");
        if (title!="armored-core" && title!="project-phantasma" && title!="master-of-arena") return;
        var target=RenderTexture.GetTemporary(16,16,0,source.format);
        var saved=RenderTexture.active;
        try {
            var black=Texture2D.blackTexture;
            present.SetTexture("_Game",black);
            present.SetTexture("_Bezel",black);
            present.SetVector("_Fit",Vector4.one);
            present.EnableKeyword("AC1_MOVIE");
            Graphics.Blit(source,target,present,0);
        } finally {
            present.DisableKeyword("AC1_MOVIE");
            present.SetTexture("_Game",screen);
            RenderTexture.active=saved;
            RenderTexture.ReleaseTemporary(target);
        }
    }
#endif

    void OnRenderImage(RenderTexture source, RenderTexture destination)
    {
#if UNITY_STANDALONE_LINUX && !UNITY_EDITOR
        if (!preparedMovie && !hasFrame) PrepareMovie(source);
#endif
        if (!hasFrame && !mission.Opening) { Graphics.Blit(source,destination); return; }
        if (mission.Present(session,source,destination)) return;
        // The native renderer already fits the game inside its output.
        // Only packed originals need the shader's 16:9 movie container.
        float aspect = (float)source.width / source.height *
            (movieFilter>=0 ? 9f/16f : (float)screen.height/screen.width);
        present.SetTexture("_Bezel", display.Bezel ? display.Bezel : Texture2D.blackTexture);
        present.SetVector("_Fit", display.Inset * new Vector4(Mathf.Max(1, aspect), Mathf.Max(1, 1/aspect), 0, 0));
        present.SetFloat("_Filter", filter ? 1 : 0);
        float blend=1f;
        if (blendReady && BlendFrames) {
            // Reduce history for queued frames. Fade the remaining weight
            // from first draw so a late pickup cannot restart a full blend.
            double now=AC1Session.Clock;
            if (firstDraw==0) firstDraw=now;
            double queued=firstDraw-lastFrameTime;
            double weight=System.Math.Min(.5, (1.0/120)/frameInterval);
            float history=(float)weight * Mathf.Clamp01(1f-(float)(queued*30));
            blend=1f-history*Mathf.Clamp01(1f-(float)((now-firstDraw)/frameInterval));
            menu.Performance?.SampleBlend((1f-blend)*frameInterval*1000);
        }
        present.SetFloat("_Blend",blend);
        if (blend<1f && !blendLogged) {
            blendLogged=true;
            Debug.Log("AC1 interpolation blending consecutive frames");
        }
        present.SetFloat("_Scan",display.Scanlines);
        present.SetFloat("_Model",display.Model);
        if (geometry!=null && geometry.Visible) {
            var frame=geometry.Draw(source.width,source.height,display.Aspect);
            present.SetTexture("_Game",frame);
            present.SetVector("_Fit",Vector4.one*display.Inset);
            Graphics.Blit(source,destination,present);
            present.SetTexture("_Game",screen);

        } else Graphics.Blit(source, destination, present);
    }

    void OnGUI()
    {
        // Use embedded glyphs even when the OS has no LegacyRuntime font.
        if (!hudFont) hudFont=Resources.Load<Font>("LatoLatin-Regular");
        if (hudFont && GUI.skin.label.font!=hudFont) GUI.skin.label.font=hudFont;
        if (mission.Opening && session.Error==null) {
            mission.Draw(hudFont,session);
            return;
        }
        if (!hasFrame && session.Error==null && Event.current.type==EventType.Repaint) {
            if (loading==null) loading=new GUIStyle(GUI.skin.label) {
                alignment=TextAnchor.MiddleCenter, fontSize=18, fontStyle=FontStyle.Bold
            };
            float x=Screen.width*.5f, y=Screen.height*.5f;
            GUI.Label(new Rect(x-250,y-36,500,32),mission.StartupLabel,loading);
            var old=GUI.color;
            GUI.color=new Color32(255,148,48,255);
            GUI.DrawTexture(new Rect(Mathf.Round(x)-120,Mathf.Round(y)+12,240,3),Texture2D.whiteTexture);
            GUI.color=old;
        }
        if (hasFrame && mission.Visible) mission.Draw(hudFont,session);
        if (hasFrame) menu?.DrawCounter(screen.width,screen.height,movieFilter>=0);
        if (hasFrame) menu?.DrawCacheStatus(mission.Visible);
        if (hudMods!=null && Event.current.type==EventType.Repaint)
            hudMods.Draw(menu,mission.Visible,session.Error!=null,session.CombatActive,movieFilter>=0);
        menu?.Draw();
        if (session.Error != null) GUI.Label(new Rect(16,16,700,60), session.Error);
        if (AC1Performance.Detail && Event.current.type==EventType.Repaint)
            menu?.Performance?.Painted();
    }

    void OnDisable()
    {
        pendingCamera=false;
        lastCullFrame=-2;
        Cursor.lockState=CursorLockMode.None;
        Cursor.visible=true;
        mission?.Close(session);
        session?.Dispose();
        menu?.Dispose();
        display?.Close();
        geometry?.Dispose();
        Destroy(present);
        Destroy(screen);
        if (previous) Destroy(previous);
    }
}
