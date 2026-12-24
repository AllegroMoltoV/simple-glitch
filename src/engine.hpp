// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sg {
enum Mask { Stutter=1, Freeze=2, Reverse=4, Shift=8, Block=16, RGB=32, Poster=64,
            Repeat=128, Gate=256, Back=512, Crush=1024, Visual=127, Sound=1920, All=2047 };
constexpr int64_t ms=1000000;
struct Config {
    int rate=35, regularity=40, mask=All;
    uint32_t seed=0;
    int64_t start=0;
};
struct Event {
    int64_t begin=0, end=0, next=0;
    int effects=0;
    uint32_t random=0;
};
inline uint32_t draw(uint32_t s)
{
    s ^= s >> 16; s *= 0x7feb352dU;
    s ^= s >> 15; s *= 0x846ca68bU;
    return s ^ (s >> 16);
}
inline int pick(int bits,uint32_t v)
{
    int count=0;
    for(int i=bits;i;i&=i-1) ++count;
    if(!count) return 0;
    for(int n=int(v%count);n;--n) bits&=bits-1;
    return bits & -bits;
}
inline int group(int enabled, std::initializer_list<int> categories, uint32_t seed)
{
    int result=0;
    for(int cat:categories){
        seed=draw(seed+1);
        if(seed&1) result |= pick(enabled & cat,seed>>1);
    }
    return result ? result : pick(enabled,draw(seed+1));
}
// 各区間内で発生時刻だけを動かす。呼び出し順とフレーム落ちに抽選結果が左右されない。
inline Event event(const Config &c,int64_t t)
{
    const int64_t interval=int64_t(6000.0*ms*std::pow(0.04,c.rate/100.0));
    auto when=[&](int64_t k){
        auto jitter=draw(uint32_t(k)^c.seed)%10001;
        return c.start+k*interval+interval*(100-c.regularity)*jitter*3/4000000;
    };
    int64_t k=t<c.start ? 0 : (t-c.start)/interval;
    if(when(k)>t) --k;
    if(k<0) return {0,0,when(0),0,0};
    auto r=draw(uint32_t(k)+c.seed+7919u);
    auto b=when(k), n=when(k+1);
    int fx=group(c.mask&Visual,{7,24,96},r)|group(c.mask&Sound,{896,1024},draw(r));
    return {b,std::min(n-8*ms,b+(150+r%86)*ms),n,fx,r};
}

class Audio {
    int hz=0, channels=0, size=0, pos=0, available=0;
    int64_t expected=0;
    std::vector<float> history;
    std::array<float,8> held{},last{};
    int oldLag=0;
    int64_t lastBegin=-1;
public:
    void reset(){available=pos=oldLag=0;expected=0;lastBegin=-1;}
    void prepare(int rate,int count){
        hz=rate; channels=std::min(8,count);
        size=hz/2+4;
        history.resize(size*channels);
        reset();
    }
    void run(float **planes,int frames,int64_t time,const Config &c){
        if(!hz || !channels || !(c.mask&Sound)){reset();return;}
        // Match the timestamp smoothing in libobs source_output_audio_data.
        constexpr int64_t smooth=70*ms;
        if(expected && std::abs(time-expected)<smooth) time=expected;
        else reset();
        expected=time+int64_t(frames)*1000000000/hz;
        Event e=event(c,time);
        const int fade=std::max(1,hz/500);
        for(int i=0;i<frames;i++){
            int64_t t=time+int64_t(i)*1000000000/hz;
            if(t>=e.next) e=event(c,t);
            int fx=t<e.end? e.effects&Sound : 0;
            int elapsed=fx?int(((t-e.begin)*hz+500000000)/1000000000):0;
            int cycle=hz/25;
            int lag=0;
            if(fx&Back) lag=2*elapsed+1;
            if(fx&Repeat) lag=cycle*(1+elapsed/cycle);
            if(lag>available) lag=0;
            float wet=fx?std::min({1.f,float(elapsed)/fade,float(e.end-t)/float(2*ms)}):0.f;
            bool jump=(fx&Repeat) && lag && (oldLag!=lag || lastBegin!=e.begin);
            for(int ch=0;ch<channels;ch++){
                if(!planes[ch]) continue;
                auto *buf=history.data()+ch*size;
                float in=planes[ch][i];
                buf[pos]=in;
                float v=(fx&Gate)?0.f:buf[(pos+size-lag)%size];
                if(jump) last[ch]=buf[(pos+size-1-oldLag)%size];
                if((fx&Repeat) && lag && elapsed%cycle<fade && elapsed>=cycle)
                    v=last[ch]+(v-last[ch])*(float(elapsed%cycle)/fade);
                if(fx&Crush){
                    if(elapsed%6==0 || lastBegin!=e.begin) held[ch]=std::round(v*64.f)/64.f;
                    v=held[ch];
                }
                if(fx) planes[ch][i]=wet==1.f?v:in+(v-in)*wet;
            }
            lastBegin=e.begin;
            oldLag=lag;
            pos=(pos+1)%size;
            available=std::min(size-1,available+1);
        }
    }
};
} // namespace sg
