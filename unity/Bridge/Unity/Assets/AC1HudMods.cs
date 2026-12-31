using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;
using UnityEngine;

// Declarative presentation hooks. Input comes from committed host-only mod
// features. There is no expression evaluator, assembly loading or file API.
sealed class AC1HudMods {
    const int MaxSources=16, MaxLabels=32;
    const string Prefix="hud-";

#pragma warning disable 0649 // JsonUtility populates these fields.
    [Serializable] sealed class Document {
        public int format;
        public Label[] labels;
    }
    [Serializable] sealed class Label {
        public string anchor, text, color, background, accent;
        public int fontSize, margin;
        public string[] when;
        public Variant[] variants;
        public Rule[] avoid;
    }
    [Serializable] sealed class Variant { public string option, equals, text; }
    [Serializable] sealed class Rule { public string target, edge; public int gap; }
#pragma warning restore 0649

    [Flags] enum Flags { Paused=1, Loading=2, Error=4, Combat=8, Movie=16, Focused=32 }
    readonly List<Widget> widgets=new List<Widget>();
    readonly Rect[] occupied=new Rect[MaxLabels];
    readonly double start=Time.realtimeSinceStartupAsDouble;
    int width, height;
    long lastTick=-1;

    static string Request(string dir,int index) => Path.Combine(dir,Prefix+index+".data");
    internal static void Cleanup(string dir) {
        for (int i=0; i<MaxSources; i++) {
            string path=Request(dir,i);
            if (!File.Exists(path)) break;
            File.Delete(path);
        }
    }

    public static AC1HudMods Open() {
        string dir=Environment.GetEnvironmentVariable("AC1_UI_DIR");
        if (string.IsNullOrEmpty(dir) || !File.Exists(Request(dir,0))) return null;
        var loader=new AC1HudMods();
        for (int i=0;i<MaxSources;i++) {
            string path=Request(dir,i);
            if (!File.Exists(path)) break;
            try { loader.Read(path); }
            catch (Exception ex) {
                Debug.LogWarning("HUD mod skipped at slot "+i+" ("+ex.GetType().Name+").");
            }
        }
        return loader.widgets.Count>0?loader:null;
    }

    // Limit document complexity before handing text to Unity's serializer.
    static bool Bounded(string json) {
        int depth=0;
        bool quoted=false, escaped=false;
        foreach (char c in json) {
            if (escaped) { escaped=false; continue; }
            if (quoted && c=='\\') { escaped=true; continue; }
            if (c=='"') quoted=!quoted;
            if (quoted) continue;
            if (c=='{' || c=='[') { if (++depth>8) return false; }
            if (c=='}' || c==']') { if (--depth<0) return false; }
        }
        return !quoted && depth==0;
    }

    void Read(string path) {
        if (new FileInfo(path).Length>32768) throw new InvalidDataException();
        using (var file=new StreamReader(path,new UTF8Encoding(false,true))) {
            string owner=file.ReadLine(), feature=file.ReadLine();
            var options=new Dictionary<string,string>(StringComparer.Ordinal);
            for (;;) {
                string line=file.ReadLine();
                if (line=="") break;
                int eq=line.IndexOf('=');
                if (eq<1 || options.Count>=32) throw new InvalidDataException();
                options.Add(line.Substring(0,eq),line.Substring(eq+1));
            }
            string json=file.ReadToEnd();
            if (!Bounded(json)) throw new InvalidDataException();
            var doc=JsonUtility.FromJson<Document>(json);
            if (doc==null || doc.format!=1 || doc.labels==null || doc.labels.Length==0 ||
                doc.labels.Length>8 || widgets.Count+doc.labels.Length>MaxLabels)
                throw new InvalidDataException();
            var pending=new List<Widget>();
            foreach (var label in doc.labels) pending.Add(new Widget(label,options,owner,feature));
            widgets.AddRange(pending);
            Debug.Log("HUD mod loaded "+owner+"/"+feature+" ("+pending.Count+" labels)");
        }
    }

    sealed class Widget {
        readonly GUIContent content=new GUIContent();
        readonly string template;
        readonly Rule[] rules;
        readonly Flags need, forbidden;
        readonly Color foreground, background, accent;
        readonly int margin, font;
        readonly bool right, center, bottom;
        GUIStyle style;
        float w,h;
        public Widget(Label spec,Dictionary<string,string> options,string owner,string feature) {
            if (spec==null) throw new InvalidDataException();
            string anchor=spec.anchor;
            if (anchor!=null && anchor.StartsWith("$",StringComparison.Ordinal))
                anchor=options[anchor.Substring(1)];
            switch (anchor) {
                case "top-left": break;
                case "top-center": center=true; break;
                case "top-right": right=true; break;
                case "bottom-left": bottom=true; break;
                case "bottom-center": bottom=true; center=true; break;
                case "bottom-right": right=true; bottom=true; break;
                default: throw new InvalidDataException();
            }
            if (spec.when!=null) foreach (string test in spec.when) {
                bool negative=test.StartsWith("!",StringComparison.Ordinal);
                var key=negative?test.Substring(1):test;
                Flags flag;
                switch (key) {
                    case "paused": flag=Flags.Paused; break;
                    case "loading": flag=Flags.Loading; break;
                    case "error": flag=Flags.Error; break;
                    case "combat": flag=Flags.Combat; break;
                    case "movie": flag=Flags.Movie; break;
                    case "focused": flag=Flags.Focused; break;
                    default: throw new InvalidDataException();
                }
                if (negative) forbidden|=flag; else need|=flag;
            }
            string text=spec.text;
            if (spec.variants!=null) foreach (var v in spec.variants) {
                if (options.TryGetValue(v.option,out string selected) && selected==v.equals) {
                    text=v.text;
                    break;
                }
            }
            if (string.IsNullOrEmpty(text) || text.Length>192) throw new InvalidDataException();
            template=text.Replace("{package}",owner).Replace("{feature}",feature);
            foreach (char c in template) if (char.IsControl(c)) throw new InvalidDataException();
            margin=Mathf.Clamp(spec.margin,0,128);
            font=spec.fontSize==0?14:Mathf.Clamp(spec.fontSize,8,36);
            foreground=ReadColor(spec.color,Color.white);
            background=ReadColor(spec.background,Color.clear);
            accent=ReadColor(spec.accent,Color.clear);
            rules=spec.avoid??Array.Empty<Rule>();
            if (rules.Length>8) throw new InvalidDataException();
            foreach (var rule in rules) {
                switch (rule.target) {
                    case "cache": case "cache-slot": case "fps": case "labels": break;
                    default: throw new InvalidDataException();
                }
                switch (rule.edge) {
                    case "left": case "right": case "above": case "below": break;
                    default: throw new InvalidDataException();
                }
                rule.gap=Mathf.Clamp(rule.gap,0,128);
            }
        }

