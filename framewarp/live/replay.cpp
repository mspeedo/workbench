// Offline only. Shares both the recording codec and decision code with the add-on.
#include "record.h"
#include "calibrate.h"
#include <fstream>
#include <iostream>
#include <vector>
#include <map>

static std::vector<std::string> split(std::string line) {
    if (!line.empty() && line.back()=='\r') line.pop_back();
    std::vector<std::string> v;
    size_t i=0;
    for (;;) {
        const auto j=line.find(',',i);
        v.push_back(line.substr(i,j-i));
        if (j==std::string::npos) return v;
        i=j+1;
    }
}

int main(int argc,char** argv) {
    const bool simulate=argc==3 && std::string(argv[2])=="--auto";
    const bool cold=argc==3 && std::string(argv[2])=="--cold-auto";
    if (argc!=2 && !simulate && !cold) {
        std::cerr<<"Usage: FrameWarpReplay recording.csv [--auto|--cold-auto]\n";
        return 2;
    }
    std::ifstream file(argv[1]);
    std::string line;
    if (!std::getline(file,line)) { std::cerr<<"Cannot read recording\n"; return 2; }
    auto names=split(line);
    std::map<std::string,size_t> col;
    for (size_t i=0;i<names.size();++i) col[names[i]]=i;
    for (auto name:{"frame","p6_v1","mfg_group","mfg_source","mfg_original","delay_learned","delay_applied"})
        if (!col.count(name)) { std::cerr<<"Requires a Phase 6 recording with "<<name<<"\n"; return 2; }
    FWHistory h{};
    bool initialized=false;
    unsigned prior=0;
    std::string engine;
    unsigned rows=0, events=0, mismatches=0, unknown=0, reported=0, estimated=0, yaw=0, pitch=0;
    while (std::getline(file,line)) {
        ++rows;
        auto fields=split(line);
        if (fields.size()!=names.size()) { std::cerr<<"Malformed row "<<rows<<"\n"; return 2; }
        auto get=[&](const char* name)->const std::string& {return fields[col.at(name)];};
        if (get("p6_v1").empty()) continue;
        fw_record::Event e;
        if (!fw_record::decode(get("p6_v1"),e) || (!initialized && !e.start) ||
            get("frame")!=std::to_string(e.input.frame)) {
            std::cerr<<"Invalid replay input at row "<<rows<<"\n"; return 2;
        }
        if (col.count("engine_commit") && engine!=get("engine_commit")) {
            engine=get("engine_commit");
            std::cout<<"Engine "<<engine<<" at frame "<<e.input.frame<<"\n";
        }
        if (e.start) {
            initialized=true;
            h=cold ? FWHistory{} : e.seed;
            prior=0;
        }
        if (cold) {
            e.input.flags=(e.input.flags & ~(FW_S2_DELAY|FW_S2_MANUAL)) | FW_AUTO;
            // A capture can start part-way through a group. Wait for slot zero.
            if (!h.count && e.input.slot) continue;
        }
        if (simulate) { e.input.flags|=FW_AUTO; h.flags|=FW_AUTO; }
        FWDecision d{};
        fw_engine::step(&h,&e.input,&d);
        if (cold && d.learned!=prior) {
            std::cout<<"Frame "<<e.input.frame;
            if (col.count("entry_ms")) std::cout<<" at "<<get("entry_ms")<<" ms";
            std::cout<<" learned yaw "<<(d.learned&1)<<" pitch "<<((d.learned>>1)&1)<<"\n";
            prior=d.learned;
        }
        ++events;
        if (!d.source) ++unknown;
        else if (d.source==2) ++reported;
        else ++estimated;
        yaw+=d.applied&1;
        pitch+=(d.applied>>1)&1;
        if (get("mfg_group")!=std::to_string(d.group) || get("mfg_source")!=std::to_string(d.source) ||
            get("mfg_original")!=std::to_string(d.original) || get("delay_learned")!=std::to_string(d.learned) ||
            get("delay_applied")!=std::to_string(d.applied)) {
            if (++mismatches<=5) std::cout<<"Changed frame "<<e.input.frame<<" group "<<d.group
                <<" learned "<<d.learned<<" applied "<<d.applied<<"\n";
        }
    }
    if (file.bad() || !events) { std::cerr<<"No usable recording or read error\n"; return 2; }
    std::cout<<events<<" pictures, "<<reported<<" reported, "<<estimated<<" estimated, "<<unknown
             <<" unknown. Delayed yaw "<<yaw<<", pitch "<<pitch<<". "
             <<mismatches<<(simulate || cold?" changed":" mismatches")<<"\n";
    return !simulate && !cold && mismatches ? 1 : 0;
}
