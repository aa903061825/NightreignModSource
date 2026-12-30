// 狼之猛袭's orbs through the actual create hook: characters, sets and target calls are fixtures, the team table is the game's own (argument 1 = nightreign.exe).
#define FIX_MODULE_ID 7
#include <string>
#include <vector>
#include <map>
static std::vector<std::string> said;
namespace gameplay_host { void Log(int,const char* text,unsigned long) noexcept {said.push_back(text);} }
#include "../modules/homing/LionVolley.cpp"
namespace {
int failed=0,checks=0;
void Check(bool good,const char* what){++checks;if(!good){++failed;std::printf("FAIL %s\n",what);}}
template<class T> void Put(void* p,size_t off,T value){memcpy(static_cast<uint8_t*>(p)+off,&value,sizeof value);}
struct Chr {
    alignas(16) uint8_t b[0x800]{};uint8_t data[0x200]{};void* modules[0x40]{};
    Chr(uint64_t handle,uint8_t team,float x,float z,int hp=100,int model=4060,bool enemy=true){
        Put(b,0,gameBase+(enemy?kEnemyVtableRva:0x1000));Put(b,kChrHandle,handle);Put(b,wolf_orbs::kPhysics,b);b[wolf_orbs::kTeam]=team;Put(b,wolf_orbs::kModel,model);
        modules[0]=data;Put(b,kChrModules,+modules);Put(data,wolf_orbs::kHp,hp);Put(b,0x700,x);Put(b,0x704,5.f);Put(b,0x708,z);
    }
    Chr(const Chr&)=delete;
};
std::map<uint64_t,void*> known;
void* __fastcall Resolve(uint64_t h){const auto it=known.find(h);return it==known.end()?nullptr:it->second;}
float* __fastcall Position(void* c,float* out){memcpy(out,static_cast<uint8_t*>(c)+0x700,12);out[3]=1;return out;}
void __fastcall ToChr(uint8_t* t,uint64_t h,char){t[0]=Resolve(h)?kTargetChr:uint8_t(0);Put(t,kTargetHandle,h);}
uint8_t* __fastcall Assign(uint8_t* to,const uint8_t* from){memcpy(to,from,kTargetSize);return to;}
void __fastcall Release(uint8_t*){}
alignas(16) uint8_t slot[kTargetSize]{};
void __fastcall Resize(uint8_t* v,size_t n){Put(v,8,+slot);Put(v,0x10,slot+n*kTargetSize);}
int made=0;alignas(16) uint8_t emitter[0x5a0]{};
void* __fastcall Make(void*,uint8_t* r,int*){++made;memset(emitter,0,sizeof emitter);memcpy(emitter+0x330,r,0x220);return emitter;}
uint64_t Shoot(int id,uint64_t locked=0){   // -> the character it flies to, 0 = nobody
    alignas(16) uint8_t r[0x220]{};Put(r,kReqBulletId,id);Put(r,kReqOwner,uint64_t(1));memset(slot,0,sizeof slot);
    if(locked){slot[0]=kTargetChr;Put(slot,kTargetHandle,locked);Put(r,kReqTargetBegin,+slot);Put(r,kReqTargetEnd,slot+kTargetSize);}
    r[multishot::kReqOneShot]=1;int e=0;const int before=made;HookCreate(nullptr,r,&e);Check(made==before+1,"always made once");
    Check(Read<int>(r,kReqBulletId)==id,"id untouched");return wolf_orbs::Inherited(r);
}
struct World {
    std::vector<uint8_t> world=std::vector<uint8_t>(0x18000);uint8_t set[0x20]{};std::vector<uint64_t> table;uint8_t search[0x60]{};std::vector<std::vector<uint8_t>> cand;std::vector<uint8_t*> list;
    Chr me{1,1,0,0,500,0,false};
    World(){known.clear();known[1]=me.b;me.modules[kModTargetSearch/8]=search;memset(wolf_orbs::casts,0,sizeof wolf_orbs::casts);said.clear();}
    void Add(Chr& c,bool listed){known[Read<uint64_t>(c.b,kChrHandle)]=c.b;table.push_back(reinterpret_cast<uint64_t>(c.b));table.push_back(0);
        if(listed){cand.emplace_back(0x100);Put(cand.back().data(),kCandHandle,Read<uint64_t>(c.b,kChrHandle));}}
    void Done(){for(auto& c:cand)list.push_back(c.data());Put(search,kSearchBegin,list.data());Put(search,kSearchEnd,list.data()+list.size());
        Put(set,0,gameBase+wolf_orbs::kSetVt);Put(set,0x10,static_cast<unsigned>(table.size()/2));Put(set,0x18,table.data());Put(world.data(),wolf_orbs::kSets+3*8,+set);Put(reinterpret_cast<void*>(gameBase),wolf_orbs::kWorldGlobal,world.data());}
};
void Late(){for(auto& c:wolf_orbs::casts)if(c.owner)c.at-=13000;}
}
int main(int argc,char** argv){
    gameBase=reinterpret_cast<uintptr_t>(VirtualAlloc(nullptr,0x4000000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    {   FILE* f=nullptr;if(argc<2||fopen_s(&f,argv[1],"rb")||!f)return 2;
        std::vector<uint8_t> h(0x1000);fread(h.data(),1,h.size(),f);const int nt=*reinterpret_cast<int*>(&h[0x3c]);const auto* n=reinterpret_cast<IMAGE_NT_HEADERS64*>(&h[nt]);const auto* s=IMAGE_FIRST_SECTION(n);long at=0;
        for(int i=0;i<n->FileHeader.NumberOfSections;++i)if(wolf_orbs::kRelations>=s[i].VirtualAddress&&wolf_orbs::kRelations<s[i].VirtualAddress+s[i].SizeOfRawData)at=static_cast<long>(wolf_orbs::kRelations-s[i].VirtualAddress+s[i].PointerToRawData);
        std::vector<uint64_t> t(81*81);fseek(f,at,SEEK_SET);fread(t.data(),8,t.size(),f);fclose(f);for(auto& v:t)v=v-0x140000000ull+gameBase;memcpy(reinterpret_cast<void*>(gameBase+wolf_orbs::kRelations),t.data(),t.size()*8);}
    resolve=Resolve;chrPosition=Position;chrTarget=ToChr;assign=Assign;release=Release;resize=Resize;originalCreate=Make;
    Check(wolf_orbs::Guard(),"the game's team table is where it is read");
    {   World w;Chr a(10,6,3,0),b(11,7,0,8),c(12,6,-12,0),dead(13,6,1,0,0),pal(14,47,1,1),table(15,6,1,2,50,100),far_(16,6,25,0),beyond(17,6,40,0),player2(18,2,2,2,400,0,false);
        w.Add(a,true);w.Add(b,true);w.Add(c,false);w.Add(dead,true);w.Add(pal,true);w.Add(table,false);w.Add(far_,false);w.Add(beyond,true);w.Add(player2,true);w.Done();
        Check(Shoot(1267056)==10&&Shoot(1267058)==10,"no lock-on: the volleys lean to the nearest");
        std::map<uint64_t,int> got;for(int i=0;i<14;++i)++got[Shoot(i<7?1267057:1267059)];
        Check(got.size()==3&&got[10]==5&&got[11]==5&&got[12]==4,"14 orbs: the two in view and the one behind him; no dead, ally, marker, player or far one");
        int hp=0;Put(a.data,wolf_orbs::kHp,hp);Put(b.data,wolf_orbs::kHp,hp);Check(Shoot(1267057)==12&&Shoot(1267057)==12,"what died meanwhile gets none");
        Put(c.data,wolf_orbs::kHp,hp);Check(Shoot(1267057)==0,"nobody left: as it is");
        Check(Shoot(1267050)==0&&Shoot(1267051,10)==10,"his other bullets are not touched");
        Late();wolf_orbs::Report();Check(said.size()>=2&&said[said.size()-2].find("kept=0|given=16|none=1|")!=std::string::npos,"the log counts them");wolf_orbs::Report();}
    {   World w;Chr a(10,6,3,0),b(11,7,0,8);w.Add(a,true);w.Add(b,true);w.Done();
        Check(Shoot(1267056,11)==11&&Shoot(1267058,11)==11,"locked on: left alone");bool all=true;for(int i=0;i<10;++i)all=all&&Shoot(1267057,11)==11;Check(all,"all to the locked one, not the nearest");
        int hp=0;Put(b.data,wolf_orbs::kHp,hp);Check(Shoot(1267057,11)==10,"it died: on to the next");}
    {   World w;Chr a(10,6,3,0),wild(11,6,1,0),loading(12,6,2,0);w.Add(wild,true);w.Add(loading,true);w.Add(a,true);Put(wild.b,kChrModules,uint64_t(0x10));Put(loading.b,wolf_orbs::kPhysics,uint64_t(0));w.Done();
        Check(Shoot(1267056)==10&&Shoot(1267057)==10,"a broken and a loading character: the others still count");Check(Shoot(1267057)==10,"and again (no lock left behind)");}
    {   // the echo (残影释放): fired without a target .6 s later; a cast of its own that takes over the lock-on
        World w;Chr a(10,6,3,0),b(11,7,0,8);w.Add(a,true);w.Add(b,true);w.Done();
        Check(Shoot(1267056,11)==11&&Shoot(1267058,11)==11&&Shoot(209831239)==11&&Shoot(209831240)==11,"the echo's volleys go for the lock-on too");
        bool all=true;for(int i=0;i<14;++i)all=all&&Shoot(i<7?1267057:1267059,11)==11&&Shoot(i<7?209833208:209833209,11)==11;Check(all,"and all of its missiles");
        int hp=0;Put(b.data,wolf_orbs::kHp,hp);Check(Shoot(209831239)==10&&Shoot(209833208,11)==10,"it died in between: the nearest one left");
        unsigned casts=0,echoes=0;for(const auto& c:wolf_orbs::casts)if(c.owner){++casts;echoes+=c.echo;if(!c.echo)Check(c.turn==14&&c.kept==14&&!c.given,"his own cast counts only his own");}Check(casts==2&&echoes==1,"two casts, one of them the echo's");
        Late();said.clear();wolf_orbs::Report();unsigned mine=0,its=0;for(const auto& l:said){mine+=l.find("|echo=0|")!=std::string::npos;its+=l.find("|echo=1|")!=std::string::npos;}Check(mine==2&&its==2,"two lines each");}
    {   World w;Chr a(10,6,3,0),b(11,7,0,8);w.Add(a,true);w.Add(b,true);w.Done();
        Check(Shoot(1267056)==10&&Shoot(209831239)==10,"no lock-on: the echo leans to the nearest");std::map<uint64_t,int> got;for(int i=0;i<14;++i)++got[Shoot(i<7?209833208:209833209)];Check(got.size()==2&&got[10]==7&&got[11]==7,"its missiles are shared out as well");
        Check(Shoot(209831238)==0&&Shoot(209833207,10)==10,"its burst is not touched");}
    {   World w;w.Done();Check(Shoot(1267056)==0&&Shoot(1267057)==0,"empty world");Chr s(20,6,2,0);known[20]=s.b;Check(Shoot(1267057,20)==20,"what the packet said stays");}
    {   World w;Chr a(10,6,3,0);w.Add(a,true);w.Done();wolf_orbs::ready=false;Check(Shoot(1267056)==10&&Shoot(1267057)==10,"team table not recognised: the game's own list still serves");wolf_orbs::ready=true;}
    {   World w;Chr a(10,6,3,0);w.Add(a,true);w.Done();const float up[12]={1,0,0,0, 0,0,.9f,6.1f, 0,1,0,0},high[12]={1,0,0,1, 0,0,.5f,8.9f, 0,1,0,0};
        for(int v=0;v<2;++v){Shoot(v?1267058:1267056);for(int i=0;i<7;++i)wolf_orbs::OnSpawn(emitter,up);}
        for(int i=0;i<14;++i){Shoot(1267057);wolf_orbs::OnSpawn(emitter,high);alignas(16) uint8_t bullet[0x100]{};Put(bullet,0x10,2.5f);Put(bullet,0x14,6.f);Put(bullet,wolf_orbs::kBulletOwnerHandle,uint64_t(1));WolfOrbEnded(bullet);}
        wolf_orbs::Report();const size_t before=said.size();Late();wolf_orbs::Report();wolf_orbs::Report();Check(said.size()==before+2,"two lines a cast, once");
        const std::string x=said[said.size()-2],y=said.back();std::printf("%s\n%s\n",x.c_str(),y.c_str());
        Check(x.find("risen=14|from=0.00,1.10,0.00|climb=0.90..0.90|born=3.9,3.9,")!=std::string::npos,"where they left and how high they got");Check(y.find("hit_or_ground=14|")!=std::string::npos&&y.find("=0.5:1.0:")!=std::string::npos,"where they ended");}
    std::printf("WOLF_ORBS_RUNTIME %d checks, %d failed\n",checks,failed);return failed!=0;
}
