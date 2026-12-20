#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "cp_fit.h"

// CPU side of the one-shot HDR sight measurement. No D3D dependencies.
namespace r2w::cp_native {
using cp_fit::half;
using cp_fit::wide;
constexpr int W=512,H=384;
constexpr unsigned bytes=W*H*8;
using RGB=std::array<float,3>;
using Gains=std::array<RGB,2>;
struct Pixel { uint16_t c[4]; };
struct Sample { RGB line{},glass{},target{}; };
struct Result {
    Gains scale{};
    unsigned blocks=0;
    float error=0,baseline=0;
    bool ok=false;
};
inline float nits(uint16_t h){
    static const auto lut=[]{
        std::array<float,15361> a{};
        for(int i=1;i<=15360;++i){
            const double p=std::pow(double(half(uint16_t(i))),32./2523.);
            a[i]=float(10000.*std::pow((std::max)(0.,p-3424./4096.)/(2413./128.-2392./128.*p),16384./2610.));
        }
        return a;
    }();
    return h<=15360?lut[h]:0.f;
}
inline float residual(const Sample& s,int j,const Gains& g){
    return s.target[j]-s.line[j]*g[0][j]-s.glass[j]*g[1][j];
}
// Robust joint fit in linear BT.2020. Hold out every fifth block, including
// samples of both layers, so a change must improve pixels outside the fit.
inline Result solve(const std::vector<Sample>& data,const Gains& prior,bool shared=false){
    Result out;out.blocks=unsigned(data.size());
    if(data.size()<20)return out;
    Gains fit=prior;
    for(int j=0;j<3;++j){
        for(int pass=0;pass<5;++pass){
            double xx=0,xy=0,yy=0,xz=0,yz=0;
            for(size_t i=0;i<data.size();++i){
                if(i%5==0)continue;
                const auto& s=data[i];
                const double x=s.line[j],y=s.glass[j],z=s.target[j];
                const double w=pass?1./(std::max)(1.,std::abs(double(residual(s,j,fit)))/(0.3+0.12*std::abs(z))):1.;
                xx+=w*x*x;xy+=w*x*y;yy+=w*y*y;xz+=w*x*z;yz+=w*y*z;
            }
            if(shared){
                // Same-shader scope layers can overlap or have only one emissive
                // component. Fit their combined light with one gain per channel.
                const double sum=xx+2*xy+yy;
                if(sum<1e-8)return out;
                fit[0][j]=fit[1][j]=float((xz+yz)/sum);
                continue;
            }
            const double det=xx*yy-xy*xy;
            if(xx<1e-8 || yy<1e-8 || det<0.015*xx*yy)return out;
            fit[0][j]=float((xz*yy-yz*xy)/det);
            fit[1][j]=float((yz*xx-xz*xy)/det);
        }
    }
    for(auto& g:fit){
        auto limits=std::minmax_element(g.begin(),g.end());
        if(!(*limits.first>=0.1f && *limits.second<=4000.f) || *limits.second>10.f * (*limits.first))return out;
    }
    double base=0,err=0,total=0;
    for(size_t i=0;i<data.size();i+=5){
        for(int j=0;j<3;++j){
            base+=std::abs(residual(data[i],j,prior));
            err+=std::abs(residual(data[i],j,fit));
            total+=std::abs(data[i].target[j]);
        }
    }
    if(total<2)return out;
    out.baseline=float(base/total);out.error=float(err/total);
    if(!(out.error<0.32f && err<base*0.95 && out.baseline-out.error>0.001f))return out;
    out.scale=fit;out.ok=true;return out;
}
// Bound CPU work per present without dropping samples or changing fit order.
struct Measurement {
    std::vector<Sample> samples;
    unsigned quiet=0,moved=0;
    int row=8;
    void reset(){samples.clear();quiet=moved=0;row=8;}
    bool advance(const Pixel* reference,const Pixel* clean,const Pixel* line,const Pixel* glass,
                 float sx,float sy,float dx,float dy,int rows=16){
    const int end=(std::min)(H-8,row+rows);
    // Spatial integration tolerates differences in the game's AA and post effects.
    for(int by=row;by<end;by+=8)for(int bx=8;bx<W-8;bx+=8){
        Sample s;
        float energy=0,delta=0;
        int valid=0;
        for(int y=by;y<by+8;++y)for(int x=bx;x<bx+8;++x){
            int k=y*W+x;
            const auto& a=reference[k];const auto& b=clean[k];
            if(a.c[3]>0x2800 || b.c[3]>0x2800)continue; // >3% HUD coverage
            float gx=(x+.5f)*sx+dx-.5f,gy=(y+.5f)*sy+dy-.5f;
            if(gx<0 || gy<0 || gx>=W-1 || gy>=H-1)continue;
            int ix=int(gx),iy=int(gy);
            const Pixel* v=glass?glass+iy*W+ix:nullptr;
            float u=gx-ix,t=gy-iy;
            float p[4],q[4];
            for(int j=0;j<4;++j){
                p[j]=half(line[k].c[j]);
                q[j]=v?((1-u)*half(v[0].c[j])+u*half(v[1].c[j]))*(1-t)
                    +((1-u)*half(v[W].c[j])+u*half(v[W+1].c[j]))*t:0.f;
            }
            const float open=1-std::clamp(p[3],0.f,1.f);
            const float through=open*(1-std::clamp(q[3],0.f,1.f));
            const RGB l=wide(p[0],p[1],p[2]),g=wide(q[0],q[1],q[2]);
            for(int j=0;j<3;++j){
                s.line[j]+=l[j];s.glass[j]+=open*g[j];
                energy+=std::abs(l[j])+std::abs(g[j]);
                s.target[j]+=nits(a.c[j])-through*nits(b.c[j]);
                delta+=std::abs(half(a.c[j])-half(b.c[j]));
            }
            ++valid;
        }
        if(valid<48)continue;
        if(energy<.0001f){
            ++quiet;if(delta>valid*3*.008f)++moved;
        }else if(energy>.01f){
            for(int j=0;j<3;++j){
                s.line[j]/=valid;s.glass[j]/=valid;s.target[j]/=valid;
            }
            samples.push_back(s);
        }
    }
    row=end;
    return row==H-8;
    }
    Result finish(const Gains& prior,bool scope)const{
    if(quiet<50 || moved*5>quiet)return {};
    auto result=solve(samples,prior);
    if(scope && !result.ok)return solve(samples,prior,true);
    return result;
    }
};
}

