Shader "Hidden/AC1Terrain" {
    SubShader {
        Cull Off ZWrite Off ZTest Always
        Pass {
            CGPROGRAM
            #pragma target 3.0
            #pragma vertex vert_img
            #pragma fragment frag
            #include "UnityCG.cginc"

            // A synthetic elevation field. Nothing is sampled from the game.
            float stroke(float dist, float width, float aa) {
                return saturate((width - abs(dist))/aa + .5);
            }
            float grid(float2 p, float stepSize, float aa) {
                float2 d=abs(frac(p/stepSize+.5)-.5)*stepSize;
                return stroke(min(d.x,d.y),.52,aa);
            }
            fixed4 frag(v2f_img i) : SV_Target {
                float2 uv=float2(i.uv.x,1-i.uv.y);
                float2 pixel=uv*_ScreenParams.xy;
                float scale=min(_ScreenParams.x/1600.,_ScreenParams.y/900.);
                float aa=max(.4,1./scale);
                float2 p=(pixel-_ScreenParams.xy*float2(.725,.435))/scale;
                float r=length(p);
                float3 glow=lerp(float3(50,71,76),float3(16,28,35),saturate(r/600.));
                float2 xy=p+float2(1160,391);
                float a=xy.x/137.,b=xy.y/94.;
                float z=(sin(a+b*.68)+1.3*cos(b-a*.45)+.6*sin(a*1.76-b*.27)
                    +.26*cos(b*2.1+a*.68)+.13*sin(b*3.2+a*1.7)
                    +.07*sin(a*4.6+b*4.)+.026*cos(b*7.-a*8.))/.148;
                float dz=max(fwidth(z),.0001);
                float contour=abs(frac(z+.5)-.5)/dz;
                float major=step(abs(frac(z*.2+.5)-.5),.1);
                glow+=float3(10,13,14)*(grid(xy,40.,aa)+grid(xy,200.,aa));
                glow=lerp(glow,float3(169,199,190),stroke(contour,(.53+.3*major)*scale,1.)*(.27+.17*major));
                float2 d=abs(p);
                float axis=min(d.x,d.y);
                float3 ivory=float3(220,233,230);
                float3 accent=float3(255,179,81);
                float angle=atan2(p.y,p.x+.0001)*15.278875;
                float fine=stroke((frac(angle+.5)-.5)*13.,.6,aa)*step(195.,r)*step(r,202.);
                float bold=stroke((frac(angle/8.+.5)-.5)*105.,1.1,aa)*step(195.,r)*step(r,213.);
                float ring=max(stroke(r-195.,.9,aa),stroke(r-125.,.56,aa));
                float lines=max(.23*stroke(axis,.5,aa),max(.45*max(ring,fine),.95*bold));
                glow=lerp(glow,ivory,lines);
                float aim=max(.54*stroke(r-54.,.78,aa),stroke(r-30.,1.1,aa));
                aim=max(aim,stroke(axis,1.2,aa)*(step(25.,r)*step(r,89.)+step(157.,r)*step(r,222.)));
                glow=lerp(glow,accent,max(aim,saturate((9.-r)/aa+.5)));
                float mask=smoothstep(.04,.79,uv.x)*smoothstep(-.08,.26,uv.y)*(1.-smoothstep(.58,1.,uv.y));
                float3 rgb=lerp(float3(11,17,21),glow,mask);
                return fixed4(rgb/255.,1);
            }
            ENDCG
        }
    }
}
