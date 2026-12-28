#include "lifecycle_gate.hpp"
#include "cue.hpp"
#include <cassert>
#include <cstdio>
#include <latch>

using namespace std::chrono_literals;

struct Owner {unsigned calls{};};
using Gate=lc::ContextGate<Owner>;
using Registration=lc::ContextRegistration<Owner,unsigned>;

static void contextCallbacks(){
    static Owner owner;
    void* old{};
    {
        Registration registration;
        assert(registration.attach(owner,[&](void* user,unsigned* handle){
            old=user;
            auto lease=Gate::enter(user);
            assert(lease&&!Gate::enter(nullptr)&&!Gate::enter(user,1));
            ++lease->calls;
            *handle=42;
            return true;
        }));
        registration.close();
        assert(registration.drain(Gate::deadline()));
        assert(registration.detach([&](unsigned handle){
            assert(handle==42&&!Gate::enter(old));
            return true;
        }));
    }
    Registration next;
    void* user{};
    assert(next.attach(owner,[&](void* token,unsigned* handle){
        user=token;*handle=42;
        assert(user!=old&&!Gate::enter(old)&&Gate::enter(user));
        auto throws=[&]{
            auto lease=Gate::enter(user);
            assert(lease);
            throw 1;
        };
        try{throws();}catch(int){}
        return true;
    }));
    assert(owner.calls==1);
    next.close();
    assert(next.drain(Gate::deadline()));
    assert(!next.detach([&](unsigned handle)->bool{
        assert(handle==42&&!Gate::enter(user));
        throw 2;
    }));
    assert(!next.attach(owner,[](void*,unsigned*){assert(false);return true;}));
    assert(!next.detach([](unsigned){assert(false);return true;}));

    Registration timeout;
    assert(timeout.attach(owner,[&](void* token,unsigned* handle){user=token;*handle=42;return true;}));
    std::latch leased(1),finish(1);
    std::thread callback([&]{
        auto lease=Gate::enter(user);
        assert(lease);
        leased.count_down();
        finish.wait();
        ++lease->calls;
    });
    leased.wait();
    timeout.close();
    assert(!Gate::enter(user)&&!timeout.drain(Gate::Clock::now()+2ms));
    assert(!timeout.detach([](unsigned){assert(false);return true;}));
    finish.count_down();
    callback.join();
    assert(owner.calls==2&&timeout.drain(Gate::deadline()));
    assert(!timeout.detach([](unsigned){assert(false);return true;}));

    Registration reentrant;
    assert(!reentrant.attach(owner,[&](void* token,unsigned* handle){
        auto lease=Gate::enter(token);
        assert(lease);
        reentrant.close();
        assert(!reentrant.drain(Gate::Clock::now()));
        assert(!Gate::enter(token));
        *handle=42;
        return true;
    }));
    assert(!reentrant.detach([](unsigned){assert(false);return true;}));

    Registration failedRegistration;
    assert(!failedRegistration.attach(owner,[&](void* token,unsigned*)->bool{
        assert(Gate::enter(token));user=token;throw 3;
    }));
    assert(!Gate::enter(user));
    failedRegistration.close();
    assert(!failedRegistration.detach([](unsigned){assert(false);return true;}));
    std::puts("PASS registration identity, synchronous reentry, unwind, and retained shutdown");
}

static void decoupledCycles(){
    lc::DecoupledGate gate;
    for(unsigned i=1;i<=200;++i){
        assert(gate.start(i)&&!gate.start(i+1));
        {
            auto lease=gate.enter();
            assert(lease&&lease.current()&&lease.payload()==i&&lease.generation()==2*i-1);
            gate.close();
            assert(!lease.current()&&!gate.enter()&&!gate.drain(0ms)&&!gate.start(i+1));
        }
        assert(gate.drain(0ms));
    }
    assert(gate.start(201));
    for(unsigned i=0;i<100000;++i){
        auto lease=gate.enter();
        assert(lease.current()&&lease.payload()==201);
    }
    gate.close();
    assert(gate.drain(0ms));
    std::puts("PASS 200 gate cycles, held-lease timeout, and 100000 steady observations");
}

