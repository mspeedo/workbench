#pragma once
#include <d3d12.h>
#include <cstring>
#include "probe_code.h"

namespace r2w::probe_pso {
// Both DXBC and DXIL containers start with DXBC. Inspect the part table.
inline bool modern(D3D12_SHADER_BYTECODE code){
    auto b=static_cast<const unsigned char*>(code.pShaderBytecode);
    const auto len=code.BytecodeLength;
    if(!b || len<32 || std::memcmp(b,"DXBC",4))return false;
    UINT n=0;std::memcpy(&n,b+28,4);
    if(n>(len-32)/4)return false;
    for(size_t i=0;i<n;++i){
        UINT pos=0;std::memcpy(&pos,b+32+i*4,4);
        if(pos<=len-8 && !std::memcmp(b+pos,"DXIL",4))return true;
    }
    return false;
}
template<size_t N> inline D3D12_SHADER_BYTECODE shader(const unsigned char (&bytes)[N]){
    return {bytes,N};
}
inline void configure(D3D12_GRAPHICS_PIPELINE_STATE_DESC& d,unsigned kind,bool dxil){
    d.PS=dxil ? (kind==1?shader(modern_gun):shader(modern_hand)) :
                (kind==1?shader(legacy_gun):shader(legacy_hand));
    d.NumRenderTargets=1;
    d.RTVFormats[0]=DXGI_FORMAT_R8_UNORM;
    d.DSVFormat=DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    d.SampleDesc.Count=1;d.SampleMask=~0u;
    d.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode=D3D12_CULL_MODE_BACK;
    d.RasterizerState.DepthClipEnable=TRUE;
    auto& z=d.DepthStencilState;
    z.DepthEnable=TRUE;z.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
    z.DepthFunc=D3D12_COMPARISON_FUNC_EQUAL;
    z.StencilEnable=FALSE;z.StencilWriteMask=0;
    z.FrontFace={D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_COMPARISON_FUNC_ALWAYS};
    z.BackFace=z.FrontFace;
    for(auto& rt:d.BlendState.RenderTarget){
        rt.SrcBlend=rt.SrcBlendAlpha=D3D12_BLEND_ONE;
        rt.DestBlend=rt.DestBlendAlpha=D3D12_BLEND_ZERO;
        rt.BlendOp=rt.BlendOpAlpha=D3D12_BLEND_OP_ADD;
        rt.LogicOp=D3D12_LOGIC_OP_NOOP;
        rt.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_RED;
    }
}
}
