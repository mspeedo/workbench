cbuffer Params : register(b0) {
    uint2 size; float near_o; float far_o;
    uint2 source_size; uint layers; uint bins;
    float4 box; float cutoff; uint rangeBase; uint2 rawSize;
};
Texture2D<float> depth : register(t0);
Texture2D<float> gun0 : register(t1);
Texture2D<float> gun1 : register(t2);
Texture2D<float> gun2 : register(t3);
RWByteAddressBuffer hist : register(u0);
uint partAt(int2 p){
    // Unused layers are null SRVs. Texture.Load also returns zero outside the texture.
    int3 q=int3(p,0);
    float m=max(gun0.Load(q),max(gun1.Load(q),gun2.Load(q)));
    return m>0.75 ? 1u : (m>0.25 ? 2u : 0u);
}
[RootSignature(RS)]
[numthreads(16,16,1)]
void main(uint3 id:SV_DispatchThreadID){
    if(any(id.xy>=size))return;
    int2 p=int2((float2(id.xy)+0.5)*float2(source_size)/float2(size));
    uint part=partAt(p);
    if(rangeBase!=0){
        int2 rawPos=min(int2((float2(id.xy)+0.5)*float2(rawSize)/float2(size)),int2(rawSize)-1);
        float raw=depth.Load(int3(rawPos,0));
        uint bin=1901;
        if(raw>=0 && raw<=1){
            if(raw==1)bin=1900;
            else if(raw>=0.9)bin=900+min(999u,(uint)floor((raw-0.9)*10000.0));
            else bin=min(899u,(uint)floor(raw*1000.0));
        }
        uint dummy;
        hist.InterlockedAdd((rangeBase+part*1902+bin)*4,1,dummy);
        return;
    }
    if(!part)return;
    uint offset=(part-1)*2*bins;
    float d=depth.Load(int3(id.xy,0));
    float q=1.0-d*(far_o-near_o)/far_o;
    float z=q>1e-6 ? near_o/q : far_o;
    uint bucket=bins-1;
    if(d>=0 && d<1 && z>0 && z<=3.0)bucket=min(bins-2,(uint)floor(z*100.0));
    uint unused;
    hist.InterlockedAdd((offset+bucket)*4,1,unused);
    // Discard one source texel around the silhouette in the second histogram.
    bool inside=true;
    [unroll] for(int y=-1;y<=1;++y)
        [unroll] for(int x=-1;x<=1;++x)
            inside=inside && (partAt(p+int2(x,y))==part);
    if(!inside)return;
    if(bucket<bins-1)hist.InterlockedMax((4*bins+2)*4,asuint(z),unused);
    hist.InterlockedAdd((offset+bins+bucket)*4,1,unused);
    if(part==2 && cutoff>0 && bucket<bins-1){
        float2 uv=(float2(id.xy)+0.5)/float2(size);
        if(any(uv<box.xy) || any(uv>box.zw))hist.InterlockedAdd(4*bins*4,1,unused);
        else if(z>=cutoff)hist.InterlockedAdd((4*bins+1)*4,1,unused);
    }
}
