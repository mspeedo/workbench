static void bench_collect(BenchSlot& b) {
    if(!b.pending)return;
    b.pending=false;
    const auto dir=bench_dir();
    if(dir.empty())return;
    void* data=nullptr;
    D3D12_RANGE empty{0,0};
    if(SUCCEEDED(b.times->Map(0,nullptr,&data))) {
        const auto ticks=static_cast<const UINT64*>(data);
        double gpu=ticks[1]>=ticks[0]?1000.*double(ticks[1]-ticks[0])/b.frequency:-1.;
        b.times->Unmap(0,&empty);
        if(b.seq<1000000) {
            // Batch output to avoid opening a file on every present.
            static std::string rows;
            char line[384];
            std::snprintf(line,sizeof(line),"%llu,%llu,%d,%d,%d,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%.6f\n",
               b.seq,b.index,b.mode,int(b.generated),int(b.ok),b.stamp,b.cpu,gpu,b.lead,b.yaw,b.error,int(b.comparable),b.t);
            rows+=line;
            if(rows.size()>=2048 || b.grab) {
                if(FILE* f=_wfopen((dir+L"warp.csv").c_str(),L"ab")) {
                    fwrite(rows.data(),1,rows.size(),f);fclose(f);
                }
                rows.clear();
            }
        }
    }
    if(!b.grab || !b.pixels)return;
    if(b.probe) {
        if(SUCCEEDED(b.pixels->Map(0,nullptr,&data))) {
            const auto pitch=b.fp.Footprint.RowPitch/4;
            const auto before=static_cast<const unsigned*>(data);
            const auto after=before+b.size/4;
            double scores[161]={};
            for(int dx=-80;dx<=80;++dx) {
                unsigned error=0;
                for(int y=0;y<128;y+=4)for(int x=96;x<224;x+=4) {
                    const int i=y*int(pitch)+x;
                    unsigned u=before[i],v=after[i+dx];
                    for(int k=0;k<30;k+=10)
                        error+=std::abs(int((u>>k)&1023)-int((v>>k)&1023));
                }
                scores[dx+80]=error/3072.;
            }
            int j=80;
            for(int i=0;i<=160;++i)if(scores[i]<scores[j])j=i;
            double shift=j-80;
            if(j>0 && j<160) {
                double curvature=scores[j-1]+scores[j+1]-2*scores[j];
                if(curvature>0)shift+=.5*(scores[j-1]-scores[j+1])/curvature;
            }
            // A warning marks a timing sample disturbed by this diagnostic readback.
            logf(Log::warning,"MouseAB seq=%llu host=%llu gen=%d phase=%d ok=%d h=%d fresh=%d held=%d current=%d used=%d latest=%d age=%.3f span=%.3f dx=%.4f zero=%.3f best=%.3f",
                b.seq,b.index,int(b.generated),b.phase,int(b.ok),b.height,b.fresh,b.held,b.current,b.used,b.latest,b.age,b.span,shift,scores[80],scores[j]);
            b.pixels->Unmap(0,&empty);
        }
        b.pixels.Reset();
        return;
    }
    if((b.mode==7 || b.ok) && SUCCEEDED(b.pixels->Map(0,nullptr,&data))) {
        const auto temp=dir+L"pair.tmp", path=dir+L"pair.bin";
        if(FILE* f=_wfopen(temp.c_str(),L"wb")){
            auto& shape=b.fp.Footprint;
            unsigned header[]={shape.Width,shape.Height,unsigned(b.mode),unsigned(b.index)};
            bool valid=fwrite(header,sizeof(header),1,f)==1;
            for(int img=0;img<(b.mode==6?2:1);img++)
                for(UINT y=0;y<shape.Height && valid;++y)
                    valid=fwrite(static_cast<char*>(data)+img*b.size+UINT64(y)*shape.RowPitch,4,shape.Width,f)==shape.Width;
            if(fclose(f)==0 && valid)MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING);
        }
        b.pixels->Unmap(0,&empty);
    }
    b.pixels.Reset();
}
static bool bench_start(BenchSlot& b,ID3D12CommandQueue* q,ID3D12GraphicsCommandList* l,
                        ID3D12Resource* bb,UINT64 seq,bool generated) {
    auto fn=bench_host();
    if(!fn)return false;
    double y;
    b.mode=fn(&b.index,&b.t,0,&y);
    if(!b.mode || bench_dir().empty())return false;
    if(!b.heap) {
        D3D12_QUERY_HEAP_DESC desc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,2,0};
        if(FAILED(g_dev.dev->CreateQueryHeap(&desc,IID_PPV_ARGS(&b.heap))))return false;
    }
    if(!b.times)b.times=make_buffer(16,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_COPY_DEST,L"FW timings");
    if(!b.times || FAILED(q->GetTimestampFrequency(&b.frequency)) || !b.frequency)return false;
    b.seq=seq;b.generated=generated;b.grab=false;b.stamp=qpc_ms(qpc_now());
    auto d=bb->GetDesc();
    b.probe=b.mode==1 && seq>=48 && seq<900 && d.Width>=320 && d.Height>=128 &&
            d.Format==DXGI_FORMAT_R10G10B10A2_UNORM;
    if(b.probe){
        b.phase=int(g_fg.cadence.place);
        
        b.height=int(d.Height);
        d.Width=320;d.Height=128;
    }
    if(b.probe || (b.mode>=6 && b.index==120 && d.Format==DXGI_FORMAT_R10G10B10A2_UNORM && d.Width*d.Height<=16777216)) {
        g_dev.dev->GetCopyableFootprints(&d,0,1,0,&b.fp,nullptr,nullptr,&b.size);
        b.size=(b.size+511)&~UINT64(511);
        b.pixels=make_buffer(2*b.size,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_COPY_DEST,L"FW pair");
        b.grab=b.pixels!=nullptr;
    }
    l->EndQuery(b.heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0);
    return true;
}
static void bench_copy(BenchSlot& b,ID3D12GraphicsCommandList* l,ID3D12Resource* bb,bool after) {
    if(!b.grab || (after && b.mode==7))return;
    D3D12_TEXTURE_COPY_LOCATION dst{},src{};
    dst.pResource=b.pixels.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint=b.fp;dst.PlacedFootprint.Offset=after?b.size:0;
    src.pResource=bb;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    barrier(l,bb,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
    auto desc=bb->GetDesc();
    const UINT cx=UINT(desc.Width/2),cy=desc.Height/2;
    D3D12_BOX box{cx-160,cy-64,0,cx+160,cy+64,1};
    l->CopyTextureRegion(&dst,0,0,0,&src,b.probe?&box:nullptr);
    barrier(l,bb,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
}

// Quantized 1 kHz trace, 0.04 deg/count. No OS input injection.
static int trace_counts(int64_t ms) {
    return int(std::round(32*std::sin((ms%10000)*0.02324778564)));
}
static double trace_ms() {
    static const auto epoch=qpc_now();
    return qpc_ms(qpc_now()-epoch);
}
static View ab_view(BenchSlot& b, CamParams c) {
    static UINT64 host=~UINT64(0);
    static int64_t first=0;
    static unsigned group=0;
    const auto now=int64_t(trace_ms());
    if(host!=b.index) { host=b.index; first=now; ++group; }
    b.fresh=((group%4)==1 || (group%4)==2);
    b.first=first;
    b.sample=b.fresh?now:first;
    b.held=trace_counts(first);
    b.current=trace_counts(now);
    b.used=trace_counts(b.sample);
    c.yaw_per_count=0.04f*0.01745329252f;
    return mouse_view(c,c.ref_x+b.used,c.ref_y);
}
