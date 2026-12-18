"""Preserve the author's two-phase beacon discovery and retirement loop; add bounded masked L writes."""
from pathlib import Path
import argparse,hashlib,json
import cpp_edit as cpp

ADDED=r'''
bool FlagReader::WritableGroup(const Layout& l) {
    if(!l.base)return false;
    const int first=l.shift+(abyss::kFlagMin-kBeaconFirst);
    const int last=l.shift+(abyss::kFlagMax-kBeaconFirst);
    const int lo=first>=0?first/8:-((-first+7)/8),hi=last/8;
    const auto begin=reinterpret_cast<uintptr_t>(l.base+lo),end=reinterpret_cast<uintptr_t>(l.base+hi+1);
    MEMORY_BASIC_INFORMATION mbi{};
    if(!VirtualQuery(reinterpret_cast<void*>(begin),&mbi,sizeof mbi)||mbi.State!=MEM_COMMIT||
       (mbi.Protect&(PAGE_GUARD|PAGE_NOACCESS))||!(mbi.Protect&(PAGE_READWRITE|PAGE_WRITECOPY|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)))return false;
    return begin>=reinterpret_cast<uintptr_t>(mbi.BaseAddress)&&end<=reinterpret_cast<uintptr_t>(mbi.BaseAddress)+mbi.RegionSize;
}
bool FlagReader::WriteBit(const Layout& l,int flag,bool value) {
    if(!l.base||flag<abyss::kFlagMin||flag>abyss::kFlagMax)return false;
    const int p=l.shift+(flag-kBeaconFirst),byte=p>=0?p/8:-((-p+7)/8),bit=p-byte*8;
    const uint8_t mask=l.msb?uint8_t(0x80>>bit):uint8_t(1<<bit);
    __try {
        auto* at=reinterpret_cast<volatile char*>(l.base+byte);
        char before=*at;
        for(int attempt=0;attempt<32;++attempt){
            const char desired=char(value?(uint8_t(before)|mask):(uint8_t(before)&uint8_t(~mask)));
            const char actual=_InterlockedCompareExchange8(at,desired,before);
            if(actual==before)return true;before=actual;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
    return false;
}
bool FlagReader::SetLocal(bool mode,const abyss::Layers& layers) {
    if(!Ready()||!abyss::ValidLayers(layers))return false;
    const auto l=Snapshot();
    if(Phase(l)<0||!WritableGroup(l)||(ReadBit(l,abyss::kHostFlag)!=1&&ReadBit(l,abyss::kSoloFlag)!=1))return false;
    const uint64_t packet=abyss::EncodeLayers(mode,layers);
    if(!WriteBit(l,abyss::LocalFlag(0),false))return false;
    for(int bit=1;bit<abyss::kProtocolPayloadBits;++bit)
        if(!WriteBit(l,abyss::LocalFlag(bit),((packet>>bit)&1)!=0))return false;
    // Mode is armed last. N and the 120 future bits are never written by this DLL.
    return WriteBit(l,abyss::LocalFlag(0),mode);
}
bool FlagReader::ReadNetwork(bool& mode,abyss::Layers& layers)const {
    if(!Ready())return false;
    const auto l=Snapshot();
    if(Phase(l)<0||ReadBit(l,abyss::kVersionFlag)!=abyss::kProtocolVersion)return false;
    uint64_t packet=0;
    for(int bit=0;bit<abyss::kProtocolPayloadBits;++bit){const int value=ReadBit(l,abyss::NetworkFlag(bit));if(value<0)return false;packet|=uint64_t(value)<<bit;}
    // Reject a packet whose copy/version changed while it was being read.
    if(ReadBit(l,abyss::kVersionFlag)!=abyss::kProtocolVersion)return false;
    uint64_t again=0;
    for(int bit=0;bit<abyss::kProtocolPayloadBits;++bit){const int value=ReadBit(l,abyss::NetworkFlag(bit));if(value<0)return false;again|=uint64_t(value)<<bit;}
    return packet==again&&abyss::DecodeLayers(packet,mode,layers);
}
bool FlagReader::AttachForTest(std::span<uint8_t> memory,int firstBitShift,bool msb) {
    ready_.store(false,std::memory_order_release);
    if(firstBitShift<0||firstBitShift>7||memory.size()<size_t((firstBitShift+1000+7)/8))return false;
    const int position=firstBitShift+kBeaconFirst-abyss::kFlagMin;
    Layout candidate{memory.data()+position/8,position%8,msb};
    if(Phase(candidate)<0||!WritableGroup(candidate))return false;
    {std::lock_guard<std::mutex> lock(mx_);layout_=candidate;}
    lastPhase_=Phase(candidate);lastFlip_=GetTickCount64();paused_=false;
    ready_.store(true,std::memory_order_release);
    return true;
}
'''

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--author',type=Path,required=True);ap.add_argument('--work',type=Path,required=True);a=ap.parse_args()
    root=Path(__file__).resolve().parents[1];original=(a.author/'src/event_flags.cpp').read_text(encoding='utf-8-sig');s=original
    s=s.replace('#include <vector>','#include <vector>\n#include <intrin.h>')
    s=s.replace('48 beacon bits','40 beacon bits')
    s=s.replace('    if (!l.base) return -1;','    if (!l.base || flag < abyss::kFlagMin || flag > abyss::kFlagMax) return -1;')
    s=cpp.replace(s,'int FlagReader::Get',r'''
int FlagReader::Get(int flag) const {
    if(!Ready()||flag<abyss::kFlagMin||flag>abyss::kFlagMax)return -1;
    const auto l=Snapshot();
    if(Phase(l)<0)return -1;
    return ReadBit(l,flag);
}
''')
    s=s.replace('            if (c.seen == 3) {\n                layout_ = c.l;','            if (c.seen == 3 && WritableGroup(c.l)) {\n                { std::lock_guard<std::mutex> lock(mx_); layout_ = c.l; }')
    s=s.replace('        layout_ = {};','        { std::lock_guard<std::mutex> lock(mx_); layout_ = {}; }')
    s+='\n'+ADDED
    (root/'src/event_flags.cpp').write_text(s,encoding='utf-8')
    (a.work/'flag-port-provenance.json').write_text(json.dumps({'authorSha256':hashlib.sha256(original.encode()).hexdigest(),
        'outputSha256':hashlib.sha256(s.encode()).hexdigest(),'retained':['32 beacon alignment/bit-order/phase variants','two-phase live confirmation','loading pause/reacquire','SEH guarded memory access'],
        'added':['hard group bounds','host/solo only masked local write','read-only stable network decode','whole-group writable allocation guard','layout publication lock']},indent=2),encoding='utf-8')
    print('FLAGS_PORT_OK chars='+str(len(s)))
if __name__=='__main__':main()
