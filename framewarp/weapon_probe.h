#pragma once
#include <tuple>
#include <cstdint>
namespace r2w::weapon_probe {
struct Key {
    uint64_t vs=0,ps=0;
    unsigned rt=0,color=0,ds=0,z=0;
    int w=0,h=0,lo=-1,hi=-1;
    unsigned indexed=0,n=0,instances=0,first=0;
    auto fields()const {
        return std::tie(vs,ps,rt,color,ds,z,w,h,lo,hi,indexed,n,instances,first);
    }
    bool operator<(const Key& k)const {return fields()<k.fields();}
    bool custom()const {return lo>=0 && (lo!=0 || hi!=1000000);}
};
enum Scope {Range,Count,Pair,Vertex,Pixel};
struct Rule {
    Key k;
    int scope=Range;
    bool matches(const Key& a)const {
        if(a.indexed!=k.indexed || a.rt!=k.rt || a.color!=k.color || a.ds!=k.ds ||
           a.z!=k.z || a.w!=k.w || a.h!=k.h || a.lo!=k.lo || a.hi!=k.hi)return false;
        if(scope==Pixel)return k.ps && a.ps==k.ps;
        if(scope==Vertex)return k.vs && a.vs==k.vs;
        if(a.vs!=k.vs || a.ps!=k.ps)return false;
        if(scope==Pair)return true;
        return a.n==k.n && a.instances==k.instances && (scope==Count || a.first==k.first);
    }
};
}

namespace r2w::weapon_probe {
inline unsigned part(const Key& k){
    if(k.rt!=4 || k.color!=24 || k.ds!=20 || k.z!=2)return 0;
    if(k.vs==0xaaba04aa1aae9c91ull && k.ps==0xb798da6666c9d233ull)return 1;
    if(k.vs==0xaa064e5f96fab182ull && k.ps==0x02695c288a4dfbb3ull)return 2;
    return 0;
}
inline bool plane(const Key& k){
    return k.indexed && part(k) && k.lo==900000 && k.hi==1000000 && k.w>0 && k.h>0;
}
}
