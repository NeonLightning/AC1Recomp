Shader "Hidden/AC1Menu" {
 SubShader {
  Pass {
   Blend SrcAlpha OneMinusSrcAlpha
   Cull Off ZTest Always ZWrite Off
   CGPROGRAM
   #pragma vertex vert
   #pragma fragment frag
   #include "UnityCG.cginc"
   sampler2D _Atlas;
   struct V {float2 pos:POSITION; float2 uv:TEXCOORD0; float4 color:TEXCOORD1; float4 bounds:TEXCOORD2;};
   struct F {float4 pos:SV_POSITION; float2 uv:TEXCOORD0; float4 color:TEXCOORD1; float4 distance:TEXCOORD2;};
   F vert(V v) {
       F f;
       f.pos=UnityObjectToClipPos(float4(v.pos,0,1));
       f.uv=v.uv;
       f.color=v.color;
       f.distance=float4(v.pos-v.bounds.xy,v.bounds.zw-v.pos);
       return f;
   }
   float4 frag(F f):SV_Target {
       clip(f.distance);
       return float4(f.color.rgb,f.color.a*tex2D(_Atlas,f.uv).a);
   }
   ENDCG
  }
 }
}
