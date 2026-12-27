#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <limits>
#include <mutex>
#include <thread>
#include <utility>

namespace lc {
namespace detail {
// Context leases are thread-affine. A callback can reenter shutdown across
// roles, including through a callback that uses a different ContextGate.
inline thread_local unsigned contextCallbackDepth{};
}

// The controller serializes start/close. Registration is unconditional;
// a rejected entrant still balances its count before returning.
class DecoupledGate {
public:
    using Word=std::uintptr_t;
    using Clock=std::chrono::steady_clock;

    class Lease {
    public:
        Lease()=default;
        Lease(const Lease&)=delete;
        Lease& operator=(const Lease&)=delete;
        Lease(Lease&& other) noexcept:
            gate(std::exchange(other.gate,nullptr)),version(other.version),value(other.value){}
        ~Lease(){release();}
        void release() noexcept{
            if(auto owner=std::exchange(gate,nullptr))owner->inFlight.fetch_sub(1);
        }
        explicit operator bool()const noexcept{return gate!=nullptr;}
        bool current()const noexcept{return gate&&gate->current()==version;}
        Word generation()const noexcept{return version;}
        Word payload()const noexcept{return value;}
    private:
        friend class DecoupledGate;
        Lease(DecoupledGate& owner,Word epoch,Word data) noexcept:
            gate(&owner),version(epoch),value(data){}
        DecoupledGate* gate{};
        Word version{},value{};
    };

