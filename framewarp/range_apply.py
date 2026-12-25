Path("src/range_test.h").write_text(insert("range_test.h"),encoding="utf-8")
Path("src/native_capture.inc").write_text(insert("native_capture.inc"),encoding="utf-8")
warp("constexpr UINT kHeapSize = kMaskProbeBase + kSlots * kPSlotDescriptors;","""constexpr UINT kRangeBase = kMaskProbeBase + kSlots * kPSlotDescriptors;
constexpr UINT kHeapSize = kRangeBase + kSlots * 12;""")
cp_after("warp.cpp","struct Frame {","""    ComPtr<ID3D12Resource> rawStream;
    bool rawValid=false;
    UINT rawW=0,rawH=0,rawToken=0,rawBatch=0;""")
anchor="""            L->SetComputeRootDescriptorTable(2, gpu_at(base + kConvUav));
            L->Dispatch(gx, gy, 1);"""
cp_after("warp.cpp",anchor,insert("stream_capture.inc"))
warp("unsigned batch=0;float cutoff=0;int64_t recorded=0;","unsigned batch=0,sources=0;float cutoff=0;int64_t recorded=0;")
cp_after("warp.cpp","                    L->SetComputeRootDescriptorTable(2,gpu_at(table+4));\n                    L->Dispatch(gx,gy,1);",insert("range_record.inc"))
edit("main.cpp","static void gun_live_text(){",insert("range_ui.inc")+"\nstatic void gun_live_text(){")
