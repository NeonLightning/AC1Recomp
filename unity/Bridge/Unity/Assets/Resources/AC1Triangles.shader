Shader "Hidden/AC1Triangles" {
Properties {
    _Dst ("Destination", Float) = 10
    _Op ("Operation", Float) = 0
}
SubShader { Pass {
    Cull Off ZWrite Off ZTest Always
    Blend One [_Dst]
    BlendOp [_Op]
    HLSLPROGRAM
    #pragma target 4.5
    #pragma vertex vert
    #pragma fragment frag
    StructuredBuffer<float> _Vertices;
    Texture2D<float> _VRAM;
    float4 _Display;
    int _First, _Phase;
    float2 _Scale;
    struct Vary {
        float4 pos:SV_POSITION;
        float3 uv:TEXCOORD0;
        float3 rgb:TEXCOORD1;
        nointerpolation int4 page:TEXCOORD2;
        nointerpolation int3 flags:TEXCOORD3;
        float2 xy:TEXCOORD4;
        nointerpolation int4 limits:TEXCOORD6;
        nointerpolation float4 bounds:TEXCOORD5;
    };
    float4 read4(uint i) {
        return float4(_Vertices[i],_Vertices[i+1],_Vertices[i+2],_Vertices[i+3]);
    }
    Vary vert(uint id:SV_VertexID) {
        uint b=(id+_First)*24;
        Vary o;
        float4 v=read4(b);
        o.xy=v.xy;
        float2 ndc=((v.xy+0.109375-_Display.xy)/_Display.zw*2-1)*_Scale;
        o.pos=float4(ndc.x,-ndc.y,0.5,1);
        float q=_Vertices[b+18];
        if(q<=0) q=1;
        o.uv=float3(v.zw*q,q);
        o.rgb=read4(b+4).rgb;
        o.page=int4(read4(b+8));
        o.flags=int3(_Vertices[b+12],_Vertices[b+13],_Vertices[b+19]);
        o.limits=int4(read4(b+14));
        o.bounds=read4(b+20);
        return o;
    }
    uint word(int2 p) {
        return (uint)round(_VRAM.Load(int3(p & int2(1023,511),0))*65535);
    }
    float4 frag(Vary i):SV_Target {
        if(any(i.xy<i.bounds.xy)||any(i.xy>=i.bounds.zw)||
           any(i.xy<_Display.xy)||any(i.xy>=_Display.xy+_Display.zw)) discard;
        float3 c=i.rgb;
        bool semi=i.flags.z>=0;
        if(i.flags.x>=0) {
            int2 uv=int2(floor(i.uv.xy/i.uv.z)) & 255;
            uv=clamp(uv,i.limits.xy,i.limits.zw);
            int shift=clamp(2-i.flags.x,0,2);
            uint tex=word(i.page.xy+int2(uv.x>>shift,uv.y));
            if(shift>0) {
                int bits=16>>shift;
                int index=(tex>>((uv.x & ((1<<shift)-1))*bits)) & ((1<<bits)-1);
                tex=word(i.page.zw+int2(index,0));
            }
            if(tex==0) discard;
            float3 color=float3(tex&31,(tex>>5)&31,(tex>>10)&31)/31;
            c=i.flags.y!=0 ? color : saturate(color*c*2);
            semi=semi && (tex&32768)!=0;
        }
        if((_Phase==1 && semi) || (_Phase==2 && !semi)) discard;
        // One / OneMinusSrcAlpha implements each PSX additive operation
        // per texel. Alpha zero keeps the destination. Alpha one replaces it.
        if (!semi) return float4(c,1);
        if (i.flags.z==0) return float4(c*.5,.5);
        return float4(i.flags.z==3 ? c*.25 : c,0);
    }
    ENDHLSL
} } }