static void reentrantDrain(){
    static Owner owner;
    Registration registration;
    void* token{};
    assert(registration.attach(owner,[&](void* user,unsigned*){
        token=user;
        return true;
    }));
    {
        auto lease=Gate::enter(token);
        assert(lease);
        registration.close();
        // The held lease can only complete after this call returns.
        const auto until=Gate::Clock::now()+1s;
        assert(!registration.drain(until)&&Gate::Clock::now()<until);
        assert(!Gate::enter(token));
    }
    assert(registration.drain(Gate::deadline()));
    assert(!registration.detach([](unsigned){assert(false);return true;}));
    std::puts("PASS same-thread shutdown rejects its own drain without waiting");
}

static void concurrentCycles(){
    lc::DecoupledGate gate;
    using Word=lc::DecoupledGate::Word;
    struct Cell {
        std::atomic_flag busy{};
        Word generation{},payload{},checksum{};
    };
    std::array<Cell,4> cells{};
    std::array<std::atomic<unsigned>,4> written{};
    std::array<std::atomic<unsigned>,2> read{};
    std::atomic_bool stop{};
    std::latch ready(6);
    std::array<std::thread,6> threads;
    auto publish=[&](unsigned j){
        auto lease=gate.enter();
        if(!lease)return;
        assert(lease.payload()==lease.generation()+7);
        auto& cell=cells[j];
        if(cell.busy.test_and_set(std::memory_order_acquire))return;
        if(lease.current()){
            cell.generation=lease.generation();
            cell.payload=lease.payload();
            cell.checksum=cell.generation^cell.payload;
            ++written[j];
        }
        cell.busy.clear(std::memory_order_release);
    };
    auto inspect=[&](unsigned reader,unsigned j){
        auto lease=gate.enter();
        if(!lease)return;
        auto& cell=cells[j];
        if(cell.busy.test_and_set(std::memory_order_acquire))return;
        if(lease.current()&&cell.generation==lease.generation()){
            assert(cell.payload==lease.payload()&&cell.checksum==(cell.generation^cell.payload));
            ++read[reader];
        }
        cell.busy.clear(std::memory_order_release);
    };
    for(unsigned i=0;i<threads.size();++i)threads[i]=std::thread([&,i]{
        ready.count_down();
        while(!stop.load()){
            if(i<cells.size())publish(i);
            else for(unsigned j=0;j<cells.size();++j)inspect(i-4,j);
            // Leave space for the controller to drain unconditional entries.
            std::this_thread::yield();
        }
    });
    ready.wait();
    for(unsigned i=0;i<200;++i){
        const auto until=lc::DecoupledGate::Clock::now()+2s;
        while(!gate.restart(2*i+8))assert(lc::DecoupledGate::Clock::now()<until);
        if(i==0)while(!read[0]||!read[1]||!written[0]||!written[1]||!written[2]||!written[3]){
            assert(lc::DecoupledGate::Clock::now()<until);
            std::this_thread::yield();
        }
        std::this_thread::yield();
        gate.close();
    }
    stop=true;
    for(auto& thread:threads)thread.join();
    assert(gate.drain(0ms));
    std::puts("PASS four writers, two readers, and 200 concurrent cycles with coherent cells");
}

static void emptyTraceEvent(){
    struct Tap final : cue::EventTap {
        unsigned calls{};
        void push(const char* name,const cue::Choice& choice,cue::U handle,cue::P value,cue::P sample) override{
            assert(std::strcmp(name,"ready")==0&&choice.token==0&&choice.kind==0);
            assert(choice.id.empty()&&choice.text.empty()&&choice.original.empty());
            assert(handle==0&&value==0&&sample==0);
            ++calls;
        }
    } tap;
    cue::Trace trace;
    trace.event("ready");
    trace.tap=&tap;
    trace.event("ready");
    assert(tap.calls==1);
    trace.tap=nullptr;
    trace.event("ready");
    assert(tap.calls==1);
    std::puts("PASS empty trace event with and without an event tap");
}

int main(){
    contextCallbacks();
    reentrantDrain();
    decoupledCycles();
    concurrentCycles();
    emptyTraceEvent();
}
