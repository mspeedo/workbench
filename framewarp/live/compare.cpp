#include "baseline.h"
#include "abi.h"
#include <cassert>
#include <cstdio>
#include <dlfcn.h>
#include <random>
int main(int argc, char** argv) {
 assert(argc==2);
 auto lib=dlopen(argv[1],RTLD_NOW);assert(lib);
 auto query=(FWQuery)dlsym(lib,"FrameWarpQuery");FWApi api{};
 assert(query && query(FW_ABI,sizeof(api),&api));
 std::mt19937 rng(541);
 r2w::BurstPacer old{};FWBurstPacer curr{};
 r2w::PanSample past{}; FWPanSample last{};
 int64_t now=1000000;unsigned checks=0;
 for(unsigned g=0;g<20000;g++) {
  unsigned n=g%200<100?4:6;
  auto pre=now;
  for(unsigned i=0;i<n;i++) {
   bool cont=(g||i) && (g%100||i) && (g%233||i);
   int64_t dt=16000/n;
   now+=rng()%6000+(g%101==0&&i==0?42000:0);
   auto a=r2w::burst_pace_deadline(old,g,i,n,now,dt,1000000);
   auto b=api.pace(&curr,g,i,n,now,dt,1000000);
   assert(a==b && curr.active==old.active && curr.period_ema==old.period_ema);
   r2w::PanSample p{};FWPanSample q{};
   p.marker=q.marker=pre;
   p.remaining_yaw=q.remaining_yaw=.02f*i;
   p.remaining_pitch=q.remaining_pitch=-.01f*i;
   FWFreshMouse m{pre,g*3,g*2,.03f,.02f,.0031f,.0019f,1};
   bool first=cont && !i;
   assert(r2w::aim_clock_step(p,past,cont,now,dt,1000000,i,n,1000,20));
   if(cont){
    p.step_x=first?p.remaining_yaw/(n-1):past.remaining_yaw-p.remaining_yaw;
    p.step_y=first?p.remaining_pitch/(n-1):past.remaining_pitch-p.remaining_pitch;
   } else if(!i){p.step_x=p.remaining_yaw/(n-1);p.step_y=p.remaining_pitch/(n-1);}
   r2w::reconcile_marker_bias(p,past,cont,first,m.x,m.y,m.group_yaw,m.group_pitch,true,.001f,.001f,n);
   assert(api.smooth(&q,&last,cont,first,now,dt,1000000,i,n,1000,20,&m,.001f,.001f));
   assert(p.step_x==q.step_x && p.step_y==q.step_y && p.bias_x==q.bias_x && p.bias_y==q.bias_y && p.aim_time==q.aim_time && p.period_ema==q.period_ema);
   past=p;last=q;checks++;
  }
 }
 printf("%u synthetic 4x/6x samples matched production\n", checks);
 dlclose(lib);
}
