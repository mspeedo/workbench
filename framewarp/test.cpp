#include "src/fg_lead.h"
#include <cassert>
#include "src/fresh_mouse.h"
#include "src/input_fusion.h"
int main() {
    using r2w::fg_lead_ticks;
    constexpr int hz = 10000000;
    for (int fps=10;fps<=360;++fps) for(int n=2;n<=6;++n) {
        int b=std::min(hz/fps/n,hz/60);
        assert(fg_lead_ticks(b,hz,100,0)==b);
        for(int p=10;p<=100;++p) for(int cap=0;cap<=17;++cap)
            assert(fg_lead_ticks(b,hz,p,cap)==std::min(b*p/100,cap?cap*10000:b));
    }
    assert(fg_lead_ticks(0,hz,100,0)==0);
    assert(fg_lead_ticks(1,hz,10,1)==1);
    assert(fg_lead_ticks(50000,hz,-1,-1)==5000);
    assert(fg_lead_ticks(50000,hz,999,999)==50000);
    using namespace r2w;
    assert(!fresh_marker_valid(0,0,10,1000));
    assert(!fresh_marker_valid(100,101,110,1000));
    assert(!fresh_marker_valid(100,100,99,1000));
    assert(!fresh_marker_valid(100,100,201,1000));
    for (int n=2; n<=6; ++n) for (int i=1; i<=n; ++i) {
        // A 0.01 radian game turn is partially baked into this picture.
        float baked = .01f*i/n, yaw=0, pitch=0;
        FreshMouse ref{100,500,200,.01f-baked,0.f};
        assert(fresh_rotation(ref,110,1000,503,198,.001f,-.001f,yaw,pitch));
        assert(std::fabs(baked+yaw-.013f)<1e-6f && std::fabs(pitch-.002f)<1e-6f);
        assert(fresh_rotation(ref,111,1000,500,200,.001f,-.001f,yaw,pitch));
        assert(std::fabs(baked+yaw-.01f)<1e-6f);
        assert(!fresh_rotation(ref,111,1000,503,198,NAN,-.001f,yaw,pitch));
        assert(!fresh_rotation(ref,210,1000,503,198,.001f,-.001f,yaw,pitch));
    }

    FreshHistory prior{8,100,4,.012f,0.f,1.f};
    auto step=[&](int strength,int frame,int size,int stamp,float recent,float turn){
        float pitch=0;
        stabilize_fresh(prior,frame,size,stamp,1000,1.f,strength,recent,0.f,turn,pitch);
        return turn;
    };
    assert(step(0,9,4,105,.01f,.016f)==.016f);
    assert(step(65,9,4,105,-.01f,.016f)==.016f);
    assert(step(65,9,4,105,.01f,-.016f)==-.016f);
    assert(step(65,9,4,105,0,.016f)==.016f);
    assert(step(65,10,4,105,.01f,.016f)==.016f);
    assert(step(65,9,6,105,.01f,.016f)==.016f);
    assert(step(65,9,4,180,.01f,.016f)==.016f);
    assert(std::fabs(step(65,9,4,105,.01f,.016f)-.0134f)<1e-6f);
    assert(step(90,9,4,105,.02f,.10f)>.092f);
    // Stationary correction during a uniform pan must be untouched.
    assert(step(65,9,4,105,.01f,.012f)==.012f);

    PanSample a{100,0,0,80,0},b{101,0,0,80,1};
    assert(std::fabs(pan_advance(a,b,5)-.8f)<1e-6f);
    b.time=105;
    assert(pan_advance(a,b,5)==0);
    b.time=101;b.marker=90;
    assert(pan_advance(a,b,5)==0);
    assert(pan_axis(.003f,.006f,.002f,0,.0032f,.001f,5)>.0044f);
    assert(pan_axis(-.003f,-.006f,-.002f,0,-.0032f,-.001f,5)<-.0044f);
    assert(pan_axis(.003f,.006f,.002f,1,.0032f,-.001f,5)==.003f);
    assert(pan_axis(.003f,.006f,.002f,1,0,0,5)==.003f);
    // A real frame can be just past the live target at a marker reset.
    assert(pan_axis(-.0003f,.003f,.002f,2,.0032f,0,5)>.001f);
    assert(pan_axis(-.0003f,.003f,.002f,2,.0032f,-.0001f,5)==-.0003f);
    for(int dir:{-1,1})for(int count=2;count<=6;count++){
        float last=dir*.009f;
        PanSample prev{100,0,0,90,0};
        for(int i=1;i<count;++i){
            PanSample cur{100+i,0,0,90,unsigned(i)};
            cur.advance=pan_advance(prev,cur,4);
            float out=pan_axis(dir*(.009f-i*.00075f),last,dir*.001f,cur.advance,
                               dir*.002f,dir*.00025f,4);
            assert(std::fabs(out-dir*.009f)<1e-6f);
            last=out;prev=cur;
        }
    }

    assert(recent_fine_motion(100,101,1000));
    assert(!recent_fine_motion(0,101,1000));
    assert(!recent_fine_motion(100,260,1000));
    constexpr float tick=.0007f;
    for(int dir:{-1,1}) {
        const float u=dir*tick;
        // First count and an immediate opposite count must both survive.
        float v=fine_aim_axis(u,0,0,0,u,u,6,tick);
        assert(std::fabs(v-u)<1e-8f);
        v=fine_aim_axis(0,v,0,0,0,-u,6,tick);
        assert(std::fabs(v)<1e-8f);
        // No new packet while the game consumes a quarter count.
        v=fine_aim_axis(.75f*u,u,.25f*u,3,u,0,6,tick);
        assert(std::fabs(v-.75f*u)<1e-8f);
        // Mismatched marker and no input: never snap a full count.
        assert(std::fabs(fine_aim_axis(u,0,0,0,0,0,6,tick))<.25f*tick);
        assert(matching_pan(4*u,4.5f*u) && !matching_pan(-4*u,4*u) && !matching_pan(0,0));
        // A dropped prediction and its return must both stay within 20% of a stride.
        const float drop=fine_aim_axis(3*u,10*u,4*u,0,6*u,0,6,tick,true);
        const float rise=fine_aim_axis(8*u,drop,4*u,2,6*u,u,6,tick,true);
        assert(std::fabs(drop/u-9.2f)<1e-4f && std::fabs(rise/u-10.f)<1e-4f);
        assert(fine_aim_axis(5*u,10*u,4*u,2,6*u,-u,6,tick,true)==
               fine_aim_axis(5*u,10*u,4*u,2,6*u,-u,6,tick,false));
        // Same prediction on a sustained fast turn.
        assert(fine_aim_axis(8*u,9*u,4*u,2,6*u,u,6,tick)==pan_axis(8*u,9*u,4*u,2,6*u,u,6));
    }

    for (unsigned size=2; size<=6; ++size) for(int dir:{-1,1}) {
        const float u=dir*tick;
        PanSample prev{100,0,0,80,size-1}, cur{100+5*int(size),0,0,90,0};
        assert(burst_share(prev,cur,5,size)==1.f);
        cur.time=105;
        assert(burst_share(prev,cur,5,size)==0.f);
        for (float stride:{0.f,u/size}) {
            float last=0, position=0;
            for(unsigned i=0;i<size;++i) {
                const float base=(i+1)*stride;
                const float raw=u-base;
                float v=slow_turn(raw,raw,last,stride,size-i,u,i?0.f:u,5,tick,1.f);
                assert((base+v-position)*dir>0);
                assert((base+v)*dir<=tick+1.e-8f);
                last=v;
                position=base+v;
            }
            assert(std::fabs(position-u)<1.e-8f);
        }
        assert(slow_turn(-u,2*u,u,u,size,u,-u,5,tick,1.f)==-u);
        assert(slow_turn(u,2*u,u,u,size,u,u,5,tick,0.f)==u);
        assert(slow_turn(0,0,0,0,size,0,0,5,tick,1.f)==0);
    }

    for(int dir:{-1,1}) {
        const float u=dir*tick;
        MouseAnchor prior{u,0,100}, marker{.75f*u}, sub{.5f*u}, next{u};
        // At a marker, one count was consumed early. Keep the new count.
        float v=anchor_turn(marker,prior,106,1000,.25f*u,u,6,tick,true);
        assert(std::fabs(v-1.75f*u)<1e-8f);
        v=anchor_turn(sub,marker,107,1000,.25f*u,0,6,tick,false);
        assert(std::fabs(v-1.5f*u)<1e-8f);
        v=anchor_turn(next,sub,131,1000,.5f*u,0,6,tick,true);
        assert(std::fabs(v-u)<1e-8f);
        MouseAnchor cut{8*u};
        assert(anchor_turn(cut,prior,108,1000,u,0,6,tick,true)==8*u);
    }

    // Synthetic 4x handoffs in both directions. Expiry of the recent
    // motion window must not undo the turn at the last slot.
    for (int dir:{-1,1}) {
        const float u=dir*tick;
        for(float recent:{0.f,8*u}) {
            float v=slow_turn(6*u,6*u,11*u,2*u,1,recent,0,4.4f,tick,.9f);
            assert((2*u+v-11*u)*dir>=-.17f*tick);
            v=slow_turn(15*u,15*u,19*u,5*u,4,recent,3*u,4.4f,tick,.91f);
            assert((5*u+v-19*u)*dir>=3.49f*tick && (5*u+v-19*u)*dir<=6.51f*tick);
        }
        // A constant lead must give exactly one camera stride per picture.
        for(unsigned n=1;n<=6;++n) {
            const float lead=4*u, raw=lead+float(n-1)*u;
            assert(std::fabs(slow_turn(raw,raw,lead,u,n,u,0,4,tick,1)-lead)<1e-8f);
            assert(std::fabs(slow_turn(raw,raw,lead,u,n,0,0,4,tick,1)-lead)<1e-8f);
        }
        // Opposite input remains immediate even with a forward base step.
        const float v=slow_turn(5*u,5*u,9*u,3*u,3,2*u,-u,4.4f,tick,.95f);
        assert(std::fabs(v-5*u)<1.e-8f);
    }

    for (unsigned size=2;size<=6;++size) {
        float x=-22*tick, y=26*tick;
        assert(pace_turn_2d(x,y,18*tick,25*tick,-2*tick,10*tick,tick,.95f,size));
        assert(x<18*tick && x>0 && y>25*tick && y<26*tick);
        float a=26*tick, b=-22*tick;
        assert(pace_turn_2d(a,b,25*tick,18*tick,10*tick,-2*tick,tick,.95f,size));
        assert(std::fabs(x-b)<1.e-7f && std::fabs(y-a)<1.e-7f);
        x=0; y=0;
        assert(pace_turn_2d(x,y,20*tick,0,tick,0,tick,1,size));
        assert(x>=19.39f*tick && x<20*tick);
        x=tick;
        assert(!pace_turn_2d(x,y,0,0,0,0,tick,1,size));
        assert(!pace_turn_2d(x,y,0,0,tick,0,tick,.3f,size));
    }

    for (unsigned size=2; size<=6; ++size) {
        FreshHistory history{};
        for (int i=0;i<120;++i) {
            PanSample sample{};
            float x=tick,y=-tick;
            assert(pace_trajectory(x,y,history,0,0,sample,size));
            assert(x>=history.yaw-1.e-8f && x<=tick+1.e-8f && std::fabs(x+y)<1.e-8f);
            history.yaw=x; history.pitch=y; history.pan=sample;
        }
        assert(std::fabs(history.yaw-tick)<1.e-8f);
        float x=tick,y=-tick;
        PanSample sample{};
        assert(pace_trajectory(x,y,history,tick,0,sample,size));
        assert(x>0 && x<tick);
        x=tick;
        history.pan={};
        assert(pace_trajectory(x,y,history,tick,0,sample,size));
        assert(std::fabs(x-tick)<1.e-8f);
    }

    // Sub-count fresh_rotation_f and C1 soft limits.
    {
        FreshMouse ref{1000, 500, 200, .006f, 0.f};
        float yaw=0, pitch=0;
        assert(fresh_rotation_f(ref, 1010, 1000, 502.5, 199.25, .001f, -.001f, yaw, pitch));
        assert(std::fabs(yaw - .0085f) < 1e-6f && std::fabs(pitch - .00075f) < 1e-6f);

        // Linear region is exact; above knee is strictly monotonic, C1, and < limit.
        assert(soft_clamp(.01f, .025f, .80f) == .01f);
        assert(soft_clamp(-.02f, .025f, .80f) == -.02f);
        const float s1 = soft_clamp(.025f, .025f, .80f);
        const float s2 = soft_clamp(.050f, .025f, .80f);
        assert(s1 > .020f && s1 < s2 && s2 < .025f);
        assert(std::fabs(soft_clamp(-.050f, .025f, .80f) + s2) < 1e-7f);

        // Radial 2D soft limit preserves exact direction on diagonals.
        float dy = .04f, dp = .03f;
        soft_limit_2d(dy, dp, .03f, .02f, .80f);
        assert(std::hypot(dy/.03f, dp/.02f) < 1.f);
        assert(std::fabs((dy/dp) - (.04f/.03f)) < 1e-6f);
    }

    // Causal virtual aim clock + continuous marker bias across burst, semi-burst, and HFM.
    for (unsigned size : {2u, 3u, 4u, 6u}) {
        constexpr int64_t hz = 10000000;
        const int64_t frame_ticks = hz / 60;
        const int64_t period = frame_ticks / size;
        for (double burst_frac : {0.05, 0.35, 0.50, 1.0}) {
            const int64_t burst_dt = std::llround(double(period) * burst_frac);
            PanSample prev{};
            int64_t prev_aim = 0;
            bool have_prev = false;
            for (int g = 0; g < 30; ++g) {
                const int64_t t_marker = int64_t(g + 1) * frame_ticks;
                for (unsigned place = 0; place < size; ++place) {
                    const int64_t now = t_marker + hz * 20 / 1000 + int64_t(place) * burst_dt;
                    PanSample cur{};
                    cur.time = now;
                    cur.marker = t_marker;
                    cur.place = place;
                    assert(aim_clock_step(cur, prev, have_prev, now, period, hz, place, size));
                    assert(cur.clock_valid && cur.aim_time <= now);
                    if (g >= 1) {
                        const double step_ratio = double(cur.aim_time - prev_aim) / double(period);
                        assert(step_ratio > 0.94 && step_ratio < 1.06);
                    }
                    if (g >= 24 && place + 1 == size) {
                        // Final slot converges to within the ~0.8 ms jitter cushion of live input.
                        assert(now - cur.aim_time <= hz / 1000 + period / 20);
                    }
                    prev_aim = cur.aim_time;
                    prev = cur;
                    have_prev = true;
                }
            }
        }
    }

    // Continuous marker bias absorbs high-speed marker error without hard snaps and decays cleanly.
    {
        constexpr float sx = .0007f;
        PanSample prev{};
        prev.clock_valid = true;
        prev.marker = 1000;
        prev.marker_x = 1000;
        // High-speed turn: 80 counts/frame (~3.2 deg), with 2-count marker discrepancy.
        PanSample cur{};
        cur.clock_valid = true;
        cur.marker = 2000;
        reconcile_marker_bias(cur, prev, true, true, 1082, 0, 80.f * sx, 0.f, true, sx, -sx, 4);
        // eps = 80*sx - 82*sx = -2*sx -> bias becomes +2*sx * 0.94 (not disabled at high speed!)
        assert(cur.bias_x > 1.8f * sx && cur.bias_x < 2.0f * sx);
        // Repeated small errors soft-clamp rather than snapping to zero.
        for (int i = 0; i < 20; ++i) {
            PanSample nxt{};
            nxt.clock_valid = true;
            nxt.marker = cur.marker + 1000;
            reconcile_marker_bias(nxt, cur, true, true, cur.marker_x + 84, 0, 80.f * sx, 0.f, true, sx, -sx, 4);
            assert(nxt.bias_x > 0.f && nxt.bias_x <= 0.015f);
            cur = nxt;
        }
        // Camera cut decays bias gracefully rather than amplifying.
        PanSample cut{};
        cut.clock_valid = true;
        cut.marker = cur.marker + 1000;
        reconcile_marker_bias(cut, cur, true, true, cur.marker_x, 0, 0.3f, 0.f, true, sx, -sx, 4);
        assert(std::fabs(cut.bias_x) < 0.6f * std::fabs(cur.bias_x));
    }

    // BurstPacer never delays slot 0 and spaces burst slots 1..size-1 evenly with headroom.
    {
        constexpr int64_t hz = 10000000;
        const int64_t period = hz * 45 / 10000; // 4.5 ms
        BurstPacer p{};
        const int64_t t0 = hz;
        assert(burst_pace_deadline(p, 100, 0, 4, t0, period, hz) == 0);
        const int64_t d1 = burst_pace_deadline(p, 100, 1, 4, t0 + hz / 1000, period, hz);
        const int64_t d2 = burst_pace_deadline(p, 100, 2, 4, d1 + hz / 1200, period, hz);
        const int64_t d3 = burst_pace_deadline(p, 100, 3, 4, d2 + hz / 1600, period, hz);
        assert(d1 > t0 + period * 85 / 100 && d1 < t0 + period);
        assert(d2 > d1 + period * 85 / 100 && d2 < d1 + period);
        assert(d3 > d2 + period * 85 / 100 && d3 < d2 + period);
        // If a slot already arrives late (e.g. Hardware Flip Metering), return 0 (no wait).
        assert(burst_pace_deadline(p, 101, 0, 4, t0 + 4 * period, period, hz) == 0);
        assert(burst_pace_deadline(p, 101, 1, 4, t0 + 5 * period, period, hz) == 0);
    }

    // Low-polling-rate mouse (125 Hz = 8 ms) keeps adaptive packet cushion so edge interpolation stays bracketed.
    {
        constexpr int64_t hz = 10000000;
        const int64_t period = hz * 45 / 10000;
        const double pkt_8ms = double(hz) * 0.008;
        PanSample prev{};
        bool have_prev = false;
        for (int g = 0; g < 20; ++g) {
            for (unsigned place = 0; place < 4; ++place) {
                const int64_t now = int64_t(g) * 4 * period + int64_t(place) * period + hz;
                PanSample cur{};
                cur.time = now; cur.marker = int64_t(g + 1) * 4 * period; cur.place = place;
                assert(aim_clock_step(cur, prev, have_prev, now, period, hz, place, 4, pkt_8ms));
                if (g >= 14 && place == 3) {
                    assert(now - cur.aim_time >= hz * 7 / 1000 && now - cur.aim_time <= hz * 9 / 1000);
                }
                prev = cur; have_prev = true;
            }
        }
    }

    // In-process foreground GameInput delta tracking, timestamp mapping, and zero-jump dual-source fusion.
    {
        MouseDeviceTracker dev{};
        int64_t dx = 0, dy = 0;
        // First packet per device seeds baseline without emitting a giant initial jump.
        assert(!dev.update(0x1001, 500000, -250000, dx, dy));
        assert(dx == 0 && dy == 0);
        // Normal relative updates.
        assert(dev.update(0x1001, 500006, -250002, dx, dy));
        assert(dx == 6 && dy == -2);
        // Button-only packet (no motion) is ignored.
        assert(!dev.update(0x1001, 500006, -250002, dx, dy));
        // Second mouse device interleaved does NOT cross-contaminate device 1.
        assert(!dev.update(0x2002, 100, 200, dx, dy));
        assert(dev.update(0x2002, 103, 199, dx, dy));
        assert(dx == 3 && dy == -1);
        assert(dev.update(0x1001, 500010, -250000, dx, dy));
        assert(dx == 4 && dy == 2);
        // Device reconnect counter reset guard absorbs insane jump cleanly.
        assert(!dev.update(0x1001, 0, 0, dx, dy));
        assert(dev.update(0x1001, 5, -3, dx, dy));
        assert(dx == 5 && dy == -3);

        // Hardware timestamp mapping subtracts dispatch delay and stays strictly monotonic.
        constexpr int64_t qhz = 10000000;
        const int64_t t_map = map_gameinput_timestamp_to_qpc(1000000, qhz, 50000, 49650, 900000);
        assert(t_map == 1000000 - 3500);
        assert(map_gameinput_timestamp_to_qpc(1000000, qhz, 50000, 50000, t_map) == 1000000);
        // Reversed or >50 ms stale timestamps fall back to now_qpc; duplicate timestamps stay monotonic.
        assert(map_gameinput_timestamp_to_qpc(1000000, qhz, 1000, 2000, 900000) == 1000000);
        assert(map_gameinput_timestamp_to_qpc(1000000, qhz, 200000, 100000, 900000) == 1000000);
        assert(map_gameinput_timestamp_to_qpc(1000000, qhz, 50000, 49000, 1000000) == 1000001);

        // DualMouseState: 1000 Hz foreground GameInput primary + 125 Hz helper ignored (no double-count).
        DualMouseState dual{};
        dual.reset(true, true);
        int64_t t = qhz;
        int64_t hx = 0;
        // Seed helper at 0.
        assert(!dual.on_helper_snapshot(0, 0, 0, t, qhz, true, true));
        for (int ms = 1; ms <= 40; ++ms) {
            t += qhz / 1000;  // 1 ms (1000 Hz)
            assert(dual.on_foreground_delta(5, 0, t, qhz, true));
            if (ms % 8 == 0) {
                hx += 40;
                // Helper batch arrives every 8 ms: must NOT double-count while GameInput is active.
                assert(!dual.on_helper_snapshot(hx, 0, t, t, qhz, true, true));
            }
        }
        assert(dual.active == InputSource::GameInput);
        assert(dual.acc_x == 200 && dual.acc_y == 0);
        const double gi_hz = dual.active_hz(qhz);
        assert(gi_hz > 950.0 && gi_hz < 1050.0);

        // Toggling prefer_foreground OFF switches cleanly to Helper with ZERO jump.
        t += qhz / 1000;
        assert(!dual.on_helper_snapshot(hx, 0, t, t, qhz, false, true));
        assert(dual.active == InputSource::Helper);
        assert(dual.acc_x == 200);
        for (int k = 1; k <= 10; ++k) {
            t += qhz * 8 / 1000;  // 8 ms (125 Hz)
            hx += 40;
            assert(dual.on_helper_snapshot(hx, 0, t, t, qhz, false, true));
        }
        assert(dual.acc_x == 600);
        const double helper_hz = dual.active_hz(qhz);
        assert(helper_hz > 115.0 && helper_hz < 135.0);

        // Re-enabling prefer_foreground promotes smoothly back to GameInput on next foreground packet.
        t += qhz / 1000;
        assert(dual.on_foreground_delta(5, 1, t, qhz, true));
        assert(dual.active == InputSource::GameInput);
        assert(dual.acc_x == 605 && dual.acc_y == 1);

        // While unfocused, helper movement must NOT trigger watchdog demotion.
        for (int k = 1; k <= 60; ++k) {
            t += qhz * 8 / 1000;
            hx += 10;
            assert(!dual.on_helper_snapshot(hx, 0, t, t, qhz, true, false));
        }
        assert(dual.active == InputSource::GameInput && dual.acc_x == 605);

        // In foreground, if GameInput goes silent for >350 ms while helper moves, watchdog demotes seamlessly.
        bool demoted = false;
        for (int k = 1; k <= 60; ++k) {
            t += qhz * 8 / 1000;
            hx += 10;
            if (dual.on_helper_snapshot(hx, 0, t, t, qhz, true, true)) {
                demoted = true;
                break;
            }
        }
        assert(demoted && dual.active == InputSource::Helper);
        // Zero jump: only the single 10-count packet was applied upon demotion!
        assert(dual.acc_x == 615 && dual.acc_y == 1);
    }
}



