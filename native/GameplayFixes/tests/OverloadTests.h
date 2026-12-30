// Included in CocktailMulticastTests.cpp. Run the production pose, Magic request construction,
// Probe/Dispatch, OnCreate and MultiShot paths. Stub only the engine calls and the entropy source.
namespace recluse_overload {
namespace fixture {
int rolls=0,seen=0,wire[3]{},effect=0,which=-1,slot=-1,freed=0;
unsigned next=0;
bool DrawOne(unsigned& out) noexcept {++rolls;out=next;return true;}
Mat* __fastcall Root(void* chr,Mat* m){assert(chr==player);*m=Mat{};return m;}
bool __fastcall Dummy(void* chr,const int* d,Mat* m){
    assert(chr==player&&*d>=5000);*m=Mat{};m->m[3][1]=float(*d);return true;
}
Vec* __fastcall Euler(Vec* v,const Mat*){*v=Vec{};return v;}
void* __fastcall Emitter(void* p,int key,void* chr){
    assert(p==player+0x338&&chr==player);slot=(key-1000001)/10;return chr;
}
void* __fastcall Init(void* p,void* chr){assert(chr==player);memset(p,0xcc,0x100);return p;}
// Actual private Magic roots. check_plan.py checks these against the generated PARAM_ROWS.
constexpr int ids[10][3]={{300},{304},{313},{},{320,337},{338},{340,341,342},{343,345},{346},{347}};
void __fastcall Magic(void* p,int id,int ref,int source){
    assert(source==6&&id>=9795210&&id<=9795219&&ref==slot&&ref>=0&&ref<=6&&ref!=3);
    if(which<0)which=id-9795210;
    assert(which==id-9795210&&ids[which][ref%4]>0);
    auto* req=static_cast<uint8_t*>(p);
    Put(req,0xc,id);Put(req,0x18,9795000+ids[which][ref%4]+(ref>=4?100:0));Put(req,0x38,source);
}
void __fastcall Position(void*,const Vec* p,const Vec*){
    assert(p->y==float(kRecipes[which].dmy[slot%4]));
}
bool __fastcall Fire(void* p,void* emitter){
    auto* req=static_cast<uint8_t*>(p);
    assert(emitter==player&&Read<int>(req,0x44)==0&&Read<uint16_t>(req,0x40)==0x0101);
    for(int i=0xb4;i<0xd0;++i)assert(!req[i]);
    assert(seen<3);wire[seen++]=Read<int>(req,0x18);
    return true;
}
void __fastcall Free(void*){++freed;}
UP __fastcall Apply(void* chr,int id,bool flag){
    assert(chr==player&&!flag&&!effect);effect=id;return 1;
}
}
UP TestNative(UP rva) noexcept {
    using namespace fixture;
    switch(rva){
    case kDmyMatrixRva:return reinterpret_cast<UP>(Dummy);
    case kChrMatrixRva:return reinterpret_cast<UP>(Root);
    case kMatrixEulerRva:return reinterpret_cast<UP>(Euler);
    case kShotEmitterRva:return reinterpret_cast<UP>(Emitter);
    case kShotInitRva:return reinterpret_cast<UP>(Init);
    case kShotMagicRva:return reinterpret_cast<UP>(Magic);
    case kShotPoseRva:return reinterpret_cast<UP>(Position);
    case kShotFireRva:return reinterpret_cast<UP>(Fire);
    case kShotFreeRva:return reinterpret_cast<UP>(Free);
    case 0x3c7fd0:return reinterpret_cast<UP>(Apply);
    default:assert(false);return 0;
    }
}
void RunTests(){
    using namespace fixture;
    ready=true;
    drawRandom=DrawOne;
    int cases=0;
    remoteOwner=false;
    Cards(player,3,true,false);
    for(int i=0;i<10;++i){Cast(kProbe+i);assert(madeCount==1&&rolls==0);}
    for(int from=0;from<10;++from)for(bool big:{false,true}){
        int mask=0;
        for(int k=0;k<(from<4?3:5);++k){
            const int prior=rolls;
            fixture::next=static_cast<unsigned>(k);
            seen=freed=effect=0;which=-1;
            remoteOwner=false;
            Cards(player,3,big,true);
            Cast(kProbe+from);
            assert(madeCount==1&&rolls==prior+1&&seen==freed);
            const int dest=effect==1800300?3:which;
            assert(dest>=0&&dest<10&&dest!=from&&(dest<4)==(from<4));
            assert(effect==(dest==2?1800200:dest==3?1800300:dest==9?1801500:0));
            assert(seen==kRecipes[dest].count&&!(mask&(1<<dest)));
            mask|=1<<dest;
            // Peer sees a native effect add and/or exact fired rows. Even mismatched local markers
            // and a different next draw must not change the received cast or create a second one.
            for(bool remote:{false,true}){
                remoteOwner=remote;
                if(remote){
                    Cards(teammate,3,!big,true);
                    fixture::next+=2;
                    Cast(kProbe+from);assert(madeCount==1);
                }
                for(int i=0;i<seen;++i){
                    int expected=9795000+ids[dest][i]+(big?100:0);
                    assert(wire[i]==expected);
                    Cast(wire[i]);assert(madeCount==1&&Row(0)==expected);
                }
                assert(rolls==prior+1);
            }
            ++cases;
        }
        assert(mask==((from<4?15:1008)^(1<<from)));
    }
    for(bool remote:{false,true}){
        remoteOwner=remote;
        Cards(remote?teammate:player,3,true,true);
        for(int id:{1263586,1263587,1263588,1263589,1263650,1263651,1263652,9795064,9795065}){
            Cast(id);assert(madeCount==1);
        }
        for(int base:{9795300,9795400})for(int j=0;j<48;++j){
            Cast(base+j);assert(madeCount==1&&Row(0)==base+j);
        }
    }
    assert(rolls==84&&cases==84&&!ms::remoteEcho&&!recluse_latent_gf::overloadFailed);
    puts("Overload PASS: 42 directed pairs x 2 sizes, one owner draw, remote replay, no self/chain/multicast, private clones excluded");
}
}
