using UnityEngine;
using System.IO;
using System.Collections.Generic;

sealed class AC1Display
{
    readonly string runtime, title, features, launcher, session;
    long stamp;
    float poll;
    int width, mode=-1, vsync=-1;
    int revision, modeRevision, resizeFrame=-1;
    bool resizeFull;
    // A menu edit can select the saved value again after a shortcut or drag.
    // Acknowledge it only once Unity has had a frame to apply the request.
    public int MenuState => Time.frameCount==resizeFrame ? 0 :
        (revision<<2) | (Screen.fullScreen ? (mode==2 ? 3 : 2) : 1);
    public int OutputWidth => width;
    public int OutputHeight => Aspect==4f/3 ? width*3/4 : Aspect==21f/9 ? width*9/21 : width*9/16;
    bool lock30;
    public bool Lock30 => lock30;
    int interpolationRate=-1;
    public bool Interpolate {get;private set;}
    public bool MouseAim {get;private set;}
    public float MouseAimSensitivity {get;private set;} = 1f;
    public float Aspect {get;private set;} = 16f/9;
    public bool Smooth {get;private set;}
    public float Scanlines {get;private set;}
    public int Model {get;private set;}

    public AC1Display(string root) {
        root=System.Environment.GetEnvironmentVariable("AC1_DATA")??Path.Combine(root,".local");
        runtime=Path.Combine(root,"settings.toml");
        title=Path.Combine(root,"games",System.Environment.GetEnvironmentVariable("AC1_TITLE")??"armored-core","settings.toml");
        features=Path.Combine(root,"features/state.toml");
        launcher=Path.Combine(root,"launcher.ini");
        string link=System.Environment.GetEnvironmentVariable("AC1_LINK_FOLDER");
        if (!string.IsNullOrEmpty(link)) {
            runtime=Path.Combine(link,"settings.toml");
            title=Path.Combine(link,"games/armored-core/settings.toml");
            features=Path.Combine(link,"features/state.toml");
        }
        string token=System.Environment.GetEnvironmentVariable("AC1_RETURN_FILE");
        session=string.IsNullOrEmpty(token)?null:token+".video";
        Refresh();
    }

