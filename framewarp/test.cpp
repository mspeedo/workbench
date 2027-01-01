#include "src/capture_log.h"
#include "src/fg_lead.h"
#include <cassert>
#include <thread>
#include "src/side_bars.h"
#include "src/fresh_mouse.h"
#include "src/scope_pause.h"
#include "src/input_fusion.h"
#include "src/cp_encoding.h"
#include "src/cp_tracking.h"
#include "src/cp_owners.h"
#include "src/cp_engine_math.h"
#include "src/cp_optic.h"
#include "src/cp_profile.h"
#include "src/sl_tag_policy.h"
#include "src/s2_ahead.h"
int main() {
    {
        using r2w::direct_rotation_ready;
        assert(direct_rotation_ready(true,true,true,100,139,1000));
        assert(!direct_rotation_ready(true,true,true,100,140,1000));
        assert(!direct_rotation_ready(true,true,true,0,10,1000));
        assert(!direct_rotation_ready(true,true,true,11,10,1000));
        assert(direct_rotation_ready(true,true,false,0,200,1000));
        assert(!direct_rotation_ready(false,true,false,0,200,1000));
        assert(!direct_rotation_ready(true,false,false,0,200,1000));
    }
    {
        using r2w::braking::Axis;
        const double steady[3]={40,20,0}, slowing[3]={30,20,0};
        const double reversal[3]={12,20,0}, stopped[3]={20,20,0};
        const double small[3]={5,3,0};
        Axis x{}, y{};
        auto run=[](Axis& axis,double velocity,const double (&samples)[3],int64_t tick,
                    double price=.001,double undo=.02,double age=.0005,double packet=.001) {
            return axis.limit(velocity,samples,.004,packet,age,.020,price,undo,tick,1000000);
        };
        assert(run(x,5000,steady,1000)==5000);
        for (int gap=0; gap<2000; gap+=25) {
            double held[3]={50-gap*.005,25,0};
            const double speed=(held[0]-held[1])/.005;
            assert(x.limit(speed,held,.005,.002,gap*1e-6,.02,.001,.02,1000+gap,1000000,true)==speed);
            assert(x.brake==0);
        }
        assert(run(x,500,small,2000)==500 && x.brake==0);
        const double decel=run(x,2500,slowing,3000);
        assert(decel>0 && decel<2500 && x.brake>0);
        assert(run(x,0,stopped,4000)==0);
        assert(run(x,-2000,reversal,5000)==0);
        const double limited=run(x,5000,steady,6000);
        assert(limited>0 && limited<5000);
        assert(run(x,5000,steady,6000,.001,.1)>limited);
        assert(run(x,5000,steady,6000,-.001)==limited);
        assert(run(y,5000,steady,6000)==5000); // independent pitch
        assert(run(x,5000,steady,6000,.001,.02,.008,.008)==5000);
        assert(run(x,5000,steady,6000,.001,.02,.013,.008)==0);
        assert(run(x,5000,steady,1100000)==5000 && x.brake==0);
        assert(run(x,2500,slowing,1101000)<2500);
        assert(run(x,5000,steady,10)==5000 && x.brake==0);
        double yaw=0, pitch=0;
        r2w::cp_math::compute_draw_ahead_lead(1,.02,3,-2,run(x,-2000,reversal,5000),0,
            .001,-.001,.3,-.2,0,yaw,pitch);
        assert(std::abs(yaw-.009)<1e-10 && std::abs(pitch+.002)<1e-10);
        // Sweep direction, count quantization, FOV budgets and report rates.
        for(int hz:{125,500,1000,2000,8000}) for(int sign:{-1,1}) {
            Axis axis{};
            for(int i=1;i<=2000;++i) {
                double d=double(i%71-35)*sign;
                double samples[3]={d,0.,double(i%53-26)};
                const double base=d/.005;
                const double v=axis.limit(base,samples,.005,1./hz,0.,.001*(1+i%90),
                    .0004*sign,.005*(1+i%8),i*1000,1000000);
                assert(std::isfinite(v) && std::abs(v)<=std::abs(base)+1e-9 && v*base>=0);
            }
        }
    }
    {
        using namespace r2w::sl_tag;
        assert(usable_in_group(0, 3, 10, 11));
        assert(usable_in_group(1, 0, 10, 10));
        assert(!usable_in_group(1, 0, 10, 11));
        assert(!usable_in_group(1, 1, 10, 10));
        assert(prefer_tag(0, 12, 1, 20));
        assert(!prefer_tag(1, 20, 0, 12));
        assert(prefer_tag(0, 20, 0, 12));
        assert(!prefer_tag(2, 12, 1, 20));
        MainViewport vp;
        assert(vp.accept(0, 100, 1000));
        assert(!vp.accept(1, 200, 1000));
        assert(!vp.accept(1, 601, 1000));
        assert(vp.accept(0, 602, 1000));
        assert(!vp.accept(1, 1103, 1000));
        assert(vp.accept(1, 1119, 1000));
        assert(!vp.accept(0, 1120, 1000));
        LegacyBatch b{1, 15, 2, 100};
        assert(b.matches(2, 15, 104, 1000));
        assert(!b.matches(1, 15, 104, 1000));
        assert(!b.matches(2, 16, 104, 1000));
        assert(!b.matches(2, 15, 105, 1000));
        assert(!b.matches(2, 15, 99, 1000));
        assert(!LegacyBatch{}.matches(0, 0, 0, 1000));
        for (int transposed : {0, 1}) for (int sign : {-1, 1}) {
            float p[16]{}, view[16]{};
            const auto idx = [=](int r, int c){ return transposed ? 4*c+r : 4*r+c; };
            p[idx(0,0)]=.8f; p[idx(2,1)]=1.7f; p[idx(1,3)]=float(sign);
            p[idx(1,0)]=.001f; p[idx(1,1)]=-.002f; p[idx(3,2)]=.1f;
            for(int i=0;i<4;i++) view[idx(i,i)]=1;
            view[idx(3,1)]=5; view[idx(3,2)]=8;
            assert(remap_projection(p,view));
            assert(p[0]==.8f && p[5]==1.7f && p[11]==sign && p[14]==.1f);
            assert(p[8]==.001f && p[9]==-.002f && view[13]==8 && view[14]==5);
            assert(!remap_projection(p));
        }
        float orthographic[16]{};
        orthographic[15]=1;
        assert(!remap_projection(orthographic));
        float invalid[16]{};
        invalid[0]=1; invalid[9]=1; invalid[7]=1; invalid[14]=.1f;
        invalid[3]=.1f;
        assert(!remap_projection(invalid));
        invalid[3]=0; invalid[9]=std::numeric_limits<float>::quiet_NaN();
        assert(!remap_projection(invalid));
    }
    {
        using namespace r2w;
        auto lookup = [](uint32_t i, int64_t& x, int64_t& y, int64_t& t) {
            x = 3; y = 40; t = 90;
            return i == UINT32_MAX;
        };
        FreshMouse cur{100, 8, 60};
        for (auto t : {0, 89, 100, 101}) {
            previous_pitch_reference(cur, 0, t, 1000, lookup);
            assert(!cur.pitch_marker && cur.y == 60);
        }
        previous_pitch_reference(cur, 1, 90, 1000, lookup);
        assert(!cur.pitch_marker && cur.y == 60);
        previous_pitch_reference(cur, 0, 90, 1000, lookup);
        assert(cur.pitch_marker == 90 && cur.y == 40 && cur.marker == 100 && cur.x == 8);
        float yaw, pitch;
        for (int i = 0; i < 4; ++i) {
            assert(fresh_rotation(cur,100+i,1000,9,60+i,1,-1,yaw,pitch));
            assert(yaw == 1 && pitch == -20-i);
            assert(fresh_rotation_f(cur,100+i,1000,9.5,60.5+i,1,-1,yaw,pitch));
            assert(yaw == 1.5f && pitch == -20.5f-i);
        }
        PanSample prev{}, next{};
        prev.marker=90; prev.pitch_marker=80; prev.clock_valid=true; prev.marker_y=30;
        next.marker=100; next.pitch_marker=90;
        assert(same_pitch_reference(next,prev,true) && same_pitch_reference(next,next,false));
        reconcile_marker_bias(next,prev,true,true,0,40,0,-.01f,true,.001f,-.001f,4);
        assert(next.bias_y==0);
        next.pitch_marker=0;
        assert(!same_pitch_reference(next,prev,true) && !same_pitch_reference(prev,next,false));
    }
    {
        auto& m=fw_capture::messages;
        assert(!m.active());
        m.append(1,3,"idle");
        assert(m.count==0);
        m.begin(100);
        assert(m.active());
        m.append(99,3,"previous");
        m.append(101,3,"current");
        assert(m.count==1 && m.lines[0].tick==101);
        for (unsigned i=1;i<=m.capacity;i++) m.append(102,3,"bounded");
        assert(m.count==m.capacity && m.dropped.load()==1);
        m.stop();
        assert(!m.active());
        m.begin(500);
        m.append(501,3,"second session");
        m.stop();
        m.append(502,3,"late");
        assert(m.count==1 && m.dropped.load()==0 && m.session.load()==2);
    }
    {
        using namespace r2w;
        struct V { float yaw=0,pitch=0,eye[3]{}; bool valid=true; PanSample pan{}; };
        V normal{-.000549f,.000738f,{.02f,0,0}};
        V initial{.007651f,-.003731f};
        initial.pan.clock_valid=true;
        float last=0;
        for (int ms=0;ms<=155;++ms) {
            float w=idle_camera_share(100000,100000+1000*ms,1000000);
            assert(w>=last && w<=1 && (ms>60 || w==0) && (ms<140 || w==1));
            V v=initial;
            handoff_to_camera(v,normal,w);
            assert(std::fabs(v.eye[0]-.02f*w)<1.e-7f);
            if (ms>=140) assert(std::fabs(v.yaw-normal.yaw)+std::fabs(v.pitch-normal.pitch)<1.e-8f);
            if (ms==100) {
                PanSample next{};
                resume_fresh_bias(next,v.pan,false,0,.015f);
                assert(next.bias_x==0 && next.bias_y==0);
                resume_fresh_bias(next,v.pan,true,0,.015f);
                assert(std::fabs(initial.yaw+next.bias_x+.001f-(v.yaw+.001f))<1.e-8f);
                assert(std::fabs(initial.pitch+next.bias_y-v.pitch)<1.e-8f);
            }
            last=w;
        }
        assert(!idle_camera_share(101,100,1000) && !idle_camera_share(0,200,1000));
    }
    static_assert(r2w::s2ahead::finish_group(21883,21884,2,0,true,0));
    static_assert(r2w::s2ahead::finish_group(21883,21884,3,1,true,0));
    static_assert(r2w::s2ahead::finish_group(21883,21884,4,2,true,0));
    static_assert(r2w::s2ahead::finish_group(21883,21884,6,4,true,0));
    static_assert(!r2w::s2ahead::finish_group(21883,21884,1,0,true,0));
    static_assert(!r2w::s2ahead::finish_group(21883,21884,6,3,true,0));
    static_assert(!r2w::s2ahead::finish_group(21883,21884,4,2,true,4));
    static_assert(!r2w::s2ahead::finish_group(21883,21884,4,3,true,0));
    static_assert(!r2w::s2ahead::finish_group(21883,21884,4,2,false,0));
    static_assert(!r2w::s2ahead::finish_group(21883,21885,4,2,true,0));
    {
        using namespace r2w::s2ahead;
        Tracker tr;
        r2w::s2cam::View v{{1,2,3},0,0,0,105};
        for (unsigned i=1;i<=20;++i) {
            if (i>=4 && i<20) {
                v.hfov=90;
                v.yaw+=.000578*30/rad;
                v.pitch-=.00042*8/rad;
            } else v.hfov=105;
            auto& h=tr.entries[i%16];
            h={1,int64_t(i)*16000,i,v}; h.mx=int64_t(i)*30; h.my=int64_t(i)*8;
            h.held=tr.held(h);
            assert(h.held==(i==2 || i==3));
            assert(tr.match(i,int64_t(i)*16000+10000,1000000,v.yaw,v.pitch,v.hfov));
            if (i==19) {
                assert(std::abs(h.zoom_x-.000578)<1e-8 && std::abs(h.zoom_y-.00042)<1e-8);
                assert(std::abs(corrected(.042f,h.zoom_x)*rad-.000578)<1e-8);
            }
            if (i==20) assert(!h.zoom_x && !h.zoom_y);
        }
    }
    {
        using namespace r2w::s2ahead;
        Tracker tr;
        r2w::s2cam::View v{{1,2,3},-10,179.9,0,90};
        for (unsigned i=1;i<=3;i++) {
            tr.entries[i]={1,int64_t(i)*16000,i,v};
            assert(tr.match(i,int64_t(i)*16000+11000,1000000,v.yaw,v.pitch,v.hfov));
        }
        tr.presented(63000,.015,.001,-.001);
        Handoff h{1,64000,4,v};
        assert(tr.eligible(h,1000000));
        h.raw.hfov=65;
        assert(!tr.eligible(h,1000000));
        h.raw=v;
        h.lead=tr.predict(1,v.pitch,1,2,200,100);
        assert(std::abs(h.lead.yaw-.004)<1e-8 && std::abs(h.lead.pitch+.0035)<1e-8);
        const auto cap=tr.predict(1,v.pitch,0,0,100000,100000);
        assert(std::abs(std::hypot(cap.yaw,cap.pitch)-15*rad)<1e-8);
        tr.entries[4]=h;
        for (int i=0;i<2;++i)
            assert(tr.match(4,75000,1000000,v.yaw-360+h.lead.yaw/rad,v.pitch+h.lead.pitch/rad,90));
        assert(tr.turns==1 && !tr.match(20,75000,1000000,0,0,90));
        assert(!tr.match(4,180000,1000000,v.yaw+h.lead.yaw/rad,v.pitch+h.lead.pitch/rad,90));
        h.token=5; h.stamp=80000; tr.entries[5]=h;
        assert(!tr.match(5,91000,1000000,v.yaw,v.pitch,90));
        assert(!tr.active && !tr.streak && tr.misses==1);
    }
    {
        using namespace r2w::sl_tag;
        uint8_t id[16]{};
        for (auto type : {0u, 1u, 2u, 23u, 69u}) {
            assert(missing_id(id, 0, type, 0));
            assert(missing_id(id, 1, type, 1));
            assert(missing_id(id, 1, type, 2));
            assert(!missing_id(id, 2, type, 1));
            assert(!missing_id(id, 1, type, 3));
        }
        assert(!missing_id(id, 1, 24, 1));
        for (auto& byte : id) {
            byte = 1;
            assert(!missing_id(id, 1, 23, 1));
            byte = 0;
        }
        assert(ui_action(true,true,true,false,false)==UiAction::retain);
        assert(ui_action(true,true,false,true,true)==UiAction::snapshot);
        assert(ui_action(true,true,false,true,false)==UiAction::skip);
        assert(ui_action(true,true,false,false,true)==UiAction::skip);
        assert(ui_action(true,false,false,true,true)==UiAction::skip);
        assert(ui_action(false,true,true,true,true)==UiAction::skip);
        uint32_t area[4]{};
        assert(full_view(3440,1440,area,3440,1440));
        area[2]=3440; area[3]=1440;
        assert(full_view(3440,1440,area,3440,1440));
        assert(!full_view(3440,1440,area,2560,1440));
        area[2]=100;
        assert(!full_view(3440,1440,area,3440,1440));
        area[2]=3440; area[0]=1;
        assert(!full_view(3440,1440,area,3440,1440));
        assert(!consumed(true,0,9,8));
        assert(!consumed(true,1,8,8));
        assert(!consumed(true,1,7,8));
        assert(!consumed(false,1,9,8));
        assert(consumed(true,1,9,8));
        assert(consumed(true,1,0,0xffffffffu));
    }
    {
        using namespace r2w::cp_tracking;
        struct SlotTest : HudStamp {
            unsigned width=0, height=0;
            bool recording=false;
        };
        SlotTest pool[hudCapacity]{};
        auto pick=[&](uint64_t done){return writableHud(pool,0,1,done,3440,1440);};
        assert(pick(0)==2);
        pool[2].recording=true;
        pool[3].serial=3;pool[3].fence=10;
        pool[4].serial=4; // submitted but not yet sealed
        assert(pick(9)==-1 && pick(10)==3);
        pool[2].recording=false;
        pool[3].width=3440;pool[3].height=1440;
        assert(pick(10)==3 && pick(9)==2);
        pool[4].width=3440;pool[4].height=1440;pool[4].fence=11;
        assert(pick(11)==3);
        pool[3].width=1920;
        assert(pick(11)==4);
        // Eight in-flight presents, varying real-to-generated ratio.
        for(int ratio : {2,4,6}) {
            SlotTest slots[hudCapacity]{};
            int displayed=-1;
            for(unsigned frame=1;frame<=2000;++frame) {
                const uint64_t value=uint64_t(frame)*ratio;
                const int next=writableHud(slots,displayed,displayed,value>8?value-8:0,3440,1440);
                assert(next>=0 && next!=displayed);
                slots[next].serial=frame;
                slots[next].fence=value;
                slots[next].width=3440;slots[next].height=1440;
                displayed=next;
            }
        }
        HudStamp ring[4]{};
        assert(chooseHud(ring,-1,-1,50)==-1);
        assert(ring[0].writable(0));
        ring[0]={1,0,49,true};
        assert(!ring[0].writable(100)); // submitted copy awaiting fence
        ring[0].fence=9;
        assert(!ring[0].writable(8) && ring[0].writable(9));
        ring[1]={2,10,51,true};
        assert(chooseHud(ring,1,0,50)==0); // producer ahead, hold displayed HUD
        assert(chooseHud(ring,1,0,51)==1);
        ring[2]={3,11,52,true};
        assert(chooseHud(ring,2,0,51)==1); // exact capture behind latest
        assert(chooseHud(ring,2,1,53)==2); // late capture
        ring[3]={4,12,0,false};
        assert(chooseHud(ring,3,2,52)==2);
        assert(chooseHud(ring,3,2,53)==3);
        ring[3]={5,13,0,true};
        assert(chooseHud(ring,3,2,0xffffffffu)==2);
        assert(chooseHud(ring,3,2,0)==3);
        HudHistory hud{};
        assert(!hud.hold(1,true,false));
        hud.ready=true;hud.serial=1;
        for(int i=0;i<100;++i)assert(hud.hold(1,false,true));
        for(int i=0;i<100;++i)assert(hud.hold(2+i,false,false));
        assert(hud.hold(2,true,true));
        assert(hud.hold(2,true,true));
        assert(hud.hold(3,true,true));
        assert(!hud.hold(4,true,true));
        assert(!hud.hold(5,true,false));
        // CP menu entry: two completed one-picture groups while the
        // estimated size is still 6, then a confirmed size of 1.
        MenuHandoff menu{};
        assert(!menu.observe(23242,5,6,false,900));
        assert(!menu.observe(23243,0,6,false,900));
        assert(!menu.observe(23244,0,6,false,900));
        assert(menu.observe(23245,0,1,false,900));
        menu.active=true;
        assert(menu.observe(23246,0,1,false,900));
        assert(!menu.observe(23247,0,1,false,901) && !menu.active);
        // Live interpolation, repeated tokens, index gaps and batch reports
        // must never turn a hitch into a menu transition.
        for(unsigned i=0;i<100;++i)assert(!menu.observe(i,0,1,false,1000+i));
        for(unsigned i=0;i<100;++i)assert(!menu.observe(99,0,1,false,1099));
        assert(!menu.observe(103,0,1,false,1099));
        assert(!menu.observe(104,0,1,false,1099));
        assert(!menu.observe(105,0,6,true,1099));
        for(unsigned i=106;i<120;++i)
            for(unsigned slot=0;slot<6;++slot)
                assert(!menu.observe(i,slot,6,false,1099));
        assert(!menu.observe(0xfffffffeu,0,6,false,1100));
        assert(!menu.observe(0xffffffffu,0,6,false,1100));
        assert(menu.observe(0,0,1,false,1100));
        menu.active=true;
        assert(!menu.observe(0,1,1,false,1100) && !menu.active);
        struct Box {struct {unsigned left,top,right,bottom;} box;float wx,wy,wz;bool hasWorld,extra;};
        struct Prior {float wx,wy,wz,u0,v0;bool hasWorld,extra;};
        Box boxes[70]{};
        Prior prev[64]{};
        for(unsigned i=0;i<70;++i)boxes[i]={{i,0,i+1,1},float(69-i),0,0,true,false};
        boxes[69].hasWorld=false;
        assert(prioritize(boxes,70,prev,0,64,3440,1440)==64);
        for(unsigned i=0;i<64;++i) {
            assert(boxes[i].wx==float(i+1));
            prev[i]={boxes[i].wx,0,0,0,0,true,false};
        }
        for(unsigned i=0;i<35;++i) { Box t=boxes[i];boxes[i]=boxes[69-i];boxes[69-i]=t; }
        boxes[0].hasWorld=true;boxes[0].wx=-50;
        assert(prioritize(boxes,70,prev,64,64,3440,1440)==64);
        for(unsigned i=0;i<64;++i)assert(boxes[i].wx==prev[i].wx);
    }
    {
        using namespace r2w::cp_profile;
        static_assert(lookup(0x6B0DCF48,0x06BBF000)==&pc251);
        static_assert(!lookup(pc251.timestamp+1,pc251.imageSize));
        static_assert(!lookup(pc251.timestamp,pc251.imageSize-1));
        static_assert(fits(256,252,4) && !fits(256,253,4) && !fits(256,0xffffffff,4));
        static_assert(pc251.frame.gap==4 && pc251.frame.width()==31);
        constexpr auto pattern=site("test",8,"\x48\x00",2,"\xff");
        const uint8_t bytes[]={0,0x48,0,9,8,0xff,0x48,0,7,6,0xff};
        Matches hits;
        hits.scan(pattern,bytes,5,7);
        assert(!hits.count);
        hits.scan(pattern,bytes,6,7);
        assert(hits.count==1 && hits.first==8);
        hits.scan(pattern,bytes+6,5,13);
        assert(hits.count==2);
        Matches duplicate;
        duplicate.scan(pattern,bytes,sizeof(bytes),7);
        assert(duplicate.count==2 && duplicate.first==8);
    }
    {
        using namespace r2w::cp_tracking;
        struct Cam {uint64_t stamp;};
        Owners<Cam> owners;
        Owners<Cam>::Root hit{};
        int controllers[3]{},refs[3]{};
        Identity a{reinterpret_cast<void*>(uintptr_t(0x10000)),refs};
        Identity b{reinterpret_cast<void*>(uintptr_t(0x1000010000ull)),refs+1};
        assert(owners.slot(a.widget)==owners.slot(b.widget));
        owners.update(controllers,a,true,{10},10);
        owners.update(controllers+1,b,true,{12},12);
        assert(owners.roots.size()==2 && owners.find(a.widget,13,hit) && hit.id.same(a));
        owners.update(controllers+1,b,false,{},14);
        assert(owners.possible(a.widget) && owners.find(a.widget,14,hit) && !owners.find(b.widget,14,hit));
        owners.update(controllers,a,true,{},15);
        assert(owners.find(a.widget,16,hit) && hit.ui.stamp==10);
        owners.update(controllers,b,true,{17},17);
        assert(!owners.find(a.widget,18,hit) && owners.find(b.widget,18,hit) && owners.epoch==1);
        Identity recycled{b.widget,refs+2};
        owners.update(controllers+2,recycled,true,{19},19);
        owners.update(controllers,b,false,{},20);
        assert(owners.find(b.widget,20,hit) && hit.id.same(recycled));
        assert(!owners.find(b.widget,369,hit));
        owners.clear();
        assert(!owners.possible(a.widget) && owners.current.empty());
        static_assert(logicKind(cname("DamageDigitLogicController"))==Kind::Damage);
        static_assert(logicKind(cname("AccumulatedDamageDigitLogicController"))==Kind::Total);
        static_assert(logicKind(cname("ChatterLineLogicController"))==Kind::Chatter);
        static_assert(logicKind(cname("SubtitlesGameController"))==Kind::None);
        static_assert(logicKind(cname("gameuiBaseMinimapMappinController"))==Kind::None);
        static_assert(nameplate(cname("gameuiNpcNameplateGameController")));
        static_assert(!nameplate(cname("gameuiProjectedHUDGameController")));
        InkPair pair;
        assert(pair.take(13202,3));
        for(unsigned n=13203;n<13215;++n)assert(!pair.take(n,2));
        for(unsigned n=13215;n<13435;++n)assert(pair.take(n,3));
        assert(!pair.take(13435,14));
        assert(pair.take(13436,3) && !pair.take(13436,3));
        assert(pair.take(0xffffffffu,1) && pair.take(0,1));
        pair={};
        assert(!pair.take(0,0) && pair.take(0,1));
        // Sustained 16-frame shift to offset 0 (bit 1) recovers automatically and snaps back to -1.
        pair={};
        int off=0;
        for(unsigned n=100;n<115;++n)assert(!pair.take(n,2,&off));
        assert(pair.take(115,2,&off) && off==0);
        assert(pair.take(116,4,&off) && off==-2);
        assert(pair.take(117,1,&off) && off==-1);
        assert(!pair.take(118,2,&off));  // back to strict -1 after snap-back
        Regions batch;
        for(int i=0;i<1000;++i)batch.append(float(i),1,2,3,true,Kind::Damage);
        assert(batch.count==64 && batch.extras==64);
        for(int i=0;i<255;++i)batch.append(float(i),2,3,4,false,Kind::Mappin);
        assert(batch.count==256 && batch.extras==1);
        batch.append(0,1,2,3,false,Kind::Plate);
        assert(batch.count==256 && batch.extras==0);
        for(auto& region:batch.regions)assert(!region.extra);
        batch={};
        for(int i=0;i<8;++i)batch.append(1,2,3,4,true,Kind::Chatter);
        assert(batch.count==1 && batch.extras==1 && batch.regions[0].chatter);
        // Identical and nested copies collapse. Overlapping and disjoint
        // boxes keep the original union without copying static pixels in gaps.
        struct Box {unsigned left,top,right,bottom;};
        Box boxes[8];
        unsigned used=0;
        appendCopy(boxes,used,Box{1,1,4,4});
        appendCopy(boxes,used,Box{8,8,11,11});
        appendCopy(boxes,used,Box{2,2,3,3});
        appendCopy(boxes,used,Box{1,1,4,4});
        assert(used==2);
        appendCopy(boxes,used,Box{3,3,6,6});
        assert(used==3);
        appendCopy(boxes,used,Box{0,0,7,7});
        assert(used==2);
        appendCopy(boxes,used,Box{0,0,11,11});
        assert(used==1 && boxes[0].right==11);
        Recovery r;
        assert(r.trip(1000) && !r.ready(2499) && r.ready(2500));
        r.resumed(2500);
        assert(r.trip(3000) && !r.ready(7999) && r.ready(8000));
        r.resumed(8000);
        assert(!r.trip(8500) && !r.ready(100000));
        r={};
        assert(r.trip(1000));
        r.resumed(2500);
        assert(r.trip(62500) && r.ready(64000)); // healthy period restores budget
        FaultWindow window;
        for(unsigned i=0;i<64;++i) assert(!window.record(i*20));
        for(unsigned i=0;i<63;++i) assert(!window.record(3000+i));
        assert(window.record(3063));
        window={};
        assert(!window.record(3064));
    }
    {
        using namespace r2w::cp_sight;
        constexpr Id size=(Id(3440)<<32)|1440;
        using namespace r2w::cp_profile;
        for(auto ps:{sightPS,sightDiscardPS,glassPS,glassDiscardPS,glassBonePS,glassBoneDiscardPS}){
            const auto o=classify(ps);
            assert(o!=Optic::None);
            assert(shaderPlane(o)==((ps==sightPS || ps==sightDiscardPS)?0u:1u));
            assert(shaderTarget({o,Indexed,3440,1440,10},1,size));
            assert(shaderTarget({o,Draw,2293,960,10},1,size)==(ps!=sightPS));
            assert(!shaderTarget({o,Indexed,3440,1440,10},4,size));
            assert(!shaderTarget({o,Draw,3440,1440,24},1,size));
            assert(!shaderTarget({o,Draw,0,1440,10},1,size));
        }
        for(auto ps:{0ull,0xe1adfd9d43a5c977ull,0x549085667c6003e4ull,
                     0x6e00894ef6d5fb18ull,0x89a4f158793ad15full}){
            assert(classify(ps)==Optic::None);
            assert(!shaderTarget({classify(ps),Draw,3440,1440,10},1,size));
        }
        assert(!shaderTarget({Optic::LineDiscard,Draw,1024,1024,10},1,size));
        assert(!shaderTarget({Optic::LineDiscard,Draw,6880,2880,10},1,size));
        assert(!shaderTarget({Optic::LineDiscard,Draw,2293,960,10},1,0));
    }
    {
        for(unsigned bits=0;bits<8;++bits)
            assert(r2w::CpEncoding::directPQ((bits&1)!=0,(bits&2)!=0,(bits&4)!=0)==(bits==7));
        using r2w::CpEncoding;
        assert(CpEncoding::fullscreenScope(true,true,true,2,.21572f));
        assert(!CpEncoding::fullscreenScope(true,false,true,2,.21572f));
        assert(!CpEncoding::fullscreenScope(false,true,true,2,.21572f));
        assert(!CpEncoding::fullscreenScope(true,true,false,2,.21572f));
        assert(!CpEncoding::fullscreenScope(true,true,true,1,.21572f));
        assert(!CpEncoding::fullscreenScope(true,true,true,2,.05f));
        assert(!CpEncoding::fullscreenScope(true,true,true,2,.35f));
        assert(CpEncoding::scopeCoverage(true,42,42,42,42,false));
        assert(CpEncoding::scopeCoverage(true,42,42,42,43,true));
        assert(!CpEncoding::scopeCoverage(false,42,42,42,42,false));
        assert(!CpEncoding::scopeCoverage(true,42,41,42,42,false));
        assert(!CpEncoding::scopeCoverage(true,42,42,41,43,true));
        assert(!CpEncoding::scopeCoverage(true,42,42,42,44,true));
        assert(!CpEncoding::scopeCoverage(true,42,42,42,43,false));
        assert(CpEncoding::scopeCoverage(true,UINT32_MAX,UINT32_MAX,UINT32_MAX,0,true));
        r2w::CpEncoding c;
        assert(c.begin(1,false)==255);
        c.observe(1,2,true);
        c.observe(1,3,true);
        assert(c.begin(2,true)==255);
        c.observe(1,3,true);
        for (unsigned i=0;i<60;++i) {
            assert(c.begin(3+i,true)==3);
            c.observe(1,512,true);
        }
        assert(c.begin(63,true)==255);
        c.observe(1,3,true);
        c.observe(63,3,true);
        assert(c.mode==255);
        c.observe(63,3,true);
        assert(c.mode==3);
        c.observe(63,512,false);
        assert(!c.epoch);
        for (unsigned bad : {255u,256u,262u}) {
            c.begin(64,false);
            c.observe(64,2,true);
            c.observe(64,bad,true);
            assert(!c.epoch);
        }
        c.begin(65,false);
        c.observe(65,0,true);
        c.observe(65,0,true);
        assert(c.begin(66,false)==255);
    }
    using r2w::side_bar_width;
    using r2w::fresh_turn_limits;
    for (int mode : {0,1,2}) {
        const auto rotation=fresh_turn_limits(mode,true);
        assert(rotation.yaw==(mode==0?.025f:.045f));
        assert(rotation.pitch==(mode==2?.045f:.025f));
        const auto regular=fresh_turn_limits(mode,false);
        assert(regular.yaw==.025f && regular.pitch==.025f);
    }
    assert(side_bar_width(2,0,3440,1440,1.03375268f,.35f,false)<160);
    assert(side_bar_width(0,160,3440,1440,1,.35f,true)==0);
    assert(side_bar_width(1,111,3440,1440,1,.35f,true)==111);
    assert(side_bar_width(1,-1,3440,1440,1,.35f,true)==0);
    assert(side_bar_width(1,9999,3441,1440,1,.35f,true)==860);
    assert(side_bar_width(2,0,3440,1440,1.03375268f,.35f,true)==160);
    assert(side_bar_width(2,0,3440,1440,1,0,true)==0);
    assert(side_bar_width(2,0,0,1440,1,.35f,true)==0);
    // Verify that the exposed side stays inside the bars for the FG
    // rotational envelope even for rays at the upper and lower corners.
    for (unsigned w : {1920u,2560u,3440u,3840u,5120u}) {
        for (int deg=15;deg<=100;++deg) {
            float vfov=float(deg*3.14159265359/180.);
            unsigned px=side_bar_width(2,0,w,1440,vfov,.35f,true);
            assert(px && px<=w/4);
            double y=std::tan(vfov*.5),x=y*w/1440.;
            double inner=x*(1.-2.*px/w);
            double distance=std::asin((x-inner)/(std::sqrt(1+x*x)*std::sqrt(1+inner*inner+y*y)));
            assert(distance>=.045*std::max(2*x/(1+x*x),2*y/(1+y*y)));
        }
    }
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

    assert(recent_fine_motion(100,101,1000));
    assert(!recent_fine_motion(0,101,1000));
    assert(!recent_fine_motion(100,260,1000));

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

        // Independent per-axis 2D soft limit: saturating pitch never compresses an in-budget yaw.
        float dy = .04f, dp = .03f;
        soft_limit_2d(dy, dp, .03f, .02f, .80f);
        assert(std::fabs(dy - soft_clamp(.04f, .03f, .80f)) < 1e-7f);
        assert(std::fabs(dp - soft_clamp(.03f, .02f, .80f)) < 1e-7f);
        assert(dy > 0.f && dy < .03f && dp > 0.f && dp < .02f);
        float diag_y = .015f, diag_p = .15f;
        soft_limit_2d(diag_y, diag_p, .045f, .020f, .80f);
        assert(diag_y == .015f);
        assert(diag_p > .016f && diag_p < .020f);
    }

    // Burst-paced cold-start delay cap reduces 12-19 ms cold-start lag without starving paced slots.
    {
        constexpr int64_t hz = 10000000;
        assert(cold_start_delay_ms(20, false, double(hz) * 0.001, hz) == 20);
        assert(cold_start_delay_ms(20, true, double(hz) * 0.001, hz) == 3);
        assert(cold_start_delay_ms(20, true, double(hz) * 0.000125, hz) == 3);
        assert(cold_start_delay_ms(20, true, double(hz) * 0.008, hz) == 10);
        assert(cold_start_delay_ms(2, true, double(hz) * 0.001, hz) == 2);
        // Combined burst_pace_deadline + cold_start_delay_ms + aim_clock_step at 4x and 6x.
        for (unsigned size : {4u, 6u}) {
            const int64_t frame_ticks = size == 4 ? hz / 60 : hz / 43;
            const int64_t period = frame_ticks / size;
            BurstPacer bp{};
            PanSample prev{};
            bool have_prev = false;
            int64_t prev_aim = 0;
            for (int g = 0; g < 10; ++g) {
                const int64_t t0 = hz + int64_t(g) * frame_ticks;
                int64_t now = t0;
                for (unsigned place = 0; place < size; ++place) {
                    const int64_t due = burst_pace_deadline(bp, 1 + g, place, size, now, period, hz);
                    if (due > now) now = due;
                    PanSample cur{};
                    cur.time = now; cur.marker = t0; cur.place = place;
                    const int delay_ms = have_prev ? 20
                        : cold_start_delay_ms(20, bp.active, double(hz) * 0.001, hz);
                    assert(aim_clock_step(cur, prev, have_prev, now, period, hz, place, size,
                                          double(hz) * 0.001, delay_ms));
                    if (g == 0 && place == 0) assert(now - cur.aim_time <= hz * 3 / 1000);
                    assert(now - cur.aim_time >= hz / 1000);
                    if (g >= 1) {
                        const double ratio = double(cur.aim_time - prev_aim) / double(period);
                        assert(ratio > 0.94 && ratio < 1.06);
                    }
                    prev_aim = cur.aim_time;
                    prev = cur;
                    have_prev = true;
                    now += hz / 5000; // 0.2 ms submit time before next burst slot arrives
                }
            }
        }
    }

    // Enforce the mouse history limit on reset, bursts and stalls.
    for (int cap : {1, 5, 20, 40}) {
        constexpr int64_t hz = 10000000;
        const int64_t limit = cap * hz / 1000;
        for (unsigned size = 2; size <= 6; ++size) {
            for (unsigned slot = 0; slot < size; ++slot) {
                PanSample start{};
                assert(aim_clock_step(start, {}, false, hz, hz/100, hz, slot, size, 0, cap));
                const int64_t wanted = (size-1-slot)*(hz/100);
                assert(hz-start.aim_time == std::min(wanted, limit));
                assert(start.group_min_slack == double(hz-start.aim_time));
            }
            PanSample prev{};
            int64_t now = hz;
            for (unsigned i = 0; i < 120; ++i) {
                now += i % size ? hz/10000 : hz*49/1000;
                PanSample cur{};
                assert(aim_clock_step(cur, prev, i != 0, now, hz/200, hz, i%size, size, hz/125, cap));
                assert(cur.aim_time >= prev.aim_time && cur.aim_time <= now);
                assert(now-cur.aim_time <= limit);
                prev = cur;
            }
        }
    }
    {
        PanSample prev{}, cur{};
        assert(aim_clock_step(prev, {}, false, 100000, 6000, 1000000, 0, 6));
        assert(prev.aim_time == 80000);
        assert(aim_clock_step(cur, prev, true, 101000, 6000, 1000000, 1, 6, 0, 5));
        assert(cur.aim_time == 96000);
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
        // 0.85 linear knee absorbs residuals up to 85% of max_bias linearly without premature clipping.
        PanSample lin{};
        lin.clock_valid = true;
        lin.marker = 2000;
        reconcile_marker_bias(lin, prev, true, true, 1000 + 12, 0, 0.f, 0.f, true, 0.001f, -0.001f, 4);
        assert(std::fabs(lin.bias_x - 0.012f * 0.94f) < 1e-6f);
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

    // All fixed and changing multipliers, with measured and inferred periods.
    for (unsigned from = 2; from <= 6; ++from) {
        for (unsigned to = 2; to <= 6; ++to) {
            for (bool inferred : {false, true}) {
                BurstPacer p{};
                constexpr int64_t hz = 1000000, span = 24000;
                for (unsigned group = 1; group <= 5; ++group) {
                    const unsigned n = group < 4 ? from : to;
                    const int64_t start = group * span, period = span / n;
                    const double headroom = std::min(double(hz) * 0.00055, 0.25 * double(period));
                    const double step = double(period) - headroom / double(n - 1);
                    int64_t now = start;
                    for (unsigned slot = 0; slot < n; ++slot) {
                        auto due = burst_pace_deadline(p, group, slot, n, now,
                                                       inferred ? 0 : period, hz);
                        if (!slot || (inferred && group == 1)) assert(!due);
                        else assert(due == start + std::llround(double(slot) * step));
                        now = (due ? due : now) + 100;
                    }
                    assert(now < start + span);
                }
            }
        }
    }
    // Bounded per-group headroom keeps slot-last -> slot-0 sawtooth ratio below 1.20x at 4x and 6x.
    for (unsigned size : {4u, 6u}) {
        constexpr int64_t hz = 10000000;
        const int64_t period = size == 4 ? hz * 4167 / 1000000 : hz * 3850 / 1000000;
        BurstPacer p{};
        const int64_t t0 = hz;
        assert(burst_pace_deadline(p, 1, 0, size, t0, period, hz) == 0);
        int64_t prev_due = t0, first_step = 0;
        for (unsigned s = 1; s < size; ++s) {
            const int64_t due = burst_pace_deadline(p, 1, s, size, prev_due + hz / 5000, period, hz);
            assert(due > prev_due);
            if (s == 1) first_step = due - t0;
            prev_due = due;
        }
        const int64_t next_t0 = t0 + int64_t(size) * period;
        assert(prev_due < next_t0);
        const double sawtooth = double(next_t0 - prev_due) / double(first_step);
        assert(sawtooth < 1.20);
    }
    {
        WakeMargin margin;
        constexpr int64_t hz = 10000000;
        assert(margin.ticks(hz) == 6250);
        for (int i = 0; i < 320; ++i) margin.observe(100, hz);
        assert(margin.ticks(hz) == 1250);
        margin.observe(6000, hz);
        assert(margin.ticks(hz) == 6750);
        margin.observe(hz, hz);
        assert(margin.ticks(hz) == 10000);
        for (int i = 0; i < 30; ++i) margin.observe(-1, hz);
        assert(margin.ticks(hz) == 10000);
        for (int i = 0; i < 32; ++i) margin.observe(0, hz);
        assert(margin.ticks(hz) == 9500);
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
        assert(burst_pace_deadline(p, 101, 2, 4, t0 + 6 * period, period, hz) == 0);
        assert(burst_pace_deadline(p, 101, 3, 4, t0 + 7 * period, period, hz) == 0);
        // When period drops to 0 (e.g. stationary mouse / fresh==0), pacing must continue
        // using wall-clock slot-0 deltas and period_ema instead of shutting off.
        const int64_t t2 = t0 + 8 * period;
        assert(burst_pace_deadline(p, 102, 0, 4, t2, 0, hz) == 0);
        const int64_t z1 = burst_pace_deadline(p, 102, 1, 4, t2 + hz / 2000, 0, hz);
        const int64_t z2 = burst_pace_deadline(p, 102, 2, 4, z1 + hz / 2000, 0, hz);
        assert(z1 > t2 + period * 85 / 100 && z1 < t2 + period);
        assert(z2 > z1 + period * 85 / 100 && z2 < z1 + period);
        // Short previous group (cut off at place 2 of 4) triggers 1-group recovery (no pacing wait),
        // then re-locks cleanly on the following group.
        const int64_t t3 = t2 + 3 * period;
        assert(burst_pace_deadline(p, 103, 0, 4, t3, period, hz) == 0);
        assert(!p.active);
        assert(burst_pace_deadline(p, 103, 1, 4, t3 + hz / 2000, period, hz) == 0);
        const int64_t t4 = t3 + 4 * period;
        assert(burst_pace_deadline(p, 104, 0, 4, t4, period, hz) == 0);
        assert(p.active);
        const int64_t r1 = burst_pace_deadline(p, 104, 1, 4, t4 + hz / 2000, period, hz);
        assert(r1 > t4 + period * 85 / 100 && r1 < t4 + period);
        // A second truncated group right after (cut off at place 1 of 4) triggers a 3-group cooldown.
        int64_t tc = t4 + 2 * period;
        for (unsigned g = 0; g < 3; ++g) {
            assert(burst_pace_deadline(p, 105 + g, 0, 4, tc, period, hz) == 0);
            assert(!p.active);
            tc += 4 * period;
        }
        assert(burst_pace_deadline(p, 108, 0, 4, tc, period, hz) == 0);
        assert(p.active);
        assert(burst_pace_deadline(p, 108, 3, 4, tc + 3 * period, period, hz) == 0);
        // Single huge hitch (12 ms period vs 4.5 ms EMA) must not inflate period_ema by > 5%.
        const double ema_before = p.period_ema;
        const int64_t t_pre = tc + 4 * period;
        assert(burst_pace_deadline(p, 109, 0, 4, t_pre, hz * 12 / 1000, hz) == 0);
        assert(p.active);
        assert(p.period_ema < ema_before * 1.05);
        assert(burst_pace_deadline(p, 109, 3, 4, t_pre + 3 * period, period, hz) == 0);
        // Late slot 0 after a clean group (hitch >1.35x expected span) resets group_start and keeps pacing.
        const int64_t t_hitch = t_pre + 8 * period; // 2.0x group span
        assert(burst_pace_deadline(p, 110, 0, 4, t_hitch, 0, hz) == 0);
        assert(p.active);
        const int64_t h1 = burst_pace_deadline(p, 110, 1, 4, t_hitch + hz / 2000, 0, hz);
        assert(h1 > t_hitch + period * 85 / 100 && h1 < t_hitch + period * 110 / 100);
        assert(burst_pace_deadline(p, 110, 3, 4, t_hitch + 3 * period, period, hz) == 0);
        // Early slot 0 after a clean group (FPS speedup <0.75x expected span) snaps period_ema down
        // immediately without disabling pacing or triggering cooldown.
        const int64_t fast_period = hz * 30 / 10000; // 3.0 ms (12 ms group vs 18 ms)
        const int64_t t_fast = t_hitch + 4 * fast_period;
        assert(burst_pace_deadline(p, 111, 0, 4, t_fast, period, hz) == 0);
        assert(p.active);
        assert(p.period_ema <= double(fast_period) * 1.02);
        const int64_t f1 = burst_pace_deadline(p, 111, 1, 4, t_fast + hz / 2000, fast_period, hz);
        assert(f1 > t_fast + fast_period * 85 / 100 && f1 < t_fast + fast_period);
        // Cold start with period==0 still learns period from consecutive slot-0 timestamps.
        BurstPacer cold{};
        assert(burst_pace_deadline(cold, 200, 0, 6, t0, 0, hz) == 0);
        assert(!cold.active);
        const int64_t t_next = t0 + 6 * period;
        assert(burst_pace_deadline(cold, 201, 0, 6, t_next, 0, hz) == 0);
        assert(cold.active);
        const int64_t c1 = burst_pace_deadline(cold, 201, 1, 6, t_next + hz / 2000, 0, hz);
        assert(c1 > t_next + period * 85 / 100 && c1 < t_next + period);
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

    // A packet arriving mid-read must never mix counts and timestamps.
    {
        MouseSnapshot snap;
        std::atomic<unsigned> ready{0};
        std::atomic<bool> done{false};
        constexpr int64_t packets = 200000;
        auto reader = [&] {
            int64_t x=0,y=0,previous=0;
            ready.fetch_add(1);
            do {
                const auto t = snap.read(x,y);
                assert(t >= previous && t == x*17 && y == -3*x);
                previous=t;
            } while (!done.load());
        };
        std::thread present(reader), latch(reader);
        while (ready.load()!=2) std::this_thread::yield();
        for (int64_t i=1;i<=packets;++i) snap.publish(i,-3*i,17*i,i);
        done.store(true);
        present.join();
        latch.join();
        int64_t x=0,y=0;
        const auto t = snap.read(x,y);
        assert(x==packets && y==-3*packets && t==17*packets);
        assert(snap.last_event_qpc()==t && snap.events()==packets);
    }

    // In-process foreground GameInput delta tracking, timestamp mapping, and polling rate estimation.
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

        // MouseRateTracker: requires >=4 intervals, measures 1000 Hz, and ignores >25 ms idle pauses.
        MouseRateTracker rate{};
        int64_t t = qhz;
        rate.record(t, qhz);
        for (int i = 1; i <= 3; ++i) {
            t += qhz / 1000;
            rate.record(t, qhz);
            assert(rate.hz(qhz) == 0.0);
        }
        t += qhz / 1000;
        rate.record(t, qhz);
        assert(rate.hz(qhz) > 990.0 && rate.hz(qhz) < 1010.0);
        // 100 ms idle pause does not drag down the measured rate.
        t += qhz / 10;
        rate.record(t, qhz);
        t += qhz / 1000;
        rate.record(t, qhz);
        assert(rate.hz(qhz) > 990.0 && rate.hz(qhz) < 1010.0);
        // 30 consecutive slow-aiming packets (10 ms apart = 300 ms) must not pollute 1000 Hz down.
        for (int i = 0; i < 30; ++i) {
            t += qhz * 10 / 1000;
            rate.record(t, qhz);
        }
        assert(rate.hz(qhz) > 900.0 && rate.hz(qhz) < 1010.0);
        // Single coalesced USB burst (0.1 ms) does not snap the rate up to 10 kHz.
        t += qhz / 10000;
        rate.record(t, qhz);
        assert(rate.hz(qhz) < 1100.0);
        // Reset and measure 125 Hz cleanly.
        rate.reset();
        assert(rate.hz(qhz) == 0.0);
        rate.record(t, qhz);
        for (int i = 0; i < 8; ++i) {
            t += qhz * 8 / 1000;
            rate.record(t, qhz);
        }
        assert(rate.hz(qhz) > 120.0 && rate.hz(qhz) < 130.0);
        // Cold start on a slow 12 ms gap still converges down cleanly to 1000 Hz during normal motion.
        rate.reset();
        rate.record(t, qhz);
        t += qhz * 12 / 1000;
        rate.record(t, qhz);
        for (int i = 0; i < 60; ++i) {
            t += qhz / 1000;
            rate.record(t, qhz);
        }
        assert(rate.hz(qhz) > 950.0 && rate.hz(qhz) < 1050.0);
    }
    // Cyberpunk 2077 engine math: Draw Ahead quaternion sign convention, ring matching,
    // FreshMouse lead cancellation, live look/ADS zoom sensitivity, and 3rd-person orbit.
    {
        using namespace r2w::cp_math;
        // Short weapons can tighten the range. Long attachments, the
        // safety margin and the rig minimum must all obey the slider.
        assert(weapon_depth_limit(2.4f, 1.5f) == 1.5f);
        assert(weapon_depth_limit(0.95f, 1.f) == 1.f);
        assert(weapon_depth_limit(0.98f, 1.f) == 1.f);
        assert(weapon_depth_limit(0.06f, 1.f) == 0.15f);
        assert(weapon_depth_limit(0.9f, 0.05f) == 0.05f);
        assert(weapon_depth_limit(0.9f, 0.f) == 0.f);
        assert(std::fabs(weapon_depth_limit(0.6f, 1.5f) - 0.65f) < 1e-6f);
        // Identity REDengine Z-up quaternion: right=(1,0,0), fwd=(0,1,0), up=(0,0,1).
        const double id[4] = {0.0, 0.0, 0.0, 1.0};
        const Axes a0 = axes_from_quat(id);
        assert(apart(a0.right, {1, 0, 0}) < 1e-12);
        assert(apart(a0.fwd, {0, 1, 0}) < 1e-12);
        assert(apart(a0.up, {0, 0, 1}) < 1e-12);

        // +yaw_right turns toward +X (right); +pitch_up tilts toward +Z (up).
        double q_yaw[4], q_pitch[4], q_both[4];
        apply_draw_ahead_quat(id, 0.20, 0.0, q_yaw);
        const Axes ay = axes_from_quat(q_yaw);
        assert(std::fabs(ay.fwd.x - std::sin(0.20)) < 1e-12);
        assert(std::fabs(ay.fwd.y - std::cos(0.20)) < 1e-12);
        assert(std::fabs(ay.fwd.z) < 1e-12);

        apply_draw_ahead_quat(id, 0.0, 0.15, q_pitch);
        const Axes ap = axes_from_quat(q_pitch);
        assert(std::fabs(ap.fwd.z - std::sin(0.15)) < 1e-12);
        assert(std::fabs(ap.fwd.y - std::cos(0.15)) < 1e-12);

        // Verify turned_axes matches apply_draw_ahead_quat for an arbitrary initial pose.
        double q_init[4];
        apply_draw_ahead_quat(id, -0.73, 0.21, q_init);
        const Axes own = axes_from_quat(q_init);
        apply_draw_ahead_quat(q_init, 0.14, -0.09, q_both);
        const Axes drawn_q = axes_from_quat(q_both);
        const Axes drawn_b = turned_axes(own, 0.14, -0.09);
        assert(apart(drawn_q.fwd, drawn_b.fwd) < 1e-12);
        assert(apart(drawn_q.right, drawn_b.right) < 1e-12);
        assert(apart(drawn_q.up, drawn_b.up) < 1e-12);

        // DrawAheadRing matching for Streamline constants and weapon plane restore.
        DrawAheadRing ring;
        HandedEntry e1;
        e1.drawn = drawn_q;
        std::memcpy(e1.own_q, q_init, sizeof(q_init));
        e1.pos[0] = 10.0; e1.pos[1] = 20.0; e1.pos[2] = 1.5;
        e1.lead_yaw_right = 0.14;
        e1.lead_pitch_up = -0.09;
        e1.handed_qpc = 123456789;
        e1.profile = {CamFirst, 0, {}, false};
        ring.push(e1);

        // Second entry with same orientation but 5 cm away: pos disambiguates.
        HandedEntry e2 = e1;
        e2.pos[0] = 10.05;
        e2.lead_yaw_right = 0.08;
        e2.handed_qpc = 123556789;
        ring.push(e2);

        const float sl_fwd[3] = {float(drawn_q.fwd.x), float(drawn_q.fwd.y), float(drawn_q.fwd.z)};
        const float sl_right[3] = {float(drawn_q.right.x), float(drawn_q.right.y), float(drawn_q.right.z)};
        const float sl_pos[3] = {10.0005f, 20.0f, 1.5f};
        float ly = 0.f, lp = 0.f;
        int64_t hq = 0;
        int mode = -1;
        assert(ring.match_streamline(sl_fwd, sl_right, sl_pos, true, ly, lp, hq, mode));
        assert(std::fabs(ly - 0.14f) < 1e-6f && std::fabs(lp - (-0.09f)) < 1e-6f);
        assert(hq == 123456789 && mode == int(CamFirst));

        double restored_q[4] = {};
        assert(ring.match_plane_camera(drawn_q, restored_q) == 2);
        for (int i = 0; i < 4; ++i) assert(std::fabs(restored_q[i] - q_init[i]) < 1e-12);
        assert(ring.match_plane_camera(own, restored_q) == 3);

        // Non-FP entry should return 1 (do not override weapon plane in TPP/driving).
        DrawAheadRing ring_tpp;
        HandedEntry et = e1;
        et.profile = {CamDrive, 42, {0, -4.0, 1.0}, true};
        ring_tpp.push(et);
        assert(ring_tpp.match_plane_camera(drawn_q, restored_q) == 1);

        // Exact FreshMouse lead cancellation on real frames, generated MFG frames, and sudden stop.
        const float own_prev = 1.00f, own_curr = 1.20f;
        const float lead_prev = 0.07f, lead_curr = 0.09f;
        const float drawn_prev = own_prev + lead_prev;
        const float drawn_curr = own_curr + lead_curr;
        const float sens = 0.001f;
        const int64_t marker_x = 1000, live_x = 1130;  // +0.13 rad since marker
        const float delta = float(live_x - marker_x) * sens;
        // Real frame (t = 1): final = drawn_curr + warp == own_curr + delta.
        {
            r2w::FreshMouse ref;
            ref.marker = 10000; ref.x = marker_x; ref.y = 0;
            ref.to_marker_yaw = 0.0f - lead_curr;
            float wy = 0.f, wp = 0.f;
            assert(r2w::fresh_rotation(ref, 15000, 10000000, live_x, 0, sens, -sens, wy, wp));
            assert(std::fabs((drawn_curr + wy) - (own_curr + delta)) < 1e-6f);
            // Sudden stop (live_x == marker_x): warp reverses lead_curr cleanly, zero overshoot.
            assert(r2w::fresh_rotation(ref, 15000, 10000000, marker_x, 0, sens, -sens, wy, wp));
            assert(std::fabs((drawn_curr + wy) - own_curr) < 1e-6f);
        }
        // Generated MFG frames at t = 0.25, 0.50, 0.75: final == own_curr + delta identically.
        for (float t : {0.25f, 0.50f, 0.75f}) {
            const float cam_t = drawn_prev + (drawn_curr - drawn_prev) * t;
            const float motion_to_end = drawn_curr - cam_t;
            r2w::FreshMouse ref;
            ref.marker = 10000; ref.x = marker_x; ref.y = 0;
            ref.to_marker_yaw = motion_to_end - lead_curr;
            float wy = 0.f, wp = 0.f;
            assert(r2w::fresh_rotation(ref, 15000, 10000000, live_x, 0, sens, -sens, wy, wp));
            assert(std::fabs((cam_t + wy) - (own_curr + delta)) < 1e-6f);
        }
        // Group delta for reconcile_marker_bias recovers exact un-predicted own_curr - own_prev.
        const float group_drawn = drawn_curr - drawn_prev;
        const float group_own = group_drawn - (lead_curr - lead_prev);
        assert(std::fabs(group_own - (own_curr - own_prev)) < 1e-6f);

        // Live look sensitivity + ADS zoom scaling & menu-pause detection.
        LookSensTracker look;
        // Mouse right (+100) -> out_heading = -12 deg => +0.12 deg/count.
        // Mouse down (+50 => CameraMouseY = -50) -> out_pitch = -6 deg => -0.12 deg/count.
        look.on_look(-12.0, -6.0, 100.0, -50.0, false, 0.016, 2.0, 1000, 500, 200);
        float sy = 0.f, sp = 0.f;
        assert(look.current_sensitivity(sy, sp));
        assert(std::fabs(sy - 0.12f) < 1e-5f && std::fabs(sp - (-0.12f)) < 1e-5f);
        // Zoom doubles from 2x to 4x without mouse movement -> sensitivity halves immediately.
        look.on_look(0.0, 0.0, 0.0, 0.0, false, 0.016, 4.0, 2000, 500, 200);
        assert(look.current_sensitivity(sy, sp));
        assert(std::fabs(sy - 0.06f) < 1e-5f && std::fabs(sp - (-0.06f)) < 1e-5f);
        // Single-call check & menu pause (0 calls).
        double sty = 0.0, stp = 0.0;
        int64_t lx = 0, ly_m = 0;
        bool has_lm = false;
        assert(!look.consume_frame(sty, stp, lx, ly_m, has_lm));  // 2 calls above -> not single
        assert(!look.consume_frame(sty, stp, lx, ly_m, has_lm));  // 0 calls -> menu paused
        look.on_look(-3.0, 1.5, 50.0, -25.0, false, 0.016, 1.0, 3000, 550, 225);
        assert(look.consume_frame(sty, stp, lx, ly_m, has_lm) && has_lm && lx == 550 && ly_m == 225);
        // Inverted Y test: CameraMouseY = -25, out_pitch = +1.5 => +0.06 deg/count (positive!).
        assert(look.current_sensitivity(sy, sp) && std::fabs(sp - 0.06f) < 1e-5f);

        // Third-person CamMatcher & translate_eye orbit test.
        CamMatcher matcher;
        CamPose drive{CamDrive, 99, {0.0, -4.0, 0.0}, true};
        matcher.record({drive, {0.0, -4.0, 0.0}, a0, 10000});
        CamPose first_sel = matcher.select(a0, {0.0, -4.0, 0.0}, 11000);
        assert(first_sel.mode == CamDrive && !first_sel.valid);  // first frame in new mode pauses
        matcher.record({drive, {0.0, -4.0, 0.0}, a0, 20000});
        CamPose second_sel = matcher.select(a0, {0.0, -4.0, 0.0}, 21000);
        assert(second_sel.mode == CamDrive && second_sel.valid);
        int32_t eye_xyz[3] = {0, int32_t(-4 * 131072), 0};
        assert(translate_eye(second_sel, a0, turned_axes(a0, 0.25, 0.0), eye_xyz));
        // Turning right by 0.25 rad orbits eye behind anchor (-4*fwd) to (-4*sin(0.25), -4*cos(0.25), 0).
        assert(std::fabs(eye_xyz[0] / 131072.0 - (-4.0 * std::sin(0.25))) < 1e-4);
        assert(std::fabs(eye_xyz[1] / 131072.0 - (-4.0 * std::cos(0.25))) < 1e-4);

        // Draw Ahead lead calculation & clamping (supports 0..150%).
        double dy_lead = 0.0, dp_lead = 0.0;
        compute_draw_ahead_lead(0.70, 0.020, 5.0, 0.0, 2000.0, 0.0, 0.002, -0.002, 0.0, 0.0, 0.0, dy_lead, dp_lead);
        // counts = 5 + 2000 * (0.70 * 0.020) = 33 -> 33 * 0.002 = 0.066 rad right.
        assert(std::fabs(dy_lead - 0.066) < 1e-9 && std::fabs(dp_lead) < 1e-9);
        // Share above 100% (e.g. 125%): counts = 0 + 2000 * (1.25 * 0.020) = 50 -> 0.100 rad.
        compute_draw_ahead_lead(1.25, 0.020, 0.0, 0.0, 2000.0, 0.0, 0.002, -0.002, 0.0, 0.0, 0.0, dy_lead, dp_lead);
        assert(std::fabs(dy_lead - 0.100) < 1e-9);
        // Share above 150% clamps to 150%: counts = 2000 * (1.50 * 0.020) = 60 -> 0.120 rad.
        compute_draw_ahead_lead(2.00, 0.020, 0.0, 0.0, 2000.0, 0.0, 0.002, -0.002, 0.0, 0.0, 0.0, dy_lead, dp_lead);
        assert(std::fabs(dy_lead - 0.120) < 1e-9);
        // Clamp at 0.35 rad and pitch clamp at 1.40 rad.
        compute_draw_ahead_lead(1.0, 0.050, 0.0, 0.0, 10000.0, -10000.0, 0.005, -0.005, 0.0, 0.0, 1.35, dy_lead, dp_lead);
        assert(std::fabs(dy_lead - 0.35) < 1e-9);
        assert(std::fabs(dp_lead - 0.05) < 1e-9);
    }

    // CpEncoding supports 8 variants (0..6 HDR10/identity + 7 sRGB) and rejects >=8.
    {
        r2w::CpEncoding enc{};
        assert(enc.begin(1, true) == 255);
        enc.observe(enc.epoch, 7, true);  // first confirmation of sRGB variant 7
        assert(enc.begin(2, true) == 255);
        enc.observe(enc.epoch, 7, true);  // second consecutive match locks variant 7
        assert(enc.begin(3, true) == 7);
        enc.observe(enc.epoch, 8, true);  // out-of-range variant invalidates cache
        assert(enc.begin(4, true) == 255);
    }

    // Peer-review regression tests (Findings 1, 2, 3, 4).
    {
        // Finding 1: UpAxisTracker must not flip Z-up -> Y-up at 60 deg pitch across headings 85..95 deg.
        r2w::UpAxisTracker uat{};
        constexpr double kD2R = 3.14159265358979323846 / 180.0;
        const double pitch = 60.0 * kD2R;
        for (int hdeg : {85, 86, 88, 90, 92, 94, 95}) {
            const double h = hdeg * kD2R;
            // Z-up camera: fwd=(cos(p)*cos(h), cos(p)*sin(h), sin(p)), right=(sin(h), -cos(h), 0)
            const float right[3] = {float(std::sin(h)), float(-std::cos(h)), 0.0f};
            const float up[3] = {float(-std::sin(pitch) * std::cos(h)),
                                 float(-std::sin(pitch) * std::sin(h)),
                                 float(std::cos(pitch))};
            assert(uat.update(right, up) == 2);
        }
        // Small roll while facing North must also retain Z-up.
        {
            const float right[3] = {-1.0f, 0.007f, -0.008f};
            const float up[3] = {0.0f, -0.12f, 0.992f};
            assert(uat.update(right, up) == 2);
        }
        // Y-up camera at 60 deg pitch retains Y-up across ambiguous heading.
        {
            r2w::UpAxisTracker yup{};
            const float r_clear[3] = {0.7f, 0.0f, 0.714f};
            const float u_clear[3] = {0.0f, 0.5f, -0.866f};
            assert(yup.update(r_clear, u_clear) == 1);
            const float r_ambig[3] = {1.0f, 0.0f, 0.02f};
            assert(yup.update(r_ambig, u_clear) == 1);
        }
        // Forced Z-up (S.T.A.L.K.E.R. 2 enhancements active) locks Z-up even on frame 0 at 60 deg pitch.
        {
            r2w::UpAxisTracker s2u{};
            const float r_north[3] = {1.0f, 0.0f, 0.0f};
            const float u_steep[3] = {0.0f, -0.866f, 0.5f};
            assert(s2u.update(r_north, u_steep, 2) == 2);
        }

        // Finding 2: PvrPending::plan_restore handles resets, unrelated camera managers, and 360-deg wrap.
        {
            constexpr int64_t hz = 10000000;
            r2w::s2ahead::PvrPending p{};
            p.pcm = 0x1000;
            p.stamp = hz;
            p.orig_yaw = 30.0;
            p.pred_yaw = 35.0;
            p.applied = {5.0 * r2w::s2ahead::rad, 0.0};
            p.has_applied = true;

            // External reset to 100 deg: must NOT subtract 5 deg (must not return 95 deg).
            double out_yaw = 0.0;
            bool clear = false;
            assert(!p.plan_restore(0x1000, hz + hz / 60, hz, 100.0, out_yaw, clear));
            assert(clear && out_yaw == 100.0);

            // Unrelated camera manager: must NOT clear owner's pending restoration while fresh.
            assert(!p.plan_restore(0x2000, hz + hz / 500, hz, 10.0, out_yaw, clear));
            assert(!clear);
            // Owner arrives next with predicted 35 deg (plus 0.3 deg recoil): restores to 30.3 deg.
            assert(p.plan_restore(0x1000, hz + hz / 60, hz, 35.3, out_yaw, clear));
            assert(clear && std::fabs(out_yaw - 30.3) < 1e-9);

            // 360-degree wrap: orig=358, lead=+5 -> pred=363, UE wraps incoming to 3.0 -> restores to -2.0.
            p.orig_yaw = 358.0;
            p.pred_yaw = 363.0;
            assert(p.plan_restore(0x1000, hz + hz / 60, hz, 3.0, out_yaw, clear));
            assert(clear && std::fabs(std::remainder(out_yaw - 358.0, 360.0)) < 1e-9);
        }

        // Finding 3: Per-picture max_bias_y defaults to 0.015f and only elevates when explicitly passed.
        {
            r2w::FreshMouse fm{};
            assert(std::fabs(fm.max_bias_y - 0.015f) < 1e-9f);
            r2w::PanSample cur{};
            cur.clock_valid = true;
            cur.marker = 1000;
            const float sy = -0.0007f;
            for (int i = 0; i < 20; ++i) {
                r2w::PanSample nxt{};
                nxt.clock_valid = true;
                nxt.marker = cur.marker + 1000;
                r2w::reconcile_marker_bias(nxt, cur, true, true, 0, cur.marker_y + 10, 0.f, 0.f, true, 0.0009f, sy, 4, fm.max_bias_y);
                assert(std::fabs(nxt.bias_y) <= 0.015f);
                cur = nxt;
            }
            r2w::PanSample s2cur{};
            s2cur.clock_valid = true;
            s2cur.marker = 1000;
            for (int i = 0; i < 20; ++i) {
                r2w::PanSample nxt{};
                nxt.clock_valid = true;
                nxt.marker = s2cur.marker + 1000;
                r2w::reconcile_marker_bias(nxt, s2cur, true, true, 0, s2cur.marker_y + 10, 0.f, 0.f, true, 0.0009f, sy, 4, 0.035f);
                assert(std::fabs(nxt.bias_y) <= 0.035f);
                s2cur = nxt;
            }
            assert(std::fabs(s2cur.bias_y) > 0.020f);
        }

        // Finding 4: Adaptive velocity & correction-capacity-aware Draw Ahead cap.
        {
            double conf = 0.0;
            // Constant-speed turn: confidence = 1.0, full velocity preserved.
            const double v_steady = r2w::s2ahead::adaptive_velocity(10.0, 10.0, 0.004, 0.0005, 0.001, conf);
            assert(std::fabs(conf - 1.0) < 1e-9 && std::fabs(v_steady - 2500.0) < 1e-6);
            // Sudden stop (6 ms packet age at 1000 Hz): velocity drops to 0.
            const double v_stop = r2w::s2ahead::adaptive_velocity(10.0, 10.0, 0.004, 0.006, 0.001, conf);
            assert(conf == 0.0 && v_stop == 0.0);
            // Direction reversal: velocity drops to 0 immediately.
            const double v_rev = r2w::s2ahead::adaptive_velocity(-4.0, 12.0, 0.004, 0.0005, 0.001, conf);
            assert(conf == 0.0 && v_rev == 0.0);
            // Deceleration: confidence scales down (5/20 = 0.25) and velocity shrinks rapidly.
            const double v_dec = r2w::s2ahead::adaptive_velocity(5.0, 20.0, 0.004, 0.0005, 0.001, conf);
            assert(std::fabs(conf - 0.25) < 1e-9 && std::fabs(v_dec - 1250.0 * 0.25) < 1e-6);

            // S2 braking integrates 20 -> 10 counts once, in either direction.
            using r2w::s2ahead::adaptive_velocity;
            for (double sign : {-1.0, 1.0}) {
                const double samples[3]={30*sign,20*sign,0};
                const double v=adaptive_velocity(10*sign,20*sign,.004,.0005,.001,conf,true);
                assert(v==2500*sign && conf==.5);
                r2w::braking::Axis axis{};
                const double limited=axis.limit(v,samples,.004,.001,.0005,.02,0,0,10000,1000000);
                assert(std::fabs(limited*.02-sign*50.0/9.0)<1e-9);
            }
            assert(adaptive_velocity(10,20,.004,.0005,.001,conf,false)==1250);
            assert(adaptive_velocity(10,20,.004,.0005,.008,conf,true)==1250);
            assert(adaptive_velocity(10,20,.004,.0035,.001,conf,true)==1250 && conf==.25);
            assert(adaptive_velocity(-10,20,.004,.0005,.001,conf,true)==0);
            assert(adaptive_velocity(9,10,.004,.0005,.001,conf,true)==
                   adaptive_velocity(9,10,.004,.0005,.001,conf,false));

            // Correction-capacity-aware cap tightens when confidence is low.
            r2w::s2ahead::Tracker tr{};
            const double corr = 2.45 * r2w::s2ahead::rad;
            tr.presented(1000000, 0.025, 0.001, -0.001, corr);
            const auto lead_hi = tr.predict(1.0, 0.0, 0.0, 0.0, 15000.0, 0.0, 1.0);
            const auto lead_lo = tr.predict(1.0, 0.0, 0.0, 0.0, 15000.0, 0.0, 0.2);
            assert(std::fabs(lead_hi.yaw) <= corr * 4.5 + 1e-6);
            assert(std::fabs(lead_lo.yaw) <= corr * 1.7 + 1e-6);
            assert(std::fabs(lead_lo.yaw) < std::fabs(lead_hi.yaw));
        }
    }
    // Restoration is transactional even when the owner returns on the same tick.
    {
        using namespace r2w::s2ahead;
        PvrPending p{7,0,10000,30.,31.,{rad,0},{rad,0},true};
        double yaw=30.;
        auto read=[&](double& v){ v=yaw; return true; };
        auto write=[&](double v){ yaw=v; return true; };
        assert(!p.restore(7,11000,1000000,read,write));
        assert(yaw==30. && !p.has_applied && !p.lead.yaw && !p.pcm);
        p={7,0,10000,30.,35.,{5*rad,0},{5*rad,0},true};
        yaw=35.;
        assert(!p.restore(8,11000,1000000,read,write) && p.has_applied);
        assert(!p.restore(7,11000,1000000,[](double&){return false;},write));
        assert(!p.restore(7,11000,1000000,read,[](double){return false;}));
        assert(p.has_applied && yaw==35.);
        auto reset=p;
        assert(p.restore(7,12000,1000000,read,write) && !p.has_applied && yaw==30.);
        yaw=100.;
        assert(!reset.restore(7,11000,1000000,read,write));
        assert(!reset.has_applied && !reset.lead.yaw && !reset.pcm && yaw==100.);
        double confidence=0;
        assert(adaptive_velocity(32,32,.004,.008,.008,confidence)==8000.);
        assert(adaptive_velocity(32,32,.004,.013,.008,confidence)==0.);
    }
    {
        r2w::StreamlineAxis axis;
        const float steep[]={0,-.8660254f,.5f};
        const float pole[]={1,0,0}, clearZ[]={.99619f,.08716f,0}, clearY[]={0,0,1};
        axis.update(pole,steep,0);
        assert(axis.update(clearZ,steep,0)==2);
        for(int i=0;i<7;++i) assert(axis.update(clearY,steep,0)==2);
        assert(axis.update(clearY,steep,0)==1);
        axis.reset();
        assert(axis.update(clearZ,steep,0)==2);
        assert(axis.update(pole,steep,2)==2);
    }
    {
        r2w::s2frames::Owners owners;
        owners.enable(true);
        assert(!owners.owns(0));
        owners.present(false,false,0);
        const auto laser=owners.capture(), sight=owners.capture();
        assert(laser && laser==sight);
        owners.present(false,false,0);
        assert(owners.lookup(false,0)==laser && !owners.owns(laser));
        owners.present(false,true,0);
        assert(!owners.capture() && !owners.lookup(false,0));
        owners.present(true,true,99);
        r2w::s2frames::Recording no_marker, delayed, unrelated, current;
        no_marker.bind(owners);
        owners.begin(100);
        assert(!no_marker.matched(owners)); // never borrow a later marker
        delayed.bind(owners);
        unrelated.bind(owners); // non-candidate, no matching draw
        current.bind(owners);
        assert(current.matched(owners)==owners.capture());
        const auto older=owners.capture();
        owners.begin(100);
        assert(older && owners.owns(older));
        owners.begin(101);
        const auto newer=owners.capture();
        assert(!delayed.matched(owners)); // RT bound in 100, first eligible draw in 101
        delayed.bind(owners);
        assert(!delayed.matched(owners)); // rebind must not relabel the old list
        assert(!current.matched(owners));
        unrelated.bind(owners);
        assert(unrelated.matched(owners)==newer);
        delayed={}; // Reset permits a new recording
        delayed.bind(owners);
        assert(delayed.matched(owners)==newer);
        owners.begin(100); // late constants must not relabel an already open list
        assert(newer && newer!=older && !owners.owns(older) && owners.owns(newer));
        owners.present(true,true,100);
        assert(owners.lookup(true,100)==older && owners.owns(newer));
        owners.present(true,true,101);
        assert(owners.lookup(true,101-1)==older && owners.lookup(true,101)==newer);
        assert(!owners.capture() && !owners.lookup(true,102));
        owners.reset();
        assert(!owners.lookup(true,101));
        owners.present(true,true,0xfffffffeu);
        owners.begin(0xffffffffu);
        owners.begin(0);
        assert(owners.lookup(true,0) && owners.lookup(true,0xffffffffu));
        owners.enable(false);
        assert(!owners.capture() && !owners.lookup(true,0));
    }

    // ScopeZoomPause hysteresis, invalid FOV guard, disable, and reset.
    {
        constexpr float kD2R = 3.14159265358979323846f / 180.0f;
        r2w::ScopeZoomPause sp{};
        assert(!sp.update(true, 60.0f * kD2R, 25.0f));
        assert(!sp.update(true, 25.5f * kD2R, 25.0f));
        // Drops below 25 deg limit -> enters paused.
        assert(sp.update(true, 24.0f * kD2R, 25.0f));
        // Stays paused inside the 2 deg hysteresis band [25, 27).
        assert(sp.update(true, 25.5f * kD2R, 25.0f));
        assert(sp.update(true, 26.9f * kD2R, 25.0f));
        // Exits paused once VFOV reaches limit + 2 deg.
        assert(!sp.update(true, 27.0f * kD2R, 25.0f));
        // Re-enters paused at 15 deg, then clears immediately when disabled or on invalid FOV.
        assert(sp.update(true, 15.0f * kD2R, 25.0f));
        assert(!sp.update(false, 15.0f * kD2R, 25.0f));
        assert(sp.update(true, 15.0f * kD2R, 25.0f));
        assert(!sp.update(true, 0.0f, 25.0f));
        assert(sp.update(true, 15.0f * kD2R, 25.0f));
        sp.reset();
        assert(!sp.paused);

        // Both presentation paths publish the same pause for camera and reticle hooks.
        using namespace r2w;
        assert(update_scope_pause(true, 20*kD2R, 25) && scope_zoom_paused());
        s2ahead::configure(100, 1000, 1000);
        s2ahead::pvr.lead.yaw = 0.1;
        s2ahead::pvr.has_applied = true;
        s2ahead::configure(scope_zoom_paused() ? 0 : 100, 1010, 1000);
        assert(!s2ahead::percent.load() && !s2ahead::pvr.lead.yaw && s2ahead::pvr.has_applied);
        s2ahead::pvr = {};
        assert(update_scope_pause(true, 26*kD2R, 25));
        assert(!update_scope_pause(true, 28*kD2R, 25) && !scope_zoom_paused());
        assert(update_scope_pause(true, 18*kD2R, 25));
        g_scope_zoom_paused.store(false); // skip or teardown also clears hysteresis
        assert(!update_scope_pause(true, 26*kD2R, 25));
        assert(update_scope_pause(true, 18*kD2R, 25));
        assert(!update_scope_pause(true, 0, 25) && !scope_zoom_paused());
        assert(!update_scope_pause(false, 18*kD2R, 25));
    }
}
