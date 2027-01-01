// Exercise the actual player timing code with deterministic clocks, without a
// display, game, disc, engine session or wall-clock sleeps.
using System;
using System.Collections.Generic;
using System.Globalization;

namespace UnityEngine {
    static class Time { public static double realtimeSinceStartupAsDouble; }
    static class Debug {
        public static readonly List<string> Lines = new List<string>();
        public static void Log(string value) { Lines.Add(value); }
    }
    struct Rect {}
    struct Color32 { public Color32(byte r,byte g,byte b,byte a) {} }
    enum TextureFormat { RGBA32 }
    enum FilterMode { Point }
    class Texture2D {
        public int width,height;
        public FilterMode filterMode;
        public Texture2D(int w,int h,TextureFormat format,bool mips) { width=w; height=h; }
        public static implicit operator bool(Texture2D t) { return t!=null; }
        public T[] GetRawTextureData<T>() { throw new InvalidOperationException(); }
        public void SetPixels32(Color32[] values) {}
        public void Apply(bool update) {}
    }
    static class Object { public static void Destroy(Texture2D t) {} }
    static class GUI { public static void DrawTexture(Rect rect, Texture2D t) {} }
}

class AC1Session {
    public const int Width=960, Height=540;
    public static bool WindowValid(int w,int h) =>
        w>=64 && h>=64 && w<=8192 && h<=8192 && w*h<=7680*4320;
    public static double Clock;
    public double FrameArrival;
    public int TakeOverwritten() { return 0; }
}

class PlayerTimingChecks {
    static void Check(bool cond, string message) {
        if (!cond) throw new Exception(message);
    }
    static void Frame(AC1Performance perf, AC1Session session, int i, double pause) {
        double begin=4.0+i*.016+pause;
        double take=begin+(i%2==1 ? .014 : 0);
        double now=take+.001;
        UnityEngine.Time.realtimeSinceStartupAsDouble=now;
        // Transport and Unity clocks have different origins.
        session.FrameArrival=100+now-.008;
        perf.Sample(session,true,begin,take,now);
        if (AC1Performance.Detail) {
            UnityEngine.Time.realtimeSinceStartupAsDouble=now+.001;
            AC1Session.Clock=100+now+.001;
            perf.Painted();
            perf.Painted();
        }
    }
    static void Main(string[] args) {
        CultureInfo.CurrentCulture=CultureInfo.InvariantCulture;
        Check(AC1Performance.Detail==(args[0]=="1"), "Unexpected diagnostic mode");
        var logged=UnityEngine.Debug.Lines;
        var session=new AC1Session();
        using (var perf=new AC1Performance()) {
            for (int i=0;i<=32;i++) Frame(perf,session,i,0);
            Check(perf.Summary.Contains("Unity 62.5 FPS") && perf.Summary.Contains("Max 16.0 ms"),
                  "Switching camera phases changed the frame interval");
            perf.DrawGraph(new UnityEngine.Rect());
            if (!AC1Performance.Detail) {
                Check(logged.Count==0,"FPS overlay wrote to disk without diagnostics");
            } else {
                Check(logged.Count==1 && logged[0].Contains("AC1 bucket update=16.00"),"Wrong update bucket");
                Check(logged[0].Contains("AC1 delivery banks=32 age=9.00 peak=9.00 gap=30.00"),
                      "Repeated repaint, mismatched clocks or missing delivery");
                perf.LoadingEnded();
                Frame(perf,session,33,5.0);
                Check(logged.Count==3 && logged[1].StartsWith("AC1 first after loading"),"Loading handoff");
                // The previous bucket closed before frame 32 painted, so
                // its 2 ms gap belongs here. Frame 33 paints after this log.
                Check(logged[2].Contains("AC1 delivery banks=1 age=9.00 peak=9.00 gap=2.00"),
                      "Lost the last pre-loading delivery");
                for (int i=34;i<=65;i++) Frame(perf,session,i,5.0);
                Check(logged[3].Contains("AC1 delivery banks=32 age=9.00 peak=9.00 gap=30.00"),
                      "Counted the held screen as a dropped picture");
            }
        }
        Console.WriteLine("PASS: player timing (diagnostics "+args[0]+")");
    }
}