    // The .video sidecar is replaced atomically on Windows. Permit the swap,
    // but never hold an in-place settings file open while parsing its sections.
    static string[] Lines(string path) {
        if (!File.Exists(path)) return System.Array.Empty<string>();
        using (var file=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read|FileShare.Delete))
        using (var reader=new StreamReader(file)) {
            var lines=new List<string>();
            string line;
            while ((line=reader.ReadLine())!=null) lines.Add(line);
            return lines.ToArray();
        }
    }

    // Only the simple scalar fields written by the packaged launcher are used.
    static Dictionary<string,string> Read(string[] lines,string section) {
        var values=new Dictionary<string,string>();
        // The launcher and runtime serialize feature keys in different orders.
        // Select the complete block, including its resources and values.
        bool feature=section.StartsWith("@"), active=section=="";
        string id=feature?section.Substring(1):"";
        string package=id=="bezel"?"psx.presentation.bezel":"psx.enhancement."+id;
        foreach (var source in lines) {
            string line=source.Trim();
            if (line.StartsWith("[")) {
                if (!feature) active=line=="["+section+"]";
                else if (line!="[feature.values]" && line!="[feature.resources]") {
                    if (active && Get(values,"id")==id && Get(values,"package_id")==package) break;
                    values.Clear();
                    active=line=="[[feature]]";
                }
                continue;
            }
            int eq=line.IndexOf('=');
            if (eq<1) continue;
            string k=line.Substring(0,eq).Trim(),v=line.Substring(eq+1).Trim().Trim('"');
            if (active) values[k]=v.Replace("\\\\","\\");
        }
        if (feature && (Get(values,"id")!=id || Get(values,"package_id")!=package ||
                        Get(values,"enabled")!="true")) values.Clear();
        return values;
    }
    static string Get(Dictionary<string,string> d,string k,string fallback="") {
        return d.TryGetValue(k,out var v) ? v : fallback;
    }
    static int Number(Dictionary<string,string> d,string k,int fallback) {
        return int.TryParse(Get(d,k),out var n) ? n : fallback;
    }

    public Texture2D Bezel {get;private set;}
    public float Inset => Bezel ? 1.10f : 1f;
    string artwork;
    void SetBezel(string path) {
        if (path==artwork) return;
        artwork=path;
        if (Bezel) Object.Destroy(Bezel);
        Bezel=null;
        if (string.IsNullOrEmpty(path)) return;
        if (!Path.IsPathRooted(path)) path=Path.Combine(Path.GetDirectoryName(runtime),path);
        if (!File.Exists(path) || new FileInfo(path).Length>33554432) return;
        var image=new Texture2D(2,2,TextureFormat.RGBA32,false);
        if (!image.LoadImage(File.ReadAllBytes(path),true)) {
            Object.Destroy(image);
            Debug.LogWarning("Cannot decode bezel "+path);
            return;
        }
        image.wrapMode=TextureWrapMode.Clamp;
        Bezel=image;
        Debug.Log("AC1 Unity bezel "+path);
    }

    public void Refresh() {
        if (Time.unscaledTime<poll) return;
        poll=Time.unscaledTime+.5f;
        try {
            long live=File.GetLastWriteTimeUtc(runtime).Ticks, saved=File.GetLastWriteTimeUtc(title).Ticks;
            long next=live+saved+File.GetLastWriteTimeUtc(features).Ticks+File.GetLastWriteTimeUtc(launcher).Ticks;
            if (session!=null) next+=File.GetLastWriteTimeUtc(session).Ticks;
            if (next==stamp) return;
            // The launcher stages the selected title's settings into the runtime.
            // The game reads that file, so an unrelated newer title file must not
            // override it. Profiles without a staged file use the title defaults.
            var settings=Lines(File.Exists(runtime)?runtime:title);
            var featureSettings=Lines(features);
            var video=Read(settings,"video");
            var controls=Read(settings,"controller");
            MouseAim=Get(controls,"mouse_aim")=="true";
            MouseAimSensitivity=Mathf.Clamp(Number(controls,"mouse_aim_sensitivity",100),25,200)/100f;
            var hub=Read(Lines(launcher),"");
            var bezel=Read(featureSettings,"@bezel");
            string art=Get(bezel,"artwork");
            string preset=System.Environment.GetEnvironmentVariable("AC1_RL_BEZEL");
            if (preset=="off") art="";
            else if (preset=="raven" || preset=="crown" || preset=="eclipse")
                art=Path.Combine("features","bundled","psx.presentation.bezel","1.0.0","bezels",preset+".png");
            SetBezel(art);
            var image=Read(featureSettings,"@image-filtering");
            var crt=Read(featureSettings,"@crt-filter");
            string aspect=Get(video,"aspect_ratio");
            var menu=Read(Lines(session),"");
            int mouseSensitivity=Number(menu,"mouse",-1);
            if (mouseSensitivity>=25 && mouseSensitivity<=200)
                MouseAimSensitivity=mouseSensitivity/100f;
            int selected=Number(menu,"aspect",-1);
            if (selected>=0) aspect=selected==0?"4:3":selected==2?"21:9":"16:9";
            float previousAspect=Aspect;
            Aspect=aspect=="4:3"?4f/3:aspect=="21:9"?21f/9:16f/9;
            int w=Mathf.Clamp(Number(video,"window_width",1280),320,7680);
            int requested=Number(menu,"width",-1);
            if (requested>=320 && requested<=2560) w=requested;
            int m=Number(video,"fullscreen",0);
            int edit=Number(menu,"revision",0);
            int modeEdit=Number(menu,"mode_revision",0);
            if (modeEdit!=modeRevision) m=Number(menu,"mode",m);
            bool modeChanged=m!=mode || modeEdit!=modeRevision;
            bool resize=w!=width || Aspect!=previousAspect || edit!=revision;
            mode=m; width=w;
            revision=edit;
            modeRevision=modeEdit;
            if (modeChanged) Resize(mode!=0);
            else if (resize && !Screen.fullScreen) Resize(false);
            int sync=Get(video,"vsync")=="immediate"?0:1;
            string requestedCap=System.Environment.GetEnvironmentVariable("AC1_LOCK_30FPS");
            bool cap=requestedCap=="0" || requestedCap=="1" ? requestedCap=="1" : Get(hub,"lock_30fps","1")!="0";
            int limit=Number(menu,"cap",-1);
            if (limit>=0) cap=limit!=0;
            bool interpolate=!cap && Get(video,"frame_interpolation")=="true";
            int refresh=Mathf.Clamp(Mathf.RoundToInt((float)Screen.currentResolution.refreshRateRatio.value),60,360);
            int rate=interpolate?refresh:60;
            if (sync!=vsync || cap!=lock30 || interpolate!=Interpolate || rate!=interpolationRate) {
                vsync=sync; lock30=cap; Interpolate=interpolate; interpolationRate=rate;
                QualitySettings.vSyncCount=cap?0:sync;
                Application.targetFrameRate=cap?30:sync==0?rate:-1;
            }
            Smooth=Get(image,"smoothing",Get(video,"antialiasing")=="true"?"smooth":"sharp")=="smooth";
            string model=Get(crt,"screen_model",Get(video,"crt_filter"));
            string filter=System.Environment.GetEnvironmentVariable("AC1_RL_FILTER");
            if (filter=="smooth" || filter=="sharp" || filter=="off") Smooth=filter=="smooth";
            string forcedModel=System.Environment.GetEnvironmentVariable("AC1_RL_CRT");
            if (!string.IsNullOrEmpty(forcedModel)) model=forcedModel;
            Model=model=="crt"?1:model=="composite"?2:model=="trinitron"?3:0;
            Scanlines=Get(crt,"scanlines",Get(video,"scanlines")=="true"?"on":"off")=="on" ?
                Mathf.Clamp01(Number(crt,"scanline_strength",50)/100f):0;
            if (forcedModel=="off") Scanlines=0;
            Debug.Log($"AC1 display mode={mode} width={width} aspect={aspect} vsync={sync} lock30={cap} interpolation={Interpolate} refresh={rate} smooth={Smooth} screen={model} scanlines={Scanlines}");
            stamp=next;
        } catch(IOException) { }
    }
    public void Close() {
        if (Bezel) Object.Destroy(Bezel);
        if (session!=null && File.Exists(session)) File.Delete(session);
    }
    public void ToggleFullscreen() {
        // A shortcut can follow a menu edit before the next half-second poll.
        // Invert that request even if Unity still shows the previous surface.
        poll=0;
        Refresh();
        Resize(!(resizeFrame==Time.frameCount ? resizeFull : Screen.fullScreen));
    }
    void Resize(bool full) {
        if (Application.isEditor) return;
        resizeFrame=Time.frameCount;
        resizeFull=full;
        if (!full) {
            Screen.SetResolution(OutputWidth,OutputHeight,FullScreenMode.Windowed);
            return;
        }
        // Keep Unity's surface at desktop size. The game produces the selected
        // Window/Output size and the final presentation pass fits it once.
        var style=FullScreenMode.FullScreenWindow;
#if UNITY_STANDALONE_WIN
        if (mode==2) style=FullScreenMode.ExclusiveFullScreen;
#endif
        Screen.SetResolution(Display.main.systemWidth,Display.main.systemHeight,style);
    }
}
