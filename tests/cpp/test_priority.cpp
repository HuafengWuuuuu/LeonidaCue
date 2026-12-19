#include "native_priority.hpp"
#include <cassert>
#include <cstdio>
using namespace voice;
int main(){
    Block<0x300> m;
    auto put=[&](U off,auto v){std::memcpy(m.bytes.data()+off,&v,sizeof v);};
    P base=0x140000000,manager=0x200000;
    auto rd=[&](P a,auto& out){
        if(a==base+0xab7eca0&&sizeof(out)==8){std::memcpy(&out,&manager,8);return true;}
        if(a<manager||a-manager+sizeof(out)>m.bytes.size())return false;
        std::memcpy(&out,m.bytes.data()+a-manager,sizeof out);return true;
    };
    put(4,1u);put(8,2u);put(12,2u);put(16,manager+0x250);
    put(0x250,41u);put(0x254,42u);put(0x114,1u);put(0x120,43u);
    auto n=inspect(base,rd,{41});
    assert(n.visible==1&&n.pending==1);
    assert(inspect(base,rd,{41,42,43}).clear());
    put(0x140,0x636261u);put(0x14f,B(0x83));
    Lines lines;
    n=inspect(base,rd,{41},&lines);
    assert(lines.contains("abc"));
    CueGate exact;
    assert(exact.evaluate(n,lines,"abc",true,true,true,true)==Decision::hide);
    assert(exact.evaluate({0,0},{},"abc",true,true,true,true)==Decision::hide);
    put(12,3u);assert(inspect(base,rd).visible==-1);
    Native free{0,0},pending{0,1};
    CueGate speech,music,same,quiet;
    assert(speech.update(free,false,false,true,true,true)==Decision::show);
    assert(speech.update(free,false,false,true,true,true)==Decision::retain);
    assert(speech.update(pending,false,false,true,true,true)==Decision::retire);
    assert(speech.update(free,false,false,true,true,true)==Decision::hide);
    assert(music.update(n,true,false,true,true,true)==Decision::hide);
    assert(music.update(free,true,false,true,true,true)==Decision::show);
    assert(music.update(free,true,false,false,true,true)==Decision::retire);
    assert(same.update(n,true,true,true,true,true)==Decision::hide);
    assert(same.update(free,true,false,true,true,true)==Decision::hide);
    assert(quiet.update(free,false,false,true,true,false)==Decision::hide);
    assert(quiet.update(free,false,false,true,false,true)==Decision::hide);
    assert(quiet.update({},false,false,true,true,true)==Decision::hide);
    puts("Native priority tests passed");
}
