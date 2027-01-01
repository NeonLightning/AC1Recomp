using System;
using UnityEngine;

// Wall-clock Unity update intervals, independent of the guest vblank counter.
sealed class AC1Performance : IDisposable
{
    const int Width=240, Height=48;
    readonly float[] history=new float[Width], sorted=new float[Width];
    readonly Color32[] pixels=new Color32[Width*Height];
    Texture2D graph;
    int cursor, count, frames, repeats;
    double start, last, nextGraph;
    double blendAge, blendPeak;
    int blendSamples;

    // The overlay's rolling maximum can outlive a loading screen by four
    // seconds. These optional half-second buckets account each gap once.
    public static readonly bool Detail=Environment.GetEnvironmentVariable("PSX_RUNTIME_PERF_DIAG")=="1";
    double lastFresh, lastArrival, updatePeak, freshPeak, arrivalPeak, beforePeak, takePeak, loadingPeak;
    int over33, over50, over100, initialGc, freshCount;
    // A submitted bank can contain the previous display image. Sample a
    // grid during diagnostics to distinguish repeats from absent deliveries.
    // Only timings and counts leave the process.
    readonly uint[] grid=Detail ? new uint[40*24] : null;
    int changed, gridWidth, gridHeight, movieBanks, movieChanges;
    bool gridMovie;
    double lastChange, changedPeak, appliedPeak, afterPeak, idlePeak, finished, painted;

    public void Applied(Texture2D frame,double start,bool movie=false) {
        double now=Time.realtimeSinceStartupAsDouble;
        appliedPeak=Math.Max(appliedPeak,(now-start)*1000);
        int w=frame.width,h=frame.height;
        if (movie ? w<=0 || h<=0 || w>AC1Session.Width || h>AC1Session.Height :
                    !AC1Session.WindowValid(w,h)) return;
        var data=frame.GetRawTextureData<uint>();
        // Packed movies use their native dimensions. Never bridge a gap
        // between two unrelated formats or compare against a stale grid.
        bool different=gridWidth!=w || gridHeight!=h || gridMovie!=movie;
        if (different) {
            gridWidth=w;
            gridHeight=h;
            gridMovie=movie;
            lastChange=0;
            Debug.Log($"AC1 picture format {w}x{h} movie={movie}");
        }
        if (movie) ++movieBanks;
        int i=0;
        for (int y=0;y<24;y++) {
            int row=((2*y+1)*h/48)*w;
            for (int x=0;x<40;x++) {
                uint value=data[row+(2*x+1)*w/80];
                different|=grid[i]!=value;
                grid[i++]=value;
            }
        }
        if (!different) return;
        ++changed;
        if (movie) ++movieChanges;
        if (lastChange>0) changedPeak=Math.Max(changedPeak,(now-lastChange)*1000);
        lastChange=now;
    }
    // Arrival is stamped by the transport worker. Compare against its
    // monotonic clock at the end of the first repaint for that bank.
    double unpainted, ageTotal, agePeak, lastPaint, paintGap;
    int deliveries;
    public void Painted() {
        painted=Time.realtimeSinceStartupAsDouble;
        if (unpainted==0) return;
        double age=(AC1Session.Clock-unpainted)*1000;
        unpainted=0;
        ageTotal+=age;
        agePeak=Math.Max(agePeak,age);
        if (lastPaint>0) paintGap=Math.Max(paintGap,(painted-lastPaint)*1000);
        lastPaint=painted;
        ++deliveries;
    }

    double releasedAt;
    public void LoadingEnded() {
        if (!Detail) return;
        // A held guest can go minutes without submitting an image. Record
        // the first post-screen delay separately from image-to-image gaps.
        lastChange=lastFresh=lastArrival=lastPaint=unpainted=0;
        releasedAt=Time.realtimeSinceStartupAsDouble;
    }

    public void SampleBlend(double ms) {
        blendAge+=ms;
        blendPeak=Math.Max(blendPeak,ms);
        ++blendSamples;
    }

    public string Summary { get; private set; }

