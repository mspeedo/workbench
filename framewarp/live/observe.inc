    // Keep host ownership of marker and swapchain lifetimes. The engine only
    // sees scalar observations and may select a validated prior origin.
    static thread_local fw_live::Timing timing;
    if (!g_fg.on && !trace) {
        timing.idle();
    } else {
        if (trace) std::memcpy(trace->engine_commit,engine->commit,sizeof(trace->engine_commit));
        timing.prepare(engine,reinterpret_cast<uintptr_t>(chain));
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
        auto& prior=timing.reference;
        if (fresh.marker && (obs.flags&FW_INDEXED) && g_fg.prev_ok && g_fg.prev.base.ok &&
            !g_fg.prev.base.ngx && prior.resolve(timing.history,obs,g_fg.prev.base.t,
                fresh.marker,qpc_freq(),hooks::frame_ref)) {
            obs.flags|=FW_REFERENCE;
            obs.marker=fresh.marker;
            obs.previous=prior.stamp;
            if (fresh.has_group_delta && cam.orbit==0 && !observe) {
                obs.input[0]=float(double(fresh.x)-double(prior.x))*cam.yaw_per_count;
                obs.input[1]=float(double(fresh.y)-double(prior.y))*cam.pitch_per_count;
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
            if (decision.applied&1) { fresh.x=prior.x; fresh.yaw_marker=prior.stamp; }
            if (decision.applied&2) { fresh.y=prior.y; fresh.pitch_marker=prior.stamp; }
        }
    }
