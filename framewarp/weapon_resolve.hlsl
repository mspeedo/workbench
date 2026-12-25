// Runs once at the first mask of a real frame, on the same queue as the mask.
// Keep metres, without padding or slider clamp, across missing measurements.
cbuffer Params : register(b0) { float linA; float linB; uint resetHistory; uint hasResult; };
ByteAddressBuffer measured : register(t2);
RWByteAddressBuffer history : register(u1);
[RootSignature(RS)]
[numthreads(1,1,1)]
void main(){
    float z=0;
    [branch] if(hasResult){
        uint2 value=measured.Load2(0);
        float nativeZ=asfloat(~value.x);
        if(value.y>=256 && nativeZ>.9 && nativeZ<=1){
            float denom=(nativeZ-.9)*10.-linA;
            float distanceM=abs(linB/denom);
            if(abs(denom)>1e-8 && distanceM>0 && distanceM<=3)z=distanceM;
        }
    }
    if(z>0 || resetHistory)history.Store(0,asuint(z));
}
