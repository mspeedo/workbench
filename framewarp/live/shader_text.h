#pragma once
#include <string>

namespace fw_live {
// Preserve the host root signatures, shared blit and rotation code. Only
// replace the two reticle bodies. These strings are owned by the host.
inline bool sight_sources(const char* blit,const char* pack,const char* pixel,const char* compute,
                          std::string& ps,std::string& cs) {
    ps=blit;
    cs=pack;
    const auto a=ps.find("// FW_SIGHT_BEGIN\n");
    const auto b=ps.find("// FW_SIGHT_END\n");
    const auto c=cs.find("// FW_PACK_BEGIN\n");
    if (a==ps.npos || b==ps.npos || a>=b || c==cs.npos) return false;
    ps.replace(a,b-a,pixel);
    cs.replace(c,cs.npos,compute);
    return true;
}
}
