#include "native_priority.hpp"
#include <cassert>
#include <cstdio>
using namespace voice;

struct StoryReader {
    static constexpr P base=0x140000000,manager=0x200000,heap=0x400000;
    Block<0x200> state;
    Block<8192> payload;
    unsigned batches{}, bytes{}, headerReads{}, managerReads{}, denied{};
    size_t readable=payload.bytes.size();
    bool shortBatch{}, movedRecord{}, movedManager{}, updatedPayload{};

    void set(size_t offset,auto value){
        std::memcpy(state.bytes.data()+offset,&value,sizeof(value));
    }

    template<class T> bool operator()(P address,T& value){
        if(address==base+0xab7eca0 && sizeof(T)==sizeof(P)){
            const P current=(++managerReads==2&&movedManager)?manager+0x1000:manager;
            std::memcpy(&value,&current,sizeof(current));
            return true;
        }
        if(address>=manager&&address-manager<=state.bytes.size()-sizeof(T)){
            std::memcpy(&value,state.bytes.data()+address-manager,sizeof(T));
            if(address==manager+0x140){
                ++headerReads;
                if(headerReads==1&&updatedPayload)payload.bytes[0]='n';
                if(headerReads==2&&movedRecord)reinterpret_cast<B*>(&value)[0]^=1;
            }
            return true;
        }
        if constexpr(sizeof(T)==1){
            ++bytes;
            if(address>=heap&&address-heap<readable){
                std::memcpy(&value,payload.bytes.data()+address-heap,1);
                return true;
            }
        }
        ++denied;
        return false;
    }

    bool operator()(P address,char* target,size_t size){
        ++batches;
        assert(size<=readable&&address>=heap&&address-heap<=readable-size);
        std::memcpy(target,payload.bytes.data()+address-heap,shortBatch?size-1:size);
        return !shortBatch;
    }

    void queued(size_t offset,H length,const std::string& text){
        set(0x114,1u);
        set(0x120,43u);
        set(0x140,heap+offset);
        set(0x148,length);
        set(0x14a,H(length+1));
        std::memcpy(payload.bytes.data()+offset,text.c_str(),text.size()+1);
    }
};

static void checkStoryReads(){
    const std::string text(96,'s');
    for(bool shortBatch : {false,true}){
        StoryReader reader;
        reader.shortBatch=shortBatch;
        reader.queued(0,96,text);
        auto read=[&](auto&&... args){return reader(args...);};
        Lines lines;
        assert(inspect(reader.base,read,{},&lines)==(Native{0,1}));
        assert(lines==Lines{text});
        assert(reader.batches==1&&reader.bytes==(shortBatch?97:0)&&reader.headerReads==2);
    }
    for(size_t offset : {3999u,4050u}){
        StoryReader reader;
        reader.queued(offset,96,text);
        auto read=[&](auto&&... args){return reader(args...);};
        Lines lines;
        assert(inspect(reader.base,read,{},&lines)==(Native{0,1}));
        assert(lines==Lines{text});
        assert(reader.batches==(offset==3999)&&reader.bytes==(offset==3999?0:97));
    }
    for(bool earlyNull : {false,true}){
        StoryReader reader;
        reader.queued(4050,96,text);
        reader.readable=4096;
        if(earlyNull)reader.payload.bytes[4052]=0;
        auto read=[&](auto&&... args){return reader(args...);};
        Lines lines;
        const auto state=inspect(reader.base,read,{},&lines);
        assert(state==(Native{0,1})&&lines.empty());
        assert(reader.batches==0&&reader.bytes==(earlyNull?3:47)&&reader.denied==!earlyNull);
        CueGate gate;
        assert(gate.evaluate(state,lines,text,true,true,true,true)==Decision::hide);
    }
    for(unsigned scenario=0;scenario<10;++scenario){
        StoryReader reader;
        reader.queued(0,96,text);
        switch(scenario){
        case 0: reader.payload.bytes[0]=0; break;
        case 1: reader.payload.bytes[96]='!'; break;
        case 2: reader.set(0x148,H(0)); break;
        case 3: reader.set(0x148,H(1025)); break;
        case 4: reader.set(0x14a,H(96)); break;
        case 5: reader.set(0x140,P(0)); break;
        case 6: reader.set(0x140,(std::numeric_limits<P>::max)()-50); break;
        case 7: reader.movedRecord=true; break;
        case 8: reader.movedManager=true; break;
        case 9: reader.set(0x140,P(0)); reader.set(0x14f,B(0x80)); break;
        }
        auto read=[&](auto&&... args){return reader(args...);};
        Lines lines{"stale"};
        assert(inspect(reader.base,read,{},&lines)==(scenario==8?Native{}:Native{0,1}));
        assert(lines.empty()&&reader.denied==0);
    }
    StoryReader reader;
    Lines lines;
    lineAt((std::numeric_limits<P>::max)()-15,reader,lines);
    assert(lines.empty()&&!reader.denied);
    reader.queued(0,96,text);
    reader.updatedPayload=true;
    auto read=[&](auto&&... args){return reader(args...);};
    assert(inspect(reader.base,read,{},&lines)==(Native{0,1}));
    assert(lines==Lines{"n"+text.substr(1)});
}

int main(){
    checkStoryReads();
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
