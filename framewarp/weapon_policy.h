#pragma once
#include <cstdint>
namespace r2w::weapon {
struct Group {
    uint32_t token=0,epoch=0;
    bool started=false,hasGun=false,seenPart=false;
    // A group commits its decision even when its first presentation misses
    // the producer fence. Late completions must never change this group's mask.
    bool begin(uint32_t next,uint32_t session,bool& reset){
        reset=!started || session!=epoch || int32_t(next-token)<0;
        if(!reset && next==token)return false;
        if(reset){seenPart=false;hasGun=false;}
        started=true;token=next;epoch=session;
        return true;
    }
    bool change(bool gun){
        const bool equip=seenPart && !hasGun && gun;
        seenPart=true;hasGun=gun;
        return equip;
    }
};
}
