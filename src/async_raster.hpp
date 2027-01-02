#pragma once
#include "hud.hpp"
#include <atomic>
#include <condition_variable>
#include <list>
#include <mutex>
#include <thread>

namespace caption {
class RasterWorker {
    struct Key {
        Line line;
        float px;
        int limit,align;
        TypefaceBinding type;
        unsigned fontRevision;
        std::optional<Layer::WarpStyle> warp;

        bool matches(const Line& other,float size,int width,int justify,const TypefaceBinding& font,
                     unsigned revision)const{
            return px==size&&limit==width&&align==justify&&fontRevision==revision&&
                type.sameRaster(font)&&line.samePixels(other);
        }
    };
    struct Request {Key key;uint64_t generation;};
    struct Ready {Key key;Layer::RasterResult result;};
    using Prepared=std::shared_ptr<const Ready>;

public:
    explicit RasterWorker(std::atomic_bool& idle):idle(idle){}
    ~RasterWorker(){stop();}

    bool start(){
        std::lock_guard guard(mutex);
        return !stopped&&startLocked();
    }
    void stop(){
        std::lock_guard guard(lifecycle);
        {
            std::lock_guard lock(mutex);
            if(!stopped)current.fetch_add(1);
            stopped=true;
        }
        wake.notify_one();
        if(thread.joinable())thread.join();
        std::lock_guard lock(mutex);
        queue.clear();
        ready.clear();
        readyBytes=0;
    }
    uint64_t generation()const{return current.load();}
    void invalidate(){
        std::list<Request> obsolete;
        std::list<Prepared> expired;
        {
            std::lock_guard guard(mutex);
            current.fetch_add(1);
            obsolete.splice(obsolete.begin(),queue);
            expired.splice(expired.begin(),ready);
            readyBytes=0;
        }
    }
    void setProfiling(bool value){profiling=value;}
    HudStats takeStats(){
        std::lock_guard guard(mutex);
        return std::exchange(stages,{});
    }

    class Frame : public Layer::RasterSource {
    public:
        Frame(RasterWorker& worker,uint64_t generation,unsigned revision):
            worker(worker),generation(generation),revision(revision){}
        std::optional<Layer::RasterResult> get(const Line& line,float px,int limit,int align,
                                               const TypefaceBinding& type)override{
            return getPrepared(line,px,limit,align,type,{});
        }
        std::optional<Layer::RasterResult> getWarp(const Line& line,float px,int limit,int align,
                                                   const TypefaceBinding& type,Layer::WarpStyle style)override{
            return getPrepared(line,px,limit,align,type,style);
        }
    private:
        std::optional<Layer::RasterResult> getPrepared(const Line& line,float px,int limit,int align,
                                                       const TypefaceBinding& type,
                                                       std::optional<Layer::WarpStyle> style){
            if(generation!=worker.generation())return {};
            // A terminal rejection for input too large to keep in the queue.
            if(line.text.size()>Layer::maxRasterText||line.next.size()>Layer::maxRasterText)
                return Layer::RasterResult{.tooWide=style.has_value()};
            auto match=[&](const Key& key){
                return key.warp==style&&key.matches(line,px,limit,align,type,revision);
            };
            for(const auto& entry:acquired)if(match(entry->key))return entry->result;
            auto entry=worker.acquire(match,line,px,limit,align,type,revision,generation,style);
            if(!entry)return {};
            const size_t cost=bytes(*entry);
            if(acquired.size()<entryLimit&&cost<=cacheByteLimit-acquiredBytes){
                acquired.push_back(entry);
                acquiredBytes+=cost;
            }
            return entry->result;
        }
        RasterWorker& worker;
        uint64_t generation;
        unsigned revision;
        std::vector<Prepared> acquired;
        size_t acquiredBytes{};
    };

private:
#ifdef LC_TEST
    friend struct RasterWorkerTest;
    bool (*beforeRaster)(){};
#endif
    static constexpr size_t entryLimit=96;
    static constexpr size_t cacheByteLimit=64*1024*1024;
    std::atomic_bool& idle;
    std::atomic<uint64_t> current{};
    std::atomic_bool profiling{};
    std::mutex lifecycle,mutex;
    std::condition_variable wake;
    bool stopped{};
    std::thread thread;
    std::list<Request> queue;
    const Request* active{}; // Owned by run() until it publishes or discards the result.
    std::list<Prepared> ready;
    size_t readyBytes{};
    HudStats stages{};

