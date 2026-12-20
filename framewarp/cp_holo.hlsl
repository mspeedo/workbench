Texture2D<float4> sight_outline : register(t5);
Texture2D<float4> sight_glass : register(t6);
ByteAddressBuffer sight_tiles : register(t7);
float3 sight_pq(float3 nits) {
    float3 l=pow(saturate(nits/10000.0),2610.0/16384.0);
    return pow((3424.0/4096.0+(2413.0/128.0)*l)/(1.0+(2392.0/128.0)*l),2523.0/32.0);
}
// Knots are uniformly spaced in log input. Use the same linear segments
// in both directions, including the origin and the high-end extrapolation.
float knot(uint base,uint i){return asfloat(sight_tiles.Load(base+16*i));}
float abscissa(uint i){return exp2(float(i)/1.55-12);}
float inverseSight(uint base,float y){
    uint lo=0;
    [unroll] for(uint bit=16;bit>0;bit>>=1){
        uint i=lo|bit;
        if(knot(base,i)<=y)lo=i;
    }
    lo=min(lo,30u);
    float a=knot(base,lo),b=knot(base,lo+1);
    float x=abscissa(lo);
    if(y<a)return x*y/max(a,1e-8);
    return lerp(x,abscissa(lo+1),(y-a)/max(b-a,1e-8));
}
float forwardSight(uint base,float x){
    uint lo=(uint)clamp(floor((log2(max(x,1e-9))+12)*1.55),0,30);
    float a=abscissa(lo),b=abscissa(lo+1);
    float y=knot(base,lo);
    if(x<a)return y*max(x,0)/a;
    return lerp(y,knot(base,lo+1),(x-a)/(b-a));
}
void sight_over(inout float3 picture, int3 p, float2 uv) {
    uint addr=0xffffffffu;
    [branch] if(mask_flags & 128u){
        uint stride=(uint(size.x)+15u)>>4;
        addr=sight_tiles.Load(1040u+4u*((uint(p.y)>>4)*stride+(uint(p.x)>>4)));
    }
    [branch] if(addr!=0){
        float3 emitted=0;
        float through=1;
        [branch] if(addr!=0xffffffffu){
            uint2 v=sight_tiles.Load2(addr+8u*((uint(p.y)&15u)*16u+(uint(p.x)&15u)));
            float4 layer=f16tof32(uint4(v.x&65535u,v.x>>16,v.y&65535u,v.y>>16));
            emitted=layer.rgb;through=1-layer.a;
        }else{
            // Allocation failure or overflow: preserve every pixel of the live layers.
            float4 glass=0, outline=0;
            if(mask_flags & 32u)glass=sight_glass.SampleLevel(linear_clamp,uv,0);
            if(mask_flags & 16u)outline=sight_outline.Load(p);
            float a=1-saturate(outline.a);
            const float3x3 wide=float3x3(0.627404,0.329283,0.043313,
                0.069097,0.919540,0.011363,0.016391,0.088013,0.895596);
            float3 lineScale=float3(372.10,414.39,262.97);
            float3 glassScale=float3(224.81,210.49,143.19);
            [branch] if(mask_flags & 128u){
                lineScale=1;glassScale=1;
                if((mask_flags&48u)==48u)
                    glassScale=clamp(asfloat(sight_tiles.Load3(528+15*16))/max(asfloat(sight_tiles.Load3(16+15*16)),.0001),.05,20);
            }
            emitted=mul(wide,outline.rgb)*lineScale+mul(wide,glass.rgb)*(glassScale*a);
            through=a*(1-saturate(glass.a));
        }
        [branch] if(any(emitted) || through!=1.0){
            float4 hud=0;
            if(mask_flags & 64u)hud=ui.Load(p);
            float open=1-saturate(hud.a);
            [branch] if(open>=0.001){
                float3 world=pq_to_nits(saturate((picture-hud.rgb)/open));
                float3 color=world*through+emitted;
                [branch] if(mask_flags&128u){
                    uint table=(mask_flags&16u)?16u:528u;
                    [unroll] for(uint j=0;j<3;j++){
                        uint base=table+4*j;
                        color[j]=forwardSight(base,inverseSight(base,world[j])*through+emitted[j]);
                    }
                }
                picture=hud.rgb+open*sight_pq(color);
            }
        }
    }
}
