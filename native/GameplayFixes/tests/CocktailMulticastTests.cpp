// Exercise the actual create path offline. Native emitter allocation, players and effect nodes are test fixtures.
#define FIX_MODULE_ID 7
#define OVERLOAD_SELF_TEST
namespace gameplay_host { void Log(int,const char*,unsigned long) noexcept {} }
#include "../modules/homing/LionVolley.cpp"
#include <cassert>
#include <initializer_list>

namespace {
namespace ms=multishot;
alignas(16) uint8_t world[0x17500]{}, player[0x400]{}, teammate[0x200]{}, effects[0x20]{}, nodes[3][0x80]{};
uint8_t* worldPtr=world;
alignas(16) uint8_t emit[8][0x5a0]{}, target[kTargetSize]{};
int madeCount=0;
template<class T> void Put(uint8_t* p,size_t off,T value){memcpy(p+off,&value,sizeof value);}
void* __fastcall Make(void*,uint8_t* req,int*){
    assert(madeCount<8);
    auto* e=emit[madeCount++];
    memset(e,0,0x5a0);
    memcpy(e+0x330,req,0x220);
    e[ms::kEmitterValid]=e[ms::kEmitterFiring]=1;
    Put(e,ms::kEmitterId,madeCount);
    return e;
}
int Card(const int (&cards)[4],int tier){return tier?cards[tier-1]:0;}
int Row(int i){return Read<int>(emit[i],ms::kEmitterBullet);}
void Cards(uint8_t* chr,int tier,bool big,bool overload){
    Put(chr,ms::kChrEffects,+effects);
    Put(effects,ms::kListOwner,chr);
    Put(effects,ms::kListHead,+nodes[0]);
    Put(nodes[0],ms::kNodeId,Card(ms::kMaster,tier));
    Put(nodes[1],ms::kNodeId,big?8972244:0);
    Put(nodes[2],ms::kNodeId,overload?8972243:0);
    Put(nodes[0],ms::kNodeNext,+nodes[1]);
    Put(nodes[1],ms::kNodeNext,+nodes[2]);
}
bool remoteOwner=false;
void Cast(int source,bool held=false){
    alignas(16) uint8_t req[0x220]{};
    Put(req,kReqBulletId,source);
    Put(req,kReqOwner,uint64_t(remoteOwner?2:1));
    Put(req,kReqTargetBegin,+target);
    Put(req,kReqTargetEnd,target+kTargetSize);
    Put(req,0x1d0,remoteOwner?123:-1);
    req[ms::kReqOneShot]=held?0:1;
    madeCount=0;
    int error=0;
    assert(HookCreate(nullptr,req,&error)==emit[0]);
    assert(Read<int>(req,kReqBulletId)==Row(0));
}
int Copies(int tier){return tier<2?tier:2;}   // two at most, then stronger ones
int Fan(int src,int expected,int index,int tier,bool held=false){
    Cast(src,held);
    assert(madeCount==1+Copies(tier)&&Row(0)==expected);
    int side=-1;
    for(int i=1;i<madeCount;++i){
        const int delta=Row(i)-209800000-index;
        assert(delta>=0&&delta%1000==0);
        const int slot=delta/1000;
        if(tier==1||(tier==3&&i==1))assert(slot<2);
        else if(tier==3)assert(slot==3-side);   // the strong one on the other side
        else assert(slot==i-1+(tier==4?2:0));
        side=slot&1;
        if(remoteOwner)assert(Read<int>(emit[i],ms::kEmitterNetId)==ms::kCopyNetId);
        if(held){
            assert(ms::TrackedCopy(emit[i])!=nullptr);
            ms::HookUpdate(emit[i],0.01f);
            assert(!emit[i][ms::kEmitterOneShot]);
        }
    }
    if(held){
        emit[0][ms::kEmitterFiring]=0;
        for(int i=1;i<madeCount;++i){
            ms::HookUpdate(emit[i],0.01f);
            assert(emit[i][ms::kEmitterOneShot]&&!ms::TrackedCopy(emit[i]));
        }
    }
    return side;
}
}
namespace {
#include "OverloadTests.h"
}
int main(){
    gameBase=reinterpret_cast<uintptr_t>(&worldPtr)-ms::kWorldGlobalRva;
    Put(world,ms::kWorldLocalPlayer,+player);
    resolve=[](uint64_t h)->void*{return h==1?player:teammate;};
    originalCreate=Make;
    ms::originalUpdate=[](uint8_t*,float)->uint64_t{return 0;};
    ms::ready=ms::netReady=ms::heldReady=weaponmaster::ready=true;
    target[kTargetKind]=kTargetChr;
    for(bool remote:{false,true})for(bool big:{false,true}){
        remoteOwner=remote;
        auto* chr=remote?teammate:player;
        for(int t=0;t<=4;++t){
            Cards(chr,t,big,false);
            Fan(10800000,10800000,227,t);
            Fan(10801300,big?9795111:10801300,big?344:341,t);
            int a=Fan(10801000,10801000,339,t);
            assert(Fan(10801017,10801017,340,t)==a);
            int b=Fan(10801017,10801017,340,t);
            assert(Fan(10801000,10801000,339,t)==b);
            if(t==1||t==3)assert(a!=b);
            int h=Fan(10802100,big?9795117:10802100,big?345:342,t,true);
            assert(Fan(10802101,big?9795118:10802101,big?346:343,t,true)==h);
            assert(ms::heldLive==0);
        }
        for(int id:{10800100,10800200,10801100,10801200,10801201,10801202,10801400,10801500,10802000,
                    10802200,10802300,10802301,1263586,1263587,1263588,1263589,1263650,1263651,1263652,
                    9795064,9795065,9795073,9795074,10801001,10801301,209804577,209804578}){
            Cast(id);assert(madeCount==1);
        }
        for(int strong:{0,2000})for(int normal:{209804315,209804317,209804576}){
            const int id=normal+strong;
            Cast(id);assert(madeCount==1);
            const int twin=strong+(normal==209804315?209804579:normal==209804317?209804580:209804581);
            assert(Row(0)==(big?twin:id));
        }
        // one card for all three families: the lower steps on beside the highest in either order; an old card adds one for its own family only
        for(int t=0;t<=4;++t)for(int order=0;order<2;++order)for(int line:{0,multishot_table::kLine,skillshot_table::kLine,spellshot_table::kLine}){
            Cards(chr,0,false,false);
            Put(nodes[order?2:0],ms::kNodeId,Card(ms::kMaster,t));Put(nodes[1],ms::kNodeId,t>1?ms::kMaster[t-2]:0);Put(nodes[order?0:2],ms::kNodeId,line);
            const auto with=[&](int own){return line==own&&t<4?t+1:t;};
            const auto rows=[&](int base,std::initializer_list<int> blocks){
                assert(madeCount==1+static_cast<int>(blocks.size()));
                int i=1;for(int block:blocks)assert(Row(i++)==base+block*1000);
            };
            const auto checkArrow=[&](int source,int index){
                const int arrow=209760000+index,arrows=with(multishot_table::kLine);
                Cast(source);assert(Row(0)==source);
                if(arrows==0)rows(arrow,{});else if(arrows==4)rows(arrow,{2,2});else if(arrows==3)rows(arrow,{0,2});else rows(arrow,{arrows-1});
            };
            checkArrow(multishot_table::kSources[0],multishot_table::kRows[0]);
            checkArrow(99880002,838);
            checkArrow(99880050,839);
            checkArrow(99880028,778);
            checkArrow(99880046,796);
            const int skill=209780000+6,skills=with(skillshot_table::kLine);   // 2060 is copy index 5, 2080 index 7, 2061 index 6
            Cast(2061);assert(madeCount==1+Copies(skills));
            if(skills==2)rows(skill,{0,1});
            if(skills==3){if(Row(1)==skill)rows(skill,{0,3});else rows(skill,{1,2});}
            if(skills==4)rows(skill,{2,3});
            Cast(10800000);assert(madeCount==1+Copies(with(spellshot_table::kLine)));
        }
        // the afterimage's shots: the same steps as the skill they stand for, own rows, the skill card of a relic line counts, the other two don't
        namespace es=echoshot_table;constexpr int echoes=static_cast<int>(sizeof es::kSources/sizeof es::kSources[0]);
        for(bool side:{false,true})for(int t=0;t<=4;++t)for(int line:{0,multishot_table::kLine,skillshot_table::kLine,spellshot_table::kLine}){
            Cards(chr,t,false,false);Put(nodes[2],ms::kNodeId,line);ms::sideReady=side;
            const int all=Copies(line==skillshot_table::kLine&&t<4?t+1:t);
            for(int i=0;i<echoes;++i){
                if(ms::NoCopy(es::kNative[i])){Cast(es::kSources[i]);assert(madeCount==1);continue;}   // Feather Throw: nothing for the afterimage either
                if(ms::HalfCopy(es::kNative[i]))continue;
                const int n=es::kKinds[i]==ms::kKindParallel&&!side?0:all;   // slashes need the spawn hook that moves them apart
                Cast(es::kSources[i]);assert(madeCount==1+n&&Row(0)==es::kSources[i]);
                bool used[2]{};
                for(int k=1;k<madeCount;++k){
                    const int d=Row(k)-es::kCloneBase-es::kRows[i];assert(d>=0&&d%es::kSlotStride==0&&d/es::kSlotStride<2&&!used[d/es::kSlotStride]);used[d/es::kSlotStride]=true;
                    assert(ms::PelletFamily(Row(k))==3);
                }
            }
        }
        // Light of Miquella: called down, copies to the left and right of it, as far for a strong one
        for(int t=0;t<=4;++t){
            Cards(chr,t,false,false);
            ms::sideReady=false;Cast(99304400);assert(madeCount==1);
            ms::sideReady=true;Cast(99304400);assert(madeCount==1+Copies(t));
            for(int k=1;k<madeCount;++k){
                const int slot=(Row(k)-209800347)/1000;assert(Row(k)==209800347+slot*1000&&slot>=0&&slot<4&&(slot>1)==(t==4||(t==3&&k==2)));
                float m[16]{1,0,0,5,0,1,0,6,0,0,1,7,0,0,0,1};ms::ShiftSide(emit[k],m);
                const float step=0.1f*spellshot_table::kGapDm[347];
                assert(step>1.f&&std::fabs(m[3]-(5+((slot&1)?-step:step)))<1e-4f&&m[7]==6&&m[11]==7);
            }
        }
        // the two skills the user missed, uncharged and charged, and the same shots of the afterimage
        for(int id:{15900010,15900016,17800019,17800020}){
            int his=0;for(int i=0;i<echoes;++i)if(es::kNative[i]==id)his=es::kSources[i];
            assert((his!=0)==(id!=17800020));ms::sideReady=true;   // the afterimage does not replay that one
            for(int t=0;t<=4;++t){Cards(chr,t,false,false);Cast(id);assert(madeCount==1+Copies(t));if(his){Cast(his);assert(madeCount==1+Copies(t));}}
        }
        ms::sideReady=false;
        // every skill and spell source: the steps, own rows, and as far to the side as its gap says (waves, eruptions and auras too)
        for(int f=1;f<=2;++f){
            const ms::Family& a=ms::kFamilies[f];int turned=0,moved=0;
            for(int t=0;t<=4;++t)for(bool side:{false,true}){
                Cards(chr,t,false,false);ms::sideReady=side;
                for(int i=0;i<a.count;++i){
                    const int src=a.sources[i];if(ms::HalfCopy(src)||ms::NoCopy(src))continue;
                    const bool parallel=a.kinds[i]==ms::kKindParallel;
                    Cast(src);if(big&&Row(0)!=src)continue;   // overload swaps the spell itself
                    assert(madeCount==1+(parallel&&!side?0:Copies(t)));
                    for(int k=1;k<madeCount;++k){
                        const int d=Row(k)-a.cloneBase-a.rows[i],slot=d/a.slotStride;
                        assert(d>=0&&d%a.slotStride==0&&slot<4&&(slot>1)==(t==4||(t==3&&k==2)));
                        float m[16]{1,0,0,5,0,1,0,6,0,0,1,7,0,0,0,1};ms::ShiftSide(emit[k],m);
                        const float step=parallel?0.1f*a.gaps[a.rows[i]]:0.f;
                        assert(std::fabs(m[3]-(5+((slot&1)?-step:step)))<1e-4f&&m[7]==6&&m[11]==7);
                        if(t==4&&side&&k==1)++(parallel?moved:turned);
                    }
                }
            }
            assert(moved>=30&&turned>=100);
        }
        for(int id:{16800086,16800087,2650,2895003,4001,8477062,10410003,99180049,10600000,10600002,10800100,99304124,10691000,10405000,209784427,209785427,209804590,209806590}){Cards(chr,4,false,false);ms::sideReady=true;Cast(id);assert(madeCount==1);}   // a chain's inner bullets, rains, the Recluse's storm, copies' children
        for(int id:{99304013,99304014,99304401,99304402,209804582,209806582}){Cards(chr,4,false,false);Cast(id);assert(madeCount==1);}   // Florissax only guards; children are left alone
        ms::sideReady=false;
        {   // turns: one shot of the player, one of the afterimage, over and over: each alternates by itself
            Cards(chr,1,false,false);
            int half=-1,plain=-1;
            for(int i=0;i<echoes;++i){if(half<0&&es::kNative[i]==2216)half=i;if(plain<0&&es::kNative[i]==2061)plain=i;}
            assert(half>=0&&plain>=0);
            int mine=0,his=0,sideMine[4]{},sideHis[4]{};
            for(int k=0;k<4;++k){Cast(2216);mine+=madeCount-1;Cast(es::kSources[half]);his+=madeCount-1;}
            assert(mine==2&&his==2);
            for(int k=0;k<4;++k){Cast(2061);sideMine[k]=(Row(1)-209780000)/1000;Cast(es::kSources[plain]);sideHis[k]=(Row(1)-es::kCloneBase)/es::kSlotStride;}
            for(int k=1;k<4;++k)assert(sideMine[k]!=sideMine[k-1]&&sideHis[k]!=sideHis[k-1]);
        }
        for(int id:{209830000,209831237,209834000,209834799,209835200}){Cards(chr,4,false,false);Cast(id);assert(madeCount==1);}   // no source, or a copy itself
        ms::remoteEcho=0;   // a copy row that arrives for a teammate turns the remote copies off: that was the line above
        Cards(chr,4,big,false);Put(nodes[0],ms::kNodeFlags,uint32_t(1));Cast(10800000);assert(madeCount==1);
        Put(nodes[0],ms::kNodeFlags,uint32_t(0));Cast(10800000);assert(madeCount==3);
        for(int old:{8972430,8972432,8972440,8972444,8972446}){Cards(chr,0,big,false);Put(nodes[0],ms::kNodeId,old);Cast(10800000);assert(madeCount==1);Cast(2061);assert(madeCount==1);}
        Cards(chr,4,big,true);
        Cast(10802100,true);
        assert(madeCount==4&&Row(0)==(big?9795032:9795030));
        assert(Row(1)==(big?9795073:9795064)&&Row(2)==(big?9795074:9795065)&&Row(3)==(big?9795027:9795026));
        Cast(10802101,true);assert(madeCount==1&&Row(0)==(big?9795033:9795031));
        Cast(10802300);assert(madeCount==3&&Row(1)==(big?9795036:9795034)&&Row(2)==(big?9795037:9795035));
        Cast(9795028);assert(madeCount==1&&Row(0)==9795029);
        Cast(10802212);assert(madeCount==2&&Row(1)==9795042);
    }
    assert(!ms::remoteEcho && !ms::failed && ms::heldStopped==56);
    recluse_overload::RunTests();
    puts("Cocktail multicast PASS: local/replica, one card 0..+4 for arrows / skills / spells, relic lines +1, two copies at most, normal / normal + strong / two strong, called-down light beside the source, old markers ignored, afterimage shots 0..+4 with their own turns, paired fans, enlarged children, 56 held stops, overload and phantom exclusions");
}
