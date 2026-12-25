// Accessed under gun_depth::guard.
namespace r2w {
inline void validationReport(const char* reason){
    const auto& m=margin::run;
    if(silhouette::directMode.load()){
        const auto& d=validation::stats;
        logf(Log::info,"DirectDepth %s close=%u dispatched=%u changed=%u denied=%u conflict=%u unsupported=%u snapshots=%u read=%u valid=%u timed=%u meanMs=%.5f p95Ms=%.5f maxMs=%.5f",
             reason,silhouette::closed.load(),silhouette::submittedDirect.load(),silhouette::changed.load(),
             silhouette::denied.load(),silhouette::conflicts.load(),silhouette::unsupported.load(),silhouette::copies.load(),
             d.directRead,d.directValid,d.direct.n,d.direct.mean(),d.direct.p95(),d.direct.maximum);
    }
    const auto report=[](const char* which,const margin::Stats& s){
        logf(Log::info,"MarginCheck %s n=%llu rejected=%llu signedMeanCm=%+.5f MAEcm=%.5f absP95cm=%.3f absP99cm=%.3f worstUnderCm=%.5f worstOverCm=%.5f",
            which,(unsigned long long)s.n,(unsigned long long)s.invalid,s.bias(),s.mae(),s.percentile(95),s.percentile(99),s.under,s.over);
    };
    if(!silhouette::directMode.load())report("pixels",m.pixels);
    report("cutoff",m.frames);
    logf(Log::info,"MarginCheck sampled=%u noSnapshot=%u noRef=%u shortToken=%u highToken=%u latestNative=%.4fm ref=%.4fm cap=%.3fm",
        m.samples,m.missing,m.noReference,m.worstToken,m.highToken,m.lastPeak,m.lastRef,m.lastCap);
    for(unsigned i=0;i<4;++i){
        const auto& t=m.trial[i];
        logf(Log::info,"MarginCheck pad=%.0fcm shortBeforeCap=%u clipped=%u shortAfterCap=%u maxGapCm=%.4f meanExtraCm=%.4f",
            100.*margin::pads[i],t.shortCount,t.clipped,t.cappedShort,t.largestGap,m.frames.n?t.extra/m.frames.n:0.);
    }
    const auto& v=validation::stats;
    logf(Log::info,"DepthCheck %s run=%u token=%u frames=%u paired=%u noSnapshot=%u noRef=%u invalid=%u ref=%ucm native=%ucm MAE=%.3fcm p95=%ucm under>2=%u over>2=%u worstUnder=%ucm@%u worstOver=%ucm@%u",
        reason,gun_depth::batch.load(),v.token,v.total,v.paired,v.noSnapshot,v.noReference,v.unreliable,v.ref,v.value,
        v.paired?double(v.absSum)/v.paired:-1.,v.p95(),v.under,v.over,v.worstUnder,v.worstUnderToken,v.worstOver,v.worstOverToken);
    if(silhouette::directMode.load())return;
    logf(Log::info,"DepthCheck GPU ms mean/p95 copy=%.4f/%.4f n=%u reduction=%.4f/%.4f n=%u sum=%.4f/%.4f n=%u maxSum=%.4f draws=%u busy=%u unsupported=%u snapshots=%u",
        v.copy.mean(),v.copy.p95(),v.copy.n,v.compute.mean(),v.compute.p95(),v.compute.n,
        v.combined.mean(),v.combined.p95(),v.combined.n,v.combined.maximum,silhouette::expected.load(),
        silhouette::busy.load(),silhouette::unsupported.load(),silhouette::copies.load());
    logf(Log::info,"DepthCheck remap samples=%u pixels=%llu error>1e-5=%llu maxRawError=%.7f remapPeak=%ucm validComparisons=%u worstRefDelta=%ucm",
        v.remapFrames,(unsigned long long)v.remapPixels,(unsigned long long)v.remapBad,v.remapWorst*.000001,
        v.remapPeak,v.remapComparable,v.remapWorstCm);
}
}
