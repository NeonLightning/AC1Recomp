using System;
using System.IO;
using UnityEngine;
using UnityEngine.Rendering;

// ImDrawVert (position, UV, RGBA) followed by the command's clip rectangle.
// Keep the native focus model and draw the same triangles at display resolution.
sealed class AC1Menu : IDisposable
{
    readonly string dir=Environment.GetEnvironmentVariable("AC1_UI_DIR");
    readonly string draw, fps, cache;
    public AC1Performance Performance;
    float nextRead, nextCacheRead, cacheUntil;
    string cacheState;
    long lastStamp;
    int windowW, windowH, pictureW, pictureH;
    bool moviePicture;
    GUIStyle counterStyle, cacheWarning;
    Rect counterBox;
    // Read-only geometry for presentation hooks. Mods never reposition these.
    public Rect CounterBounds { get; private set; }
    public Rect CacheBounds { get; private set; }
    int visibleFrame=-1, cacheHeight;
    bool menuVisible;
    long cacheStamp;
    readonly GUIContent compileFailed=new GUIContent("Cache build failed  /  See log");
    readonly GUIContent compileIncomplete=new GUIContent("Cache build incomplete  /  See log");
    readonly GUIContent counter=new GUIContent();
    readonly Mesh mesh=new Mesh { name="Pause menu" };
    readonly Material material=new Material(Resources.Load<Shader>("AC1Menu"));
    Texture2D atlas, cacheIcon;
    bool smallAtlas;
    byte[] bytes;
    int serial;
    const int Limit=120000, Stride=36;
    public AC1Menu() {
        if (string.IsNullOrEmpty(dir)) return;
        draw=Path.Combine(dir,"draw");
        fps=Path.Combine(dir,"fps");
        cache=Path.Combine(dir,"cache");
        cacheIcon=CreateCacheIcon();
        mesh.MarkDynamic();
        mesh.SetVertexBufferParams(Limit,
            new VertexAttributeDescriptor(VertexAttribute.Position,VertexAttributeFormat.Float32,2),
            new VertexAttributeDescriptor(VertexAttribute.TexCoord0,VertexAttributeFormat.Float32,2),
            new VertexAttributeDescriptor(VertexAttribute.TexCoord1,VertexAttributeFormat.UNorm8,4),
            new VertexAttributeDescriptor(VertexAttribute.TexCoord2,VertexAttributeFormat.Float32,4));
        var indices=new int[Limit];
        for(int i=0;i<Limit;i++) indices[i]=i;
        mesh.SetIndexBufferParams(Limit,IndexFormat.UInt32);
        mesh.SetIndexBufferData(indices,0,0,Limit);
        mesh.subMeshCount=1;
    }
    void LoadAtlas() {
        using(var reader=new BinaryReader(File.OpenRead(Path.Combine(dir,"atlas")))) {
            int w=reader.ReadInt32(), h=reader.ReadInt32();
            if(w<1 || h<1 || w>8192 || h>8192 || reader.BaseStream.Length!=8+w*h)
                throw new InvalidDataException();
            atlas=new Texture2D(w,h,TextureFormat.Alpha8,true);
            atlas.SetPixelData(reader.ReadBytes(w*h),0);
            atlas.Apply(true,true);
            atlas.filterMode=FilterMode.Trilinear;
            atlas.mipMapBias=-8f;
            material.SetTexture("_Atlas",atlas);
        }
    }
    // Input, interpolation and the HUD share a single menu snapshot per frame.
    public bool Visible {
        get {
            int frame=Time.frameCount;
            if (visibleFrame!=frame) {
                menuVisible=draw!=null && File.Exists(draw);
                visibleFrame=frame;
            }
            return menuVisible;
        }
    }
    // The native FPS overlay requires a full frame readback. Keep geometry
    // streaming while the counter is visible, including during scale changes.
    public void DrawCounter(int widthPx,int heightPx,bool movie) {
        if (Event.current.type!=EventType.Repaint) return;
        CounterBounds=default;
        if (fps==null) return;
        if (Time.unscaledTime>=nextRead) {
            nextRead=Time.unscaledTime+.15f;
            try {
                if (!File.Exists(fps)) {
                    counter.text=null;
                    lastStamp=0;
                    if (Performance != null) { Performance.Dispose(); Performance=null; }
                    return;
                }
                if (Performance == null) Performance=new AC1Performance();
                long stamp=File.GetLastWriteTimeUtc(fps).Ticks;
                if (stamp!=lastStamp || windowW!=Screen.width || windowH!=Screen.height ||
                    pictureW!=widthPx || pictureH!=heightPx || moviePicture!=movie) {
                    pictureW=widthPx; pictureH=heightPx; moviePicture=movie;
                    windowW=Screen.width; windowH=Screen.height;
                    // Keep the output resolution before the entire Windows line break.
                    string status=File.ReadAllText(fps).Replace("\r\n","\n");
                    string output=(movie ? "  |  Movie " : "  |  Output ")+pictureW+"x"+pictureH;
                    int line=status.IndexOf('\n');
                    counter.text=status.Insert(line<0?status.Length:line,output)+Performance?.Summary;
                    lastStamp=stamp;
                    if (counterStyle==null) counterStyle=new GUIStyle(GUI.skin.label) {
                        alignment=TextAnchor.MiddleCenter, fontStyle=FontStyle.Bold
                    };
                    counterStyle.normal.textColor=Color.white;
                    counterStyle.fontSize=Mathf.Clamp(windowH/58,13,32);
                    Vector2 size=counterStyle.CalcSize(counter);
                    while (counterStyle.fontSize>9 && size.x>windowW-32) {
                        --counterStyle.fontSize;
                        size=counterStyle.CalcSize(counter);
                    }
                    float width=Mathf.Ceil(size.x);
                    counterBox=new Rect(windowW-width-24,8,width+16,Mathf.Ceil(size.y)+6);
                }
            } catch(IOException) { return; }
        }
        if (string.IsNullOrEmpty(counter.text) || Visible) return;
        Rect box=counterBox;
        CounterBounds=new Rect(box.x,box.y,box.width,box.height+(Performance!=null?48:0));
        var old=GUI.color;
        GUI.color=new Color(0,0,0,.82f);
        GUI.DrawTexture(box,Texture2D.whiteTexture);
        GUI.color=Color.white;
        GUI.Label(box,counter,counterStyle);
        Performance?.DrawGraph(new Rect(box.x,box.yMax,box.width,48));
        GUI.color=old;
    }
    // Draw one rotating texture. Build it once so a cache miss cannot
    // allocate textures or issue one draw for every tick on the ring.
    static Texture2D CreateCacheIcon() {
        const int side=64;
        var pixels=new Color32[side*side];
        var amber=new Color(1f,.66f,.20f,1f);
        var dark=new Color(.025f,.036f,.044f,.76f);
        for (int y=0;y<side;y++) for (int x=0;x<side;x++) {
            float dx=x+.5f-side*.5f,dy=y+.5f-side*.5f;
            float r=Mathf.Sqrt(dx*dx+dy*dy);
            float angle=(Mathf.Atan2(dy,dx)+Mathf.PI)/(2f*Mathf.PI);
            float arc=Mathf.Clamp01((.81f-angle)*1.28f);
            float band=Mathf.Clamp01(4f-Mathf.Abs(r-21f));
            var color=Color.Lerp(dark,amber,band*arc);
            color.a*=Mathf.Clamp01(31f-r);
            pixels[y*side+x]=color;
        }
        var icon=new Texture2D(side,side,TextureFormat.RGBA32,true) {
            name="Background loading", wrapMode=TextureWrapMode.Clamp, filterMode=FilterMode.Trilinear
        };
        icon.SetPixels32(pixels);
        icon.Apply(true,true);
        return icon;
    }

