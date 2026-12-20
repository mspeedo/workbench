// One entry per output tile: zero=empty, ~0=use the source layers, else
// byte offset into the packed RGBA16F payload (linear BT.2020 + opacity).
Texture2D<float4> outlineTex : register(t0);
Texture2D<float4> glassTex : register(t1);
RWByteAddressBuffer packet : register(u0);
cbuffer Prep : register(b0) {
    uint2 dims; uint flags; uint capacity;
    uint2 glassSize;
};
groupshared uint occupied;
groupshared uint address;
float4 glassAt(int2 p){
    return glassTex.Load(int3(clamp(p,int2(0,0),int2(glassSize)-1),0));
}
[RootSignature(RS)]
[numthreads(16,16,1)]
void main(uint3 id:SV_DispatchThreadID, uint3 tile:SV_GroupID, uint lane:SV_GroupIndex){
    if(lane==0){occupied=0;address=0;}
    GroupMemoryBarrierWithGroupSync();
    float4 a=0,b=0;
    if(all(id.xy<dims)){
        [branch] if(flags & 16u)a=outlineTex.Load(int3(id.xy,0));
        [branch] if(flags & 32u){
            float2 uv=(float2(id.xy)+0.5)*float2(glassSize)/float2(dims)-0.5;
            int2 p=int2(floor(uv));
            float2 f=frac(uv);
            b=lerp(lerp(glassAt(p),glassAt(p+int2(1,0)),f.x),
                   lerp(glassAt(p+int2(0,1)),glassAt(p+1),f.x),f.y);
        }
    }
    if(any(a)||any(b))InterlockedOr(occupied,1u);
    GroupMemoryBarrierWithGroupSync();
    if(lane==0){
        uint2 grid=(dims+15u)/16u;
        uint record=0;
        if(occupied){
            uint index;
            packet.InterlockedAdd(0,1u,index);
            record=0xffffffffu;
            if(index<capacity){
                address=1040u+4u*(grid.x*grid.y)+index*2048u;
                record=address;
            }
        }
        packet.Store(1040u+4u*(tile.y*grid.x+tile.x),record);
    }
    GroupMemoryBarrierWithGroupSync();
    if(address!=0){
        const float3x3 wide=float3x3(0.627404,0.329283,0.043313,
            0.069097,0.919540,0.011363,0.016391,0.088013,0.895596);
        float open=1-saturate(a.a);
        float3 ratio=1;
        if((flags&48u)==48u){
            float3 lineMid=asfloat(packet.Load3(16+15*16));
            float3 glassMid=asfloat(packet.Load3(528+15*16));
            ratio=clamp(glassMid/max(lineMid,.0001),.05,20);
        }
        float3 light=mul(wide,a.rgb)+mul(wide,b.rgb)*(ratio*open);
        float4 v=float4(clamp(light,-65504.0,65504.0),1-open*(1-saturate(b.a)));
        packet.Store2(address+lane*8u,f32tof16(v.xz)|(f32tof16(v.yw)<<16));
    }
}