    public void Sample(AC1Session session,bool fresh,double begin,double take,double taken) {
        // Pickup can move from Update to OnPreCull and back at a combat
        // boundary. Measure the main loop consistently from Update start.
        double now=Detail ? Time.realtimeSinceStartupAsDouble : begin;
        if (Detail && fresh) unpainted=session.FrameArrival;
        if (Detail && fresh && releasedAt>0) {
            Debug.Log(FormattableString.Invariant($"AC1 first after loading ms={(now-releasedAt)*1000:F2}"));
            releasedAt=0;
        }
        if (last==0) {
            start=last=begin;
            if (Detail) {
                initialGc=GC.CollectionCount(0);
                if (fresh) { lastFresh=now; lastArrival=session.FrameArrival; }
            }
            session.TakeOverwritten();
            return;
        }
        if (Detail) {
            double ms=(begin-last)*1000;
            if (finished>0 && painted>=finished) {
                afterPeak=Math.Max(afterPeak,(painted-finished)*1000);
                idlePeak=Math.Max(idlePeak,(begin-painted)*1000);
            }
            finished=now;
            updatePeak=Math.Max(updatePeak,ms);
            if (ms>33.5) ++over33;
            if (ms>50) ++over50;
            if (ms>100) ++over100;
            beforePeak=Math.Max(beforePeak,(take-begin)*1000);
            takePeak=Math.Max(takePeak,(taken-take)*1000);
            loadingPeak=Math.Max(loadingPeak,(now-taken)*1000);
            if (fresh) {
                ++freshCount;
                if (lastFresh!=0) {
                    freshPeak=Math.Max(freshPeak,(now-lastFresh)*1000);
                    arrivalPeak=Math.Max(arrivalPeak,(session.FrameArrival-lastArrival)*1000);
                }
                lastFresh=now;
                lastArrival=session.FrameArrival;
            }
        }
        history[cursor]=(float)((begin-last)*1000);
        cursor=(cursor+1)%Width;
        count=Math.Min(count+1,Width);
        last=begin;
        ++frames;
        if (!fresh) ++repeats;
        double elapsed=begin-start;
        if (elapsed<.5) return;

        Array.Copy(history,sorted,count);
        Array.Sort(sorted,0,count);
        int slow=(count+99)/100;
        double worst=0;
        for (int i=count-slow;i<count;i++) worst+=sorted[i];
        int skipped=session.TakeOverwritten();
        Summary=$"\nUnity {frames/elapsed:F1} FPS  |  1% low {1000*slow/worst:F1}  |  Max {sorted[count-1]:F1} ms"+
                $"\nNo new frame {repeats}  |  Overwritten {skipped}";
        if (Detail) {
            string extra=blendSamples==0 ? "" :
                $"\nBlend age {blendAge/blendSamples:F2} ms avg | {blendPeak:F2} ms max";
            int gc=GC.CollectionCount(0);
            extra+=FormattableString.Invariant($"\nAC1 bucket update={updatePeak:F2} fresh={freshPeak:F2} arrival={arrivalPeak:F2} before={beforePeak:F2} take={takePeak:F2} loading={loadingPeak:F2} frames={freshCount} over33={over33} over50={over50} over100={over100} gc={gc-initialGc}");
            extra+=FormattableString.Invariant($"\nAC1 stages changed={changed} gap={changedPeak:F2} apply={appliedPeak:F2} repaint={afterPeak:F2} next={idlePeak:F2}");
            double mean=deliveries==0 ? 0 : ageTotal/deliveries;
            extra+=FormattableString.Invariant($"\nAC1 delivery banks={deliveries} age={mean:F2} peak={agePeak:F2} gap={paintGap:F2}");
            extra+=FormattableString.Invariant($"\nAC1 pictures movie={movieBanks} changes={movieChanges} seconds={elapsed:F5} updates={frames}");
            movieBanks=movieChanges=0;
            Debug.Log("AC1 timing"+Summary+extra);
            deliveries=0;
            ageTotal=agePeak=paintGap=0;
            initialGc=gc;
            changed=0;
            changedPeak=appliedPeak=afterPeak=idlePeak=0;
            updatePeak=freshPeak=arrivalPeak=beforePeak=takePeak=loadingPeak=0;
            freshCount=over33=over50=over100=0;
        }
        blendAge=blendPeak=0;
        blendSamples=0;
        frames=repeats=0;
        start=begin;
    }

    public void DrawGraph(Rect box) {
        if (!graph || last>=nextGraph) {
            if (!graph) graph=new Texture2D(Width,Height,TextureFormat.RGBA32,false)
                { filterMode=FilterMode.Point };
            nextGraph=last+.2;
            for (int x=0;x<Width;x++) {
                float ms=history[(cursor+x)%Width];
                Color32 bar=ms>25 ? new Color32(255,130,70,255) : new Color32(93,218,196,255);
                for (int y=0;y<Height;y++)
                    pixels[y*Width+x]=y==16 ? new Color32(255,255,255,190) :
                        y<ms ? bar : new Color32(0,0,0,210);
            }
            graph.SetPixels32(pixels);
            graph.Apply(false);
        }
        GUI.DrawTexture(box,graph);
    }

    public void Dispose() => UnityEngine.Object.Destroy(graph);
}
