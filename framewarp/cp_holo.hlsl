Texture2D<float4> sight_outline : register(t5);
Texture2D<float4> sight_glass : register(t6);
ByteAddressBuffer sight_tiles : register(t7);
float3 sight_pq(float3 nits) {
    float3 l=pow(saturate(nits/10000.0),2610.0/16384.0);
    return pow((3424.0/4096.0+(2413.0/128.0)*l)/(1.0+(2392.0/128.0)*l),2523.0/32.0);
}
void sight_over(inout float3 picture, int3 p, float2 uv) {
    uint addr=0xffffffffu;
    [branch] if(mask_flags & 128u){
        uint stride=(uint(size.x)+15u)>>4;
        addr=sight_tiles.Load(4u+4u*((uint(p.y)>>4)*stride+(uint(p.x)>>4)));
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
            [branch] if(mask_flags & 16u){
                uint ow,oh;
                sight_outline.GetDimensions(ow,oh);
                [branch] if(all(uint2(ow,oh)==uint2(size)))outline=sight_outline.Load(p);
                else outline=sight_outline.SampleLevel(linear_clamp,uv,0);
            }
            const bool lineAdd=((mask_flags>>19)&1u)!=0u;
            const bool glassAdd=(mask_flags>>31)!=0u;
            const float aCov=lineAdd?0.0:saturate(outline.a);
            const bool glassTrans=(mask_flags & 4u)!=0u;
            const float bCov=glassAdd?0.0:(glassTrans?(1.0-saturate(glass.a)):saturate(glass.a));
            const float a=1.0-aCov;
            const float3x3 wide=float3x3(0.627404,0.329283,0.043313,
                0.069097,0.919540,0.011363,0.016391,0.088013,0.895596);
            const float lineScale=pow(float((mask_flags>>8)&2047u)/200.0,2.0/3.0);
            const float glassScale=pow(float((mask_flags>>20)&2047u)/200.0,2.0/3.0);
            emitted=max(mul(wide,max(outline.rgb,0.0)*lineScale+max(glass.rgb,0.0)*(glassScale*a)),0.0);
            through=a*(1.0-bCov);
        }
        [branch] if(any(emitted>0.0) || through!=1.0){
            float4 hud=0;
            if(mask_flags & 64u)hud=ui.Load(p);
            float open=1-saturate(hud.a);
            [branch] if(open>=0.001){
                float3 world=pq_to_nits(saturate((picture-hud.rgb)/open));
                // Reversible shadow-toe HDR composite (g=1.5): preserves OLED black floor & contrast behind glass
                // while keeping emissive reticle lines at exact slider brightness (1.0 -> slider nits over black).
                float3 worldLin=pow(max(world,0.0)/200.0,2.0/3.0);
                float3 color=200.0*pow(max(worldLin*through+emitted,0.0),1.5);
                picture=hud.rgb+open*sight_pq(color);
            }
        }
    }
}
