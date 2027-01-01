    // Keep host ownership of marker and swapchain lifetimes. The engine only
    // sees scalar observations and may select a validated prior origin.
    static thread_local fw_live::Timing timing;
    timing.prepare(*engine.operator->(),reinterpret_cast<uintptr_t>(chain));
    FWObservation obs{};
    obs.frame=frame;
    obs.token=p.present_index;
    obs.slot=g_fg.cadence.place;
    obs.count=g_fg.cadence.size;
    if (g_fg.on && p.by_index && g_fg.cadence.have_index &&
        g_fg.cadence.index==obs.token) obs.flags|=FW_INDEXED;
    if (g_fg.cadence.reported) obs.flags|=FW_REPORTED;
    if (g_settings.fg_auto_delay) obs.flags|=FW_AUTO;
    if (g_settings.s2_enhancements && s2ahead::force_z_up.load(std::memory_order_relaxed)) {
        obs.flags|=FW_S2_MANUAL;
        if (g_settings.s2_pitch_delay) obs.flags|=FW_S2_DELAY;
    }
    auto& fresh=target.fresh;
    int64_t px=0,py=0,pt=0;
    if (fresh.marker && (obs.flags&FW_INDEXED) && g_fg.prev_ok && g_fg.prev.base.ok &&
        !g_fg.prev.base.ngx && hooks::frame_ref(obs.token-1u,px,py,pt) &&
        pt==g_fg.prev.base.t && pt>0 && pt<fresh.marker && fresh.marker-pt<=qpc_freq()/10) {
        obs.flags|=FW_REFERENCE;
        obs.marker=fresh.marker;
        obs.previous=pt;
        if (fresh.has_group_delta && cam.orbit==0 && !observe) {
            obs.input[0]=float(double(fresh.x)-double(px))*cam.yaw_per_count;
            obs.input[1]=float(double(fresh.y)-double(py))*cam.pitch_per_count;
            obs.camera[0]=fresh.group_yaw;
            obs.camera[1]=fresh.group_pitch;
            if (std::isfinite(obs.input[0]) && std::isfinite(obs.input[1]) &&
                std::isfinite(obs.camera[0]) && std::isfinite(obs.camera[1]))
                obs.flags|=FW_MOTION;
            else for (unsigned i=0;i<2;++i) obs.input[i]=obs.camera[i]=0;
        }
    }
    const auto decision=timing.advance(*engine.operator->(),obs,trace ? &trace->integration : nullptr);
    if (obs.flags&FW_REFERENCE) {
        if (decision.applied&1) { fresh.x=px; fresh.yaw_marker=pt; }
        if (decision.applied&2) { fresh.y=py; fresh.pitch_marker=pt; }
    }
