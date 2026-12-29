// Presenter thread only. Keep the last successfully presented sample.
struct RepeatHistory {
    repeatwarp::Correction correction{};
    camera::Pose pose{};
    int64_t stamp=0,x=0,y=0;
    float fov=0;
    View sample(const CamParams& cam,bool repeat) {
        View v{};
        v.valid=true;
        if (!cam.base.ok || cam.direct || !cam.refresh.follow || cam.refresh.lead<=0 ||
            cam.orbit!=0 || cam.missing_subject_depth || cam.extra_yaw!=0 ||
            camera::follows_mouse()!=1 || (g_settings.sens_auto && !camera::measured().yaw_ok)) {
            *this={};
            return v;
        }
        int64_t mx=0,my=0;
        g_input.read(mx,my);
        const auto now=qpc_now();
        repeatwarp::Turn step{};
        if (!stamp || std::fabs(fov-cam.vfov)>.002f ||
            (!repeat && !camera::marker_delta(pose,cam.base,step.yaw,step.pitch))) {
            correction={};
        } else {
            const repeatwarp::Turn movement{float(double(mx)-double(x))*cam.yaw_per_count,
                                             float(double(my)-double(y))*cam.pitch_per_count};
            const auto turn=correction.update(repeat,qpc_ms(now-cam.first_shown),qpc_ms(now-stamp),
                movement,step,std::min(cam.max_angle,.04f));
            v.yaw=turn.yaw;
            v.pitch=turn.pitch;
        }
        pose=cam.base;
        stamp=now; x=mx; y=my; fov=cam.vfov;
        return v;
    }
};