        static Color ReadColor(string hex,Color fallback) {
            if (string.IsNullOrEmpty(hex)) return fallback;
            if (hex[0]!='#' || (hex.Length!=7 && hex.Length!=9) ||
                !ColorUtility.TryParseHtmlString(hex,out Color color)) throw new InvalidDataException();
            return color;
        }

        static string Two(long value) => value.ToString("00",CultureInfo.InvariantCulture);
        public void Refresh(long tick,DateTime now,int width,int height) {
            if (style==null) style=new GUIStyle(GUI.skin.label) {
                alignment=TextAnchor.MiddleCenter, fontStyle=FontStyle.Bold,
                richText=false, wordWrap=false, clipping=TextClipping.Clip
            };
            style.normal.textColor=foreground;
            style.fontSize=Mathf.Clamp(Mathf.RoundToInt(font*(height/720f)),10,48);
            content.text=template
                .Replace("{width}",width.ToString()).Replace("{height}",height.ToString())
                .Replace("{uptime.hours}",Two(tick/3600)).Replace("{uptime.minutes}",Two(tick/60%60))
                .Replace("{uptime.seconds}",Two(tick%60))
                .Replace("{local.hour}",Two(now.Hour)).Replace("{local.minute}",Two(now.Minute))
                .Replace("{local.second}",Two(now.Second));
            var size=style.CalcSize(content);
            w=Mathf.Min(width,Mathf.Ceil(size.x)+22);
            h=Mathf.Min(height,Mathf.Ceil(size.y)+7);
        }

        static void Place(ref Rect box,Rect obstacle,Rule rule) {
            if (obstacle.width<=0 || obstacle.height<=0 || !box.Overlaps(obstacle)) return;
            switch (rule.edge) {
                case "above": box.y=obstacle.yMin-box.height-rule.gap; break;
                case "below": box.y=obstacle.yMax+rule.gap; break;
                case "left": box.x=obstacle.xMin-box.width-rule.gap; break;
                case "right": box.x=obstacle.xMax+rule.gap; break;
            }
        }

        public bool Paint(Flags state,AC1Menu menu,Rect[] earlier,int count,out Rect box) {
            box=default;
            if ((state&need)!=need || (state&forbidden)!=0) return false;
            float x=right?Screen.width-w-margin:center?Mathf.Floor((Screen.width-w)/2):margin;
            box=new Rect(x,bottom?Screen.height-h-margin:margin,w,h);
            foreach (var rule in rules) {
                switch (rule.target) {
                    case "cache": Place(ref box,menu.CacheBounds,rule); break;
                    case "cache-slot": Place(ref box,AC1Menu.CacheSlot(),rule); break;
                    case "fps": Place(ref box,menu.CounterBounds,rule); break;
                    case "labels":
                        for (int i=0;i<count;i++) Place(ref box,earlier[i],rule);
                        break;
                }
            }
            box.x=Mathf.Clamp(box.x,0,Screen.width-w);
            box.y=Mathf.Clamp(box.y,0,Screen.height-h);
            if (background.a>0) {
                GUI.color=background;
                GUI.DrawTexture(box,Texture2D.whiteTexture);
            }
            if (accent.a>0) {
                GUI.color=accent;
                GUI.DrawTexture(new Rect(box.x,box.y,3,h),Texture2D.whiteTexture);
            }
            GUI.color=Color.white;
            GUI.Label(box,content,style);
            return true;
        }
    }

    public void Draw(AC1Menu menu,bool loading,bool error,bool combat,bool movie) {
        var state=(menu.Visible?Flags.Paused:0)|(loading?Flags.Loading:0)|(error?Flags.Error:0)|
                  (combat?Flags.Combat:0)|(movie?Flags.Movie:0)|(Application.isFocused?Flags.Focused:0);
        long tick=(long)(Time.realtimeSinceStartupAsDouble-start);
        bool update=tick!=lastTick || width!=Screen.width || height!=Screen.height;
        var now=update?DateTime.Now:default;
        Color saved=GUI.color;
        int count=0;
        try {
            foreach (var widget in widgets) {
                if (update) widget.Refresh(tick,now,Screen.width,Screen.height);
                if (widget.Paint(state,menu,occupied,count,out Rect rect)) occupied[count++]=rect;
            }
            width=Screen.width;
            height=Screen.height;
            lastTick=tick;
        } finally { GUI.color=saved; }
    }
}
