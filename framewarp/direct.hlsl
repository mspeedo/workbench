// Reverse Z is monotone. Reduce in native units and use this token's
// projection constants later. Complement positive float bits so zero is empty.
cbuffer Params : register(b0) { uint2 size; };
Texture2D<float> depth : register(t0);
RWByteAddressBuffer outputData : register(u0);
groupshared uint tile[18][18];
groupshared uint peak, countInside;
[RootSignature(RS)]
[numthreads(16,16,1)]
void main(uint3 group:SV_GroupID,uint3 tid:SV_GroupThreadID,uint gi:SV_GroupIndex){
    if(!gi){peak=0;countInside=0;}
    for(uint i=gi;i<324;i+=256){
        int2 t=int2(i%18,i/18);
        int2 p=int2(group.xy*16)+t-1;
        float z=depth.Load(int3(p,0));
        tile[t.y][t.x]=(all(p>=0)&&all(p<int2(size))&&z>.9&&z<=1)?~asuint(z):0;
    }
    GroupMemoryBarrierWithGroupSync();
    uint zBits=tile[tid.y+1][tid.x+1];
    if(zBits){
        bool inside=true;
        [unroll] for(uint y=0;y<3;y++)
            [unroll] for(uint x=0;x<3;x++)inside=inside && tile[tid.y+y][tid.x+x]!=0;
        if(inside){InterlockedMax(peak,zBits);InterlockedAdd(countInside,1);}
    }
    GroupMemoryBarrierWithGroupSync();
    if(!gi && countInside){
        uint old;
        outputData.InterlockedMax(0,peak,old);
        outputData.InterlockedAdd(4,countInside,old);
    }
}
