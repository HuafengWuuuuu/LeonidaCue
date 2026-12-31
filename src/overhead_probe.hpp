#pragma once
#include "game_offsets.hpp"
#include "live_pool.hpp"
#include "spatial.hpp"
#include "cue.hpp"
#include "host.hpp"
#include <bit>
#include <initializer_list>
#include <limits>

namespace lc::overhead_probe {
inline constexpr P playerId=0x6471f11ff69d8a77ull, exists=0xd1f0e9882bd42914ull;
inline constexpr P entityCoords=0x6c660bb25792a0f9ull;
inline constexpr P bone=0xbf1794b1e83f8039ull, screen=0x3374f13934af2850ull;
inline constexpr P camera=0xf467a691a6acdfdfull, losCoord=0x394591b3f36240b7ull;
inline constexpr P intervalMs=250;

// Diagnostic TSV: call rows use handle=Result and value=host status (high
// 32 bits, signed) + elapsed us (low 32 bits). Coordinate rows contain raw
// IEEE-754 bits: value=x low/y high, handle=z (zero for screen outputs).
enum Result : U {False, True, HostError, BadCount, BadValue, Outside};
enum Skip : U {NoTarget=1, StalePosition, NoPlayer, NoNpcScriptHandle};

inline P xy(float x,float y){
    return P(std::bit_cast<U>(x))|(P(std::bit_cast<U>(y))<<32);
}
inline bool useful(spatial::Point p){return p.valid()&&(p.x!=0||p.y!=0||p.z!=0);}

struct Call {
    vise_native_ctx_v1 ctx;
    vise_status_t status;
    U elapsed;
    Result result(U count)const{
        if(status!=VISE_OK)return HostError;
        return ctx.return_count>=count?True:BadCount;
    }
    Result boolean()const{
        auto r=result(1);
        if(r!=True)return r;
        auto value=ctx.returns[0];
        return value>1?BadValue:value?True:False;
    }
    spatial::Point vector()const{
        return {std::bit_cast<float>(U(ctx.returns[0])),std::bit_cast<float>(U(ctx.returns[0]>>32)),
                std::bit_cast<float>(U(ctx.returns[1]))};
    }
    void report(cue::Trace& trace,const cue::Choice& line,const char* event,Result r)const{
        trace.event(event,line,r,(P(U(status))<<32)|elapsed);
    }
};

inline Call invoke(const vise_host_api_v1& api,P hash,std::initializer_list<P> args={}){
    vise_native_ctx_v1 ctx{sizeof ctx,U(args.size())};
    std::copy(args.begin(),args.end(),ctx.args);
    const P start=us();
    const auto status=api.invoke_native(api.ctx,hash,&ctx);
    return {ctx,status,U(std::min<P>(us()-start,UINT32_MAX))};
}
inline void point(cue::Trace& trace,const cue::Choice& line,const char* event,spatial::Point p){
    trace.event(event,line,std::bit_cast<U>(p.z),xy(p.x,p.y));
}
inline std::optional<spatial::Point> vectorResult(cue::Trace& trace,const cue::Choice& line,
                                                const Call& call,const char* event,const char* coordinates){
    auto r=call.result(2);
    auto p=call.vector();
    if(r==True&&!useful(p))r=BadValue;
    call.report(trace,line,event,r);
    if(r==True||r==BadValue)point(trace,line,coordinates,p);
    return r==True?std::optional{p}:std::nullopt;
}
inline void project(const vise_host_api_v1& api,cue::Trace& trace,const cue::Choice& line,
                    spatial::Point p,const char* event,const char* coordinates){
    float sx=std::numeric_limits<float>::quiet_NaN(),sy=sx;
    auto call=invoke(api,screen,{xy(p.x,p.y),std::bit_cast<U>(p.z),P(&sx),P(&sy)});
    auto r=call.boolean();
    if(r==True){
        if(!std::isfinite(sx)||!std::isfinite(sy))r=BadValue;
        else if(sx<0||sx>1||sy<0||sy>1)r=Outside;
    }
    // A false native return alone does not distinguish off-screen from behind.
    call.report(trace,line,event,r);
    if(call.result(1)==True)trace.event(coordinates,line,0,xy(sx,sy));
}

struct Target {
    const cue::Choice& line;
    U poolId;
    U node;
    const Identity& playback;
};

template<class LiveState>
inline std::optional<Target> candidate(const LiveState& live,auto visible){
    const P now=live.trace.now;
    for(const auto& [node,s]:live.states){
        const auto& t=s.ticket;
        if(s.monitor!=now||s.silentRun||!LiveState::selectable(t,now)||!live.grouped(s)||
           !s.groupVerified||s.groupVerified!=s.partyAt||now-s.partyAt>150)continue;
        const auto& o=t.observation;
        const auto location=o.location();
        if(o.token()!=t.line.token||o.generation()!=live.sessionGeneration||!location||
           location->observedMs()!=s.partyAt||location->entityHandle()!=s.groupMember||
           !visible(t.line.token))continue;
        return Target{t.line,s.groupMember,node,s.prev.id};
    }
    return {};
}

enum class Binding { Current, Unavailable, EntityGone, PlaybackChanged };
struct EntitySample {
    std::optional<spatial::Point> point;
    P entity{};
    Binding binding=Binding::Unavailable;
};

inline EntitySample entityPosition(P base,U poolId,auto read,const Target* target=nullptr){
    spatial::Snapshot<decltype(read)> snap{base,read,{}};
    if(!read(base+game_offsets::ped::pool,snap.pool)||!snap.pool)return {};
    const auto header=voice::pageFields<game_offsets::ped::pool_header_span>(snap.pool,read);
    if(!header.template get<game_offsets::ped::pool_entities>(snap.entities)||!snap.entities||
       !header.template get<game_offsets::ped::pool_stride>(snap.stride)||snap.stride<0xa0||snap.stride>0x100000||
       !header.template get<game_offsets::ped::pool_flags>(snap.flags)||!snap.flags||!header.template get<game_offsets::ped::pool_mask>(snap.mask))return {};
    snap.ready=true;
    const auto address=snap.entityAddress(poolId);
    if(!address)return {};
    const P ped=*address;
    if(!ped)return {{},0,Binding::EntityGone};
    spatial::Packed pos{};
    const bool readPosition=read(ped+game_offsets::ped::position,pos);
    Binding binding=Binding::Current;
    if(target){
        spatial::Member speaker{};
        const bool participant=snap.participant(ped,speaker);
        if(!participant||speaker.id!=poolId||!snap.playing(speaker,target->node,target->playback)){
            binding=Binding::Unavailable;
            const auto& id=target->playback;
            P clip{};
            U bankOrd{};
            if((participant&&(speaker.id!=poolId||speaker.link.node!=target->node))||
               (read(id.node+game_offsets::node::clip,clip)&&clip&&clip!=id.clip)||
               (read(id.node+game_offsets::node::bank,bankOrd)&&bankOrd&&bankOrd!=(U(id.bank)|(U(id.ord)<<16))))
                binding=Binding::PlaybackChanged;
        }
    }
    if(!snap.same(base+game_offsets::ped::pool,snap.pool))return {};
    // Re-read the pool layout before checking the entity's generation again.
    const auto end=voice::pageFields<game_offsets::ped::pool_header_span>(snap.pool,snap.rd);
    P entities{},flags{};
    U stride{},mask{};
    if(!end.template get<game_offsets::ped::pool_entities>(entities)||entities!=snap.entities||
       !end.template get<game_offsets::ped::pool_stride>(stride)||stride!=snap.stride||
       !end.template get<game_offsets::ped::pool_flags>(flags)||flags!=snap.flags||
       !end.template get<game_offsets::ped::pool_mask>(mask)||mask!=snap.mask)return {};
    const auto rechecked=snap.entityAddress(poolId);
    if(!rechecked)return {};
    if(*rechecked!=ped)return {{},0,Binding::EntityGone};
    const auto p=pos.world();
    return {readPosition&&p.valid()?std::optional{p}:std::nullopt,ped,binding};
}
inline std::optional<spatial::Point> entityWorld(P base,U poolId,auto read){
    return entityPosition(base,poolId,read).point;
}
inline std::optional<spatial::Point> world(P base,const Target& target,auto read){
    const auto sample=entityPosition(base,target.poolId,read,&target);
    return sample.binding==Binding::Current?sample.point:std::nullopt;
}

class Probe {
    std::optional<P> last_;
    bool missingTarget_{};
public:
    void sample(bool testMode,P now,cue::Trace& trace,const vise_host_api_v1& api,
                auto find,auto position){
        if(!testMode||(!trace.f&&!trace.tap)||(last_&&now-*last_<intervalMs))return;
        last_=now;
        const auto target=find();
        if(!target){
            if(!missingTarget_)trace.event("t05_probe_skip",{},NoTarget);
            missingTarget_=true;
            return;
        }
        missingTarget_=false;
        const auto& line=target->line;
        const auto playerCall=invoke(api,playerId);
        auto r=playerCall.result(2);
        Handle player{playerCall.ctx.returns[0],playerCall.ctx.returns[1]};
        if(r==True&&!player.a)r=BadValue;
        playerCall.report(trace,line,"t05_probe_player",r);
        if(r==True){
            const auto call=invoke(api,exists,{player.a,player.b});
            r=call.boolean();
            call.report(trace,line,"t05_probe_player_exists",r);
        }
        if(r!=True){trace.event("t05_probe_skip",line,NoPlayer,target->poolId);return;}

        const auto p=position(*target);
        if(!p){trace.event("t05_probe_skip",line,StalePosition,target->poolId);return;}
        // No reverse mapping from pool ID to script Handle is used. The
        // target sample is its entity origin, and LOS tests that point.
        trace.event("t05_probe_skip",line,NoNpcScriptHandle,target->poolId);
        point(trace,line,"t05_probe_npc_origin",*p);
        project(api,trace,line,*p,"t05_probe_npc_screen","t05_probe_npc_xy");
        const auto los=invoke(api,losCoord,{player.a,player.b,xy(p->x,p->y),std::bit_cast<U>(p->z),0,0});
        los.report(trace,line,"t05_probe_los_coord",los.boolean());

        vectorResult(trace,line,invoke(api,camera),"t05_probe_camera","t05_probe_camera_xyz");
        const auto head=vectorResult(trace,line,invoke(api,bone,{player.a,player.b,31086,0,0}),
                                     "t05_probe_player_bone","t05_probe_player_head");
        if(head)project(api,trace,line,*head,"t05_probe_player_screen","t05_probe_player_xy");
    }
    void tick(auto& live,P image,P now,const vise_host_api_v1& api){
        if(live.disabled||!live.ui||live.lastScan!=now||live.base!=image)return;
        typename std::remove_reference_t<decltype(live)>::AuxiliaryScope timing(&live.probeProfile);
        auto& display=live.ui->display;
        sample(true,now,live.trace,api,[&]{
            return candidate(live,[&](P token){
                return display.custom(1)&&display.presenting(token)&&display.visible(token);
            });
        },[&](const Target& target){
            const P start=us();
            return world(image,target,[&](P addr,auto& value){
                return us()-start<3000&&live_pool::read<live_pool::Bucket::OverheadWorld>(addr,value);
            });
        });
    }
};
}
