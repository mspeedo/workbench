// One entry per output tile: zero=empty, ~0=use the source layers, else
// byte offset into the packed RGBA16F payload (BT.2020 nits + opacity).
Texture2D<float4> outlineTex : register(t0);
Texture2D<float4> glassTex : register(t1);
RWByteAddressBuffer packet : register(u0);
cbuffer Prep : register(b0) {
    uint2 dims; uint flags; uint capacity;
    uint2 glassSize,outlineSize;
};
groupshared uint occupied;
groupshared uint address;
float4 scaledAt(Texture2D<float4> tex,uint2 pixel,uint2 src){
    float2 uv=(float2(pixel)+0.5)*float2(src)/float2(dims)-0.5;
    int2 p=int2(floor(uv)),hi=int2(src)-1;
    int2 lo=clamp(p,int2(0,0),hi);
    hi=clamp(p+1,int2(0,0),hi);
    float2 f=frac(uv);
    return lerp(lerp(tex.Load(int3(lo,0)),tex.Load(int3(hi.x,lo.y,0)),f.x),
                lerp(tex.Load(int3(lo.x,hi.y,0)),tex.Load(int3(hi,0)),f.x),f.y);
}
[RootSignature(RS)]
[numthreads(16,16,1)]
void main(uint3 id:SV_DispatchThreadID, uint3 tile:SV_GroupID, uint lane:SV_GroupIndex){
    if(lane==0){occupied=0;address=0;}
    GroupMemoryBarrierWithGroupSync();
    float4 a=0,b=0;
    if(all(id.xy<dims)){
        [branch] if(flags & 16u){
            [branch] if(all(outlineSize==dims))a=outlineTex.Load(int3(id.xy,0));
            else a=scaledAt(outlineTex,id.xy,outlineSize);
        }
        [branch] if(flags & 32u){
            [branch] if(all(glassSize==dims))b=glassTex.Load(int3(id.xy,0));
            else b=scaledAt(glassTex,id.xy,glassSize);
            if((flags & 4u)!=0u)b.a=1.0-saturate(b.a);
        }
    }
    if((any(a)||any(b)) && !occupied)InterlockedOr(occupied,1u);
    GroupMemoryBarrierWithGroupSync();
    if(lane==0){
        uint2 grid=(dims+15u)/16u;
        uint record=0;
        if(occupied){
            uint index;
            packet.InterlockedAdd(0,1u,index);
            record=0xffffffffu;
            if(index<capacity){
                address=4u+4u*(grid.x*grid.y)+index*2048u;
                record=address;
            }
        }
        packet.Store(4u+4u*(tile.y*grid.x+tile.x),record);
    }
    GroupMemoryBarrierWithGroupSync();
    if(address!=0){
        const float3x3 wide=float3x3(0.627404,0.329283,0.043313,
            0.069097,0.919540,0.011363,0.016391,0.088013,0.895596);
        const bool lineAdd=((flags>>19)&1u)!=0u;
        const bool glassAdd=(flags>>31)!=0u;
        const float aCov=lineAdd?0.0:saturate(a.a);
        const float bCov=glassAdd?0.0:saturate(b.a);
        const float open=1.0-aCov;
        const float lineScale=pow(float((flags>>8)&2047u)/200.0,2.0/3.0);
        const float glassScale=pow(float((flags>>20)&2047u)/200.0,2.0/3.0);
        const float3 light=max(mul(wide,max(a.rgb,0.0)*lineScale+max(b.rgb,0.0)*(glassScale*open)),0.0);
        const float4 v=float4(clamp(light,0.0,65504.0),1.0-open*(1.0-bCov));
        packet.Store2(address+lane*8u,f32tof16(v.xz)|(f32tof16(v.yw)<<16));
    }
}
