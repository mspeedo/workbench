// Only protected destinations and off-screen samples reach this path.
// Work in the separated scene so reflected taps cannot drag the HUD.
float3 rotation_fill(int3 p, float2 xy, float w)
{
    const bool no_mask = (mask_flags & 2u) != 0u;
    [branch] if (w <= 1e-6 || (!no_mask && mask.Load(p) >= 0.001))
        return prior_or_scene.Load(p).rgb;
    float2 edge = clamp(xy,0.0,size-1.0);
    float2 delta = edge-xy;
    float2 centre = edge + (strength > 0.01 ? delta : 0.0);
    float2 span = delta * min(0.4*strength,32.0/max(length(delta),1.0));
    float3 sum = 0;
    float weight = 0;
    [unroll] for (int j=-2;j<=2;++j) {
        int3 q = int3(clamp(centre+span*(0.5*j)+0.5,0.0,size-1.0),0);
        float tap = (no_mask || mask.Load(q)<0.001) ? 3.0-abs(j) : 0.0;
        sum += prior_or_scene.Load(q).rgb*tap;
        weight += tap;
    }
    if (weight>0) return sum/weight;
    int3 e = int3(edge+0.5,0);
    return (no_mask || mask.Load(e)<0.001) ? prior_or_scene.Load(e).rgb : prior_or_scene.Load(p).rgb;
}
