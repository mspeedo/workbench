// One group fits both planes for synchronized fallback. The packet header holds two sets of 32 RGB knots
// plus confidence. The remaining bytes belong to the sparse tile packer.
Texture2D<float4> preLine : register(t0);
Texture2D<float4> preGlass : register(t1);
Texture2D<float4> postScene : register(t2);
RWByteAddressBuffer packet : register(u0);
cbuffer Params : register(b0){
    uint2 dims; uint2 glassSize; uint enabledPlanes; uint history;
};
groupshared int sums[192];
groupshared uint counts[192];
groupshared float knots[192];
groupshared float4 moments[512];
groupshared float4 crossTerms[512];
groupshared float4 fitted[64];
float3 pqDecode(float3 v){
    float3 x=pow(saturate(v),32.0/2523.0);
    return 10000.0*pow(max(x-3424.0/4096.0,0)/(2413.0/128.0-2392.0/128.0*x),16384.0/2610.0);
}
[RootSignature(RS)]
[numthreads(16,16,2)]
void main(uint3 tid:SV_GroupThreadID,uint threadId:SV_GroupIndex){
    uint plane=tid.z, lane=threadId%256u, offset=plane*96u;
    if(lane<96){sums[offset+lane]=0;counts[offset+lane]=0;}
    GroupMemoryBarrierWithGroupSync();
    uint2 xy=tid.xy*8+4;
    uint2 srcSize=plane==0?dims:glassSize;
    float3 raw=0;float4 post=0;
    [branch] if(enabledPlanes & (1u<<plane)){
        raw=plane==0?preLine.Load(int3(xy,0)).rgb:preGlass.Load(int3(xy,0)).rgb;
        float2 uv=(float2((srcSize-128u)/2u+xy)+.5)/float2(srcSize);
        post=postScene.Load(int3(uint2(uv*dims),0));
    }
    const float3x3 wide=float3x3(.627404,.329283,.043313,.069097,.919540,.011363,.016391,.088013,.895596);
    float3 x=mul(wide,raw),y=pqDecode(post.rgb);
    const float3 weights=float3(.2627,.678,.0593);
    float a=dot(x,weights),b=dot(y,weights);
    bool valid=post.a<=.01 && a>.000244 && a<256 && b>.05 && b<9000 &&
        b>8*a && b<5000*a && all(x>=0) && all(y>=0);
    float u=log2(max(a,.0001)),v=log2(max(b,.001));
    moments[threadId]=valid?float4(u,v,u*u,v*v):0;
    // Compare linear RGB at the same scene positions, accounting for DLSS scale.
    // Require agreement in the current picture before sharing any live curve.
    float2 agreement=0;
    [branch] if(plane==0 && enabledPlanes==3 && valid){
        float2 uv=(float2((dims-128u)/2u+xy)+.5)/float2(dims);
        int2 g=int2(floor(uv*glassSize))-int2((glassSize-128u)/2u);
        if(all(g>=0) && all(g<128)){
            float3 other=mul(wide,preGlass.Load(int3(g,0)).rgb);
            float err=dot(abs(x-other),weights);
            agreement=float2(err<=.15*a?1:0,1);
        }
    }
    crossTerms[threadId]=float4(valid?float2(u*v,1):float2(0,0),agreement);
    if(valid){
        [unroll] for(uint j=0;j<3;j++){
            if(x[j]>.000244 && y[j]>.02 && x[j]>.12*a && y[j]>.08*b){
                uint k=offset+j*32+(uint)clamp(round((log2(x[j])+12)*1.55),0,31);
                InterlockedAdd(sums[k],(int)round(clamp(log2(y[j]/x[j]),1,13)*4096));
                InterlockedAdd(counts[k],1u);
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    [unroll] for(uint stepSize=128;stepSize>0;stepSize>>=1){
        if(lane<stepSize){
            moments[threadId]+=moments[threadId+stepSize];
            crossTerms[threadId]+=crossTerms[threadId+stepSize];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    float n=crossTerms[plane*256u].y;
    float4 m=moments[plane*256u]/max(n,1);
    float2 variance=m.zw-m.xy*m.xy;
    float cov=crossTerms[plane*256u].x/max(n,1)-m.x*m.y;
    bool good=n>=48 && all(variance>.012) && cov>.72*sqrt(max(0,variance.x*variance.y));
    if(lane<96){
        int k=int(offset+lane),base=k & ~31;
        int lo=-1,hi=-1;
        [loop] for(int i=base;i<base+32;i++){
            if(counts[i]>=4){
                if(i<=k)lo=i;
                if(i>=k){hi=i;break;}
            }
        }
        if(lo<0)lo=hi;
        if(hi<0)hi=lo;
        float gain=-100;
        if(good && lo>=0){
            float left=float(sums[lo])/(4096*counts[lo]);
            float right=float(sums[hi])/(4096*counts[hi]);
            gain=lerp(left,right,float(k-lo)/max(1,hi-lo));
        }
        knots[k]=gain;
    }
    GroupMemoryBarrierWithGroupSync();
    if(lane<32){
        float3 result=0;
        bool usable=good && min(knots[offset],min(knots[offset+32],knots[offset+64]))>0;
        if(usable){
            float3 peak=-100;
            [loop] for(uint h=0;h<=lane;h++){
                uint i=offset+h;
                float3 logGain=float3(knots[i],knots[i+32],knots[i+64]);
                peak=max(peak,logGain+float(h)/1.55-12+.02*float(lane-h));
            }
            result=exp2(peak);
        }
        fitted[plane*32+lane]=float4(result,usable?1:0);
    }
    GroupMemoryBarrierWithGroupSync();
    if(lane<32){
        uint addr=16+plane*512+lane*16;
        float4 old=0;
        [branch] if(history!=0)old=asfloat(packet.Load4(addr));
        float4 own=fitted[plane*32+lane];
        float4 peer=fitted[(1u-plane)*32+lane];
        float2 votes=crossTerms[0].zw;
        bool compatible=votes.y>=48 && votes.x>=.75*votes.y;
        // Only a valid measurement on this plane renews its history.
        float age=own.w>0?1:max(0,old.w-.125);
        float3 target=80.0*exp2(float(lane)/1.55-12);
        float speed=.125;
        if(own.w>0){target=own.rgb;speed=.25;}
        else if(age>0){target=old.rgb;speed=0;}
        else if(compatible && peer.w>0){target=peer.rgb;speed=.25;}
        if(history!=0)target=lerp(old.rgb,target,speed);
        packet.Store4(addr,asuint(float4(target,age)));
    }
}
