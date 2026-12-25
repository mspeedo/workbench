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
