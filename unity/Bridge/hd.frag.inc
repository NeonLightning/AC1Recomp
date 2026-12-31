    if (pc.mode!=0) {
        ivec2 p=ivec2(floor(uv)) & 255;
        if ((pc.u_twin.x|pc.u_twin.y)!=0)
            p=(p & ~(pc.u_twin.xy*8)) | ((pc.u_twin.zw & pc.u_twin.xy)*8);
        else p=clamp(p,v_limits.xy,v_limits.zw);
        vec2 coord=(vec2(p-pc.region.xy)+fract(uv))/vec2(pc.region.zw);
        vec4 hd=textureLod(replacement,coord,0);
        rgb=hd.rgb;
        if (pc.u_lod_taps>0 && hd.a==1.0)
            rgb=worldMip(replacement,coord,dx,dy,vec4(pc.region),v_limits,rgb);
        stp=0;
        if(pc.mode==5) {
            if(hd.a<0.5) discard;
            int raw=vram_at(v_clut.x+int(round(hd.r*255.0)),v_clut.y);
            if(raw==0) discard;
            rgb=col5(raw); stp=(raw>>15)&1;
        } else if(pc.mode==1) {
            if(hd.a==0) discard;
            stp=(fetch_texel(int(floor(uv.x)),int(floor(uv.y)))>>15)&1;
        } else if(pc.mode==2) {
            if(hd.a<0.5) discard;
        } else if(pc.mode==4) {
            if(hd.a==0) discard;
            stp=hd.a<1.0 ? 1 : 0;
        } else {
            stp=hd.a<242.5/255.0 ? 1 : 0;
            if (all(equal(hd,vec4(0))) || (stp==0 && all(equal(hd.rgb,vec3(0))))) discard;
        }
    } else
