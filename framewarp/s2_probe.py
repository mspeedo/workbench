# Experimental S.T.A.L.K.E.R. 2 section under Game-specific:
#   - Protect ADS reticles & lasers (redirects UE5 post-upscale separate translucency into cp_holo unwarped overlay)
#   - One-shot D3D12 ADS reticle/laser probe + diagnostic hide tests

Path("src/s2_probe.inc").write_text(insert("s2_probe.inc"), encoding="utf-8")

# Extend cp_holo.h with genericMode, genericNits, and pickLatest() (zero effect when genericMode is false).
cp_after("cp_holo.h",
         "inline std::atomic<bool> enabled{false};",
         "inline std::atomic<bool> genericMode{false};\ninline std::atomic<int> genericNits{400};")
cp_after("cp_holo.h",
'''inline void pick(uint32_t index,Ref (&layers)[2]){
    // Snapshot both planes under one lock, including on generated frames.
    std::lock_guard<std::mutex> l(lock);
    for(unsigned plane=0;plane<2;++plane){
        layers[plane].reset();
        for(const auto& r:pool[plane]){
            if(r && r->index==index && r->submitted && ms_since(r->stamp)<120.){
                layers[plane]=r;
                break;
            }
        }
    }
}''',
'''inline void pickLatest(Ref (&layers)[2]){
    std::lock_guard<std::mutex> l(lock);
    for(unsigned plane=0;plane<2;++plane){
        layers[plane].reset();
        for(const auto& r:pool[plane]){
            if(r && r->submitted && ms_since(r->stamp)<60.){
                if(!layers[plane] || r->stamp>layers[plane]->stamp) layers[plane]=r;
            }
        }
    }
}''')

# Allow warp.cpp to composite cp_holo layers in genericMode (e.g. S.T.A.L.K.E.R. 2).
edit("warp.cpp",
'''    unsigned sightFlags=0;
    const bool sightOn=cp_holo::enabled.load();
    const bool sightAvailable=sightOn && f.cp_active && p.by_index && !big_ui && ensureSightPipeline(bbd.Format);
    if(sightAvailable){
        const uint32_t token=p.present_index-(p.generated?1u:0u);
        cp_holo::pick(token,s.holo);
        for(unsigned i=0;i<2;++i){
            auto& layer=s.holo[i];
            if(!layer)continue;
            if(!i && !cp_sight::compatibleOutline(layer->w,layer->h,w,h)){layer.reset();continue;}
            write_srv(p.base+kBlitSrv+5+i,layer->texture.Get(),kWarpFormat);
            sightFlags|=16u<<i;
            if(layer->additive)sightFlags|=1u<<(i?31:19);
        }
        if(sightFlags){
            // Bits 8..18 & 20..30 carry 11-bit nit scales (0..2000); bits 19 & 31 mark additive PSO blend mode.
            const unsigned nits=unsigned(std::clamp(g_settings.cp_reticle_nits,0,2000));
            sightFlags|=(nits<<8)|(nits<<20);
            if(p.hud_used)sightFlags|=64u;
            if(packSight(p,f,s,sightFlags))sightFlags|=128u;
        }
    }''',
'''    unsigned sightFlags=0;
    const bool sightOn=cp_holo::enabled.load();
    const bool sightGeneric=cp_holo::genericMode.load(std::memory_order_relaxed) && !f.cp_active;
    const bool sightAvailable=sightOn && ((f.cp_active && p.by_index) || sightGeneric) && !big_ui && ensureSightPipeline(bbd.Format);
    if(sightAvailable){
        if(sightGeneric) cp_holo::pickLatest(s.holo);
        else cp_holo::pick(p.present_index-(p.generated?1u:0u),s.holo);
        for(unsigned i=0;i<2;++i){
            auto& layer=s.holo[i];
            if(!layer)continue;
            if(!sightGeneric && !i && !cp_sight::compatibleOutline(layer->w,layer->h,w,h)){layer.reset();continue;}
            write_srv(p.base+kBlitSrv+5+i,layer->texture.Get(),kWarpFormat);
            sightFlags|=16u<<i;
            if(layer->additive)sightFlags|=1u<<(i?31:19);
        }
        if(sightFlags){
            // Bits 8..18 & 20..30 carry 11-bit nit scales (0..2000); bits 19 & 31 mark additive PSO blend mode.
            const int rawNits=sightGeneric?cp_holo::genericNits.load(std::memory_order_relaxed):g_settings.cp_reticle_nits;
            const unsigned nits=unsigned(std::clamp(rawNits,0,2000));
            sightFlags|=(nits<<8)|(nits<<20);
            if(!sightGeneric && p.hud_used)sightFlags|=64u;
            if(packSight(p,f,s,sightFlags))sightFlags|=128u;
        }
    }''')

