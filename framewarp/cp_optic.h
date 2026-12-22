#pragma once
#include <cstdint>
#include "cp_profile.h"

namespace r2w::cp_sight {
using Id=uint64_t;
enum Kind { Draw,Indexed };
enum class Optic : unsigned char { Line,LineDiscard,Glass,GlassDiscard,Bone,BoneDiscard,None };
constexpr Optic classify(Id ps){
    using namespace cp_profile;
    switch(ps){
    case sightPS: return Optic::Line;
    case sightDiscardPS: return Optic::LineDiscard;
    case glassPS: return Optic::Glass;
    case glassDiscardPS: return Optic::GlassDiscard;
    case glassBonePS: return Optic::Bone;
    case glassBoneDiscardPS: return Optic::BoneDiscard;
    default: return Optic::None;
    }
}
constexpr unsigned shaderPlane(Optic optic){
    return optic==Optic::Line || optic==Optic::LineDiscard ? 0u : 1u;
}
struct Group { Optic optic; Kind kind; unsigned w,h,format; };
// Allow a lower-resolution discard pass only at the output aspect ratio.
// One pixel of rounding per axis accommodates fractional render scales.
inline bool compatibleOutline(unsigned w,unsigned h,unsigned ow,unsigned oh){
    if(!w || !h || w>ow || h>oh)return false;
    const Id a=Id(w)*oh,b=Id(h)*ow;
    return (a>b?a-b:b-a)<=Id(ow)+oh;
}
inline bool shaderTarget(const Group& g,unsigned samples,Id size){
    if(g.format!=10 || samples!=1 || !g.w || !g.h || g.optic==Optic::None)return false;
    if(shaderPlane(g.optic)==1)return true;
    const unsigned w=unsigned(size>>32),h=unsigned(size);
    return (g.w==w && g.h==h) ||
           (g.optic==Optic::LineDiscard && compatibleOutline(g.w,g.h,w,h));
}
}
