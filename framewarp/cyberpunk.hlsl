// Probe only on startup, invalidation and periodic revalidation.
// A second dispatch converts only the private snapshot, never the game's texture.
cbuffer Params : register(b0) { uint2 dims; uint probe; uint reservedWord; };
Texture2D<float4> scene : register(t0);
Texture2D<float4> finished : register(t1);
RWTexture2D<float4> converted : register(u0);
RWByteAddressBuffer decision : register(u1);
groupshared float scores[8*256];

float3 encodePQ(float3 nits) {
    float3 x = pow(saturate(nits / 10000.0), 2610.0/16384.0);
    return pow((3424.0/4096.0 + (2413.0/128.0)*x) /
               (1.0 + (2392.0/128.0)*x), 2523.0/32.0);
}
float3 encodeSRGB(float3 lin) {
    float3 c = saturate(lin);
    return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1.0/2.4) - 0.055;
}
float3 encodeScene(float3 v, uint variant) {
    float3 result = saturate(v);
    if (variant == 7) {
        result = encodeSRGB(v);
    } else if (variant != 0) {
        const float3 wide = mul(float3x3(0.627404,0.329283,0.043313,
                             0.069097,0.919540,0.011363,
                             0.016391,0.088013,0.895596),v);
        float scale = (variant==1 || variant==4) ? 80.0 :
                      (variant==2 || variant==5) ? 100.0 : 1.0;
        const float3 linearRGB = variant <= 3 ? wide : v;
        result = encodePQ(linearRGB*scale);
    }
    return result;
}
[RootSignature(RS)]
[numthreads(16,16,1)]
void main(uint3 id : SV_DispatchThreadID, uint gi : SV_GroupIndex) {
    [branch] if (probe == 1) {
        uint2 xy = ((2*id.xy+1)*dims)/32;
        float3 v = scene.Load(int3(xy,0)).rgb;
        float3 refRGB = finished.Load(int3(xy,0)).rgb;
        [unroll] for (uint j=0;j<8;++j) {
            float3 e=abs(encodeScene(v,j)-refRGB);
            scores[256*j+gi]=min(0.08,max(e.r,max(e.g,e.b)));
        }
        GroupMemoryBarrierWithGroupSync();
        [unroll] for (uint stride=128;stride>0;stride>>=1) {
            if (gi<stride) {
                [unroll] for (uint k=0;k<8;++k)
                    scores[256*k+gi]+=scores[256*k+gi+stride];
            }
            GroupMemoryBarrierWithGroupSync();
        }
        if (gi==0) {
            float best=0.024*256.0;
            uint selected=255;
            [unroll] for (uint n=0;n<8;++n)
                if (scores[256*n]<best) { best=scores[256*n]; selected=n; }
            // Preserve the per-picture winner, but avoid caching near ties.
            uint flags=0;
            [unroll] for (uint j2=0;j2<8;++j2)
                if (j2!=selected && scores[256*j2]<best+0.001*256.0) flags=256;
            decision.Store(0,selected|flags);
        }
        return;
    }
    if (any(id.xy>=dims)) return;
    uint mode=probe-2;
    [branch] if (probe==0) mode=decision.Load(0)&255u;
    // Rejected pairs yield zero difference, so no UI is pinned.
    float3 rgb=mode==255 ? finished.Load(int3(id.xy,0)).rgb :
        encodeScene(scene.Load(int3(id.xy,0)).rgb,mode);
    converted[id.xy]=float4(rgb,1);
}
