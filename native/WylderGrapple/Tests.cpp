// Execute the production hooks against an explicit, controlled collision fixture.
// Real image getters/classifiers and prologues are checked separately. This is
// not a Havok world or a gameplay acceptance test.
#include "Native.cpp"
#include <array>
#include <vector>
#include <fstream>
#include <limits>
// Only the snapshot layout is needed here.
struct DebugRescueSnapshot {
 std::uint32_t size{sizeof(DebugRescueSnapshot)},version{1},capability{3},state{};
 std::uint64_t player{},data{},tick{},targetHandle{};
 std::uint32_t map{},level{1},gaugeMilli{},maximumMilli{},failure{},exception{},serial{},reserved{};
 // Capability 3 also requires effective team77, native gauge and HUD selection.
};
static_assert(sizeof(DebugRescueSnapshot)==80);
static_assert(sizeof(RescueSnapshot)==sizeof(DebugRescueSnapshot)&&offsetof(RescueSnapshot,state)==offsetof(DebugRescueSnapshot,state)
    &&offsetof(RescueSnapshot,player)==offsetof(DebugRescueSnapshot,player)&&offsetof(RescueSnapshot,data)==offsetof(DebugRescueSnapshot,data)
    &&offsetof(RescueSnapshot,tick)==offsetof(DebugRescueSnapshot,tick)&&offsetof(RescueSnapshot,map)==offsetof(DebugRescueSnapshot,map)
    &&offsetof(RescueSnapshot,targetHandle)==offsetof(DebugRescueSnapshot,targetHandle)&&offsetof(RescueSnapshot,serial)==offsetof(DebugRescueSnapshot,serial)
    &&offsetof(RescueSnapshot,reserved)==offsetof(DebugRescueSnapshot,reserved));
