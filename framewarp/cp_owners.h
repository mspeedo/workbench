#pragma once
#include <atomic>
#include <cstdint>
#include <unordered_map>

namespace r2w::cp_tracking {
struct Identity {
    void* widget;
    void* refs;
    bool same(Identity b) const {return widget==b.widget && refs==b.refs;}
};
// Only possible() runs without rootLock. An occupied hash bucket is a hint,
// never proof of ownership. Engine pointers are opaque, never dereferenced.
template<class Camera>
struct Owners {
    struct Root { Identity id; void* controller; uint64_t expires; Camera ui; bool painted; float world[3]{}; bool hasWorld=false; };
    static unsigned slot(void* w){return unsigned(((uintptr_t(w)>>4)*0x9e3779b9u>>20)&4095);}
    std::atomic<bool> occupied[4096]{};
    unsigned counts[4096]{};
    std::unordered_map<void*,Root> roots;
    std::unordered_map<void*,void*> current;
    uint64_t sweep=0;
    unsigned epoch=0;
    bool possible(void* w)const{return occupied[slot(w)].load(std::memory_order_acquire);}
    void remove(void* w) {
        auto i=roots.find(w);
        if(i==roots.end())return;
        current.erase(i->second.controller);
        roots.erase(i);
        auto k=slot(w);
        if(!--counts[k])occupied[k].store(false,std::memory_order_release);
    }
    void update(void* c, Identity id,bool eligible,Camera ui,uint64_t now,const float* world=nullptr,bool hasWorld=false){
        if(now>=sweep){
            sweep=now+500;
            for(auto i=roots.begin();i!=roots.end();){
                auto old=i++;
                if(old->second.expires<=now)remove(old->first);
            }
        }
        // A stable controller only needs the widget lookup. Consult the
        // reverse mapping when the binding changes or becomes ineligible.
        const bool valid=eligible && id.widget && id.refs;
        auto found=valid ? roots.find(id.widget) : roots.end();
        if(found!=roots.end() && found->second.controller==c && found->second.id.same(id)){
            auto& r=found->second;
            if(!ui.stamp && now-r.ui.stamp<30)ui=r.ui;
            r.expires=now+350;
            r.ui=ui;
            if(hasWorld && world){r.world[0]=world[0];r.world[1]=world[1];r.world[2]=world[2];r.hasWorld=true;}
            return;
        }
        auto prev=current.find(c);
        if(prev!=current.end() && (!valid || prev->second!=id.widget)){
            auto w=prev->second;
            if(valid && roots.at(w).painted)++epoch;
            remove(w);
        }
        if(!valid)return;
        if(found!=roots.end()){
            if(found->second.painted)++epoch;
            remove(id.widget);
        }
        const auto k=slot(id.widget);
        ++counts[k];
        Root nr{id,c,now+350,ui,false,{},false};
        if(hasWorld && world){nr.world[0]=world[0];nr.world[1]=world[1];nr.world[2]=world[2];nr.hasWorld=true;}
        roots.emplace(id.widget,nr);
        current.emplace(c,id.widget);
        occupied[k].store(true,std::memory_order_release);
    }
    bool find(void* w,uint64_t now,Root& result){
        auto it=roots.find(w);
        if(it==roots.end() || now>=it->second.expires)return false;
        it->second.painted=true;
        result=it->second;
        return true;
    }
    void clear(){
        while(!roots.empty())remove(roots.begin()->first);
        sweep=0;
    }
};
}
