#pragma once
#include <cstdint>
#include "cp_profile.h"

namespace r2w::cp_sight {
using Id=uint64_t;
using cp_profile::sightPS;
using cp_profile::glassPS;
enum Kind { Draw,Indexed };
struct Group { Id ps;Kind kind;unsigned w,h,format; };
inline int shaderPlane(Id ps){
    return ps==sightPS?0:ps==glassPS?1:-1;
}
inline bool shaderTarget(const Group& g,unsigned samples,Id size){
    // Reticles are loaded by pixel coordinate. Glass uses normalized UVs
    // and can remain at its original internal render resolution.
    return g.format==10 && samples==1 && g.w && g.h &&
           (g.ps==glassPS || (g.ps==sightPS && g.w==unsigned(size>>32) && g.h==unsigned(size)));
}
}
