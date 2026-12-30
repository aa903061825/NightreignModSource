#include <fstream>
#include <vector>
namespace {
int checks=0;
void Check(bool ok,const char* msg) {++checks;if(!ok){std::fprintf(stderr,"FAIL %d: %s\n",checks,msg);ExitProcess(1);}}
constexpr float kDash=0.4f,kRest=0.001f,kFrame=1.0f/60.0f;
// 0x1403B9C30 as disassembled, from the button reads (0x1403B9FEC) on. Returns the bits it requests.
struct Pad {
    alignas(8) uint8_t raw[0x200]{};
    bool dash=false;                                            // [module+0x11C] |= 4
    float& Held(){return *reinterpret_cast<float*>(raw+kHeld);}
    uint8_t& Rest(){return raw[kRestArmed];}
    uint8_t& Armed(){return raw[kArmed];}
    void Stick(float x,float y){
        auto& i=*reinterpret_cast<int32_t*>(raw+kStickIndex);i=(i+1)%6;
        *reinterpret_cast<float*>(raw+kStickX+i*4)=x;*reinterpret_cast<float*>(raw+kStickY+i*4)=y;
    }
    uint64_t Native(bool held,bool pressed,float x,float y,float dt){
        Stick(x,y);
        const bool rest=(x<0?-x:x)<=kRest&&(y<0?-y:y)<=kRest;
        uint64_t out=0;dash=false;
        auto reset=[&]{Held()=0;Rest()=Armed()=0;};
        if(Held()>kDash)dash=true;
        else if(Held()>0&&kDash>Held()&&!held&&!rest&&Armed()){out|=1ull<<kRoll;reset();return out;}
        if(pressed){if(rest)Rest()=1;Armed()=1;}
        else if(rest&&Rest()&&!held){out|=1ull<<kBackstep;reset();return out;}
        if(held)Held()+=dt;else reset();
        return out;
    }
};
struct Run {
    Pad pad;Press press;bool on=true,ladder=false,last=false;int rolls=0,backs=0,frame=0,firstRoll=-1,firstBack=-1,dashAt=-1,ladderAsks=0;
    void Step(bool held,float x=0,float y=0,float dt=kFrame){
        const bool pressed=held&&!last;last=held;
        const bool was=on&&pad.Armed()!=0;
        uint64_t bits=pad.Native(held,pressed,x,y,dt);
        if(on){const int a=Decide(pad.raw,was,dt,kRest,press,[&]{++ladderAsks;return ladder;});if(a)bits|=1ull<<a;}
        if(bits>>kRoll&1){++rolls;if(firstRoll<0)firstRoll=frame;}
        if(bits>>kBackstep&1){++backs;if(firstBack<0)firstBack=frame;}
        if(pad.dash&&dashAt<0)dashAt=frame;
        ++frame;
    }
    void Hold(int frames,bool held,float x=0,float y=0){for(int i=0;i<frames;++i)Step(held,x,y);}
};
void Presses() {
    {Run r;r.on=false;r.Hold(3,false,1);r.Hold(8,true,1);r.Hold(5,false,1);
     Check(r.rolls==1&&r.firstRoll==11,"the game alone rolls on release");}
    {Run r;r.Hold(3,false,1);r.Hold(8,true,1);r.Hold(20,false,1);
     Check(r.rolls==1&&r.firstRoll==3,"rolls on the press");Check(r.backs==0&&!r.pad.Armed()&&!r.pad.Rest(),"the release adds nothing");}
    {Run r;r.Hold(3,false,0,-1);r.Hold(60,true,0,-1);r.Hold(10,false,0,-1);
     Check(r.rolls==1&&r.firstRoll==3&&r.backs==0,"holding on rolls once");
     Run n;n.on=false;n.Hold(3,false,0,-1);n.Hold(60,true,0,-1);
     Check(r.dashAt==n.dashAt&&n.rolls==0,"and dashes when the game alone would");}
    {Run r;for(int i=0;i<5;++i){r.Hold(1,true,1);r.Hold(1,false,1);}Check(r.rolls==5&&r.backs==0,"one-frame taps: one roll each");}
    {Run r;r.Hold(30,true,1);r.Hold(1,false,1);r.Hold(4,true,1);r.Hold(4,false,1);Check(r.rolls==2,"dash, let go, press again: a second roll");}
}
void AtRestPresses() {
    {Run r;r.Hold(2,false);r.Hold(20,true);r.Hold(10,false);
     Check(r.backs==1&&r.rolls==0,"stick at rest: one backstep");
     Check(r.firstBack>=2+2&&r.firstBack<=2+4,"after the short wait for the stick, not on release");}
    {Run r;r.Hold(2,false);r.Hold(2,true);r.Hold(10,true,0.7f,0.7f);r.Hold(5,false);
     Check(r.rolls==1&&r.firstRoll==4&&r.backs==0,"the stick arrives two frames late: a roll");}
    {Run r;r.Hold(2,false);r.Hold(2,true);r.Hold(10,false);
     Check(r.backs==1&&r.firstBack==4,"let go inside the wait: the game's own backstep, once");}
    {Run r;r.Hold(2,false);r.Hold(1,true);r.Hold(10,false,1);
     Check(r.rolls==1&&r.firstRoll==3&&r.backs==0,"let go inside the wait with the stick out: the game's own roll, once");}
    {Run r;r.Hold(1,true);r.Step(true,0,0,0.2f);Check(r.backs==1,"a long frame ends the wait");}
    {Run r;r.Hold(1,true);r.Step(true,0,0,-1.0f);r.Step(true,0,0,0);Check(r.backs==0&&r.press.waited==0,"no time passes backwards");}
}
void Ladder() {
    Run r;r.ladder=true;r.Hold(2,false);r.Hold(6,true);Check(r.backs==0&&r.rolls==0,"on a ladder the press does nothing");
    r.Hold(3,false);Check(r.backs==1&&r.firstBack==8,"the release lets go of the ladder as always");
    Check(r.ladderAsks==1,"asked once per press");
    Run s;s.ladder=true;s.Hold(3,true,0,-1);s.ladder=false;s.Hold(3,true,0,-1);Check(s.rolls==0,"a press made on the ladder stays the game's");
    s.Hold(2,false,0,-1);Check(s.rolls==1,"and rolls on release");
}
void Switching() {
    Run r;r.on=false;r.Hold(5,true,1);r.on=true;r.Hold(5,true,1);Check(r.rolls==0,"switched on mid-hold: nothing fires");
    r.Hold(2,false,1);Check(r.rolls==1,"that press still rolls on release");
    Run s;s.Hold(1,true);s.on=false;s.Hold(1,false);Check(s.backs==1,"switched off inside the wait: the game finishes it");
    Pad p;auto& i=*reinterpret_cast<int32_t*>(p.raw+kStickIndex);
    i=kSticks;Check(!AtRest(p.raw,kRest),"stick index past the end");i=-1;Check(!AtRest(p.raw,kRest),"negative stick index");
    i=0;Check(AtRest(p.raw,kRest),"zero stick is at rest");
}
struct Exe {
    std::vector<uint8_t> file;const IMAGE_SECTION_HEADER* sections{};unsigned count{};const IMAGE_NT_HEADERS64* nt{};
    explicit Exe(const char* path) {
        std::ifstream in(path,std::ios::binary|std::ios::ate);Check(in.good(),"open nightreign.exe");
        file.resize(static_cast<size_t>(in.tellg()));in.seekg(0);in.read(reinterpret_cast<char*>(file.data()),static_cast<std::streamsize>(file.size()));
        nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(file.data()+reinterpret_cast<const IMAGE_DOS_HEADER*>(file.data())->e_lfanew);
        sections=IMAGE_FIRST_SECTION(nt);count=nt->FileHeader.NumberOfSections;
    }
    const uint8_t* At(uintptr_t rva) const {
        for(unsigned i=0;i<count;++i){const auto& s=sections[i];if(rva>=s.VirtualAddress&&rva<s.VirtualAddress+s.SizeOfRawData)return file.data()+s.PointerToRawData+(rva-s.VirtualAddress);}
        return nullptr;
    }
    int64_t Target(uintptr_t at) const {int32_t rel;std::memcpy(&rel,At(at)+1,4);return static_cast<int64_t>(at)+5+rel;}
};
void RealExe(const char* path) {
    Exe exe(path);
    Check(exe.nt->FileHeader.TimeDateStamp==kTimestamp&&exe.nt->OptionalHeader.SizeOfImage==kImageSize,"supported exe");
    Check(SitesMatch([&](uintptr_t rva){return exe.At(rva);}),"all sites match the game");
    for(const auto& site:kSites){
        std::vector<uint8_t> moved;
        Check(!SitesMatch([&](uintptr_t rva)->const uint8_t*{
            if(rva!=site.rva)return exe.At(rva);
            moved.assign(exe.At(rva),exe.At(rva)+site.size);moved[2]^=1;return moved.data();}),"a changed site is refused");
    }
    Check(exe.Target(kCallRva+6)==static_cast<int64_t>(kEvasionRva),"the input update calls the hooked function");
    Check(exe.Target(kLadderCallRva+14)==static_cast<int64_t>(kLadderRva),"env 283 calls the ladder check");
    float dash;std::memcpy(&dash,exe.At(0x398a580),4);Check(dash==kDash,"dash threshold");
    int32_t sticks;std::memcpy(&sticks,exe.At(0x398a57c),4);Check(sticks>0&&sticks<=kSticks,"stick history length");
    int32_t rel;std::memcpy(&rel,exe.At(kRestCompareRva)+4,4);Check(kRestCompareRva+8+rel==kRestLimitRva,"stick rest limit");
}
}
int main(int argc,char** argv) {
    Check(argc==2,"usage: InstantDodgeTests nightreign.exe");
    Presses();AtRestPresses();Ladder();Switching();RealExe(argv[1]);
    std::printf("INSTANTDODGE_SELF_TEST_PASS checks=%d\n",checks);return 0;
}