static unsigned assertions{},failures{};
static void Check(bool v,const char* name) {++assertions;if(!v){++failures;std::printf("FAIL %s\n",name);}}
static void Require(bool v,const char* name) {Check(v,name);if(!v)std::exit(1);}
static bool Near(float a,float b,float e=.0001f) {return std::abs(a-b)<=e;}
template<class T> static void Put(void* p,std::size_t offset,const T& v) {std::memcpy(static_cast<unsigned char*>(p)+offset,&v,sizeof v);}
template<class T> static T At(void* p,std::size_t offset) {T v{};std::memcpy(&v,static_cast<unsigned char*>(p)+offset,sizeof v);return v;}
static alignas(16) std::array<unsigned char,0x17500> world;
static alignas(16) std::array<unsigned char,0x780> actor,remoteActor;
static alignas(16) std::array<unsigned char,0x780> debugActor;
static alignas(16) std::array<unsigned char,0x200> debugModules,debugHook,debugBattle,dataMan;
static alignas(16) std::array<unsigned char,0x200> debugRequest,remoteRequest;
static alignas(16) std::array<unsigned char,0x100> sceneQuery;
static alignas(16) std::array<unsigned char,0x30> aimBodyProxy;
static std::array<U,3> playerCollectionVtable;
static alignas(16) std::array<unsigned char,0x40> debugData;
static alignas(16) std::array<unsigned char,0x200> modules,request,hook,remoteModules,remoteHook,battle,remoteBattle;
static alignas(16) std::array<unsigned char,0x180> peerManager,peerRecords;
static alignas(16) std::array<unsigned char,0x130> worldEpoch;
static alignas(16) std::array<unsigned char,0x40> localData,remoteData;
static alignas(16) std::array<unsigned char,0x550> physics;
static alignas(16) std::array<unsigned char,0x550> debugPhysics;
static alignas(16) std::array<unsigned char,0xb8> controllers[2];
static alignas(16) std::array<unsigned char,0x160> proxies[2];
static alignas(16) std::array<unsigned char,0xb8> debugControllers[2];
static alignas(16) std::array<unsigned char,0x160> debugProxies[2];
static alignas(16) std::array<unsigned char,0x30> bodyProxy,bodyUser;
static V scanPoint{10,6,0,1},scanNormal{-1,0,0,0},nativeVelocity{20,-.163f,0,0};
static constexpr float capsuleMargin=1.2f;
static float dt=1.0f/60,ceiling=1000;
static bool blockedWorld{},airborneWorld{},accumulatedGravity{};
static V remotePosition{20,0,0,1};
static unsigned wireCalls{},networkCalls{};
static unsigned feedCalls{},integrateCalls{},groundCalls{};
static bool debugAuthority=true;
static unsigned rescuePollCalls{};
using NativeNpcFields=void(__fastcall*)(void*,const void*);
static NativeNpcFields nativeNpcFields{};
static U aimBodyActor{};static bool aimWall{},hitBoneReady=true;static unsigned aimRayCalls{};
static V aimDirections[4];
static std::uint64_t terrainHandle=0x1234;
static bool nativeBreakQuery{};
static int __fastcall FakeEnv(int query,void* lua,void* actorPtr) {
    if(query==411)return nativeBreakQuery?1:0;
    if(query==1116)return lua&&*static_cast<unsigned*>(lua)==700530u?1:0;
    return query+static_cast<int>(reinterpret_cast<U>(lua))+static_cast<int>(reinterpret_cast<U>(actorPtr));
}
static V* __fastcall PositionFixture(void* subject,V* out) {*out=subject==remoteActor.data()?remotePosition:At<V>(subject==debugActor.data()?debugPhysics.data():physics.data(),0x70);return out;}
static bool __fastcall AuthorityFixture(void* subject){return subject==debugActor.data()&&debugAuthority;}
static unsigned __cdecl RescuePollFixture(const RescueSnapshot*){++rescuePollCalls;return 7;}
static V BodyPoint(void* subject){V p{};PositionFixture(subject,&p);p.y+=At<unsigned char>(subject,0x710)==1?.45f:1.1f;return p;}
static int __fastcall PoseMatrixFixture(void* subject,V* out,const int* id,int count){
    if(!id||*id!=123||count!=1)return 0;
    out[0]={1,0,0,0};out[1]={0,1,0,0};out[2]={0,0,1,0};out[3]=BodyPoint(subject);return 1;
}
static int __fastcall CollectionCountFixture(void*){return 2;}
static U __fastcall CollectionAtFixture(void*,int index){return index==0?reinterpret_cast<U>(actor.data()):(index==1?reinterpret_cast<U>(remoteActor.data()):0);}
static void __fastcall CollectorInitFixture(void* p){std::memset(p,0,0x40);}
static void __fastcall CollectorReserveFixture(void*,unsigned){}
static void __fastcall CollectorEndFixture(void*){}
static int __fastcall BoneKindFixture(const unsigned*){return 1;}
static int __fastcall BoneIdFixture(unsigned){return 123;}
static void* __fastcall TerrainInfoFixture(void*){return nullptr;}
static V* __fastcall RootMatrixFixture(void*,V* out){out[0]={1,0,0,0};out[1]={0,1,0,0};out[2]={0,0,1,0};out[3]={0,0,0,1};return out;}
static bool __fastcall HitBoneMatrixFixture(void*,V* out,int){(void)RootMatrixFixture(nullptr,out);return hitBoneReady;}
static void* __fastcall AimedBodyFixture(const unsigned* body){return *body==18?aimBodyProxy.data():bodyProxy.data();}
static bool __fastcall AimedRayFixture(void*,void* collector,unsigned,const V* from,const V* delta){
    static alignas(16) unsigned char records[0xe0]{};unsigned count=0;
    if(aimRayCalls<4)aimDirections[aimRayCalls]=*delta;++aimRayCalls;
    if(aimWall){Put(records,0,V{from->x+delta->x*.25f,from->y+delta->y*.25f,from->z+delta->z*.25f,1});Put(records,0x10,V{-1,0,0,0});Put(records,0x20,.25f);Put(records,0x48,17u);++count;}
    const V point=BodyPoint(reinterpret_cast<void*>(aimBodyActor)),to=Minus(point,*from);const float length=Length(*delta);
    const float fraction=(to.x*delta->x+to.y*delta->y+to.z*delta->z)/(length*length);
    const V closest{from->x+delta->x*fraction,from->y+delta->y*fraction,from->z+delta->z*fraction,1};
    if(fraction>=0&&fraction<=1&&Length(Minus(point,closest))<.3f){
        auto* record=records+count*0x70;Put(record,0,point);Put(record,0x10,V{-1,0,0,0});Put(record,0x20,fraction);Put(record,0x48,18u);++count;
    }
    Put(collector,0xc,count);Put(collector,0x30,reinterpret_cast<U>(records));return count!=0;
}
static bool __fastcall TeamOverrideFixture(void* container){return At<unsigned char>(static_cast<unsigned char*>(container)-0x338,0x710)==1;}
static unsigned char* __fastcall TeamOverrideValueFixture(void*,unsigned char* out){*out=77;return out;}
static unsigned char __fastcall RelationFixture(const unsigned char* one,const unsigned char* two,int){return (*one==6||*two==6)?1:0;}
static U __fastcall PeerLookupFixture(U,U data){return data==reinterpret_cast<U>(remoteData.data())?reinterpret_cast<U>(peerRecords.data()):0;}
static std::uint64_t __cdecl SelfFixture(void*){return 0x0110000100000001ULL;}
static void* __fastcall ActorLookupFixture(void*,const std::uint64_t* handle){
    if(*handle==At<std::uint64_t>(actor.data(),8))return actor.data();
    if(*handle==At<std::uint64_t>(remoteActor.data(),8))return remoteActor.data();
    if(*handle==At<std::uint64_t>(debugActor.data(),8))return debugActor.data();
    return nullptr;
}
static void __fastcall WireFixture(void*,const std::uint64_t*,int,void*){++wireCalls;}
static unsigned __fastcall ClassifyFixture(void*,const std::uint64_t*){return 20;}
static void __fastcall NetworkFixture(void* module,void*){
    ++networkCalls;Put(module,0x70,static_cast<unsigned char>(1));Put(module,0x71,static_cast<unsigned char>(1));
    Put(module,0x78,At<std::uint64_t>(actor.data(),8));
}
static void* __fastcall ResolveFixture(const unsigned*) {return bodyProxy.data();}
static bool __fastcall RayFixture(void*,void* collector,unsigned,const V*,const V*) {
    static alignas(16) unsigned char record[0x70];
    Put(record,0,scanPoint);Put(record,0x10,scanNormal);Put(record,0x48,17u);
    Put(collector,0xc,1);Put(collector,0x30,reinterpret_cast<U>(record));Put(collector,0x38,1);return true;
}
static void __fastcall ScanFixture(void* module,unsigned char) {
    alignas(16) unsigned char collector[0x50]{};V origin{},delta{10,6,0,0};
    (void)RayHook(nullptr,collector,0x61,&origin,&delta);
    Put(module,0x21,static_cast<unsigned char>(1));Put(module,0x28,terrainHandle);Put(module,0x50,scanPoint);
}
static void __fastcall FeedFixture(void*,void*,const Motion*,unsigned char) {++feedCalls;}
static void __fastcall IntegrateFixture(void* proxy,void*,void*,const V*,void*,void*,void*) {
    ++integrateCalls;if(blockedWorld){const V v=At<V>(proxy,0xb0);Put(proxy,0xb0,V{0,0,0,v.w});return;}V p=At<V>(proxy,0x80),v=At<V>(proxy,0xb0);
    p.x+=v.x*dt;p.y=std::min(ceiling,p.y+v.y*dt);p.z+=v.z*dt;Put(proxy,0x80,p);
}
static void __fastcall GroundFixture(void* p,const V* candidate,float) {
    if(airborneWorld){++groundCalls;Put(p,0x11c,-capsuleMargin);Put(p,0x92,static_cast<unsigned char>(0));return;}
    ++groundCalls;Put(p,0x11c,-std::max(0.0f,candidate->y));Put(p,0x92,static_cast<unsigned char>(1));
}
static void __fastcall OutputFixture(void* p,void*) {
    auto* selected=p==debugPhysics.data()?debugProxies:proxies;
    V candidate=At<V>(selected[0].data(),0x80);
    GroundHook(p,&candidate,capsuleMargin);candidate.y+=At<float>(p,0x11c);Put(p,0x70,candidate);
    for(unsigned i=0;i<2;++i)Put(selected[i].data(),0x80,candidate);
}
static void PatchJump(unsigned char* address,void* fn) {
    const unsigned char jump[6]={0xff,0x25,0,0,0,0};std::memcpy(address,jump,6);std::memcpy(address+6,&fn,8);
    FlushInstructionCache(GetCurrentProcess(),address,14);
}
static void Reset() {
    state={};flight={};allyFlight={};momentum={};lastWallVelocity={};lastWallGeneration=0;wallHealth=0;nextFlight=0;bridgeReady=true;observedFlight=0;observedOwner=0;originalEnv=&FakeEnv;
    debugFlight={};debugBinding={};debugLatchHook=0;debugLatchHandle=0;debugReady=false;rescueSnapshot={};rescuePublisherReturn=1;debugAuthority=true;
    scanCandidate=0;scanTeam=0;peerReader.cache={};wireCalls=networkCalls=0;remotePosition={20,0,0,1};nativeBreakQuery=false;
    surfaces={};for(auto& r:routes)r={};reportedElapsed=-1;ceiling=1000;blockedWorld=airborneWorld=accumulatedGravity=false;
    scanPoint={10,6,0,1};scanNormal={-1,0,0,0};nativeVelocity={20,-.163f,0,0};dt=1.0f/60;
    Put(physics.data(),0x70,V{0,0,0,1});Put(physics.data(),0x11c,0.0f);
    Put(physics.data(),0x130,V{});
    Put(physics.data(),0x110,capsuleMargin);
    for(auto& p:proxies) {Put(p.data(),0x80,V{0,capsuleMargin,0,1});Put(p.data(),0xb0,nativeVelocity);}
    Put(hook.data(),0x70,static_cast<unsigned char>(1));Put(hook.data(),0x71,static_cast<unsigned char>(1));
    Put(hook.data(),0x78,terrainHandle);Put(hook.data(),0x80,-1);Put(hook.data(),0xa0,scanPoint);
    Put(request.data(),0x58,1ULL<<53);
}
static void Frame(bool capture=true,bool heartbeat=true) {
    if(capture) ScanHook(hook.data(),0);
    if(heartbeat)(void)EnvDispatch(9904,nullptr,actor.data());
    float time[4]={0,0,dt,1/dt};Motion motion{};
    FeedHook(physics.data(),time,&motion,0);
    if(accumulatedGravity){
        // The real velocity producer may reuse the unprojected world velocity
        // at +130, not the collision proxy corrected later by our hook.
        nativeVelocity.y=std::max(-50.0f,At<float>(physics.data(),0x134)-9.8f*dt);
        Put(physics.data(),0x134,nativeVelocity.y);
    }
    for(auto& proxy:proxies) {
        // Simulate the real queue copying its native input immediately before
        // integrate. Intercepting earlier cache reads would miss later changes.
        Put(proxy.data(),0xb0,nativeVelocity);
        V center=At<V>(physics.data(),0x70);center.y+=capsuleMargin;Put(proxy.data(),0x80,center);
        IntegrateHook(proxy.data(),time,nullptr,nullptr,nullptr,nullptr,nullptr);
    }
    OutputHook(physics.data(),time);
}
static void PublishDebug(bool downed) {
    debugReady=true;RescueSnapshot s{};s.player=reinterpret_cast<U>(actor.data());s.data=reinterpret_cast<U>(localData.data());
    s.tick=GetTickCount64();s.targetHandle=At<std::uint64_t>(debugActor.data(),8);s.serial=123;s.level=1;
    s.map=At<unsigned>(dataMan.data(),0x164);s.state=downed?3u:4u;s.reserved=downed?63u:64u;s.gaugeMilli=downed?321500u:0u;
    ObserveRescue(&s,rescuePublisherReturn);
}
static void SetupDebug(bool downed) {
    Reset();nativeVelocity={0,-.163f,0,0};
    Put(debugActor.data(),0, reinterpret_cast<U>(image)+0x2c307f8);Put(debugActor.data(),8,0xffffffff10f00000ULL);
    std::array<unsigned char,0x50> creation{};Put(creation.data(),0x48,521040010u);Put(creation.data(),0x28,5u);
    nativeNpcFields(debugActor.data(),creation.data());Put(debugActor.data(),0x74,static_cast<unsigned char>(downed?77:2));
    Put(debugActor.data(),0x5a0,reinterpret_cast<U>(debugData.data()));Put(debugActor.data(),0x1b8,reinterpret_cast<U>(debugModules.data()));
    Put(debugModules.data(),0,reinterpret_cast<U>(debugBattle.data()));Put(debugModules.data(),0x138,reinterpret_cast<U>(debugHook.data()));
    Put(debugModules.data(),8,reinterpret_cast<U>(debugRequest.data()));Put(debugRequest.data(),0xec,123);
    Put(debugBattle.data(),0,reinterpret_cast<U>(image)+0x2c10b88);Put(debugBattle.data(),8,reinterpret_cast<U>(debugActor.data()));
    Put(debugBattle.data(),0x140,downed?0u:1000u);Put(debugBattle.data(),0x144,1000u);
    Put(debugActor.data(),0x710,static_cast<unsigned char>(downed?1:0));Put(debugActor.data(),0x714,321.5f);Put(debugActor.data(),0x718,59.0f);Put(debugActor.data(),0x730,static_cast<unsigned char>(1));
    Put(debugHook.data(),0,reinterpret_cast<U>(image)+0x2c123e8);Put(debugHook.data(),8,reinterpret_cast<U>(debugActor.data()));
    Put(debugPhysics.data(),8,reinterpret_cast<U>(debugActor.data()));Put(debugPhysics.data(),0x110,capsuleMargin);Put(debugPhysics.data(),0x70,V{20,0,0,1});
    for(unsigned i=0;i<2;++i){Put(debugPhysics.data(),0x98+i*8,reinterpret_cast<U>(debugControllers[i].data()));Put(debugControllers[i].data(),0x88,reinterpret_cast<U>(debugProxies[i].data()));Put(debugProxies[i].data(),0x80,V{20,capsuleMargin,0,1});}
    Put(image,0x3c078d0,reinterpret_cast<U>(dataMan.data()));Put(dataMan.data(),8,reinterpret_cast<U>(localData.data()));Put(dataMan.data(),0x164,0x3c000000u);
    Put(hook.data(),0x78,At<std::uint64_t>(debugActor.data(),8));
    PublishDebug(downed);
}
static void DebugFrame(bool source=true) {
    if(source)Frame(false,false);
    float time[4]={0,0,dt,1/dt};Motion motion{};FeedHook(debugPhysics.data(),time,&motion,0);
    for(auto& proxy:debugProxies){V center=At<V>(debugPhysics.data(),0x70);center.y+=capsuleMargin;Put(proxy.data(),0x80,center);Put(proxy.data(),0xb0,nativeVelocity);IntegrateHook(proxy.data(),time,nullptr,nullptr,nullptr,nullptr,nullptr);}
    OutputHook(debugPhysics.data(),time);
}
int wmain(int argc,wchar_t** argv) {
    Require(argc==4||argc==6,"arguments");char sha[65]{};
    Require(HavokCapacity::FileSha256(argv[1],sha)&&!std::strcmp(sha,GrappleGame::Sha256),"actual image identity");
    std::ifstream file(argv[1],std::ios::binary);std::vector<char> bytes((std::istreambuf_iterator<char>(file)),{});
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(bytes.data());
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(bytes.data()+dos->e_lfanew);
    image=static_cast<unsigned char*>(VirtualAlloc(nullptr,nt->OptionalHeader.SizeOfImage,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));
    Require(image!=nullptr,"isolated image allocation");std::memcpy(image,bytes.data(),nt->OptionalHeader.SizeOfHeaders);
    const auto* section=IMAGE_FIRST_SECTION(nt);
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i)
        if(section[i].SizeOfRawData)std::memcpy(image+section[i].VirtualAddress,bytes.data()+section[i].PointerToRawData,section[i].SizeOfRawData);
    for(const auto& pin:GrappleGame::Pins)Check(!std::memcmp(image+pin.rva,pin.bytes,pin.length),"real ABI byte pin");
    const U base=reinterpret_cast<U>(image);
    // Execute the actual common ChrIns constructor's straight-line field copy,
    // with only an ABI wrapper. Source NPC and creation-kind are distinct.
    auto* fieldCode=static_cast<unsigned char*>(VirtualAlloc(nullptr,64,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));
    Require(fieldCode!=nullptr,"native ChrIns field-copy harness allocation");
    const unsigned char fieldPrefix[]={0x57,0x48,0x8b,0xf9},fieldSuffix[]={0x5f,0xc3};
    std::memcpy(fieldCode,fieldPrefix,4);std::memcpy(fieldCode+4,image+0x3c61c2,19);std::memcpy(fieldCode+23,fieldSuffix,2);
    FlushInstructionCache(GetCurrentProcess(),fieldCode,25);nativeNpcFields=reinterpret_cast<NativeNpcFields>(fieldCode);
    for(unsigned kind:{0u,5u,14u}){
        std::array<unsigned char,0x80> subject{},creation{};Put(creation.data(),0x48,521040010u);Put(creation.data(),0x28,kind);
        nativeNpcFields(subject.data(),creation.data());
        Check(At<unsigned>(subject.data(),0x68)==521040010u&&At<unsigned>(subject.data(),0x70)==kind
            &&At<unsigned>(subject.data(),0x70)!=521040010u,"real native constructor reproduces v7 wrong-NPC-field rejection for valid actor");
    }
    Check(peerReader.Initialize(base),"maintained native peer reader accepts exact real image ABI");
    // Execute the real effective-team reader; only its action-property lookup
    // is simulated. This preserves the native +74 / +338 override data flow.
    PatchJump(image+0x4b41a0,reinterpret_cast<void*>(&TeamOverrideFixture));
    PatchJump(image+0x4b4100,reinterpret_cast<void*>(&TeamOverrideValueFixture));
    originalTeam=reinterpret_cast<TeamInfo>(image+0x3d1b30);originalRelation=&RelationFixture;originalClassify=reinterpret_cast<ClassifyTarget>(image+0x448400);
    originalWire=&WireFixture;originalNetworkApply=&NetworkFixture;
    steamIdentity.user=actor.data();steamIdentity.getId=&SelfFixture;
    Put(image,0x3c21ec8,reinterpret_cast<U>(peerManager.data()));
    Put(peerManager.data(),0x78,reinterpret_cast<U>(peerRecords.data()));Put(peerManager.data(),0x80,reinterpret_cast<U>(peerRecords.data()+0xf0));
    Put(peerRecords.data(),0x10,0x0110000100000002ULL);
    Put(actor.data(),8,0x10000001ULL);Put(actor.data(),0x5a0,reinterpret_cast<U>(localData.data()));
    Put(remoteActor.data(),0,base+0x2c307f8);Put(remoteActor.data(),8,0x10000002ULL);Put(remoteActor.data(),0x5a0,reinterpret_cast<U>(remoteData.data()));
    Put(actor.data(),0x74,static_cast<unsigned char>(0));Put(remoteActor.data(),0x74,static_cast<unsigned char>(1));
    Put(remoteActor.data(),0x1b8,reinterpret_cast<U>(remoteModules.data()));Put(remoteModules.data(),0x138,reinterpret_cast<U>(remoteHook.data()));
    Put(remoteHook.data(),0,base+0x2c123e8);Put(remoteHook.data(),8,reinterpret_cast<U>(remoteActor.data()));
    for(auto pair:{std::pair{actor.data(),battle.data()},std::pair{remoteActor.data(),remoteBattle.data()}}){
        Put(pair.first,0x710,static_cast<unsigned char>(0));Put(pair.second,0,base+0x2c10b88);Put(pair.second,8,reinterpret_cast<U>(pair.first));
        Put(pair.second,0x140,1000u);Put(pair.second,0x144,1000u);
    }
    Put(modules.data(),0,reinterpret_cast<U>(battle.data()));Put(remoteModules.data(),0,reinterpret_cast<U>(remoteBattle.data()));
    Put(image,0x3c0f0a8,reinterpret_cast<U>(world.data()));Put(world.data(),0x174e8,reinterpret_cast<U>(actor.data()));Put(world.data(),0x174f0,U{});
    Put(world.data(),0x9910,reinterpret_cast<U>(worldEpoch.data()));Put(worldEpoch.data(),0x120,1u);
    Put(actor.data(),0,base+0x2c307f8);Put(actor.data(),0x1b8,reinterpret_cast<U>(modules.data()));
    Put(modules.data(),8,reinterpret_cast<U>(request.data()));Put(modules.data(),0x138,reinterpret_cast<U>(hook.data()));
    Put(hook.data(),0,base+0x2c123e8);Put(hook.data(),8,reinterpret_cast<U>(actor.data()));Put(physics.data(),8,reinterpret_cast<U>(actor.data()));
    for(unsigned i=0;i<2;++i) {Put(physics.data(),0x98+i*8,reinterpret_cast<U>(controllers[i].data()));Put(controllers[i].data(),0x88,reinterpret_cast<U>(proxies[i].data()));}
    Put(bodyProxy.data(),0x10,reinterpret_cast<U>(bodyUser.data()));Put(bodyUser.data(),8,terrainHandle);
    originalScan=&ScanFixture;originalRay=&RayFixture;originalFeed=&FeedFixture;originalIntegrate=&IntegrateFixture;originalGround=&GroundFixture;originalOutput=&OutputFixture;
    // Only these two environment boundaries are mocked in the private image.
    PatchJump(image+0x3d0e60,reinterpret_cast<void*>(&PositionFixture));PatchJump(image+0xdb1590,reinterpret_cast<void*>(&ResolveFixture));
    PatchJump(image+0x518f30,reinterpret_cast<void*>(&ActorLookupFixture));PatchJump(image+0xdf0630,reinterpret_cast<void*>(&PeerLookupFixture));
    PatchJump(image+0x3d3fe0,reinterpret_cast<void*>(&AuthorityFixture));
    Reset();Check(Local()==reinterpret_cast<U>(actor.data()),"production local-player selection");
    using Pulse=unsigned(__fastcall*)(void*);
    Put(hook.data(),0xcb,static_cast<unsigned char>(1));
    Check(reinterpret_cast<Pulse>(image+0x447060)(hook.data())==1,"real initial hit notification");
    Put(hook.data(),0xcb,static_cast<unsigned char>(0));
    Check(reinterpret_cast<Pulse>(image+0x447060)(hook.data())==0,"real one-frame notification clears");
    Check(LatchedHit(reinterpret_cast<DecodeTarget>(image+0xaec6d0),reinterpret_cast<ClassifyTarget>(image+0x448400),hook.data())==1,"real persistent terrain classifier");
    V goal{};Check(reinterpret_cast<Goal>(image+0x4470a0)(hook.data(),&goal)&&Near(goal.y,6),"real persistent goal");
    // Reproduce the downstream loss that cache/free integration tests missed.
    Put(proxies[0].data(),0xb0,V{12,12,0,0});IntegrateFixture(proxies[0].data(),nullptr,nullptr,nullptr,nullptr,nullptr,nullptr);
    Check(At<V>(proxies[0].data(),0x80).y>.1f,"fixture physics can produce upward travel");
    OutputFixture(physics.data(),nullptr);Check(Near(At<V>(physics.data(),0x70).y,0),"downstream adhesion cancels v3-style positive velocity");
    Reset();Frame();
    const float firstRise=At<V>(physics.data(),0x70).y;
    Check(firstRise>.01f,"production wall hooks retain eased solved rise after ground correction");
    Check(routes[0].solverCalls==1&&routes[1].solverCalls==1,"both local capsules reach consuming hook");
    Check(routes[0].released==1&&Near(routes[0].snapAfter,-capsuleMargin)&&routes[0].snapBefore<-capsuleMargin,"adhesion removed while capsule-to-feet conversion retained");
    Check(routes[0].submitted.y>0&&routes[0].native.y<0,"direction is changed at actual solver input");
    // Future preview contacts must not erase the active latch's wall evidence.
    for(unsigned i=0;i<20;++i)surfaces.Store(reinterpret_cast<U>(hook.data()),{{static_cast<float>(i),0,99,1},{0,1,0,0},terrainHandle},GetTickCount64());
    Frame(false);Check(state.announced&&At<V>(physics.data(),0x70).y>firstRise,"latched normal survives preview cache eviction");
    Put(hook.data(),0x78,terrainHandle+1);Frame(false);
    Check(state.announced&&flight.active,"later preview or latch cleanup cannot replace armed flight target");
    for(V normal:{V{0,1,0,0},V{.7071068f,.7071068f,0,0},V{0,-1,0,0}}) {
        Reset();scanNormal=normal;Frame();Check(!state.announced&&routes[0].proxy==0,"floor slope and ceiling keep original path");
        Check(Near(At<V>(proxies[0].data(),0xb0).x,nativeVelocity.x)&&Near(At<V>(proxies[0].data(),0xb0).y,nativeVelocity.y),"non-wall native velocity unchanged");
    }
    Reset();Frame(false);Check(!state.announced,"missing original normal leaves native behavior");
    Reset();scanPoint={10,0,0,1};Put(hook.data(),0xa0,scanPoint);Frame();Check(state.announced,"level wall supported without height heuristic");
    Reset();Frame();Put(request.data(),0x58,0ULL);Frame(false);
    Check(flight.active&&routes[0].proxy!=0,"native request expiry alone cannot terminate wall flight");
    (void)EnvDispatch(9905,nullptr,actor.data());Frame(false);
    Check(!state.seen&&routes[0].proxy==0,"cancel ends solver and adhesion scope immediately");
    Check(Near(At<V>(proxies[0].data(),0xb0).y,nativeVelocity.y),"cancel restores native velocity");
    for(float fps:{30.0f,60.0f}){
        Reset();dt=1/fps;airborneWorld=accumulatedGravity=true;
        for(unsigned i=0;i<8;++i)Frame(i==0);
        const V detach=At<V>(physics.data(),0x70);
        nativeBreakQuery=true;unsigned detachArgument=700530;
        (void)EnvDispatch(9905,&detachArgument,actor.data());
        Check(!flight.active&&momentum.active,"native detach before target arrival transfers solved forward speed to inertia");
        for(unsigned i=0;i<6;++i)Frame(false,false);
        const V coast=At<V>(physics.data(),0x70);
        Check(coast.x>detach.x+.5f&&coast.y>detach.y-.5f,"early native detach carries forward with the current solved vertical history");
        unsigned cancelArgument=0;
        (void)EnvDispatch(9905,&cancelArgument,actor.data());Frame(false,false);
        Check(!momentum.active&&routes[0].proxy==0,"damage/manual cancellation still invalidates a coasting route immediately");
        Reset();dt=1/fps;Frame();Put(battle.data(),0x140,900u);
        nativeBreakQuery=true;(void)EnvDispatch(9905,&detachArgument,actor.data());
        Check(!flight.active&&!momentum.active,"native detach after damage cannot grant new momentum");Put(battle.data(),0x140,1000u);
    }
    Reset();Put(physics.data(),8,U{0x123456});Frame();Check(!state.announced,"remote actor excluded");Put(physics.data(),8,reinterpret_cast<U>(actor.data()));
    Reset();ceiling=capsuleMargin;Frame();Check(routes[0].solverCalls==1&&Near(routes[0].rise,0)&&routes[0].released==0,"blocked ceiling preserves collision result");
    Reset();Frame();alignas(16) unsigned char unrelated[0x160]{};Put(unrelated,0xb0,V{3,4,5,7});
    IntegrateHook(unrelated,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr);
    Check(At<V>(unrelated,0xb0).y==4&&At<V>(unrelated,0xb0).w==7,"other solver proxy unchanged");
    ScanContacts ambiguous;V normal{};
    ambiguous.Add({scanPoint,{-1,0,0,0},terrainHandle});ambiguous.Add({scanPoint,{0,1,0,0},terrainHandle});
    Check(!ambiguous.Selected(terrainHandle,scanPoint,normal),"ambiguous surface rejected");
    ScanContacts overflow;for(unsigned i=0;i<65;++i)overflow.Add({scanPoint,scanNormal,terrainHandle});
    Check(!overflow.Selected(terrainHandle,scanPoint,normal),"overflow cannot select partial evidence");
    Check(!WallNormal({0,0,0,0})&&!WallNormal({1,std::numeric_limits<float>::quiet_NaN(),0,0}),"invalid normals excluded");
    for(unsigned kind:{0u,10u,20u,21u}) {
        State s{};Input in{};PullFrame frame{};in.local=in.pulling=in.targetValid=in.surfaceValid=true;
        in.normal={-1,0,0,0};in.anchor={10,6,0,1};in.dt=dt;in.hitType=kind;
        Check(!BeginFrame(s,in,frame),"enemy and unrelated target policy excluded");
    }
    for(float offset:{.2f,0.0f,-.2f}) {
        float copy=offset;Check(!ReleaseDownwardAdhesion(false,12,.2f,capsuleMargin,copy)&&Near(copy,offset),"inactive ground correction unchanged");
        copy=offset;Check(!ReleaseDownwardAdhesion(true,-2,.2f,capsuleMargin,copy)&&Near(copy,offset),"descending pull retains landing correction");
    }
    float nativeAir=-capsuleMargin;
    Check(!ReleaseDownwardAdhesion(true,12,.2f,capsuleMargin,nativeAir)&&Near(nativeAir,-capsuleMargin),"native airborne offset is not treated as adhesion");
    float penetration=-.8f;
    Check(!ReleaseDownwardAdhesion(true,12,.2f,capsuleMargin,penetration)&&Near(penetration,-.8f),"upward penetration correction preserved");
    float horizontalSnap=-5;
    Check(!ReleaseDownwardAdhesion(true,0,0,capsuleMargin,horizontalSnap)&&Near(horizontalSnap,-5),"ordinary horizontal movement keeps original ground correction");
    Check(ReleaseDownwardAdhesion(true,0,0,capsuleMargin,horizontalSnap,true)&&Near(horizontalSnap,-capsuleMargin),"moving wall crest retains collision-solved height until arrival");
    horizontalSnap=-5;
    Check(!ReleaseDownwardAdhesion(true,-2,-.03f,capsuleMargin,horizontalSnap,true)&&Near(horizontalSnap,-5),"descending crest still preserves native landing correction");
    Check(feedCalls>0&&integrateCalls>0&&groundCalls>0,"original pipeline functions remain called");
    Check(EnvDispatch(9901,reinterpret_cast<void*>(2),reinterpret_cast<void*>(3))==9906&&
          EnvDispatch(9902,reinterpret_cast<void*>(2),reinterpret_cast<void*>(3))==9907&&
          EnvDispatch(328,reinterpret_cast<void*>(2),reinterpret_cast<void*>(3))==333,"existing MindBridge and built-in queries forwarded exactly");
    Check(EnvDispatch(9904,nullptr,reinterpret_cast<void*>(3))==0&&EnvDispatch(9906,nullptr,reinterpret_cast<void*>(3))==0,"private wall queries exclude remote actor");
    Reset();Frame();flight.heartbeat=GetTickCount64()-151;Frame(false,false);
    Check(!flight.active&&routes[0].proxy==0,"leaving HKS move state expires flight heartbeat");
    Reset();Frame();(void)EnvDispatch(9905,nullptr,actor.data());
    Check(!flight.active&&EnvDispatch(9904,nullptr,actor.data())==0,"cancelled move window cannot restart flight");
    // Replay the three measured failed trajectories and a longer wall anchor.
    struct Trial {V from,anchor,normal;};
    const Trial trials[]={
      {{14.332f,8.902f,-12.919f,1},{16.452f,15.739f,-23.665f,1},{0,0,1,0}},
      {{13.194f,8.906f,-13.817f,1},{6.697f,16.235f,-18.052f,1},{1,0,0,0}},
      {{15.293f,8.916f,-14.633f,1},{6.697f,16.875f,-15.652f,1},{1,0,0,0}},
      {{0,0,0,1},{50,25,0,1},{-1,0,0,0}}};
    for(float rate:{30.0f,60.0f})for(const auto& trial:trials) {
      Reset();dt=1/rate;scanPoint=trial.anchor;scanNormal=trial.normal;
      Put(physics.data(),0x70,trial.from);Put(hook.data(),0xa0,scanPoint);
      float elapsed=0;unsigned frames=0;
      while(elapsed<5&&!flight.finished) {
        if(elapsed>=.283f)Put(request.data(),0x58,0ULL);
        if(elapsed>=.9f)Put(hook.data(),0x71,static_cast<unsigned char>(0));
        nativeVelocity={1,-9.8f*elapsed,0,0};Frame(frames==0);elapsed+=dt;++frames;
      }
      const V result=At<V>(physics.data(),0x70);
      std::printf("WALL_REPLAY fps=%.0f from_y=%.3f final_y=%.3f elapsed=%.3f crest=%u remaining=%.4f\n",rate,
          trial.from.y,result.y,elapsed,flight.plan.cresting?1u:0u,Length(Minus(result,flight.plan.goal)));
      Check(flight.finished&&!flight.active&&Length(Minus(result,flight.plan.goal))<=.251f,"recorded wall target reached after native request ends");
      Check(flight.plan.cresting&&!flight.plan.crestPending&&
            (flight.plan.goal.x-trial.anchor.x)*trial.normal.x+(flight.plan.goal.z-trial.anchor.z)*trial.normal.z<-.64f,
            "elevated wall arrival completes inward crest phase instead of stopping in front of wall");
      Check(result.y-trial.from.y>7&&elapsed>.283f&&elapsed<4.3f,"slower eased wall flight still covers measured height with bounded arrival time");
      Check(momentum.active&&Length(momentum.velocity)>.25f,"wall arrival hands collision-solved horizontal velocity to inertia instead of clearing it");
    }
    for(float fps:{30.0f,60.0f}){
        Reset();dt=1/fps;airborneWorld=accumulatedGravity=true;
        Put(physics.data(),0x130,V{101,-50,103,107});
        Frame();
        Check(At<float>(physics.data(),0x134)>0,"upward wall solve replaces stale terminal fall speed in the native unprojected velocity history");
        const V history=At<V>(physics.data(),0x130);
        Check(history.x==101&&history.z==103&&history.w==107,"vertical-history repair preserves native horizontal history and W");
        float elapsed=dt;
        while(!flight.finished&&elapsed<5){Frame(false);elapsed+=dt;}
        const V release=At<V>(physics.data(),0x70);
        Check(flight.finished&&momentum.active,"authentic accumulated-gravity route reaches wall crest and arms forward inertia");
        float coast=0;
        while(momentum.active&&coast<1.2f){Frame(false,false);coast+=dt;}
        const V result=At<V>(physics.data(),0x70);
        std::printf("FALL_HISTORY_REPLAY fps=%.0f forward=%.3f drop=%.3f release_y=%.3f next_native_y=%.3f\n",fps,result.x-release.x,result.y-release.y,release.y,At<float>(physics.data(),0x134));
        Check(result.x-release.x>2.5f&&result.y-release.y>-4.5f,"wall release keeps visible forward travel without resuming old terminal descent");
        const float before=At<float>(physics.data(),0x134);
        Frame(false,false);
        Check(std::abs(At<float>(physics.data(),0x134)-before)<.4f,"coast expiration returns smoothly to native gravity without a terminal-speed snap");
    }
    for(float fps:{30.0f,60.0f}){
        Reset();dt=1/fps;airborneWorld=true;nativeVelocity={0,-2,0,7};
        Put(physics.data(),0x70,V{0,10,0,1});
        momentum.Arm(reinterpret_cast<U>(actor.data()),77,V{8,12,0,0},GetTickCount64(),1000);
        float elapsed=0;while(momentum.active&&elapsed<1.2f){Frame(false,false);elapsed+=dt;}
        const V result=At<V>(physics.data(),0x70);
        std::printf("MOMENTUM_REPLAY fps=%.0f drift_x=%.3f fall_y=%.3f t=%.3f\n",fps,result.x,result.y-10,elapsed);
        Check(result.x>3&&result.x<3.5f&&result.y<9&&!momentum.active,"airborne release continues forward while game vertical velocity falls naturally");
        Check(Near(At<V>(proxies[0].data(),0xb0).y,-2)&&Near(At<V>(proxies[0].data(),0xb0).w,7),"inertia keeps original vertical velocity and W exactly");
    }
    Reset();momentum.Arm(reinterpret_cast<U>(actor.data()),78,V{8,0,0,0},GetTickCount64(),1000);
    for(unsigned i=0;i<20&&momentum.active;++i)Frame(false,false);
    Check(momentum.landed&&!momentum.active&&momentum.elapsed<.2f,"native grounded output shortens inertia and restores ground handling");
    Reset();momentum.Arm(reinterpret_cast<U>(actor.data()),79,V{8,0,0,0},GetTickCount64(),1000);blockedWorld=true;Frame(false,false);
    Check(!momentum.active,"collision-removed inertia is never reapplied into a wall");
    Reset();momentum.Arm(reinterpret_cast<U>(actor.data()),80,V{8,0,0,0},GetTickCount64(),1000);Put(battle.data(),0x140,900u);Frame(false,false);
    Check(!momentum.active&&routes[0].proxy==0,"taking damage drops inertia before original hit response");Put(battle.data(),0x140,1000u);
    Reset();blockedWorld=true;
    for(unsigned i=0;i<40&&(!flight.finished||i==0);++i)Frame(i==0);
    Check(flight.finished&&flight.blockedTime>=.30f,"blocked collision ends bounded flight instead of holding indefinitely");
    Flight generations{};Input eligible{};eligible.owner=1;eligible.local=eligible.pulling=eligible.surfaceValid=eligible.targetValid=true;
    eligible.hitType=1;eligible.normal={-1,0,0,0};eligible.anchor={10,6,0,1};
    Check(generations.Pulse(eligible,2,100,1)&&generations.Cancel(1,1),"first flight generation cancels");
    Check(!generations.Pulse(eligible,2,120,2),"same callback window cannot restart cancelled generation");
    Check(generations.Pulse(eligible,2,300,2)&&!generations.Cancel(1,1)&&generations.active,"old cancellation cannot terminate next generation");
    Check(FlightSpeed(1.0f,20,20)<=20&&FlightSpeed(.0167f,20,20)<5,"wall speed reduced and initial acceleration eased");
    Check(FlightSpeed(1.0f,.30f,20)<3&&FlightSpeed(1.0f,1,20)<FlightSpeed(1.0f,4,20),"approach decelerates before the arrival threshold");
    Reset();
    Check(PartyFriend(reinterpret_cast<U>(actor.data()),reinterpret_cast<U>(remoteActor.data())),"friendly player has stable real-session peer identity");
    Check(PlayerLife(reinterpret_cast<U>(actor.data()),true)&&!DownedRecipient(reinterpret_cast<U>(actor.data())),"standing shooter remains alive but cannot be a rescue recipient");
    Check(!PullTarget(reinterpret_cast<U>(actor.data()),reinterpret_cast<U>(remoteActor.data())),"authenticated standing teammate excluded from target selection");
    Put(remoteActor.data(),0x710,static_cast<unsigned char>(1));Put(remoteBattle.data(),0x140,0u);
    unsigned char effectiveTeam{};
    Check(*originalTeam(remoteActor.data(),&effectiveTeam)==77&&At<unsigned char>(remoteActor.data(),0x74)==1,
          "real native team reader applies near-death override without losing the base party affiliation");
    // Execute the real filter CALL instruction with a bounded private-frame
    // harness. Only environment and party records are explicit mocks.
    const unsigned char prefix[]={0x48,0x83,0xec,0x28,0x90,0x90},suffix[]={0x48,0x83,0xc4,0x28,0xc3};
    std::memcpy(image+0x44543c,prefix,sizeof prefix);std::memcpy(image+0x445447,suffix,sizeof suffix);
    PatchJump(image+0x52ce00,reinterpret_cast<void*>(&RelationHook));
    const auto scanRelation=reinterpret_cast<Relation>(image+0x44543c);
    ScanContacts allyContacts;collecting=&allyContacts;unsigned char ownTeam=0,otherTeam=1;
    TeamHook(remoteActor.data(),&otherTeam);
    Check(scanRelation(&ownTeam,&otherTeam,0)==1,"actual native scan call permits authenticated downed teammate");
    Put(remoteActor.data(),0x710,static_cast<unsigned char>(0));Put(remoteBattle.data(),0x140,1000u);
    Check(scanRelation(&ownTeam,&otherTeam,0)==0,"standing teammate remains filtered even on a direct native ray hit");
    Put(remoteActor.data(),0x710,static_cast<unsigned char>(1));Put(remoteBattle.data(),0x140,0u);
    Check(RelationHook(&ownTeam,&otherTeam,0)==0,"same friendly relation outside exact scan call remains untouched");
    collecting=nullptr;
    Check(scanRelation(&ownTeam,&otherTeam,0)==0,"native relation outside local grapple scope unchanged");
    for(unsigned char excluded:{static_cast<unsigned char>(6),static_cast<unsigned char>(15),static_cast<unsigned char>(77)}){
        Put(remoteActor.data(),0x74,excluded);collecting=&allyContacts;TeamHook(remoteActor.data(),&otherTeam);
        Check(scanRelation(&ownTeam,&otherTeam,0)==0,"downed hostile/disguised/tutorial base affiliation cannot gain friendly grapple permission");
    }
    collecting=nullptr;Put(remoteActor.data(),0x74,static_cast<unsigned char>(1));
    Put(remoteActor.data(),0x5a0,reinterpret_cast<U>(localData.data()));
    Check(!PartyFriend(reinterpret_cast<U>(actor.data()),reinterpret_cast<U>(remoteActor.data())),"local player-data clone is not treated as teammate");
    Put(remoteActor.data(),0x5a0,reinterpret_cast<U>(remoteData.data()));Put(peerRecords.data(),0x10,0x0110000100000001ULL);
    Check(!PartyFriend(reinterpret_cast<U>(actor.data()),reinterpret_cast<U>(remoteActor.data())),"local Steam identity is not a remote teammate");
    Put(peerRecords.data(),0x10,0x0110000100000002ULL);Reset();
    originalClassify=&ClassifyFixture;
    auto peerHandle=At<std::uint64_t>(remoteActor.data(),8);
    Check(ClassifyHook(hook.data(),&peerHandle)==21,"downed teammate uses recipient-pull animation and never self-pull classification");
    Put(remoteActor.data(),0x710,static_cast<unsigned char>(0));Put(remoteBattle.data(),0x140,1000u);
    Check(ClassifyHook(hook.data(),&peerHandle)==20,"standing teammate receives no added pull classification");
    Put(remoteActor.data(),0x74,static_cast<unsigned char>(6));
    Check(ClassifyHook(hook.data(),&peerHandle)==20,"enemy target classification unchanged");
    Put(remoteActor.data(),0x74,static_cast<unsigned char>(1));
    for(float fps:{30.0f,60.0f})for(bool downed:{false,true}){
        Reset();dt=1/fps;nativeVelocity={0,-.163f,0,0};
        Put(actor.data(),0x710,static_cast<unsigned char>(downed?1:0));Put(actor.data(),0x714,321.5f);Put(actor.data(),0x718,59.0f);
        Put(battle.data(),0x140,downed?0u:1000u);
        Put(remoteHook.data(),0x70,static_cast<unsigned char>(0));Put(remoteHook.data(),0x71,static_cast<unsigned char>(0));
        NetworkApplyHook(remoteHook.data(),nullptr);
        Check(networkCalls==1&&allyFlight.active==downed,"first native network update arms only a downed receiver before wire binding");
        const auto generation=allyFlight.generation;WireHook(hook.data(),&peerHandle,0,nullptr);
        Check(wireCalls==1&&allyFlight.generation==generation,"duplicate original wire attachment cannot restart teammate pull");
        float elapsed=0;while(allyFlight.active&&elapsed<5){Frame(false,false);elapsed+=dt;}
        const auto final=At<V>(physics.data(),0x70);
        std::printf("ALLY_REPLAY fps=%.0f downed=%u end_x=%.3f t=%.3f remaining=%.3f\n",fps,downed?1u:0u,final.x,elapsed,allyFlight.lastDistance);
        Check(!allyFlight.active&&(downed?(final.x>17.4f&&final.x<18.1f&&elapsed<2.5f):Near(final.x,0)),"downed receiver reaches shooter while standing receiver stays at original position");
        Check(At<unsigned>(battle.data(),0x140)==(downed?0u:1000u)&&At<unsigned char>(actor.data(),0x710)==(downed?1:0)
              &&Near(At<float>(actor.data(),0x714),321.5f)&&Near(At<float>(actor.data(),0x718),59),"pull preserves recipient health downed state rescue gauge and timer");
        Check(remotePosition.x==20&&remotePosition.y==0&&At<unsigned>(remoteBattle.data(),0x140)==1000,"remote authoritative position and health are never written");
    }
    Put(actor.data(),0x710,static_cast<unsigned char>(1));Put(battle.data(),0x140,0u);
    Reset();NetworkApplyHook(remoteHook.data(),nullptr);blockedWorld=true;
    for(unsigned i=0;i<70&&allyFlight.active;++i)Frame(false,false);
    Check(!allyFlight.active&&allyFlight.blockedTime>=.35f,"blocked teammate pull stops with native collision retained");
    Reset();NetworkApplyHook(remoteHook.data(),nullptr);Put(peerManager.data(),0x80,reinterpret_cast<U>(peerRecords.data()));
    Frame(false,false);Check(!allyFlight.active&&routes[0].proxy==0,"leaving native party session cancels teammate movement and restores native pipeline");
    Put(peerManager.data(),0x80,reinterpret_cast<U>(peerRecords.data()+0xf0));
    Reset();nativeVelocity={0,-.163f,0,0};NetworkApplyHook(remoteHook.data(),nullptr);Frame(false,false);
    Check(allyFlight.active&&routes[0].kind==2&&StillPulling(routes[0]),"downed receiver has a live native physics route before revival");
    const V beforeRevive=At<V>(physics.data(),0x70);
    Put(actor.data(),0x710,static_cast<unsigned char>(0));Put(battle.data(),0x140,1000u);
    Check(!StillPulling(routes[0]),"revival invalidates a queued receiver route before the next solver consumption");
    Frame(false,false);Check(!allyFlight.active&&routes[0].proxy==0&&Near(At<V>(physics.data(),0x70).x,beforeRevive.x),"revived receiver stops before another pull step");
    Reset();Put(battle.data(),0x140,0u);NetworkApplyHook(remoteHook.data(),nullptr);
    Check(!allyFlight.active,"fully dead recipient excluded from teammate pull");Put(battle.data(),0x140,1000u);
    Reset();Put(actor.data(),0x710,static_cast<unsigned char>(1));Put(battle.data(),0x140,0u);
    Put(remoteBattle.data(),0x140,0u);NetworkApplyHook(remoteHook.data(),nullptr);
    Check(!allyFlight.active,"invalid dead shooter cannot initiate teammate pull");Put(remoteBattle.data(),0x140,1000u);
    Put(actor.data(),0x710,static_cast<unsigned char>(0));Put(battle.data(),0x140,1000u);
    // The exact F6-owned NPC is a separate local-authority path, with no
    // invented Steam/session record and no general exception for tutorial NPCs.
    for(float fps:{30.0f,60.0f})for(bool downed:{false,true}){
        SetupDebug(downed);dt=1/fps;
        Check(DebugTarget(reinterpret_cast<U>(debugActor.data()))==downed,"paired F6 snapshot authorizes only the downed native target");
        Check(!PartyFriend(reinterpret_cast<U>(actor.data()),reinterpret_cast<U>(debugActor.data())),"F6 NPC never impersonates a real remote peer");
        auto npcHandle=At<std::uint64_t>(debugActor.data(),8);
        Check(ClassifyHook(hook.data(),&npcHandle)==(downed?21u:20u),"F6 pull classification applies only while downed");
        collecting=&allyContacts;TeamHook(debugActor.data(),&otherTeam);
        Check(scanRelation(&ownTeam,&otherTeam,0)==(downed?1:0),"F6 local grapple filter rejects a standing target");collecting=nullptr;
        const auto savedActor=debugActor;const auto savedBattle=debugBattle;const auto savedPlayer=actor;
        float elapsed=0;DebugFrame();elapsed+=dt;
        const auto generation=debugFlight.generation;
        Check(routes[0].proxy==0&&(downed?(debugFlight.active&&routes[2].solverCalls==1&&routes[3].solverCalls==1):(!debugFlight.active&&routes[2].proxy==0&&routes[3].proxy==0)),"F6 latch drives both downed NPC capsules and never arms a standing target");
        while(debugFlight.active&&elapsed<5){PublishDebug(downed);DebugFrame();elapsed+=dt;}
        const auto final=At<V>(debugPhysics.data(),0x70);
        std::printf("F6_NPC_REPLAY fps=%.0f downed=%u end_x=%.3f t=%.3f remaining=%.3f\n",fps,downed?1u:0u,final.x,elapsed,debugFlight.lastDistance);
        Check(!debugFlight.active&&(downed?(final.x>2.1f&&final.x<2.6f&&elapsed<2.5f):Near(final.x,20)),"downed F6 NPC reaches shooter while standing target keeps its original position");
        Check(debugActor==savedActor&&debugBattle==savedBattle&&actor==savedPlayer,"F6 pull preserves all actor life rescue fields and player actor bytes");
        DebugFrame();Check(debugFlight.generation==generation&&!debugFlight.active,"persistent completed latch cannot rearm F6 movement every frame");
        Put(hook.data(),0x71,static_cast<unsigned char>(0));DebugFrame();Put(debugPhysics.data(),0x70,V{20,0,0,1});
        Put(hook.data(),0x71,static_cast<unsigned char>(1));DebugFrame();
        Check(downed?(debugFlight.active&&debugFlight.generation!=generation):(!debugFlight.active&&debugFlight.generation==generation),"a new original latch can re-pull only the downed F6 target");
    }
    SetupDebug(true);const auto validSnapshot=rescueSnapshot;
    for(unsigned which=0;which<12;++which){
        rescueSnapshot=validSnapshot;
        switch(which){case 0:rescueSnapshot.serial=0;break;case 1:rescueSnapshot.tick=GetTickCount64()-2001;break;
            case 2:rescueSnapshot.targetHandle++;break;case 3:rescueSnapshot.player++;break;case 4:rescueSnapshot.data++;break;
            case 5:rescueSnapshot.map++;break;case 6:rescueSnapshot.failure=1;break;case 7:rescueSnapshot.exception=1;break;
            case 8:rescueSnapshot.reserved&=~8u;break;case 9:rescueSnapshot.state=6;break;case 10:rescueSnapshot.gaugeMilli=0;break;case 11:rescueSnapshot.size=79;break;}
        Check(!DebugTarget(reinterpret_cast<U>(debugActor.data())),"invalid stale foreign or incomplete rescue publication cannot authorize NPC");
    }
    rescueSnapshot=validSnapshot;debugAuthority=false;Check(!DebugTarget(reinterpret_cast<U>(debugActor.data())),"remote-owned NPC excluded even with valid rescue snapshot");debugAuthority=true;
    Put(debugActor.data(),0x68,521040011u);Check(!DebugTarget(reinterpret_cast<U>(debugActor.data())),"another NPC of same team is excluded");Put(debugActor.data(),0x68,521040010u);
    Put(debugActor.data(),0x5a0,reinterpret_cast<U>(localData.data()));Check(!DebugTarget(reinterpret_cast<U>(debugActor.data())),"NPC sharing local player profile excluded");Put(debugActor.data(),0x5a0,reinterpret_cast<U>(debugData.data()));
    Put(world.data(),0x174f0,reinterpret_cast<U>(remoteActor.data()));Check(!DebugTarget(reinterpret_cast<U>(debugActor.data())),"controlled override cannot borrow Core primary snapshot");Put(world.data(),0x174f0,U{});
    SetupDebug(true);DebugFrame();++rescueSnapshot.serial;DebugFrame(false);
    Check(!debugFlight.active&&routes[2].proxy==0,"new Core command serial cancels old NPC flight before solver");
    SetupDebug(true);DebugFrame();rescueSnapshot.state=6;DebugFrame(false);
    Check(!debugFlight.active&&routes[2].proxy==0,"rescue transition immediately stops NPC pull");
    SetupDebug(true);DebugFrame();const V beforeNpcRevive=At<V>(debugPhysics.data(),0x70);
    Check(debugFlight.active&&StillPulling(routes[2]),"downed F6 target has a live route before revival");
    Put(debugActor.data(),0x710,static_cast<unsigned char>(0));Put(debugBattle.data(),0x140,1000u);
    Check(!StillPulling(routes[2]),"actual revived NPC state immediately invalidates even a stale downed snapshot");
    PublishDebug(false);DebugFrame(false);
    Check(!debugFlight.active&&routes[2].proxy==0&&Near(At<V>(debugPhysics.data(),0x70).x,beforeNpcRevive.x),"standing publication stops F6 motion without one more pull step");
    SetupDebug(true);blockedWorld=true;for(unsigned i=0;i<70&&(i==0||debugFlight.active);++i)DebugFrame();
    Check(!debugFlight.active&&debugFlight.blockedTime>=.35f,"F6 NPC keeps collision and bounded blocked exit");
    SetupDebug(true);momentum.Arm(reinterpret_cast<U>(actor.data()),90,V{8,0,0,0},GetTickCount64(),1000);DebugFrame();
    Check(routes[0].kind==3&&routes[2].kind==4&&StillPulling(routes[0])&&StillPulling(routes[2]),"NPC and local inertia retain independent physics routes in same frame");
    SetupDebug(true);debugReady=false;DebugFrame();Check(!debugFlight.active,"missing matching optional debug platform leaves NPC unchanged");
    // Reopen the actual helper body after the earlier isolated relation-CALL
    // harness. Mock scene/pose providers, not its hit filtering/result logic.
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i)if(0x4452e0>=section[i].VirtualAddress&&0x44563f<=section[i].VirtualAddress+section[i].SizeOfRawData)
        std::memcpy(image+0x4452e0,bytes.data()+section[i].PointerToRawData+0x4452e0-section[i].VirtualAddress,0x35f);
    PatchJump(image+0xd94c40,reinterpret_cast<void*>(&CollectorInitFixture));PatchJump(image+0xd94f00,reinterpret_cast<void*>(&CollectorReserveFixture));
    PatchJump(image+0xd94d30,reinterpret_cast<void*>(&CollectorEndFixture));PatchJump(image+0x1a0fd90,reinterpret_cast<void*>(&CollectorEndFixture));
    PatchJump(image+0xdaece0,reinterpret_cast<void*>(&RayHook));PatchJump(image+0xdb1590,reinterpret_cast<void*>(&AimedBodyFixture));
    PatchJump(image+0xda2830,reinterpret_cast<void*>(&BoneKindFixture));PatchJump(image+0xda28e0,reinterpret_cast<void*>(&BoneIdFixture));
    PatchJump(image+0xda2760,reinterpret_cast<void*>(&TerrainInfoFixture));PatchJump(image+0x3d1290,reinterpret_cast<void*>(&RootMatrixFixture));
    PatchJump(image+0x39be40,reinterpret_cast<void*>(&HitBoneMatrixFixture));
    originalAimHelper=reinterpret_cast<AimHelper>(image+0x4452e0);originalRay=&AimedRayFixture;
    Put(image,0x3c1e028,reinterpret_cast<U>(sceneQuery.data()));Put(sceneQuery.data(),0x98,reinterpret_cast<U>(sceneQuery.data()));
    Put(image,0x2c307f8+0x4b8,reinterpret_cast<U>(&PoseMatrixFixture));
    playerCollectionVtable={reinterpret_cast<U>(&CollectionCountFixture),0,reinterpret_cast<U>(&CollectionAtFixture)};
    Put(world.data(),0x9a40,reinterpret_cast<U>(playerCollectionVtable.data()));
    Put(localData.data(),8,0u);Put(remoteData.data(),8,1u);Put(debugData.data(),8,15u);
    Put(remoteModules.data(),8,reinterpret_cast<U>(remoteRequest.data()));Put(remoteRequest.data(),0xec,123);
    Check(MH_Initialize()==MH_OK&&teamCall.Install(image+0x445428,GrappleGame::TeamScanCallBytes,reinterpret_cast<void*>(&TeamHook)),"native aim sweep uses production narrow team CALL while shared getter stays unchanged");
    for(bool downed:{false,true}){
        SetupDebug(downed);Put(debugPhysics.data(),0x70,V{10,0,.8f,1});
        aimBodyActor=reinterpret_cast<U>(debugActor.data());Put(aimBodyProxy.data(),8,static_cast<unsigned short>(2));Put(aimBodyProxy.data(),0x10,aimBodyActor);
        V nativePoint{};reinterpret_cast<Position>(image+0x3d0e80)(debugActor.data(),&nativePoint);
        Check(Near(nativePoint.y,downed?.45f:1.1f)&&Near(nativePoint.z,.8f),"actual configured pose-point getter follows standing/downed provider matrix");
        AimQuery input{};input.from={0,1.2f,0,1};input.delta={20,0,0,0};
        unsigned char team=0;collecting=&allyContacts;aimWall=false;aimRayCalls=0;
        if(!downed){
            Check(!RescueReady(rescueSnapshot,GetTickCount64())&&!DebugTarget(aimBodyActor)&&!ChooseFriend(input).actor,"standing F6 publication is excluded from rescue readiness and cone selection");
            AimQuery standing=input;AimHelperHook(nullptr,&standing,&team,0,~std::uint64_t{},nullptr);
            Check(!standing.valid&&aimRayCalls==1&&Near(aimDirections[0].z,0),"standing F6 target receives no direction assist");
            AimQuery direct=input;direct.delta=Minus(nativePoint,direct.from);aimRayCalls=0;
            AimHelperHook(nullptr,&direct,&team,0,~std::uint64_t{},nullptr);
            Check(!direct.valid&&aimRayCalls==1,"direct native bone hit on standing F6 target remains filtered");
            continue;
        }
        for(unsigned kind:{0u,5u,14u}){Put(debugActor.data(),0x70,kind);Check(DebugTarget(aimBodyActor),"correct native NPC ID gate accepts each independent creation-kind enum");}
        AimQuery original=input;originalAimHelper(nullptr,&original,&team,0,~std::uint64_t{},nullptr);
        Check(!original.valid&&aimRayCalls==1,"actual original thin ray misses the valid off-axis F6 target");
        AimQuery selected=input;aimRayCalls=0;AimHelperHook(nullptr,&selected,&team,0,~std::uint64_t{},nullptr);
        Check(selected.valid&&selected.target==At<std::uint64_t>(debugActor.data(),8)&&selected.bone==123&&aimRayCalls==1,"production friendly assist reaches actual native helper bone/identity output");
        Check(!std::memcmp(&selected,&input,0x20)&&aimDirections[0].z>1,"only temporary ray direction changes and native input start/delta stay exact");
        AimQuery stale=input;stale.target=At<std::uint64_t>(debugActor.data(),8);hitBoneReady=false;aimRayCalls=0;
        AimHelperHook(nullptr,&stale,&team,0,~std::uint64_t{},nullptr);
        Check(!stale.valid&&aimRayCalls==2,"native hit-valid before failed bone resolution cannot reuse stale friendly identity");hitBoneReady=true;
        aimWall=true;AimQuery blocked=input;aimRayCalls=0;AimHelperHook(nullptr,&blocked,&team,0,~std::uint64_t{},nullptr);
        Check(blocked.valid&&blocked.target==terrainHandle&&aimRayCalls==2&&Near(aimDirections[1].z,0),"occluding native terrain rejects friendly assist and reruns original ray");
        aimWall=false;Put(debugPhysics.data(),0x70,V{10,0,4,1});AimQuery outside=input;aimRayCalls=0;AimHelperHook(nullptr,&outside,&team,0,~std::uint64_t{},nullptr);
        Check(!outside.valid&&aimRayCalls==1&&Near(aimDirections[0].z,0),"outside-cone friend retains original targeting");
        Put(debugPhysics.data(),0x70,V{21,0,0,1});Check(!ChooseFriend(input).actor,"friendly aim preserves native 20m ray range");
        Put(debugPhysics.data(),0x70,V{10,0,.8f,1});collecting=nullptr;AimQuery noScope=input;aimRayCalls=0;AimHelperHook(nullptr,&noScope,&team,0,~std::uint64_t{},nullptr);
        Check(!noScope.valid&&aimRayCalls==1,"other native helper callers gain no friendly aim behavior");
    }
    SetupDebug(false);debugReady=false;remotePosition={10,0,.8f,1};aimBodyActor=reinterpret_cast<U>(remoteActor.data());Put(aimBodyProxy.data(),0x10,aimBodyActor);
    AimQuery peerQuery{};peerQuery.from={0,1.2f,0,1};peerQuery.delta={20,0,0,0};unsigned char own=0;collecting=&allyContacts;aimRayCalls=0;aimWall=false;
    AimQuery standingPeer=peerQuery;AimHelperHook(nullptr,&standingPeer,&own,0,~std::uint64_t{},nullptr);
    Check(!standingPeer.valid&&aimRayCalls==1&&Near(aimDirections[0].z,0),"authenticated standing peer receives no native cone assistance");
    Put(remoteActor.data(),0x710,static_cast<unsigned char>(1));Put(remoteBattle.data(),0x140,0u);aimRayCalls=0;
    AimHelperHook(nullptr,&peerQuery,&own,0,~std::uint64_t{},nullptr);
    Check(peerQuery.valid&&peerQuery.target==At<std::uint64_t>(remoteActor.data(),8),"native player collection plus authenticated downed peer enables original friend aim route");
    Put(remoteActor.data(),0x74,static_cast<unsigned char>(6));AimQuery enemyLocked{};enemyLocked.from=peerQuery.from;enemyLocked.delta=peerQuery.delta;
    const auto enemyHandle=At<std::uint64_t>(remoteActor.data(),8);aimRayCalls=0;AimHelperHook(nullptr,&enemyLocked,&own,1,enemyHandle,&remotePosition);
    Check(aimRayCalls==1&&Near(aimDirections[0].z,0),"explicit native enemy aim identity is never stolen for friend assist");Put(remoteActor.data(),0x74,static_cast<unsigned char>(1));
    Put(remoteActor.data(),0x710,static_cast<unsigned char>(0));Put(remoteBattle.data(),0x140,1000u);
    // Exercise native encode/decode with the recorded sign-extended F6 raw
    // handle. Its raw epoch differs from the world, so BOTH actual native
    // functions preserve it, even though PGD id15 is absent from the roster.
    SetupDebug(true);collecting=&allyContacts;
    using Encoder=std::uint64_t*(__fastcall*)(std::uint64_t*,std::uint64_t);
    const auto rawNpc=At<std::uint64_t>(debugActor.data(),8);std::uint64_t nativeEncoded{};
    reinterpret_cast<Encoder>(image+0xaec590)(&nativeEncoded,rawNpc);
    Check(ResolveEncoded(&rawNpc)==reinterpret_cast<U>(debugActor.data()),"real decoder accepts recorded sign-extended raw F6 handle");
    Check(nativeEncoded==rawNpc&&ResolveEncoded(&nativeEncoded)==reinterpret_cast<U>(debugActor.data()),"actual native encode/decode preserves recorded F6 identity without a session roster entry");
    Check(!std::memcmp(image+0xaec590,GrappleGame::EncodeTargetBytes,32)&&!std::memcmp(image+0xaec6d0,GrappleGame::DecodeTargetBytes,32)
        &&!std::memcmp(image+0x4462d8,GrappleGame::ActorEncodingCallBytes,8),"public native handle functions and original hookshot encoder call remain exact");
    Check(teamCall.Restore()&&MH_Uninitialize()==MH_OK,"native targeting sweep restores its owned team call");collecting=nullptr;
    Reset();
    originalClassify=reinterpret_cast<ClassifyTarget>(image+0x448400);
    alignas(16) unsigned char manager[0x30]{};
    Put(manager,0x10,reinterpret_cast<U>(image+0x408030));
    Check(!ChainManager(reinterpret_cast<U>(manager),&FakeEnv),"never replace builtin slot before MindBridge installs");
    Put(manager,0x10,reinterpret_cast<U>(&FakeEnv));
    Check(ChainManager(reinterpret_cast<U>(manager),&FakeEnv)&&At<U>(manager,0x10)==reinterpret_cast<U>(&EnvDispatch),"qualified callback CAS chains existing backend");
    Check(!ChainManager(reinterpret_cast<U>(manager),&FakeEnv)&&!ChainManager(0,&FakeEnv),"unknown or invalid callback slot is not overwritten");
    const HMODULE provider=LoadLibraryExW(argv[3],nullptr,DONT_RESOLVE_DLL_REFERENCES);
    Check(provider!=nullptr,"actual GameplayFixes provider mapped without initialization");
    if(provider) {
        const auto providerBase=reinterpret_cast<U>(provider);
        const auto* providerNt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(providerBase+reinterpret_cast<const IMAGE_DOS_HEADER*>(providerBase)->e_lfanew);
        Check(QualifiedBridge(provider,providerBase+providerNt->OptionalHeader.AddressOfEntryPoint),"callback inside provider code qualifies without any provider hash");
        Check(!QualifiedBridge(provider,providerBase)&&!QualifiedBridge(provider,providerBase+providerNt->OptionalHeader.SizeOfImage),"provider headers and addresses past the image are rejected");
        Check(!QualifiedBridge(provider,reinterpret_cast<U>(image+0x408030))&&!QualifiedBridge(nullptr,providerBase+providerNt->OptionalHeader.AddressOfEntryPoint)&&!QualifiedBridge(provider,0),"builtin game callback, missing provider and empty slot are rejected");
    }
    if(provider)FreeLibrary(provider);
    // Restore mocked private bytes before checking all production detours.
    for(const auto& pin:GrappleGame::Pins)std::memcpy(image+pin.rva,pin.bytes,pin.length);
    Check(MH_Initialize()==MH_OK,"detour runtime init");
    // Replay the reported guard failure, then prove the narrow replacement
    // leaves that exact shared entry intact while the real grapple CALL works.
    void* oldTeam{};
    Check(MH_CreateHook(image+0x3d1b30,reinterpret_cast<void*>(&TeamHook),&oldTeam)==MH_OK&&MH_EnableHook(image+0x3d1b30)==MH_OK
        &&std::memcmp(image+0x3d1b30,GrappleGame::TeamInfoBytes,20)!=0,"v6 common team detour reproduces shared Core rescue ABI rejection");
    Check(MH_DisableHook(image+0x3d1b30)==MH_OK&&MH_RemoveHook(image+0x3d1b30)==MH_OK,"remove reproduced v6 incompatible team detour");
    Check(teamCall.Install(image+0x445428,GrappleGame::TeamScanCallBytes,reinterpret_cast<void*>(&TeamHook)),"aligned original grapple CALL installs atomic near relay");
    Check(!std::memcmp(image+0x3d1b30,GrappleGame::TeamInfoBytes,20)&&!std::memcmp(image+0x44542d,GrappleGame::TeamScanCallBytes+5,3),"F6 common team entry and following instruction bytes remain exact");
    const unsigned char teamPrefix[]={0x41,0x55,0x48,0x83,0xec,0x20,0x49,0x89,0xd5,0x90,0x90,0x90,0x90,0x90,0x90};
    const unsigned char teamSuffix[]={0x48,0x83,0xc4,0x20,0x41,0x5d,0xc3};
    std::memcpy(image+0x445419,teamPrefix,sizeof teamPrefix);std::memcpy(image+0x445433,teamSuffix,sizeof teamSuffix);
    collecting=&allyContacts;scanCandidate=0;
    const auto scanTeamCall=reinterpret_cast<TeamInfo>(image+0x445419);
    Check(scanTeamCall(remoteActor.data(),&otherTeam)==&otherTeam&&scanCandidate==reinterpret_cast<U>(remoteActor.data()),"real original team CALL reaches scoped capture with original result");collecting=nullptr;
    GrappleNearCall duplicate;
    Check(!duplicate.Install(image+0x445428,GrappleGame::TeamScanCallBytes,reinterpret_cast<void*>(&TeamHook)),"foreign CALL ownership is never overwritten");
    const LONG64 ownedWord=At<LONG64>(image,0x445428);Put(image,0x445428,ownedWord^0x1000000000000000LL);
    Check(!teamCall.Restore()&&At<LONG64>(image,0x445428)==(ownedWord^0x1000000000000000LL),"restore preserves unexpected replacement bytes");Put(image,0x445428,ownedWord);
    Check(teamCall.Restore()&&!std::memcmp(image+0x445428,GrappleGame::TeamScanCallBytes,8),"owned original CALL and relay restore exactly");
    const U targets[]={0x4456f0,0x4452e0,0xdaece0,0x468b80,0x1a36690,0x471360,0x469b20,0x52ce00,0x448400,0x4474b0,0x448000};
    void* trampolines[11]{};
    for(unsigned i=0;i<11;++i)Check(MH_CreateHook(image+targets[i],reinterpret_cast<void*>(&FeedFixture),&trampolines[i])==MH_OK&&trampolines[i],"real production prologue supports trampoline");
    for(U target:targets)Check(MH_QueueEnableHook(image+target)==MH_OK,"queue production hook");
    Check(MH_ApplyQueued()==MH_OK,"eleven game hooks enable together");
    for(U target:targets)Check(MH_DisableHook(image+target)==MH_OK&&MH_RemoveHook(image+target)==MH_OK,"real hook restores and releases");
    if(argc==6){
        const HMODULE debugCore=LoadLibraryExW(argv[4],nullptr,DONT_RESOLVE_DLL_REFERENCES),debugPanel=LoadLibraryExW(argv[5],nullptr,DONT_RESOLVE_DLL_REFERENCES);
        Check(debugCore&&debugPanel&&QualifiedDebugPair(debugCore,debugPanel),"actual current Core and Panel qualify exact rescue publication without initialization");
        if(debugCore&&debugPanel){
            auto* poll=reinterpret_cast<unsigned char*>(debugPanel)+GrappleDebug::PanelPollRva;void* pollTrampoline{};
            Check(MH_CreateHook(poll,reinterpret_cast<void*>(&RescuePollHook),&pollTrampoline)==MH_OK&&pollTrampoline&&MH_EnableHook(poll)==MH_OK,"actual Panel rescue export supports transparent observer trampoline");
            originalRescuePoll=&RescuePollFixture;debugReady=true;rescuePollCalls=0;
            rescuePublisherReturn=reinterpret_cast<U>(debugCore)+GrappleDebug::CorePublishReturnRva;
            RescueSnapshot publication{};publication.serial=789;publication.targetHandle=0x10000003;
            ObserveRescue(&publication,rescuePublisherReturn+1);Check(rescueSnapshot.serial!=789,"same-layout snapshot from wrong Core caller is ignored");
            // Private mapped Core harness executes a six-byte call at the real
            // publisher return boundary; no uninitialized Core/Panel logic runs.
            auto* site=reinterpret_cast<unsigned char*>(debugCore)+0x2e3d8;unsigned char saved[64]{};std::memcpy(saved,site,sizeof saved);DWORD protection{},unused{};
            Require(VirtualProtect(site,sizeof saved,PAGE_EXECUTE_READWRITE,&protection)!=FALSE,"private Core caller harness writable");
            const unsigned char stack[]={0x48,0x83,0xec,0x28},call[]={0xff,0x15,0x1a,0,0,0},done[]={0x48,0x83,0xc4,0x28,0xc3};
            std::memcpy(site+4,stack,4);std::memcpy(site+8,call,6);std::memcpy(site+14,done,5);Put(site,0x28,reinterpret_cast<U>(poll));
            FlushInstructionCache(GetCurrentProcess(),site,sizeof saved);
            const auto forwarded=reinterpret_cast<RescuePoll>(site+4)(&publication);
            Check(forwarded==7&&rescuePollCalls==1&&rescueSnapshot.serial==789&&rescueSnapshot.targetHandle==publication.targetHandle,"actual Core call boundary reaches Panel observer and preserves original return");
            const auto observed=rescueSnapshot;Check(!std::memcmp(&observed,&publication,80),"all 80 publication bytes preserved by observer");
            publication={};(void)reinterpret_cast<RescuePoll>(site+4)(&publication);Check(rescueSnapshot.targetHandle==0,"empty Core publication revokes prior NPC target");
            std::memcpy(site,saved,sizeof saved);VirtualProtect(site,sizeof saved,protection,&unused);FlushInstructionCache(GetCurrentProcess(),site,sizeof saved);
            Check(MH_DisableHook(poll)==MH_OK&&MH_RemoveHook(poll)==MH_OK&&QualifiedDebugPair(debugCore,debugPanel),"current paired DLL code restores exactly after observer check");
        }
        if(debugCore)FreeLibrary(debugCore);if(debugPanel)FreeLibrary(debugPanel);
    } else {
        std::puts("SKIP paired observer: external Core and Panel fixtures not supplied");
    }
    Check(MH_Uninitialize()==MH_OK,"detour runtime released");
    for(const auto& pin:GrappleGame::Pins)Check(!std::memcmp(image+pin.rva,pin.bytes,pin.length),"all exact prologues restored");
    VirtualFree(fieldCode,0,MEM_RELEASE);nativeNpcFields=nullptr;VirtualFree(image,0,MEM_RELEASE);image=nullptr;
    HMODULE dll=LoadLibraryW(argv[2]);Check(dll!=nullptr,"production dll load");
    const auto contract=reinterpret_cast<unsigned(*)()>(GetProcAddress(dll,"EldenNR_WylderGrappleContractV10"));
    Check(contract&&contract()==10,"v10 built contract readback");FreeLibrary(dll);
    char after[65]{};Check(HavokCapacity::FileSha256(argv[1],after)&&!std::strcmp(sha,after),"source artifact unchanged");
    if(failures){std::printf("FAILED %u of %u assertions; full scoped sweep completed\n",failures,assertions);return 1;}
    std::printf("PASS %u assertions; downed-only peer/F6 aim and pull, standing rejection and revival cancellation PASS; real ChrIns field copy, configured pose getter, native grapple helper fallback and original target encode/decode PASS; wall inertia and authenticated receiver regression PASS; eleven game hooks and narrow team CALL PASS; Havok terrain and gameplay NOT_RUN\n",assertions);
}
