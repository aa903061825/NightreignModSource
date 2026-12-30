// Runs the game's own "may not be thrown" out of the mapped nightreign.exe on stand-in heroes, before and after the hook.
#include <initializer_list>
namespace {
int checks=0,notes=0;
void Check(bool ok,const char* msg) {++checks;if(!ok){std::fprintf(stderr,"FAIL %d: %s\n",checks,msg);std::fflush(stderr);ExitProcess(1);}}
void NoteRefused(const uint8_t*,uint8_t,uint8_t) noexcept {++notes;}

template<class T> void Put(uint8_t* at,T value) {std::memcpy(at,&value,sizeof value);}
// Only what 0x66D440, 0x3D3EA0, 0x427260 and 0x3D1B30 read.
struct Hero {
    alignas(16) uint8_t chr[0x800]{},view[0x40]{},anim[0x100]{},flags[0x40]{},slots[0x20]{},stats[0x180]{},guard[0x80]{};
    uint8_t effects[0x40]{},heal[0x80]{},healParam[0x200]{},over[0x40]{},overNode[0x40]{},overParam[0x40]{};void* overRef=nullptr;
    Hero(){
        Put<void*>(chr+0x18,view);view[8]=4;                    // drawn and active
        Put<void*>(chr+0x60,anim);Put<void*>(anim+0xc8,flags);
        Put<void*>(chr+0x1b8,slots);Put<void*>(slots,stats);Put<void*>(slots+8,guard);
        Put<void*>(stats+8,chr);Put<int32_t>(stats+0x140,900);
        Put<void*>(chr+0x190,effects);chr[0x74]=1;
    }
    Hero(const Hero&)=delete;Hero& operator=(const Hero&)=delete;
    void Hp(int32_t hp){Put(stats+0x140,hp);}
    void HksBlock(){flags[0x21]=0xff;}                          // act(103, 255)
    void State(uint8_t state){chr[0x710]=state;}
    // SpEffect with no duration and a negative HP rate: a heal that has not been applied yet.
    void PendingHeal(){Put<float>(healParam+0x9c,-10.f);Put<void*>(heal,healParam);Put<void*>(effects+8,heal);}
    // SpEffect 102180 the way 0x3D1B30 finds it: override 0x19 in the list at +0x338, team byte at +0x14 of its source.
    void DownedTeam(){
        overParam[0x14]=kDownedTeam;overRef=overParam;
        Put<uint32_t>(overNode+0xc,0x19);overNode[0x18]=1;Put<void*>(overNode+0x30,&overRef);Put<uint64_t>(overNode+0x38,1);
        Put<void*>(chr+0x338+0x10,overNode);
    }
};
}

int main(int argc,char** argv) {
    if(argc<2){std::fputs("usage: DownedThrowTests <nightreign.exe>\n",stderr);return 2;}
    auto* const image=reinterpret_cast<uint8_t*>(LoadLibraryExA(argv[1],nullptr,DONT_RESOLVE_DLL_REFERENCES));
    Check(image!=nullptr,"the exe maps");
    Check(Supported(image),"it is the supported build");
    Check(SitesMatch(image),"both functions are where they should be");
    Check(*reinterpret_cast<uint8_t**>(image+0x2c307f8+0x208)==image+kNoThrowRva,"PlayerIns answers with the hooked function");
    Check(*reinterpret_cast<uint8_t**>(image+0x2c0ba90+0x208)!=image+kNoThrowRva,"plain characters do not");

    Hero up,dead,flagged,healed,healedStateOnly,healedTeamOnly,gettingUp,invincible;
    for(Hero* h:{&dead,&flagged,&healed,&healedStateOnly}){h->Hp(0);h->State(1);}
    for(Hero* h:{&dead,&flagged,&healed,&healedTeamOnly})h->DownedTeam();
    for(Hero* h:{&flagged,&healed,&healedStateOnly,&healedTeamOnly})h->PendingHeal();
    healedTeamOnly.Hp(0);flagged.HksBlock();
    gettingUp.State(2);
    invincible.guard[0x58]=1;

    const auto game=reinterpret_cast<NoThrowFn>(image+kNoThrowRva);
    const auto team=reinterpret_cast<TeamFn>(image+kTeamRva);
    uint8_t t=0;
    Check(*team(up.chr,&t)==1&&*team(healed.chr,&t)==77&&*team(healedStateOnly.chr,&t)==1,"the game reads the downed team");

    // The game alone.
    Check(!game(up.chr),"game: a hero on their feet can be thrown");
    Check(game(dead.chr),"game: a downed hero cannot");
    Check(game(flagged.chr),"game: nor with a heal waiting, while the HKS byte is set");
    Check(!game(healed.chr),"game: but a waiting heal without that byte opens them up, the bug");
    Check(!game(gettingUp.chr)&&game(invincible.chr),"game: getting up and invincible");

    Check(Hook(image)==MH_OK,"the hook goes in");
    Check(!game(up.chr),"a hero on their feet still can be thrown");
    Check(!game(gettingUp.chr),"and one getting up is left to the game");
    Check(game(dead.chr)&&game(flagged.chr)&&game(invincible.chr)&&!notes,"what the game refused stays refused, without a log line");
    Check(game(healed.chr)&&notes==1,"the bug is closed");
    Check(game(healedStateOnly.chr)&&notes==2,"by the downed state alone");
    Check(game(healedTeamOnly.chr)&&notes==3,"or by the downed team alone");
    std::printf("DOWNED_THROW_TESTS_PASS checks=%d\n",checks);
    std::fflush(stdout);
    ExitProcess(0);                                              // the mapped exe has no business being unloaded
}
