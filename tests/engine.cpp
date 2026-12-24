#include "../src/engine.hpp"
#include <cstdlib>
#include <cstdio>
using namespace sg;
#define CHECK(cond) do{ if(!(cond)){std::fprintf(stderr,"failure at %d\n",__LINE__);return 1;} }while(0)
int main(){
    Config c; c.start=1000*ms;
    c.rate=c.regularity=100;
    int all=0;
    for(int i=0;i<1000;i++){
        auto e=event(c,c.start+240*ms*i);
        CHECK(e.next-e.begin==240*ms);
        for(int groupMask:{7,24,96,896}) {
            int x=e.effects&groupMask;
            CHECK((x&(x-1))==0);
        }
        CHECK((e.effects&Visual)&&(e.effects&Sound));
        all|=e.effects;
    }
    CHECK(all==All);
    c.regularity=0;
    auto t=event(c,c.start-1).next;
    auto initial=t;
    int varied=0;
    for(int i=0;i<1000;i++){
        auto e=event(c,t);
        CHECK(e.begin==t && e.end<e.next);
        if(e.next-t!=240*ms) ++varied;
        t=e.next;
    }
    CHECK(varied && std::abs(t-initial-240000*ms)<240*ms);
    c.regularity=100;
    for(int m=1;m<=Crush;m*=2){
        c.mask=m;
        CHECK(event(c,c.start).effects==m);
        Audio a;a.prepare(48000,2);
        std::vector<float> x(24000),y;
        for(int j=0;j<24000;j++) x[j]=float(j%1777)/1777.f;
        auto orig=x; y=x;
        float *planes[]={x.data(),y.data()};
        a.run(planes,24000,c.start-200*ms,c);
        CHECK(x==y);
        CHECK((x!=orig)==bool(m&Sound));
        CHECK(std::equal(x.begin(),x.begin()+9600,orig.begin()));
        CHECK(x[21000]==orig[21000]);
        if(m==Gate) CHECK(x[11000]==0);
        if(m==Back) CHECK(x[11000]==orig[8199]);
        if(m==Repeat) CHECK(x[11000]==orig[9080]);
    }
}