edit("warp.cpp",
'''    if(sightAvailable && warped && composed){
        cp_holo::outputSize=(uint64_t(w)<<32)|h;
        cp_holo::heartbeat=qpc_now();
    }''',
'''    if(sightAvailable && warped && (composed || sightGeneric)){
        cp_holo::outputSize=(uint64_t(w)<<32)|h;
        cp_holo::heartbeat=qpc_now();
    }''')

cp_after("main.cpp", '#include "cp_holo.inc"', '#include "s2_probe.inc"')
cp_after("main.cpp", "            cp_sight::events(true);", "            s2_probe::events(true);")
cp_after("main.cpp", "            cp_sight::events(false);", "            s2_probe::events(false);")
cp_after("main.cpp", "    cp_sight::tick();", "    s2_probe::tick();")

edit("main.cpp",
'''            } else {
                ImGui::TextDisabled("Inactive: current process is not Cyberpunk2077.exe.");
            }
            ImGui::Unindent();
        }
    }''',
'''            } else {
                ImGui::TextDisabled("Inactive: current process is not Cyberpunk2077.exe.");
            }
            ImGui::Unindent();
        }
        ImGui::Separator();
        ImGui::TextUnformatted("S.T.A.L.K.E.R. 2 (experimental)");
        ImGui::Indent();
        if (s2_probe::is_stalker2()) {
            bool prot = s2_probe::protect_enabled();
            if (ImGui::Checkbox("Protect ADS reticles & lasers (unwarped overlay)", &prot))
                s2_probe::set_protect(prot);
            ImGui::SetItemTooltip("Redirects S.T.A.L.K.E.R. 2's post-upscale translucent reticle & laser draws into a separate unwarped overlay so DLSS-FG and FrameWarp cannot ghost or smear them.");
            ImGui::BeginDisabled(!prot);
            int nits = s2_probe::reticle_nits();
            if (ImGui::SliderInt("Reticle & laser brightness (nits)", &nits, 50, 1500, "%d nit"))
                s2_probe::set_reticle_nits(nits);
            ImGui::EndDisabled();
            if (prot) {
                ImGui::TextDisabled("Redirected draws: %llu", static_cast<unsigned long long>(s2_probe::redirected_draws()));
            }
            ImGui::Spacing();
            const int pst = s2_probe::probe_state();
            ImGui::BeginDisabled(pst == 1 || pst == 2);
            if (ImGui::Button("Probe ADS reticle & laser draws in 4s")) s2_probe::request_probe();
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("Close the overlay and aim down sights with a holo sight + laser pointer ON. Logs translucent/no-depth-write D3D12 draws for ~150 ms to ReShade.log.");
            switch (pst) {
            case 1: ImGui::TextDisabled("Close overlay & ADS with laser ON. Probe starts in 4s..."); break;
            case 2: ImGui::TextDisabled("Probing translucent draws..."); break;
            case 3: ImGui::TextDisabled("Probe complete. See STALKER2 PROBE in ReShade.log."); break;
            default: break;
            }
            if (ImGui::TreeNode("Diagnostic hide tests")) {
                uint32_t hm = s2_probe::hide_mask();
                const uint32_t hm0 = hm;
                auto hcb = [&](const char* label, uint32_t bit) {
                    bool on = (hm & (1u << bit)) != 0;
                    if (ImGui::Checkbox(label, &on)) {
                        if (on) hm |= (1u << bit);
                        else hm &= ~(1u << bit);
                    }
                };
                hcb("Hide A: post-upscale alpha v=84 (0x58cf...)", 0);
                hcb("Hide B: post-upscale additive quad v=6 #1 (0xd142...)", 1);
                hcb("Hide C: post-upscale additive v=84 (0xa763...)", 2);
                hcb("Hide D: post-upscale additive quad v=6 #2 (0x19d0...)", 3);
                hcb("Hide E: pre-upscale additive v=432 (0xd03f...)", 4);
                hcb("Hide ALL post-upscale translucent draws (any sight/laser)", 5);
                if (hm != hm0) s2_probe::set_hide_mask(hm);
                ImGui::TreePop();
            }
        } else {
            ImGui::TextDisabled("Inactive: current process is not Stalker2.");
        }
        ImGui::Unindent();
    }''')
