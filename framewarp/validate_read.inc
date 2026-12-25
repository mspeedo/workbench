            auto& v=validation::stats;
            const auto* raw=snapshot?h+gd::validationBase:nullptr;
            if(snapshot){
                const double copy=snapshot->timer.ms(),calc=m.timer.ms();
                v.copy.add(copy);v.compute.add(calc);
                if(copy>=0 && calc>=0)v.combined.add(copy+calc);
            }
            const bool worst=v.add(m.token,gd::result.current,gd::hands.current,raw,m.remap);
            const float ref=v.ref ? margin::unpack(h[gd::baseWords-1]) : 0.f;
            const bool newLimit=margin::run.add(m.token,ref,raw,m.cap,m.remap);
            if(worst || newLimit || v.total==1 || v.total%100==0){
                logf(Log::info,"DepthCheck sample=%u token=%u size=%ux%u inferred=%d gun=%u hands=%u candidate=%u validPx=%u excludedPx=%u handOutside=%u handDeep=%u",
                    v.total,m.token,m.sw,m.sh,int(m.inferred),gd::result.current,gd::hands.current,v.value,
                    raw?raw[1]:0u,raw?raw[2]:0u,gd::outside,gd::tooDeep);
                validationReport(worst?"new-worst":"periodic");
            }
