// The probe and conversion are separate dispatches. Reuse its 1792
// floats for two RGB planes during conversion (1536 floats).
void store_pair(uint i, float3 b, float3 c) {
    scores[i]=b.r; scores[i+256]=b.g; scores[i+512]=b.b;
    scores[i+768]=c.r; scores[i+1024]=c.g; scores[i+1280]=c.b;
}
float3 read_plane(uint i) {
    return float3(scores[i],scores[i+256],scores[i+512]);
}
// Local model in display code values: C = HUD + transmission * B.
// Fit centred slopes and reject neighbourhoods containing unrelated edges.
float background_weight(uint gi,float3 b,float3 c) {
    int2 pos=int2(gi%16,gi/16);
    float bb=0,bc=0,cc=0;
    [unroll] for (int k=0;k<8;++k) {
        int stepSize=k<4 ? 1 : 3;
        int2 axis=(k&1) ? int2(1,0) : int2(0,1);
        int2 q=pos+axis*((k&2) ? stepSize : -stepSize);
        if (any(q<0) || any(q>15)) q=pos;
        uint j=uint(q.x+16*q.y);
        float3 x=read_plane(j)-b, y=read_plane(j+768)-c;
        bb+=dot(x,x); bc+=dot(x,y); cc+=dot(y,y);
    }
    float t=saturate(bc/max(bb,1e-7));
    float residual=max(0,cc-2*t*bc+t*t*bb);
    float confidence=smoothstep(.0003,.004,bb) *
        (1-smoothstep(.04,.40,residual/(cc+.00015)));
    return min(.98,t)*confidence;
}