    Word current()const noexcept{return generation.load();}
    bool start(Word value) noexcept{return start(value,[]{});}
    template<class Prepare> bool start(Word value,Prepare&& prepare) noexcept{
        const auto closed=current();
        if((closed&1)||closed>=std::numeric_limits<Word>::max()-1||inFlight.load())return false;
        prepare();
        payload.store(value,std::memory_order_relaxed);
        generation.store(closed+1);
        return true;
    }
    void close() noexcept{
        const auto open=current();
        if(open&1)generation.store(open+1);
    }
    Lease enter() noexcept{
        // A counted entrant that confirms an open generation precedes the
        // close in the same atomic order as the controller's drain check.
        const auto epoch=current();
        inFlight.fetch_add(1);
        const auto value=payload.load(std::memory_order_relaxed);
        if((epoch&1)&&current()==epoch)return Lease(*this,epoch,value);
        inFlight.fetch_sub(1);
        return {};
    }
    bool drain(Clock::duration limit=std::chrono::milliseconds(50)) const{
        const auto deadline=Clock::now()+limit;
        while(inFlight.load()){
            if(Clock::now()>=deadline)return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return true;
    }
    bool restart(Word value){return restart(value,[]{});}
    template<class Prepare> bool restart(Word value,Prepare&& prepare){
        const auto deadline=Clock::now()+std::chrono::milliseconds(5);
        do{
            if(start(value,prepare))return true;
            if(current()&1)return false;
            std::this_thread::yield();
        }while(Clock::now()<deadline);
        return false;
    }
private:
    static_assert(std::atomic<Word>::is_always_lock_free);
    alignas(64) std::atomic<Word> generation{};
    alignas(64) std::atomic<Word> inFlight{};
    alignas(64) std::atomic<Word> payload{};
};
static_assert(sizeof(DecoupledGate)==3*64);

// Stable storage indexed by an opaque registration identity. In particular,
// a late callback never dereferences its user argument as a pointer.
template<class T> class ContextGate {
    using Id=std::uintptr_t;
    struct Slot {
        Id id{};
        T* object{};
        unsigned inFlight{};
        unsigned role{};
        bool open{};
    };
    inline static std::mutex mutex;
    inline static std::condition_variable drained;
    inline static std::array<Slot,32> slots{};
    inline static Id sequence{};
    static Slot* find(Id id){
        if(id)for(auto& slot:slots)if(slot.id==id)return &slot;
        return nullptr;
    }
public:
    using Clock=std::chrono::steady_clock;
    static Clock::time_point deadline(){return Clock::now()+std::chrono::milliseconds(100);}

    class Lease {
    public:
        Lease()=default;
        Lease(const Lease&)=delete;
        Lease& operator=(const Lease&)=delete;
        Lease(Lease&& other) noexcept:slot(std::exchange(other.slot,nullptr)){}
        ~Lease(){
            if(!slot)return;
            --detail::contextCallbackDepth;
            std::lock_guard lock(mutex);
            if(!--slot->inFlight&&!slot->open)drained.notify_all();
        }
        explicit operator bool()const noexcept{return slot!=nullptr;}
        T* operator->()const noexcept{return slot->object;}
        T& operator*()const noexcept{return *slot->object;}
    private:
        friend class ContextGate;
        explicit Lease(Slot& bound):slot(&bound){++detail::contextCallbackDepth;}
        Slot* slot{};
    };
    static Lease enter(void* user,unsigned role=0) noexcept try{
        std::lock_guard lock(mutex);
        auto slot=find(reinterpret_cast<Id>(user));
        if(!slot||!slot->open||slot->role!=role)return {};
        ++slot->inFlight;
        return Lease(*slot);
    }catch(...){return {};}
    static void* start(T& object,unsigned role=0){
        std::lock_guard lock(mutex);
        if(sequence==std::numeric_limits<Id>::max())return nullptr;
        for(auto& slot:slots)if(!slot.id){
            slot={++sequence,&object,0,role,true};
            return reinterpret_cast<void*>(slot.id);
        }
        return nullptr;
    }
    static void close(void* user){
        std::lock_guard lock(mutex);
        if(auto slot=find(reinterpret_cast<Id>(user)))slot->open=false;
    }
    static bool drain(void* user,Clock::time_point until){
        std::unique_lock lock(mutex);
        const auto id=reinterpret_cast<Id>(user);
        auto idle=[&]{
            auto slot=find(id);
            return !slot||!slot->inFlight;
        };
        if(detail::contextCallbackDepth)return idle();
        return drained.wait_until(lock,until,idle);
    }
    static void retire(void* user){
        std::lock_guard lock(mutex);
        if(auto slot=find(reinterpret_cast<Id>(user));slot&&!slot->open&&!slot->inFlight)
            *slot={};
    }
};

// Owns one host registration. A failed detach is terminal and the caller
// must retain the callback owner. Host functions run without either mutex.
template<class T,class Handle,unsigned Role=0> class ContextRegistration {
    using Gate=ContextGate<T>;
public:
    bool connected()const noexcept{return connected_.load();}
    template<class Register> bool attach(T& owner,Register&& registerHost){
        void* token;
        {
            std::lock_guard lock(mutex);
            if(sealed||busy||user)return false;
            user=token=Gate::start(owner,Role);
            if(!token)return false;
            busy=true;
        }
        Handle next{};
        bool accepted=false,uncertain=false;
        try{accepted=registerHost(token,&next);}
        catch(...){uncertain=true;}
        std::lock_guard lock(mutex);
        busy=false;
        handle=next;
        registered=accepted;
        retained|=uncertain;
        if(!accepted||sealed)Gate::close(user);
        if(!accepted&&!retained){
            // A host can call back synchronously even on a rejected register.
            // Reap an idle slot immediately, never discard an active one.
            if(Gate::drain(user,Gate::Clock::now())){
                Gate::retire(user);
                user=nullptr;
            }else retained=true;
        }
        connected_=accepted&&!sealed;
        return connected();
    }
    void close(){
        std::lock_guard lock(mutex);
        sealed=true;
        connected_=false;
        Gate::close(user);
    }
    bool drain(typename Gate::Clock::time_point until){
        void* token;
        {
            std::lock_guard lock(mutex);
            if(busy){retained=true;return false;}
            token=user;
        }
        if(Gate::drain(token,until))return true;
        std::lock_guard lock(mutex);
        retained=true;
        return false;
    }
    template<class Unregister> bool detach(Unregister&& unregisterHost){
        Handle old{};
        bool attached;
        {
            std::lock_guard lock(mutex);
            if(!sealed||busy||retained)return false;
            if(!Gate::drain(user,Gate::Clock::now())){retained=true;return false;}
            attached=registered;
            old=handle;
            busy=true;
        }
        bool removed=!attached;
        try{if(attached)removed=unregisterHost(old);}
        catch(...){}
        std::lock_guard lock(mutex);
        busy=false;
        retained|=!removed;
        if(retained)return false;
        Gate::retire(user);
        user=nullptr;
        registered=false;
        return true;
    }
private:
    std::mutex mutex;
    void* user{};
    Handle handle{};
    std::atomic_bool connected_{};
    bool sealed{},busy{},registered{},retained{};
};
}
