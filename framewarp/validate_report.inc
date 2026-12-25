// Accessed under gun_depth::guard.
namespace r2w {
inline void validationReport(const char* reason){
    const auto& v=validation::stats;
    logf(Log::info,"DepthCheck %s run=%u token=%u frames=%u paired=%u noSnapshot=%u noRef=%u invalid=%u ref=%ucm native=%ucm MAE=%.3fcm p95=%ucm under>2=%u over>2=%u worstUnder=%ucm@%u worstOver=%ucm@%u",
        reason,gun_depth::batch.load(),v.token,v.total,v.paired,v.noSnapshot,v.noReference,v.unreliable,v.ref,v.value,
        v.paired?double(v.absSum)/v.paired:-1.,v.p95(),v.under,v.over,v.worstUnder,v.worstUnderToken,v.worstOver,v.worstOverToken);
    logf(Log::info,"DepthCheck GPU ms mean/p95 copy=%.4f/%.4f n=%u reduction=%.4f/%.4f n=%u sum=%.4f/%.4f n=%u maxSum=%.4f draws=%u busy=%u unsupported=%u snapshots=%u",
        v.copy.mean(),v.copy.p95(),v.copy.n,v.compute.mean(),v.compute.p95(),v.compute.n,
        v.combined.mean(),v.combined.p95(),v.combined.n,v.combined.maximum,silhouette::expected.load(),
        silhouette::busy.load(),silhouette::unsupported.load(),silhouette::copies.load());
    logf(Log::info,"DepthCheck remap samples=%u pixels=%llu error>1e-5=%llu maxRawError=%.7f remapPeak=%ucm validComparisons=%u worstRefDelta=%ucm",
        v.remapFrames,(unsigned long long)v.remapPixels,(unsigned long long)v.remapBad,v.remapWorst*.000001,
        v.remapPeak,v.remapComparable,v.remapWorstCm);
}
}
