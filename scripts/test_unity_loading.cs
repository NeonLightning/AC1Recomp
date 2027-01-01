// Compile with unity/Bridge/Unity/Assets/AC1Loading.cs. Synthetic BGRA only.
using System;
using System.Collections.Generic;
using UnityEngine;

namespace Unity.Collections {
    public struct NativeArray<T> where T:struct {
        public T[] Data;
        public T this[int i] { get { return Data[i]; } }
    }
}

namespace UnityEngine {
    public struct Color32 {
        public byte r,g,b,a;
        public Color32(byte x,byte y,byte z,byte w) { r=x; g=y; b=z; a=w; }
        public static implicit operator Color(Color32 c) { return new Color(); }
    }
    public struct Color {
        public static Color white;
        public static Color Lerp(Color a,Color b,float f) { return a; }
    }
    public class Texture2D {
        public static Texture2D whiteTexture,blackTexture;
        public int width=960,height=540;
        public readonly Color32[] pixels=new Color32[960*540];
        public Unity.Collections.NativeArray<T> GetRawTextureData<T>() where T:struct {
            return new Unity.Collections.NativeArray<T> { Data=(T[])(object)pixels };
        }
    }
    public class RenderTexture {}
    public class Font {}
    public class RectOffset {}
    public class Object {
        public static implicit operator bool(Object x) { return x!=null; }
        public static void Destroy(Object x) {}
    }
    public class Shader:Object { public bool isSupported=true; }
    public class Material:Object { public Material(Shader shader) {} }
    public static class Resources {
        public static bool Missing;
        public static T Load<T>(string s) where T:new() { return Missing ? default(T) : new T(); }
    }
    public static class Graphics {
        public static object source;
        public static Material material;
        public static void Blit(object src,object dst,Material shader=null) { source=src; material=shader; }
    }
    public static class Debug {
        public static List<string> lines=new List<string>();
        public static void Log(string s) { lines.Add(s); }
    }
    public static class Screen { public static int width=1280,height=720; }
    public static class Time { public static double realtimeSinceStartupAsDouble; public static float unscaledTime; }
    public static class Mathf {
        public static int Max(int a,int b) { return Math.Max(a,b); }
        public static float Max(float a,float b) { return Math.Max(a,b); }
        public static int Min(int a,int b) { return Math.Min(a,b); }
        public static float Min(float a,float b) { return Math.Min(a,b); }
        public static int Clamp(int n,int a,int b) { return Math.Max(a,Math.Min(n,b)); }
        public static float Clamp01(float f) { return Math.Min(1,Math.Max(0,f)); }
        public static float Abs(float n) { return Math.Abs(n); }
        public static float Round(float n) { return (float)Math.Round(n); }
        public static int RoundToInt(float n) { return (int)Math.Round(n); }
        public static float PingPong(float t,float n) { return 0; }
    }
    public struct Vector2 { public Vector2(float a,float b) {} }
    public struct Rect { public Rect(float x,float y,float w,float h) {} }
    public enum TextAnchor { MiddleRight,MiddleLeft }
    public enum FontStyle { Normal,Bold }
    public enum EventType { Repaint,Layout }
    public class Event { public static Event current=new Event(); public EventType type; }
    public class GUIStyle {
        public GUIStyle(GUIStyle other) {}
        public FontStyle fontStyle;
        public Font font;
        public int fontSize;
        public bool wordWrap,richText;
        public TextAnchor alignment;
        public Color textColor;
        public GUIStyle normal { get { return this; } }
        public RectOffset padding,margin;
    }
    public static class GUIUtility { public static void RotateAroundPivot(int n,Vector2 v) {} }
    public class GUI {
        public static GUI skin=new GUI();
        public GUIStyle label;
        public static Color color;
        public static int matrix;
        public static List<string> labels=new List<string>();
        public static void Label(Rect r,string s,GUIStyle style) { labels.Add(s); }
        public static void DrawTexture(Rect r,Texture2D texture) {}
    }
}
public class AC1Session {
    public const int Width=960,Height=540;
    public ulong LoadingState;
    public uint returnId;
    public ulong ReadLoading(out uint id) {
        id=LoadingState==0 ? returnId : 0;
        return LoadingState;
    }
    public uint visible,drawn,markers,modules=(1u<<16)|3u;
    public bool reject;
    public bool modelAck;
    public bool ShowLoading(uint id) {
        markers++;
        // Opt in for the same-client handoff test only. This models the
        // clearing and serial recheck in AC1Session, without a shared segment.
        if (modelAck && id!=0) {
            drawn=0;
            if (reject || (uint)(LoadingState>>32)!=id) { visible=0; return false; }
        }
        if (reject && id!=0) return false;
        visible=id;
        return true;
    }
    public uint LoadingModules(uint visit) { return modules; }
    public void PresentedLoading(uint id) { markers++; drawn=id; }
}

