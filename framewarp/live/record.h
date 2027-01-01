#pragma once
#include "identity.h"
#include <sstream>
#include <iomanip>
#include <locale>

namespace fw_record {
struct Event {
    FWObservation input{};
    FWDecision output{};
    FWHistory seed{};
    bool valid=false, start=false;
};

// Use named CSV results and one space-delimited input field. No pointers,
// binary struct padding, DLL addresses or game memory are serialized.
inline std::string encode(const Event& e) {
    if (!e.valid) return {};
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s<<std::setprecision(9);
    const auto& o=e.input;
    s<<o.frame<<' '<<o.stream<<' '<<o.token<<' '<<o.slot<<' '<<o.count<<' '<<o.flags<<' '
     <<o.profile<<' '<<o.marker<<' '<<o.previous;
    for (unsigned i=0;i<2;++i) s<<' '<<o.input[i]<<' '<<o.camera[i];
    s<<' '<<int(e.start);
    if (e.start) {
        const auto& h=e.seed;
        s<<' '<<h.frame<<' '<<h.stream<<' '<<h.group<<' '<<h.token<<' '<<h.slot<<' '
         <<h.count<<' '<<h.flags<<' '<<h.profile<<' '<<h.motion<<' '<<h.marker;
        for (auto& a:h.axis)
            s<<' '<<a.last<<' '<<a.error_now<<' '<<a.error_old<<' '<<a.votes<<' '<<a.delayed;
    }
    return s.str();
}
inline bool decode(const std::string& field, Event& e) {
    std::istringstream s(field);
    s.imbue(std::locale::classic());
    e={};
    auto& o=e.input;
    s>>o.frame>>o.stream>>o.token>>o.slot>>o.count>>o.flags>>o.profile>>o.marker>>o.previous;
    for (unsigned i=0;i<2;++i) s>>o.input[i]>>o.camera[i];
    s>>e.start;
    if (e.start) {
        auto& h=e.seed;
        s>>h.frame>>h.stream>>h.group>>h.token>>h.slot>>h.count>>h.flags>>h.profile>>h.motion>>h.marker;
        for (auto& a:h.axis) {
            s>>a.last>>a.error_now>>a.error_old>>a.votes>>a.delayed;
            if (a.votes>1000000000u || a.delayed>1) return false;
        }
    }
    return e.valid=bool(s) && s.eof();
}
}
