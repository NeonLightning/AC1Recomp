Shader "Hidden/AC1Present" {
    Properties { _Game ("Frame", 2D) = "black" {} _Previous ("Previous frame", 2D) = "black" {} _Blend ("Frame blend", Float) = 1 }
    SubShader {
        Cull Off ZWrite Off ZTest Always
        Pass {
            CGPROGRAM
            #pragma target 3.0
            #pragma multi_compile __ AC1_MOVIE
            #pragma vertex vert_img
            #pragma fragment frag
            #include "UnityCG.cginc"
            sampler2D _Game, _Bezel, _Previous;
            float4 _Game_TexelSize;
            float2 _Fit;
            float _Filter, _Scan, _Model, _Blend;
            float4 sampleFrame(float2 uv) {
                float4 current=tex2D(_Game,uv);
                if (_Blend>=1) return current;
                float4 previous=tex2D(_Previous,uv);
                // Attenuate history at moving silhouettes, HUD edges and flashes.
                // Use the largest channel change so saturated colors count too.
                float3 delta=abs(current.rgb-previous.rgb);
                float change=max(delta.r,max(delta.g,delta.b));
                float history=(1.0-_Blend)*(1.0-smoothstep(0.04,0.24,change));
                return lerp(current,previous,history);
            }
            #ifdef AC1_MOVIE
            float _MovieFilter;

            // Catmull-Rom with the two positive inner weights combined into
            // one bilinear fetch per axis. Clamp addressing protects the edges.
            float3 cubicWeights(float t) {
                float outer0 = -.5*t*(1-t)*(1-t);
                float outer3 = -.5*t*t*(1-t);
                return float3(outer0,1-outer0-outer3,outer3);
            }
            float3 sampleBicubic(float2 pixel, float2 texel) {
                float2 base = floor(pixel-.5)+.5;
                float2 t = pixel-base;
                float3 wx=cubicWeights(t.x), wy=cubicWeights(t.y);
                float2 inner = t*(.5+t*(2-1.5*t))/float2(wx.y,wy.y);
                float3 x=(base.x+float3(-1,inner.x,2))*texel.x;
                float3 y=(base.y+float3(-1,inner.y,2))*texel.y;
                float3 color=0;
                [unroll] for (int row=0;row<3;row++) {
                    [unroll] for (int col=0;col<3;col++)
                        color+=sampleFrame(float2(x[col],y[row])).rgb*wx[col]*wy[row];
                }
                return saturate(color);
            }
            float3 sampleMovie(float2 uv) {
                float2 pixel=uv*_Game_TexelSize.zw;
                float2 texel=_Game_TexelSize.xy;
                float3 color;
                if (_MovieFilter >= 2.5) {
                    color=sampleBicubic(pixel,texel);
                } else {
                    if (_MovieFilter >= 1.5) {
                        // Hold pixel interiors flat and blend over one output pixel.
                        float2 footprint=clamp(fwidth(pixel),.0001,1);
                        float2 offset=frac(pixel)-.5;
                        float2 edge=.5*(1-footprint);
                        uv=(floor(pixel)+.5+(offset-clamp(offset,-edge,edge))/footprint)*texel;
                    }
                    color=sampleFrame(uv).rgb;
                }
                return color;
            }
            #endif
            float4 outputColor(float3 c,float2 uv) {
                float2 t=abs(_Game_TexelSize.xy);
                if (_Model>1.5 && _Model<2.5) {
                    c.r=lerp(c.r,sampleFrame(uv+float2(t.x,0)).r,.45);
                    c.b=lerp(c.b,sampleFrame(uv-float2(t.x,0)).b,.45);
                }
                if (_Model>2.5) {
                    float channel=fmod(floor(uv.x*_ScreenParams.x),3);
                    c*=.82+.18*step(abs(channel-float3(0,1,2)),.1);
                }
                float wave=.5+.5*cos(uv.y*6.2831853*240);
                return float4(c*(1-wave*max(_Scan,_Model==1?.18:0)),1);
            }
            float luma(float3 c) { return dot(c, float3(.299,.587,.114)); }
            float4 frag(v2f_img input) : SV_Target {
                float2 uv = (input.uv - .5) * _Fit + .5;
                if (any(uv < 0) || any(uv > 1)) return float4(tex2D(_Bezel,input.uv).rgb,1);
                uv.y = 1 - uv.y;
                #ifdef AC1_MOVIE
                // Original NTSC scanout occupies a 4:3 rect inside the 16:9 frame.
                float2 movieScale=float2(4.0/3.0,max(1,240.0/_Game_TexelSize.w));
                uv=(uv-.5)*movieScale+.5;
                if (any(uv<0) || any(uv>1)) return float4(0,0,0,1);
                return outputColor(sampleMovie(uv),uv);
                #else
                float3 center = sampleFrame(uv).rgb;
                if (_Filter < .5) return outputColor(center,uv);
                // Edge-directed low-pass along the local contour. Avoid blending across edges.
                float2 t = _Game_TexelSize.xy;
                float n = luma(sampleFrame(uv + float2(0,t.y)).rgb);
                float s = luma(sampleFrame(uv - float2(0,t.y)).rgb);
                float e = luma(sampleFrame(uv + float2(t.x,0)).rgb);
                float w = luma(sampleFrame(uv - float2(t.x,0)).rgb);
                float2 tangent = float2(n-s,w-e);
                float contrast = max(abs(tangent.x),abs(tangent.y));
                float2 offset = .65*t*tangent/max(.01,contrast);
                float3 pair = .5*(sampleFrame(uv+offset).rgb+sampleFrame(uv-offset).rgb);
                return outputColor(lerp(center,pair,.6*smoothstep(.06,.35,contrast)),uv);
                #endif
            }
            ENDCG
        }
    }
}
