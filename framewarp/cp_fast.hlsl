// CP rotation path: t0 NGX fallback, t1 previous clean scene, t5 difference
// mask, t3 GPU pixel count, t4 current picture with the original HUD.
Texture2D<float> cp_mask : register(t5);
float cp_outer(int3 at) { return max(mask.Load(at),cp_mask.Load(at)); }
float3 cp_scene_at(float2 xy) {
    float2 ndc=(xy+.5)/size*float2(2,-2)+float2(-1,1);
    float4 refPos=mul(float4(ndc,.99999,1),cp_reference);
    float2 uv=refPos.xy/max(refPos.w,1e-6)*float2(.5,-.5)+.5;
    return ui.SampleLevel(linear_clamp,uv,0).rgb;
}
// Mirror uncovered edges in drawn space (prior_or_scene) using cp_mask rather than
// ui.a (which stores continuous pin ratio >0.001 on non-HUD pixels), avoiding both
// disabled edge blur and HUD smear from Latewarp's HUD-baked output.
float3 cp_edge_smear(int2 p, float3 here, bool valid) {
    float3 result=here;
    const float2 at=float2(p)+.5;
    const float2 ndc=at/size*float2(2,-2)+float2(-1,1);
    const float4 from=mul(float4(ndc,.99999,1.),to_drawn);
    [branch] if (strength>.01 && from.w>1e-6 && any(abs(from.xy)>from.w) && mask.Load(int3(p,0))<.5) {
        const float2 limit=(1.-2./size)*from.w;
        const float2 reflected=2.*clamp(from.xy,-limit,limit)-from.xy;
        const float2 from_px=(from.xy/from.w*float2(.5,-.5)+.5)*size;
        const float2 centre=clamp((reflected/from.w*float2(.5,-.5)+.5)*size,.5,size-.5);
        const float2 delta=centre-from_px;
        const float2 span=delta*min(.2*strength,32./max(length(delta),1.));
        float3 sum=0.;
        float weight=0.;
        [unroll] for (int i=0;i<8;++i) {
            const float2 q=centre+span*((i+.5)*.25-1.);
            const int3 k=int3(clamp(q,0.,size-1.),0);
            const float w=all(q>=0.) && all(q<size) && (!valid || cp_mask.Load(k)<.5) && mask.Load(k)<.5 ? 1. : 0.;
            sum+=prior_or_scene.Load(k).rgb*w;
            weight+=w;
        }
        [branch] if (weight==0.) {
            const float2 q=centre+2.*delta/max(length(delta),1.);
            const int3 k=int3(clamp(q,0.,size-1.),0);
            if ((!valid || cp_mask.Load(k)<.5) && mask.Load(k)<.5) {
                sum=prior_or_scene.Load(k).rgb;
                weight=1.;
            } else if (valid) {
                sum=cp_scene_at(centre-.5);
                weight=1.;
            }
        }
        if (weight>0.) result=sum/weight;
    }
    return result;
}
[RootSignature(RS)]
float4 ps_cp(V i) : SV_Target {
    const int3 p=int3(i.pos.xy,0);
    const bool valid=mask_count[mask_slot]<=max_hud_pixels;
    float pin=0;
    [branch] if (valid && cp_mask.Load(p)>.5) {
        // The extra dilation covers the reconstruction footprint. Only
        // actual UI contrast should lock a pixel to screen coordinates.
        pin=smoothstep(.35,1.0,ui.Load(p).a);
        if (pin>=.999) return float4(prior_or_scene.Load(p).rgb,1);
    }
    if (filter_rotation<.5) {
        float3 fallback=cp_edge_smear(p.xy,warped.Load(p).rgb,valid);
        return float4(pin>0 ? lerp(fallback,prior_or_scene.Load(p).rgb,pin) : fallback,1);
    }
    float2 clip_xy=i.pos.xy/size*float2(2,-2)+float2(-1,1);
    float4 src=mul(float4(clip_xy,.99999,1),to_drawn);
    float2 xy=(src.xy/max(src.w,1e-6)*float2(.5,-.5)+.5)*size-.5;
    float3 result;
    [branch] if (src.w>1.e-6 && all(xy>=0) && all(xy<size-1)) {
        int3 a0=int3(floor(xy),0), a1=a0+int3(1,0,0);
        int3 b0=a0+int3(0,1,0), b1=b0+int3(1,0,0);
        float2 f=frac(xy);
        // Interior weapon/hand pixels stay stationary; return crisp prior_or_scene to avoid HUD bleed from warped.
        if (mask.Load(p)>.5) return float4(prior_or_scene.Load(p).rgb,1);
        if (mask.Load(p)>.001 || any(mask.GatherRed(linear_clamp,(float2(a0.xy)+1)/size)>.001))
            return float4(lerp(warped.Load(p).rgb,prior_or_scene.Load(p).rgb,pin),1);
        float4 m=valid ? cp_mask.GatherRed(linear_clamp,(float2(a0.xy)+1)/size) : 0;
        [branch] if (any(m>0)) {
            float3 sceneRGB=cp_scene_at(xy);
            [branch] if (all(m>.5)) result=sceneRGB;
            else {
                float3 tl=lerp(prior_or_scene.Load(a0).rgb,sceneRGB,m.w);
                float3 tr=lerp(prior_or_scene.Load(a1).rgb,sceneRGB,m.z);
                float3 bl=lerp(prior_or_scene.Load(b0).rgb,sceneRGB,m.x);
                float3 br=lerp(prior_or_scene.Load(b1).rgb,sceneRGB,m.y);
                result=lerp(lerp(tl,tr,f.x),lerp(bl,br,f.x),f.y);
            }
        } else {
            // Reuse the smooth branch's anti-ringed Catmull-Rom kernel.
            CP_FILTER_BODY
            result=sampled;
        }
    } else result=cp_edge_smear(p.xy,warped.Load(p).rgb,valid);
    if (pin>0) result=lerp(result,prior_or_scene.Load(p).rgb,pin);
    return float4(result,1);
}
