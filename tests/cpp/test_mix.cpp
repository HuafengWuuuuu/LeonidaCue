#include "mix_probe.hpp"
#include <cassert>
#include <iostream>
using namespace voice;
int main(){
    Block<0x600> v{};
    Block<12> masks{};
    auto put=[](auto& block,U offset,auto value){
        std::memcpy(block.bytes.data()+offset,&value,sizeof value);
    };
    put(v,21,B(1));
    put(masks,4,U(1));
    assert(!alternateCandidate(v,masks));
    put(masks,8,U(1));
    assert(alternateCandidate(v,masks));
    put(v,21,B(2));
    assert(!alternateCandidate(v,masks));
    put(masks,8,U(0x60));
    put(v,6*24+21,B(1));
    assert(!alternateCandidate(v,masks));
    put(v,5*24+21,B(1));
    assert(alternateCandidate(v,masks));

    P ring=0x70000,input=0x40000;
    U offset=4352;
    Meter history{};
    std::array<std::int16_t,4608> wave{};
    auto read=[&](P p,auto& out){
        if(p==input+0x5e0&&sizeof(out)==8){std::memcpy(&out,&ring,8);return true;}
        if(p==input+0x5e8&&sizeof(out)==4){std::memcpy(&out,&offset,4);return true;}
        if(p<ring||p-ring+sizeof(out)>sizeof(wave))return false;
        std::memcpy(&out,reinterpret_cast<char*>(wave.data())+p-ring,sizeof(out));return true;
    };
    auto at=[&](P now,P serial=1){return measure(input,serial,now,ring,offset,history,read,true);};
    assert(at(100).rms<0);
    for(int i=4352;i<4608;i++)wave[i]=(i&1)?-16384:16384;
    offset=0;
    auto full=at(145);
    assert(std::abs(full.rms-.5)<.0001 && full.peak==full.rms);
    assert(std::abs(full.first-257.0/512)<1e-6);
    assert(std::abs(full.second-257.0*513/(6*256*256))<1e-6);
    assert(at(170).rms<0);
    offset=256;
    assert(at(210).rms==0);
    offset=512;wave[300]=32767;
    auto impulse=at(260);
    assert(impulse.peak==1&&impulse.rms==.0625f);
    assert(impulse.first==45.f/256 && impulse.second==impulse.first*impulse.first);
    offset=768;assert(at(300,2).rms<0);
    offset=1024;assert(at(400,2).rms<0);
    offset=1025;assert(at(450,2).rms<0);
    assert(measure(input,2,470,ring,1280,history,read).rms<0);
    std::cout<<"PASS input meter: wrap, silence, impulse, stall, reuse, gap, torn snapshot\n";
}