    public static Rect CacheSlot() {
        float size=Mathf.Clamp(Mathf.Round(Screen.height/32f),18f,40f);
        float inset=Mathf.Round(size*.5f);
        return new Rect(Screen.width-inset-size,Screen.height-inset-size,size,size);
    }

    void DrawCacheIcon() {
        var rect=CacheSlot();
        CacheBounds=rect;
        var matrix=GUI.matrix;
        var color=GUI.color;
        GUI.color=Color.white;
        GUIUtility.RotateAroundPivot(Mathf.Repeat(Time.unscaledTime*300f,360f),rect.center);
        GUI.DrawTexture(rect,cacheIcon);
        GUI.matrix=matrix;
        GUI.color=color;
    }

    // Planned work has a dedicated display. Never leave a completion
    // notification over the HUD for a successful background build.
    public void DrawCacheStatus(bool loadingScreen) {
        if (Event.current.type!=EventType.Repaint) return;
        CacheBounds=default;
        if (cache==null || Visible) return;
        if (Time.unscaledTime>=nextCacheRead) {
            nextCacheRead=Time.unscaledTime+.15f;
            try {
                // The native writer replaces this file only on state transitions.
                long stamp=File.GetLastWriteTimeUtc(cache).Ticks;
                if (stamp!=cacheStamp) {
                    cacheState=File.Exists(cache) ? File.ReadAllText(cache).Trim() : "";
                    cacheStamp=stamp;
                    cacheUntil=Time.unscaledTime+6f;
                }
            } catch(IOException) { }
        }
        if (loadingScreen) return;
        if (cacheState=="building") {
            if (cacheIcon) DrawCacheIcon();
            return;
        }
        bool failed=cacheState=="failed";
        if (Time.unscaledTime>=cacheUntil || (!failed && cacheState!="unknown")) return;
        if (cacheWarning==null || cacheHeight!=Screen.height) {
            cacheHeight=Screen.height;
            cacheWarning=new GUIStyle(GUI.skin.label) {
                fontSize=Mathf.Clamp(cacheHeight/58,12,19),alignment=TextAnchor.MiddleCenter,
                wordWrap=false,clipping=TextClipping.Clip
            };
        }
        var text=failed ? compileFailed : compileIncomplete;
        var size=cacheWarning.CalcSize(text);
        float w=Mathf.Min(Mathf.Ceil(size.x)+18,Mathf.Max(1,Screen.width-24));
        float h=Mathf.Ceil(size.y)+6;
        var box=new Rect(Screen.width-w-12,Screen.height-h-12,w,h);
        CacheBounds=box;
        var old=GUI.color;
        GUI.color=new Color(0,0,0,.84f);
        GUI.DrawTexture(box,Texture2D.whiteTexture);
        GUI.color=failed ? new Color(1f,.35f,.2f) : new Color(1f,.6f,.2f);
        GUI.DrawTexture(new Rect(box.x,box.y,3,h),Texture2D.whiteTexture);
        GUI.color=Color.white;
        GUI.Label(box,text,cacheWarning);
        GUI.color=old;
    }
    public void Draw() {
        if (draw==null || Event.current.type!=EventType.Repaint || !Visible) return;
        try {
            float w,h;
            using(var reader=new BinaryReader(new FileStream(draw,FileMode.Open,FileAccess.Read,
                                                             FileShare.Read|FileShare.Delete))) {
                var src=reader.BaseStream;
                long length=src.Length-12;
                if(length<=0 || length%108!=0 || length>Limit*Stride) return;
                int next=reader.ReadInt32();
                w=reader.ReadSingle();
                h=reader.ReadSingle();
                if(atlas==null) LoadAtlas();
                if(serial!=next) {
                    int size=(int)length;
                    if(bytes==null || bytes.Length<size) bytes=new byte[Limit*Stride];
                    for(int n=0;n<size;) {
                        int got=src.Read(bytes,n,size-n);
                        if(got==0) return;
                        n+=got;
                    }
                    mesh.SetVertexBufferData(bytes,0,0,size);
                    mesh.SetSubMesh(0,new SubMeshDescriptor(0,size/Stride){vertexCount=size/Stride},
                        MeshUpdateFlags.DontRecalculateBounds|MeshUpdateFlags.DontValidateIndices);
                    serial=next;
                }
            }
            // The 48-pixel atlas loses strokes in very small desktop windows.
            // Filter only at that scale. Preserve the normal display sample.
            bool small=w>0 && h>0 && Mathf.Min(Screen.width/w,Screen.height/h)<.89f;
            if (small!=smallAtlas) {
                atlas.mipMapBias=small ? -.45f : -8f;
                smallAtlas=small;
            }
            GL.PushMatrix();
            try {
                GL.LoadPixelMatrix(0,w,h,0);
                material.SetPass(0);
                Graphics.DrawMeshNow(mesh,Matrix4x4.identity);
            } finally { GL.PopMatrix(); }
        } catch(IOException) { } // Closed during this frame.
    }
    public void Dispose() {
        Performance?.Dispose();
        UnityEngine.Object.Destroy(mesh);
        UnityEngine.Object.Destroy(atlas);
        UnityEngine.Object.Destroy(cacheIcon);
        UnityEngine.Object.Destroy(material);
        if(draw!=null) try {
            foreach(string name in new[]{"draw","next","atlas","fps","fps.new","cache","cache.new"}) File.Delete(Path.Combine(dir,name));
            AC1HudMods.Cleanup(dir);
            Directory.Delete(dir);
        } catch(IOException) { }
    }
}