    bool startLocked(){
        if(thread.joinable())return true;
        try{thread=std::thread([this]{run();});}
        catch(...){return false;}
        return true;
    }

    template<class Match>
    Prepared acquire(Match match,const Line& line,float px,int limit,int align,
                     const TypefaceBinding& type,unsigned revision,uint64_t generation,
                     std::optional<Layer::WarpStyle> style){
        std::unique_lock guard(mutex,std::try_to_lock);
        if(!guard||stopped||generation!=current.load())return {};
        for(auto it=ready.begin();it!=ready.end();++it)if(match((*it)->key)){
            ready.splice(ready.begin(),ready,it);
            return *it;
        }
        if(active&&active->generation==generation&&match(active->key))return {};
        for(const auto& request:queue)
            if(request.generation==generation&&match(request.key))return {};
        if(queue.size()<entryLimit){
            queue.push_back({{line,px,limit,align,type,revision,style},generation});
            if(!startLocked()){
                queue.pop_back();
                return {};
            }
            wake.notify_one();
        }
        return {};
    }
    static size_t bytes(const Ready& entry){
        const auto& result=entry.result;
        return sizeof entry+sizeof(wchar_t)*(entry.key.line.text.capacity()+entry.key.line.next.capacity())+
            (result.image?result.image->data.capacity():0)+
            (result.warp?result.warp->texels.capacity()*sizeof(lyrics3d::WarpSource::Texel):0);
    }
    void run(){
        Bitmap bitmap;
        unsigned bitmapRevision{};
        for(;;){
            std::list<Request> work;
            {
                std::unique_lock guard(mutex);
                wake.wait(guard,[&]{return stopped||!queue.empty();});
                if(stopped)return;
                work.splice(work.begin(),queue,queue.begin());
                active=&work.front();
            }
            auto& request=work.front();
            const auto& key=request.key;
            HudStats stats{};
            std::list<Prepared> completed,evicted;
            try{
                if(bitmapRevision!=key.fontRevision){
                    // A reloaded face can have the same family name as the old file.
                    bitmap.clear();
                    bitmapRevision=key.fontRevision;
                }
                Layer::RasterResult result{};
#ifdef LC_TEST
                if(!beforeRaster||beforeRaster())
#endif
                {
                    auto* profile=profiling.load()?&stats:nullptr;
                    result=key.warp?Layer::rasterizeWarp(bitmap,key.line,key.px,key.limit,key.align,key.type,
                                                         *key.warp,profile):
                        Layer::rasterize(bitmap,key.line,key.px,key.limit,key.align,key.type,profile);
                }
                if(result.image||result.warp||result.tooWide)
                    completed.push_back(std::make_shared<Ready>(Ready{key,std::move(result)}));
            }catch(...){
                // An allocation failure leaves the request eligible for retry.
            }
            std::lock_guard guard(mutex);
            active=nullptr;
            if(stopped)return;
            // These stages measure worker CPU preparation separately from hud_us.
            stages.layoutUs+=stats.layoutUs;
            stages.gdiUs+=stats.gdiUs;
            stages.downsampleUs+=stats.downsampleUs;
            stages.outlineUs+=stats.outlineUs;
            if(request.generation!=current.load()||completed.empty())continue;
            readyBytes+=bytes(*completed.front());
            ready.splice(ready.begin(),completed);
            while(ready.size()>entryLimit||readyBytes>cacheByteLimit){
                readyBytes-=bytes(*ready.back());
                evicted.splice(evicted.begin(),ready,std::prev(ready.end()));
            }
            idle=false;
        }
    }
};
}