class LoadingChecks {
    static Texture2D screen=new Texture2D();
    static void Check(bool value,string reason) { if (!value) throw new Exception(reason); }
    static void Blank() { Array.Clear(screen.pixels,0,screen.pixels.Length); }
    static void Band(int x,int y,int width,int height) {
        for(int j=y;j<y+height;j++) for(int i=x;i<x+width;i++)
            screen.pixels[j*960+i]=new Color32(12,85,150,255);
    }
    static void Card(bool campaign) {
        Blank();
        if (campaign) {
            Band(170,76,185,25); Band(160,202,120,21); Band(140,330,168,24);
        } else {
            Band(260,247,72,48); Band(570,246,96,48);
        }
    }
    static ulong Word(uint id,int n=4) {
        return (7ul<<32)|((ulong)id<<22)|((ulong)n<<11)|4ul;
    }
    static void Test(uint id,bool campaign,string badge,string destination) {
        var session=new AC1Session {LoadingState=Word(id,1)};
        var load=new AC1Loading();
        Blank();
        for(int i=0;i<3;i++) Check(!load.Update(session,screen,true,true),"premature black fade");
        Card(!campaign);
        Check(!load.Update(session,screen,true,true),"wrong card");
        Card(campaign);
        Band(605,192,120,32);
        Check(!load.Update(session,screen,true,true),"visible prompt");
        Card(campaign);
        Check(!load.Update(session,screen,false,true),"stale frame");
        session.reject=true;
        Check(!load.Update(session,screen,true,true),"cancel race");
        session.reject=false;
        Check(load.Update(session,screen,true,true) && load.Visible && session.visible==7,"supported card");
        Blank();
        Check(load.Update(session,screen,true,true) && load.Visible,"pulse flicker");
        session.LoadingState=Word(id)|(1ul<<31);
        load.Update(session,screen,false,true);
        GUI.labels.Clear();
        load.Draw(null,session);
        Check(session.drawn==0 && GUI.labels.Contains("1  /  3"),"compile progress");
        Check(GUI.labels.Contains("4  /  4") && GUI.labels.Contains("SECTOR READS"),"compile reset the bar");
        session.LoadingState=Word(id,2)|(1ul<<31);
        session.modules=0;
        load.Update(session,screen,false,true);
        GUI.labels.Clear();
        load.Draw(null,session);
        Check(GUI.labels.Contains("4  /  4") && GUI.labels.Contains("1  /  3"),
              "busy metadata regressed within the visit");
        session.LoadingState=Word(id)|(1ul<<28);
        load.Update(session,screen,false,true);
        GUI.labels.Clear();
        load.Draw(null,session);
        Check(session.drawn==7 && GUI.labels.Contains(destination) && GUI.labels.Contains(badge),"completion");
        Card(campaign);
        session.LoadingState=0;
        Check(load.Update(session,screen,true,true) && !load.Visible,"handoff");
        Check(load.Present(session,null,null) && session.visible==0,"stale caption");
        Band(0,0,960,540);
        Check(!load.Update(session,screen,true,true) && !load.Present(session,null,null),"world hidden");
    }
    static void TestDeployment() {
        Environment.SetEnvironmentVariable("AC1_TITLE","armored-core");
        var s=new AC1Session();
        var load=new AC1Loading();
        const uint ms=0x4d530000u;
        Time.realtimeSinceStartupAsDouble=1;
        Card(false);
        foreach (uint bad in new uint[]{ms|30u,ms|64u,ms|80u,ms|93u,ms|103u,ms|115u,ms|127u,0x1234005eu}) {
            s.returnId=bad;
            Check(!load.Update(s,screen,true,true),"invalid deployment request");
        }
        s.returnId=ms|64u|30u;
        Check(!load.Update(s,screen,false,true),"stale deployment bank");
        Blank();
        Check(!load.Update(s,screen,true,true),"deployment on blank fade");
        Card(true);
        Check(!load.Update(s,screen,true,true),"deployment over briefing");
        Time.realtimeSinceStartupAsDouble=15;
        Card(false);
        Check(load.Update(s,screen,true,true) && load.Visible,"slow reprint launch");
        Check(load.Present(s,null,null),"missing deployment artwork");
        GUI.labels.Clear();
        load.Draw(null,s);
        Check(GUI.labels.Contains("REQUEST  30") && GUI.labels.Contains("LOADING") &&
              GUI.labels.Contains("MISSION") && !GUI.labels.Contains("RETURNING") &&
              !GUI.labels.Contains("SECTOR READS") && !GUI.labels.Contains("COMPILING") &&
              !GUI.labels.Contains("CACHE READY") && !GUI.labels.Exists(v=>v.Contains("%")) &&
              s.markers==0,"deployment claimed progress or issued an ack");
        Band(84,42,156,25);
        load.Update(s,screen,true,true);
        Check(!load.Visible && !load.Present(s,null,null),"deployment hid world");
        Card(false);
        Check(!load.Update(s,screen,true,true),"deployment returned during play");
        s.returnId=ms|128u|49u;
        Check(load.Update(s,screen,true,true),"paired finale missing");
        GUI.labels.Clear();
        load.Draw(null,s);
        Check(GUI.labels.Contains("REQUEST  49"),"paired finale mislabeled");
        s.returnId=0;
        load.Update(s,screen,false,true);
        Check(!load.Visible && s.markers==0,"control did not clear deployment");
        s.returnId=ms|192u|30u;
        Check(load.Update(s,screen,true,true),"repeat deployment blocked");
        load.Update(s,screen,true,false);
        Check(!load.Visible && s.markers==0,"deployment hid menu or movie");
        s.returnId=ms|256u|30u;
        load.Update(s,screen,true,true);
        Time.realtimeSinceStartupAsDouble=75;
        load.Update(s,screen,true,true);
        Check(!load.Visible && !load.Present(s,null,null) && s.markers==0,"stale deployment timeout");
        s.returnId=ms|320u|30u;
        Check(load.Update(s,screen,true,true),"deployment retry missing");
        s.LoadingState=Word(0);
        load.Update(s,screen,true,true);
        Check(load.Visible && s.visible==7 && s.markers==1,"real visit lost to deployment");
        load.Close(s);
        foreach (string title in new[]{"project-phantasma","master-of-arena"}) {
            Environment.SetEnvironmentVariable("AC1_TITLE",title);
            s.LoadingState=0;
            Check(!new AC1Loading().Update(s,screen,true,true),"reprint hint escaped AC1");
        }
    }
    static void TestExit(string title) {
        Environment.SetEnvironmentVariable("AC1_TITLE",title);
        var s=new AC1Session();
        var load=new AC1Loading();
        Time.realtimeSinceStartupAsDouble=1;
        Card(false);
        Check(!load.Update(s,screen,true,true),"exit without signal");
        s.returnId=12;
        Check(!load.Update(s,screen,false,true),"stale exit bank");
        Blank();
        Check(!load.Update(s,screen,true,true),"blank exit");
        Card(true);
        Check(!load.Update(s,screen,true,true),"mission heading mistaken for exit");
        Card(false);
        Check(load.Update(s,screen,true,true) && load.Visible,"missing exit");
        Check(load.Present(s,null,null),"return terrain missing");
        GUI.labels.Clear(); load.Draw(null,s);
        Check(GUI.labels.Contains("RETURNING") && GUI.labels.Contains("TO MENU") &&
              !GUI.labels.Contains("SECTOR READS") && !GUI.labels.Contains("COMPILING") &&
              s.markers==0,"return simulated progress or wrote an ack");
        Time.realtimeSinceStartupAsDouble=2;
        load.Update(s,screen,false,true);
        Check(load.Visible,"stale bank dropped caption");
        load.Update(s,screen,true,true);
        Blank();
        Time.realtimeSinceStartupAsDouble=2.1;
        Check(load.Update(s,screen,true,true) && load.Visible,"short pulse");
        Time.realtimeSinceStartupAsDouble=2.7;
        load.Update(s,screen,true,true);
        Check(!load.Visible,"extended fade blocked");
        Card(false);
        Check(load.Update(s,screen,true,true) && load.Visible,"caption failed to recover");
        Band(180,183,640,42);
        load.Update(s,screen,true,true);
        Check(!load.Visible && !load.Present(s,null,null),"menu hidden");
        Card(false);
        Check(!load.Update(s,screen,true,true),"replayed caption");
        s.returnId++;
        Check(load.Update(s,screen,true,true) && load.Visible,"next return lost");
        load.Update(s,screen,false,false);
        Check(!load.Visible && s.markers==0,"permission loss");
        s.returnId++;
        Check(load.Update(s,screen,true,true) && load.Visible,"new id");
        Time.realtimeSinceStartupAsDouble=14;
        load.Update(s,screen,false,true);
        Check(!load.Visible && s.markers==0,"stuck producer");
        s.returnId++;
        load.Update(s,screen,true,true);
        s.LoadingState=Word(0);
        load.Update(s,screen,true,true);
        Check(load.Visible && s.visible==7 && s.markers==1,"real visit must replace return");
        load.Close(s);
        Time.realtimeSinceStartupAsDouble=0;
    }
    static void TestOpening(string game,string label,string first,string last) {
        Time.realtimeSinceStartupAsDouble=0;
        Environment.SetEnvironmentVariable("PSX_LOAD_SLOT",null);
        Environment.SetEnvironmentVariable("AC1_TITLE",game);
        Environment.SetEnvironmentVariable("PSX_LOAD_SLOT","0");
        var restore=new AC1Loading();
        restore.BeginOpening();
        Check(!restore.Opening && restore.StartupLabel==label+"   /   LOADING",
              "savestate ran intro or showed wrong title");
        Environment.SetEnvironmentVariable("PSX_LOAD_SLOT",null);
        var session=new AC1Session();
        var load=new AC1Loading();
        load.BeginOpening();
        Blank();
        load.UpdateOpening(screen,false,true);
        Check(load.Opening && !load.Visible,"start without mission");
        Time.realtimeSinceStartupAsDouble=17;
        load.UpdateOpening(screen,true,true);
        Card(false);
        Band(8,3,540,26); Band(741,45,115,21);
        load.UpdateOpening(screen,true,true);
        Check(load.Opening,"native title caption");
        GUI.labels.Clear();
        Check(load.Present(session,null,null),"opening background");
        load.Draw(null,session);
        Check(GUI.labels.Contains(first) && GUI.labels.Contains(last) &&
              GUI.labels.Contains("LOADING") && !GUI.labels.Contains("SECTOR READS") &&
              session.markers==0,"title and no progress claim");
        Blank();
        load.UpdateOpening(screen,true,true);
        Check(load.Opening,"pulse");
        load.UpdateOpening(screen,true,false);
        Check(!load.Opening && !load.Present(session,null,null) && session.markers==0,"movie handoff");
        Card(false);
        load.UpdateOpening(screen,true,true);
        Check(!load.Opening,"repeated caption after movie");
        session.LoadingState=Word(0,1);
        Check(load.Update(session,screen,true,true) && session.visible==7,"next real visit");
        load.Close(session);
        var prompt=new AC1Loading();
        prompt.BeginOpening();
        Band(655,166,81,41);
        prompt.UpdateOpening(screen,true,true);
        Check(!prompt.Opening,"visible prompt or skipped movie");
        var stale=new AC1Loading();
        stale.BeginOpening();
        Card(false);
        stale.UpdateOpening(screen,true,true);
        Time.realtimeSinceStartupAsDouble=29;
        stale.UpdateOpening(screen,false,true);
        Check(!stale.Opening,"startup upper bound");
        stale.BeginOpening();
        stale.UpdateOpening(screen,true,true);
        Check(stale.Opening,"fresh opening uses a new deadline");
        Time.realtimeSinceStartupAsDouble=0;
    }
    static void TestStartupHandoff(string game,string title,string last) {
        Environment.SetEnvironmentVariable("AC1_TITLE",game);
        Environment.SetEnvironmentVariable("PSX_LOAD_SLOT",null);
        var session=new AC1Session();
        Time.realtimeSinceStartupAsDouble=0;
        var load=new AC1Loading();
        load.BeginOpening();
        Debug.lines.Clear();
        GUI.labels.Clear();
        Event.current.type=EventType.Layout;
        load.Draw(null,session);
        Check(Debug.lines.Count==0 && GUI.labels.Count==0,"layout is not a repaint");
        Event.current.type=EventType.Repaint;
        Check(load.Present(session,null,null) && Graphics.material!=null,"pre-bank terrain");
        load.Draw(null,session);
        load.Draw(null,session);
        Check(Debug.lines.Count==1 && Debug.lines[0].Contains("opening repaint terrain") &&
              GUI.labels.Contains("LOADING") && load.StartupLabel.StartsWith(title) &&
              session.markers==0,"missing or repeated pre-bank card");
        Band(0,0,960,540);
        Check(!load.UpdateOpening(screen,true,true,false,false) && load.Opening,
              "device clear briefly revealed generic loader");
        Blank();
        Check(!load.UpdateOpening(screen,false,true,true,false) && load.Opening,
              "stale movie metadata released the opening");
        Check(load.UpdateOpening(screen,true,true,true,false) && !load.Opening &&
              !load.Present(session,null,null) && session.markers==0,
              "first black movie packet rejected or covered");
        Card(false);
        load.UpdateOpening(screen,true,true);
        Check(!load.Opening,"opening returned after direct movie");

        load.BeginOpening();
        Blank(); Band(473,224,60,78);
        Check(load.UpdateOpening(screen,true,true) && !load.Opening &&
              !load.Present(session,null,null),"first real logo covered");
        load.BeginOpening();
        Check(!load.UpdateOpening(screen,false,false,false,false) && !load.Opening,
              "interrupt without a fresh bank");
        load.BeginOpening();
        Card(false);
        session.LoadingState=Word(0,1);
        Check(load.Update(session,screen,true,true) && load.Visible && !load.Opening &&
              session.visible==7,"native visit did not supersede startup");
        GUI.labels.Clear();
        load.Draw(null,session);
        // Request zero opens the qualifier on AC1 and AC Test on the sequels.
        Check(GUI.labels.Contains(game=="armored-core" ? "QUALIFIER" : "A.C. TEST") &&
              !GUI.labels.Contains("SYSTEM  STARTUP"),
              "startup heading masked a visit");
        load.Close(session);

        Resources.Missing=true;
        var plain=new AC1Loading();
        Resources.Missing=false;
        plain.BeginOpening();
        session=new AC1Session();
        Texture2D.blackTexture=new Texture2D();
        Check(plain.Opening && plain.Present(session,null,null) && Graphics.material==null &&
              Graphics.source==Texture2D.blackTexture,"missing shader hid title");
        GUI.labels.Clear();
        plain.Draw(null,session);
        Check(GUI.labels.Contains(last) &&
              !GUI.labels.Contains("PRECACHING") && session.markers==0,"shader fallback");
        Check(plain.UpdateOpening(screen,true,true,true,false) &&
              !plain.Present(session,null,null),"shader fallback masked first film");
        plain.Close(session);
    }
    static void TestGarage() {
        var load=new AC1Loading();
        var s=new AC1Session {LoadingState=Word(63,0)};
        Blank();
        for (int i=0;i<3;i++)
            Check(!load.Update(s,screen,true,true),"garage fade before read");
        Card(false);
        Band(84,42,156,25);
        Check(!load.Update(s,screen,true,true),"garage prompt");
        Card(false);
        Check(!load.Update(s,screen,false,true),"stale garage frame");
        s.LoadingState=Word(63,1);
        Check(load.Update(s,screen,true,true) && s.visible==7 && load.Visible,"garage visit");
        GUI.labels.Clear();
        load.Draw(null,s);
        Check(GUI.labels.Contains("GARAGE") && GUI.labels.Contains("A.C. TEST") &&
              GUI.labels.Contains("1  /  4") && !GUI.labels.Contains("QUALIFIER") &&
              !GUI.labels.Contains("BUILDING"),"garage labels or progress");
        s.LoadingState=Word(63)|(1ul<<28);
        load.Update(s,screen,true,true);
        GUI.labels.Clear();
        load.Draw(null,s);
        Check(GUI.labels.Contains("4  /  4") && s.drawn==7,"garage completion");
        s.LoadingState=0;
        Check(load.Update(s,screen,false,true) && !load.Visible,"garage handoff");
        Check(load.Present(s,null,null) && s.visible==0,"garage delayed bank");
        Band(84,42,156,25);
        Check(!load.Update(s,screen,true,true) && !load.Present(s,null,null),"garage covered gameplay");
        s.LoadingState=Word(63,1)|(1ul<<30);
        Card(false);
        Check(!new AC1Loading().Update(s,screen,true,true),"garage cannot be briefing");
        s.LoadingState=Word(5,1);
        load=new AC1Loading();
        Check(load.Update(s,screen,true,true) && load.Visible,"mission 5");
        GUI.labels.Clear();
        load.Draw(null,s);
        Check(GUI.labels.Contains("REQUEST  05") && GUI.labels.Contains("MISSION") &&
              !GUI.labels.Contains("GARAGE"),"garage confused with mission 5");
    }
    static void MasterRails(int left=28,int right=28,int bottom=124) {
        Blank();
        Band(99,201,1,6*left);
        Band(861,201,1,6*right);
        Band(111,379,6*bottom,1);
    }
    static void TestMasterRails() {
        Environment.SetEnvironmentVariable("AC1_TITLE","master-of-arena");
        Environment.SetEnvironmentVariable("PSX_LOAD_SLOT","7");
        var view=new AC1Loading();
        view.BeginOpening();
        Environment.SetEnvironmentVariable("PSX_LOAD_SLOT",null);
        var s=new AC1Session();
        MasterRails();
        Check(!view.Opening && !view.Update(s,screen,true,true),"Master restore without visit");
        s.LoadingState=Word(1,0)|(1ul<<28);
        Check(!view.Update(s,screen,true,true),"Master worker ready before consumption");
        s.LoadingState=Word(1,1)|(1ul<<28);
        Blank();
        for(int i=0;i<3;i++)
            Check(!view.Update(s,screen,true,true),"Master blank takeover");
        Card(false);
        Check(!view.Update(s,screen,true,true),"Master centered caption on rail route");
        MasterRails(23);
        Check(!view.Update(s,screen,true,true),"short left rail");
        MasterRails(28,23);
        Check(!view.Update(s,screen,true,true),"short right rail");
        MasterRails(28,28,107);
        Check(!view.Update(s,screen,true,true),"short bottom rail");
        foreach(int y in new int[]{355,407}) {
            MasterRails();
            Band(111,y,36,1);
            Check(!view.Update(s,screen,true,true),"busy Master row "+y);
        }
        MasterRails(24,24,108);
        Band(111,355,30,1);
        Band(111,407,30,1);
        screen.height=539;
        Check(!view.Update(s,screen,true,true),"incorrect bank geometry");
        screen.height=540;
        Check(!view.Update(s,screen,false,true) && s.markers==0,"stale first rails");
        s.reject=true;
        Check(!view.Update(s,screen,true,true) && !view.Visible,"withdrawn Master visit");
        s.reject=false;
        Check(view.Update(s,screen,true,true) && view.Visible && s.visible==7,"Master rail thresholds");
        s.LoadingState=Word(1)|(1ul<<28)|(1ul<<31);
        view.Update(s,screen,false,true);
        view.Draw(null,s);
        Check(s.drawn==0,"Master build still running");
        s.LoadingState=Word(1)|(1ul<<28);
        view.Update(s,screen,false,true);
        view.Draw(null,s);
        Check(s.drawn==7,"Master final paint");
        s.LoadingState=0;
        Check(view.Update(s,screen,false,true) && !view.Visible,"Master delayed handoff");
        Check(view.Present(s,null,null) && s.visible==0,"Master release on stale frame");
        Check(view.Update(s,screen,true,true) && view.Present(s,null,null),"late rail bank");
        Band(111,355,36,1);
        Check(!view.Update(s,screen,true,true) && !view.Present(s,null,null),"first world bank hidden");
        MasterRails();
        s.returnId=2;
        Check(!view.Update(s,screen,true,true) && s.visible==0,"rail captured as return");
        s.returnId=0;
        s.LoadingState=Word(21);
        Check(!view.Update(s,screen,true,true),"rails leaked to Arena");
        Card(false);
        Check(view.Update(s,screen,true,true) && s.visible==7,"Arena after campaign");
        view.Close(s);
        view=new AC1Loading();
        s.LoadingState=Word(19,1);
        MasterRails();
        Check(view.Update(s,screen,true,true) && s.visible==7,"last rail request");
        Band(111,407,36,1);
        view.Update(s,screen,true,true);
        Check(!view.Visible && !view.Present(s,null,null) && s.visible==0,"late control release");
        MasterRails();
        Check(!view.Update(s,screen,true,true),"reopened on stale visit");
        view.Close(s);
        foreach(uint id in new uint[]{0,20,21,32}) {
            var center=new AC1Loading();
            s.LoadingState=Word(id);
            MasterRails();
            Check(!center.Update(s,screen,true,true),"rails on center route "+id);
            center.Close(s);
        }
        foreach(string title in new string[]{"project-phantasma","armored-core"}) {
            Environment.SetEnvironmentVariable("AC1_TITLE",title);
            var other=new AC1Loading();
            s.LoadingState=Word(1,1);
            MasterRails();
            Check(!other.Update(s,screen,true,true),"Master rails on "+title);
            other.Close(s);
        }
        Environment.SetEnvironmentVariable("AC1_TITLE","master-of-arena");
    }
    static void TestMaster() {
        Environment.SetEnvironmentVariable("AC1_TITLE","master-of-arena");
        var s=new AC1Session();
        for(uint id=0; id<64; ++id) {
            var view=new AC1Loading();
            s.LoadingState=Word(id);
            if (id>=1 && id<20) MasterRails(); else Card(false);
            Check(view.Update(s,screen,true,true)==(id<=32),"Master route "+id);
            if (id>32) continue;
            GUI.labels.Clear();
            view.Draw(null,s);
            Check(GUI.labels.Contains("MASTER OF ARENA"),"Master heading");
            Check(GUI.labels.Contains(id==0 ? "GARAGE" : id>20 ? "ARENA" : "REQUEST  "+id.ToString("D2")) &&
                  GUI.labels.Contains(id==0 ? "A.C. TEST" : id>20 ? "BATTLE" : "MISSION"),"Master destination");
            view.Update(s,screen,true,false);
            Check(!view.Visible && !view.Present(s,null,null) && s.visible==0,"Master menu or FMV");
            view.Close(s);
            s.LoadingState|=1ul<<30;
            Check(!new AC1Loading().Update(s,screen,true,true),"Master briefing");
        }
    }
    // One presentation client can outlive the native reader that issued a visit.
    // Synthetic colors, native count units and observed Master route numbers only.
    static ulong MasterWord(uint visit,uint request,uint n,uint total,bool compiling=false) {
        Check(visit!=0 && request<=32 && n<=total && total<=1536 && total>0,"Master test input");
        return ((ulong)visit<<32)|((ulong)request<<22)|((ulong)n<<11)|total|
               (1ul<<28)|(compiling ? 1ul<<31 : 0ul);
    }
    static void MasterFrame(uint request) {
        if (request>=1 && request<=19) MasterRails(); else Card(false);
    }
    static void MasterLeg(AC1Loading view,AC1Session s,uint serial,uint request,uint total) {
        MasterFrame(request);
        s.LoadingState=MasterWord(serial,request,2,total);
        Check(!view.Update(s,screen,false,true) && !view.Visible && s.visible==0,
              "previous bank acquired visit "+serial);
        Check(view.Update(s,screen,true,true) && view.Visible && s.visible==serial && s.drawn==0,
              "Master claim missing or inherited final paint "+serial);
        GUI.labels.Clear();
        view.Draw(null,s);
        string badge=request==0 ? "GARAGE" : request>20 ? "ARENA" : "REQUEST  "+request.ToString("D2");
        string where=request==0 ? "A.C. TEST" : request>20 ? "BATTLE" : "MISSION";
        Check(GUI.labels.Contains(badge) && GUI.labels.Contains(where) &&
              GUI.labels.Contains("2  /  "+total) && s.drawn==0,"wrong destination or progress "+serial);
        s.LoadingState=MasterWord(serial,request,total,total,true);
        view.Update(s,screen,false,true);
        GUI.labels.Clear();
        view.Draw(null,s);
        Check(s.drawn==0 && GUI.labels.Contains("BUILDING"),"marked complete while compiling "+serial);
        s.LoadingState=MasterWord(serial,request,total,total);
        view.Update(s,screen,false,true);
        Event.current.type=EventType.Layout;
        view.Draw(null,s);
        Check(s.drawn==0,"layout was mistaken for a repaint "+serial);
        Event.current.type=EventType.Repaint;
        GUI.labels.Clear();
        view.Draw(null,s);
        Check(GUI.labels.Contains(total+"  /  "+total) && s.drawn==serial,"final repaint missing "+serial);
        s.LoadingState=0;
        Check(view.Update(s,screen,false,true) && !view.Visible,"handoff missing "+serial);
        Check(view.Present(s,null,null) && s.visible==0 && s.drawn==serial,"release erased history "+serial);
        Check(view.Update(s,screen,true,true) && view.Present(s,null,null),"late source card leaked "+serial);
        Blank();
        Band(84,42,156,25);
        Check(!view.Update(s,screen,true,true) && !view.Present(s,null,null) && s.visible==0,
              "post-handoff world remained covered "+serial);
    }
    static void TestMasterHandoff() {
        Environment.SetEnvironmentVariable("AC1_TITLE","master-of-arena");
        var s=new AC1Session {modelAck=true};
        var view=new AC1Loading();
        // Observed idle and Present release before each new reader. No native
        // remount is simulated by creating a new instance of the view.
        MasterLeg(view,s,1,1,964);
        MasterLeg(view,s,1,21,298);
        MasterLeg(view,s,1,1,964);
        MasterLeg(view,s,2,21,367);
        MasterLeg(view,s,3,21,298);
        MasterLeg(view,s,4,0,442);
        MasterLeg(view,s,5,20,543);
        MasterLeg(view,s,6,19,859);
        MasterLeg(view,s,0x80000001u,1,986);
        MasterLeg(view,s,0xffffffffu,20,552);
        view.Close(s);

        // A distinct native visit wins even if the idle update was skipped.
        s=new AC1Session {modelAck=true};
        view=new AC1Loading();
        Card(false);
        s.LoadingState=MasterWord(1,21,367,367);
        Check(view.Update(s,screen,true,true) && view.Visible,"D1 Arena setup");
        view.Draw(null,s);
        Check(s.visible==1 && s.drawn==1,"D1 Arena final");
        s.LoadingState=MasterWord(2,21,2,298);
        Check(view.Update(s,screen,true,true) && view.Visible,"D2 same request");
        GUI.labels.Clear();
        view.Draw(null,s);
        Check(s.visible==2 && s.drawn==0 && GUI.labels.Contains("2  /  298") &&
              !GUI.labels.Contains("367  /  367"),"stale progress won after reader change");
        s.LoadingState=0;
        view.Update(s,screen,true,false);
        Check(!view.Visible && !view.Present(s,null,null) && s.visible==0 && s.drawn==0,
              "lost permission during partial visit");
        view.Close(s);
    }
    // Optional negative witness. This deliberately violates the channel
    // lifecycle. A failure means the managed consumer cannot disambiguate it.
    static void ProbeRepeatedMasterVisit() {
        Environment.SetEnvironmentVariable("AC1_TITLE","master-of-arena");
        var s=new AC1Session {modelAck=true};
        var view=new AC1Loading();
        Card(false);
        s.LoadingState=MasterWord(1,21,367,367);
        Check(view.Update(s,screen,true,true) && view.Visible,"missing old claim");
        view.Draw(null,s);
        Check(s.visible==1 && s.drawn==1,"missing old acknowledgment");
        // No intermediate Update or Present, same serial and request.
        s.LoadingState=MasterWord(1,21,2,298);
        view.Update(s,screen,true,true);
        GUI.labels.Clear();
        if (view.Visible) view.Draw(null,s);
        bool stale=s.visible==1 && s.drawn==1 && GUI.labels.Contains("367  /  367");
        view.Close(s);
        Check(!stale,"negative witness: an unobserved idle and reused serial retained the D1 claim");
    }
    static void Main() {
        if (Environment.GetEnvironmentVariable("DOC62_MASTER_ALIAS")=="1") {
            ProbeRepeatedMasterVisit();
            return;
        }
        Environment.SetEnvironmentVariable("AC1_TITLE","unsupported");
        Environment.SetEnvironmentVariable("PSX_LOAD_SLOT",null);
        var other=new AC1Loading();
        other.BeginOpening();
        Check(!other.Opening,"unexpected startup for unknown title");
        TestOpening("armored-core","AC1","ARMORED","CORE");
        TestOpening("project-phantasma","PROJECT PHANTASMA","PROJECT","PHANTASMA");
        TestOpening("master-of-arena","MASTER OF ARENA","MASTER OF","ARENA");
        TestStartupHandoff("armored-core","AC1","CORE");
        TestStartupHandoff("project-phantasma","PROJECT PHANTASMA","PHANTASMA");
        TestStartupHandoff("master-of-arena","MASTER OF ARENA","ARENA");
        TestExit("master-of-arena");
        TestMaster();
        TestMasterRails();
        TestMasterHandoff();
        TestDeployment();
        TestExit("armored-core");
        TestExit("project-phantasma");
        Environment.SetEnvironmentVariable("AC1_TITLE","project-phantasma");
        Test(0,false,"GARAGE","A.C. TEST");
        Test(1,true,"REQUEST  01","MISSION");
        Test(17,true,"REQUEST  17","MISSION");
        Test(21,false,"ARENA","BATTLE");
        Test(50,false,"ARENA","BATTLE");
        var s=new AC1Session();
        foreach(uint id in new uint[]{18,19,20,51,63}) {
            Card(false);
            s.LoadingState=Word(id);
            Check(!new AC1Loading().Update(s,screen,true,true),"unassigned display ID");
        }
        Card(true);
        s.LoadingState=Word(1)|(1ul<<30);
        Check(!new AC1Loading().Update(s,screen,true,true),"briefing");
        s.LoadingState=Word(1);
        Check(!new AC1Loading().Update(s,screen,true,false),"menu or movie");
        Environment.SetEnvironmentVariable("AC1_TITLE","armored-core");
        TestGarage();
        var original=new AC1Loading();
        Blank();
        s.LoadingState=Word(0);
        Check(!original.Update(s,screen,true,true),"AC1 single blank");
        Check(original.Update(s,screen,true,true) && original.Visible,"AC1 two blanks");
        GUI.labels.Clear();
        original.Draw(null,s);
        Check(GUI.labels.Contains("NEW GAME") && GUI.labels.Contains("QUALIFIER"),"AC1 labels");
        Card(false);
        original.Update(s,screen,true,true);
        Blank();
        Band(252,249,15,12); Band(564,249,15,12);
        Check(original.Update(s,screen,true,true) && original.Visible,"dim AC1 pulse");
        Band(84,42,156,25);
        original.Update(s,screen,true,true);
        Check(!original.Visible,"AC1 prompt visible");
        Console.WriteLine("Unity loading detection, progress, return and handoff passed");
    }
}
