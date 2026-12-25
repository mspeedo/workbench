// The first dispatch has no dependency on replayed gun/hand labels.
// The optional second dispatch checks the proposed raw remap on reference interiors.
cbuffer Params : register(b0) {
    uint2 sourceSize; uint2 outputSize;
    float near_o; float far_o; uint baseWord; uint verify;
    float linA; float linB;
};
Texture2D<float> nativeZ : register(t0);
Texture2D<float> warpZ : register(t1);
Texture2D<float> streamZ : register(t2);
Texture2D<float> labels : register(t3);
RWByteAddressBuffer result : register(u0);
groupshared uint tile[18][18];
groupshared uint peak,validCount,badCount,largestError;
[RootSignature(RS)]
[numthreads(16,16,1)]
void main(uint3 group:SV_GroupID,uint3 tid:SV_GroupThreadID,uint gi:SV_GroupIndex,uint3 id:SV_DispatchThreadID)
{
    if(gi==0){peak=0;validCount=0;badCount=0;largestError=0;}
    for(uint i=gi;i<324;i+=256){
        int2 t=int2(i%18,i/18);
        int2 p=int2(group.xy*16)+t-1;
        float z=nativeZ.Load(int3(p,0));
        uint part=1;
        [branch] if(verify==1){
            float label=labels.Load(int3(p,0));
            part=label>.75?1u:(label>.25?2u:0u);
        }
        tile[t.y][t.x]=(all(p>=0) && all(p<int2(sourceSize)) && z>=.9 && z<=1)?part:0;
    }
    GroupMemoryBarrierWithGroupSync();
    uint center=tile[tid.y+1][tid.x+1];
    [branch] if(center!=0){
        bool inside=true;
        [unroll] for(uint y=0;y<3;y++)
            [unroll] for(uint x=0;x<3;x++)inside=inside && tile[tid.y+y][tid.x+x]==center;
        if(inside){
            uint2 q=min(uint2((float2(id.xy)+.5)*float2(outputSize)/float2(sourceSize)),outputSize-1);
            float d=0; [branch] if(verify!=2) d=warpZ.Load(int3(q,0));
            float k=1.0-d*(far_o-near_o)/far_o;
            float w=k>1e-6?near_o/k:far_o;
            bool ok=d>=0 && d<1 && w>0 && w<=3;
            [branch] if(verify==2){
                float raw=(nativeZ.Load(int3(id.xy,0))-.9)*10.;
                w=abs(linB/(raw-linA));
                ok=w>0 && w<=3;
                if(ok)InterlockedAdd(validCount,1);
                else InterlockedAdd(badCount,1);
            }else if(verify==1){
                float raw=(nativeZ.Load(int3(id.xy,0))-.9)*10.;
                float tagged=streamZ.Load(int3(id.xy,0));
                float error=abs(raw-tagged);
                bool finitePair=tagged>=0 && tagged<=1;
                InterlockedMax(largestError,finitePair?(uint)round(error*1000000.):1000000u);
                if(!finitePair || error>0.00001)InterlockedAdd(badCount,1);
                w=abs(linB/(raw-linA));
                ok=w>0 && w<=3;
                float tagDistance=abs(linB/(tagged-linA));
                bool metricOK=tagDistance>0 && tagDistance<=3;
                // Compare metric distances on the same pixel. Store signed
                // micrometre sums in two 32-bit words per sign, plus magnitude bins.
                uint unused;
                uint at=baseWord+12;
                if(ok && metricOK && finitePair){
                    float delta=w-tagDistance;
                    float magnitude=abs(delta);
                    uint signIndex=delta<0?1u:0u;
                    uint bin=min(3900u,(uint)round(magnitude<=.1 ? magnitude*10000. : 1000.+(magnitude-.1)*1000.));
                    result.InterlockedAdd((baseWord+22+signIndex*3901+bin)*4,1,unused);
                    result.InterlockedMax((at+2-signIndex)*4,asuint(magnitude),unused);
                    uint lo=(baseWord+15+signIndex*2)*4;
                    uint amount=(uint)round(magnitude*1000000.);
                    uint prior;
                    result.InterlockedAdd(lo,amount,prior);
                    if(prior+amount<prior)result.InterlockedAdd(lo+4,1,unused);
                }else result.InterlockedAdd(at*4,1,unused);
                InterlockedAdd(validCount,1);
            }else if(ok)InterlockedAdd(validCount,1);
            else InterlockedAdd(badCount,1);
            if(ok)InterlockedMax(peak,verify==2?asuint(w):1u+(uint)floor(w*100.0));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if(gi==0 && (validCount || badCount)){
        uint offset=(baseWord+4*verify)*4;
        uint old;
        result.InterlockedMax(offset,verify==2?peak:min(peak,300u),old);
        result.InterlockedAdd(offset+4,validCount,old);
        result.InterlockedAdd(offset+8,badCount,old);
        if(verify==1)result.InterlockedMax(offset+12,largestError,old);
    }
}
