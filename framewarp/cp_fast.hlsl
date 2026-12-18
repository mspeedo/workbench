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
[RootSignature(RS)]
float4 ps_cp(V i) : SV_Target {
    const int3 p=int3(i.pos.xy,0);
    if (filter_rotation<.5) return float4(prior_or_scene.Load(p).rgb,1);
    const bool valid=mask_count[mask_slot]<=max_hud_pixels;
    float pin=0, transmission=0;
    [branch] if (valid && cp_mask.Load(p)>.5) {
        // The extra dilation covers the reconstruction footprint. Only
        // actual UI contrast should lock a pixel to screen coordinates.
        float tag=ui.Load(p).a;
        transmission=saturate(tag-1);
        pin=smoothstep(.35,1.0,tag);
        [branch] if (transmission>.001 && mask.Load(p)<.001) {
            float2 ndc=i.pos.xy/size*float2(2,-2)+float2(-1,1);
            float4 from=mul(float4(ndc,.99999,1),to_drawn);
            float2 at=(from.xy/max(from.w,1e-6)*float2(.5,-.5)+.5)*size-.5;
            if (from.w>1.e-6 && all(at>=0) && all(at<size-1)) {
                float3 original=prior_or_scene.Load(p).rgb;
                float3 delta=cp_scene_at(at)-cp_scene_at(float2(p.xy));
                return float4(saturate(original+transmission*delta),1);
            }
        }
        if (pin>=.999) return float4(prior_or_scene.Load(p).rgb,1);
    }
    float2 clip_xy=i.pos.xy/size*float2(2,-2)+float2(-1,1);
    float4 src=mul(float4(clip_xy,.99999,1),to_drawn);
    float2 xy=(src.xy/max(src.w,1e-6)*float2(.5,-.5)+.5)*size-.5;
    float3 result;
    [branch] if (src.w>1.e-6 && all(xy>=0) && all(xy<size-1)) {
        int3 a0=int3(floor(xy),0), a1=a0+int3(1,0,0);
        int3 b0=a0+int3(0,1,0), b1=b0+int3(1,0,0);
        float2 f=frac(xy);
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
    } else result=edge_smear(p.xy,warped.Load(p).rgb);
    if (pin>0) result=lerp(result,prior_or_scene.Load(p).rgb,pin);
    return float4(result,1);
}
