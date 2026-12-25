cbuffer Params : register(b0) {
    uint2 size; float near_o; float far_o;
    uint2 source_size; uint layers; uint bins;
};
Texture2D<float> depth : register(t0);
Texture2D<float> gun0 : register(t1);
Texture2D<float> gun1 : register(t2);
Texture2D<float> gun2 : register(t3);
RWByteAddressBuffer hist : register(u0);
bool gun(int2 p){
    // Unused layers are null SRVs. Texture.Load also returns zero outside the texture.
    int3 q=int3(p,0);
    return max(gun0.Load(q),max(gun1.Load(q),gun2.Load(q)))>0.75;
}
[RootSignature(RS)]
[numthreads(16,16,1)]
void main(uint3 id:SV_DispatchThreadID){
    if(any(id.xy>=size))return;
    int2 p=int2((float2(id.xy)+0.5)*float2(source_size)/float2(size));
    if(!gun(p))return;
    float d=depth.Load(int3(id.xy,0));
    float q=1.0-d*(far_o-near_o)/far_o;
    float z=q>1e-6 ? near_o/q : far_o;
    uint bucket=bins-1;
    if(d>=0 && d<1 && z>0 && z<=3.0)bucket=min(bins-2,(uint)floor(z*100.0));
    uint unused;
    hist.InterlockedAdd(bucket*4,1,unused);
    // Discard one source texel around the silhouette in the second histogram.
    bool inside=true;
    [unroll] for(int y=-1;y<=1;++y)
        [unroll] for(int x=-1;x<=1;++x)
            inside=inside && gun(p+int2(x,y));
    if(inside)hist.InterlockedAdd((bins+bucket)*4,1,unused);
}
