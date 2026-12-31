using System;
using System.Runtime.InteropServices;
using UnityEngine;

// Layout matches AC1Scene in Bridge/offscreen.h. Consume only the published bank.
sealed class AC1Geometry : IDisposable
{
    const int Capacity = 49152, Stride = 24, RawBytes = 1024*512*2;
    const int SceneBytes = 24 + RawBytes + Capacity*Stride*4;
    readonly float[] vertices = new float[Capacity*Stride];
    readonly ComputeBuffer buffer = new ComputeBuffer(Capacity*Stride,4);
    readonly Texture2D vram = new Texture2D(1024,512,TextureFormat.R16,false,true);
    readonly Material material = new Material(Resources.Load<Shader>("AC1Triangles"));
    int count, serial, drawn, sourceCount;
    RenderTexture output;
    float drawnAspect;
    static readonly int First=Shader.PropertyToID("_First"), Phase=Shader.PropertyToID("_Phase"),
        Dst=Shader.PropertyToID("_Dst"), Op=Shader.PropertyToID("_Op");
    int passes;
    public AC1Geometry()
    {
        material.SetBuffer("_Vertices",buffer);
        material.SetTexture("_VRAM",vram);
    }

    public bool Enabled = true;
    public bool Visible => count > 0;

    public bool Receive(IntPtr address, int bank)
    {
        var data = IntPtr.Add(address,2*AC1Session.Bytes + 4 + bank*SceneBytes);
        int n = Marshal.ReadInt32(data);
        if (n <= 0 || n > Capacity || n%3 != 0) { count=0; return false; }
        int index=Marshal.ReadInt32(data,20);
        if (serial==index && sourceCount==n && count>0) return true;
        var rect = new Vector4(Marshal.ReadInt32(data,4),Marshal.ReadInt32(data,8),
                               Marshal.ReadInt32(data,12),Marshal.ReadInt32(data,16));
        if (rect.z<=0 || rect.w<=0) { count=0; return false; }
        var raw=IntPtr.Add(data,24);
        vram.LoadRawTextureData(raw,RawBytes);
        vram.Apply(false,false);
        Marshal.Copy(IntPtr.Add(raw,RawBytes),vertices,0,n*Stride);
        // AC1 flips VRAM pages after drawing. Select the page being drawn,
        // which is usually opposite the scanout page in this packet.
        int top=0,bottom=0;
        for (int b=0;b<n*Stride;b+=Stride*3) {
            if (vertices[b+22]-vertices[b+20]<rect.z*.75f) continue;
            if (vertices[b+21]>=rect.w) bottom++;
            else if (vertices[b+23]<=rect.w) top++;
        }
        if (top+bottom>0) rect.y=bottom>top?rect.w:0;
        // Clip by page and scissor before upload. Allow one extra pixel for
        // the shader sampling offset and keep all edge-crossing triangles.
        float right=rect.x+rect.z, bottomEdge=rect.y+rect.w;
        sourceCount=n;
        int kept=0, start=0;
        for (int i=0;i<=n;i+=3) {
            int b=i*Stride;
            if (i<n && vertices[b+20]<right && vertices[b+22]>rect.x &&
                vertices[b+21]<bottomEdge && vertices[b+23]>rect.y) {
                float x=vertices[b],y=vertices[b+1];
                float x1=vertices[b+Stride],y1=vertices[b+Stride+1];
                float x2=vertices[b+2*Stride],y2=vertices[b+2*Stride+1];
                if (!(x<rect.x-1 && x1<rect.x-1 && x2<rect.x-1) &&
                    !(x>right && x1>right && x2>right) &&
                    !(y<rect.y-1 && y1<rect.y-1 && y2<rect.y-1) &&
                    !(y>bottomEdge && y1>bottomEdge && y2>bottomEdge)) continue;
            }
            if (i>start && start!=kept)
                Array.Copy(vertices,start*Stride,vertices,kept*Stride,(i-start)*Stride);
            kept+=i-start;
            start=i+3;
        }
        if (kept>0) n=kept;
        buffer.SetData(vertices,0,0,n*Stride);
        material.SetVector("_Display",rect);
        if (serial==0 || index%120==0)
            Debug.Log($"AC1 Unity triangles {n/3}, frame {index}, display {rect}");
        serial=index;
        count=n;
        return true;
    }

    void Batch(int first,int length,int mode,int phase)
    {
        passes++;
        material.SetInt(First,first);
        material.SetInt(Phase,phase);
        material.SetInt(Dst,mode>0 ? (int)UnityEngine.Rendering.BlendMode.One :
            (int)UnityEngine.Rendering.BlendMode.OneMinusSrcAlpha);
        material.SetInt(Op,mode==2 ? (int)UnityEngine.Rendering.BlendOp.ReverseSubtract :
            (int)UnityEngine.Rendering.BlendOp.Add);
        if (material.SetPass(0)) Graphics.DrawProceduralNow(MeshTopology.Triangles,length);
    }

    public RenderTexture Draw(int width,int height,float aspect)
    {
        if (!output || output.width!=width || output.height!=height) {
            if (output) UnityEngine.Object.Destroy(output);
            output=new RenderTexture(width,height,0,RenderTextureFormat.ARGB32);
            output.wrapMode=TextureWrapMode.Clamp;
            drawn=-1;
        }
        if (drawn==serial && drawnAspect==aspect && output.IsCreated()) return output;
        var target=output;
        var previous=RenderTexture.active;
        Graphics.SetRenderTarget(target);
        GL.Clear(false,true,Color.black);
        float ratio=(float)target.width/target.height/aspect;
        material.SetVector("_Scale",new Vector4(Mathf.Min(1,1/ratio),Mathf.Min(1,ratio),0,0));
        // Only reverse subtraction needs another blend operation. The
        // shader handles each other mode per texel in original draw order.
        passes=0;
        int originalRuns=0, previousMode=int.MinValue;
        for (int first=0; first<count;) {
            int mode=vertices[first*Stride+19]==2 ? 2 : 0;
            int end=first;
            bool textured=false;
            while (end<count) {
                int next=(int)vertices[end*Stride+19];
                if ((next==2)!=(mode==2)) break;
                if (next!=previousMode) { originalRuns++; previousMode=next; }
                if (mode>0 && vertices[end*Stride+12]>=0) textured=true;
                end+=3;
            }
            if (mode>0 && textured) Batch(first,end-first,-1,1);
            Batch(first,end-first,mode,mode>0 && textured?2:0);
            first=end;
        }
        if (serial%120==0)
            Debug.Log($"AC1 mesh upload {count}/{sourceCount} vertices, {passes} passes for {originalRuns} runs");
        RenderTexture.active=previous;
        drawn=serial;
        drawnAspect=aspect;
        return target;
    }

    public void Dispose()
    {
        if (output) UnityEngine.Object.Destroy(output);
        buffer.Release();
        UnityEngine.Object.Destroy(vram);
        UnityEngine.Object.Destroy(material);
    }
}
