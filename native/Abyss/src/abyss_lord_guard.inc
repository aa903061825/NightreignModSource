// Game-thread half of abyss_lord_guard.h (included by dll_main.cpp before the world-generation hook).
#ifdef ABYSS_TEST_PROBES
// Test builds only. EldenNR-Abyss.ini [LordTest] mode: "unset" = this game comes back without a lord (repair works),
// "wrong" = the same with the repair off, so the arena loads Gladius; "solo:<lord>:<everdark>" = "wrong" plus
// a made-up room lord and one made-up teammate, who drops out 60 s after a kill was held.
struct LordTest {bool unset=false,noRepair=false,solo=false;abyss_coop::Lord room{};};
static const LordTest& LordTestMode(){
    static const LordTest mode=[]{
        LordTest t;wchar_t w[32]{};char v[32]{};GetPrivateProfileStringW(L"LordTest",L"mode",L"",w,32,gIni.c_str());
        for(int i=0;i<31&&w[i]>0&&w[i]<128;++i)v[i]=char(w[i]);
        t.noRepair=!strcmp(v,"wrong")||!strncmp(v,"solo:",5);t.unset=t.noRepair||!strcmp(v,"unset");
        unsigned lord=0,dark=0;
        if(sscanf_s(v,"solo:%u:%u",&lord,&dark)==2&&lord<=9&&dark<=1){t.solo=true;t.room={1u,std::uint8_t(lord),std::uint8_t(dark)};}
        if(t.unset)Log("ABYSS_LORD_TEST|mode=%s",v);
        return t;
    }();
    return mode;
}
static void LordTestUnset(){
    if(!LordTestMode().unset)return;
    if(const auto slot=abyss_native_lord::Slot())if(const auto data=*reinterpret_cast<const std::uintptr_t*>(slot)){
        *reinterpret_cast<volatile std::uint8_t*>(data+abyss_native_lord::lordOffset)=0xFF;
        *reinterpret_cast<volatile std::uint8_t*>(data+abyss_native_lord::everdarkOffset)=0;
    }
}
#endif
static void RepairMissingLord(const char* source,std::uint32_t map){
    abyss_coop::Lord room{};abyss_native_lord::Pair session{};
#ifdef ABYSS_TEST_PROBES
    LordTestUnset();
    if(LordTestMode().noRepair){Log("ABYSS_NIGHTLORD_FOLLOW|edge=test_no_repair|source=%s|map=%08X",source,map);return;}
#endif
    const char* edge=abyss_lord_guard::RepairMissing(abyss_coop::runtime,room,session);
    if(strcmp(edge,"already_set"))
        Log("ABYSS_NIGHTLORD_FOLLOW|edge=%s|source=%s|map=%08X|room_token=%u|room_lord=%u/%u|session=%u/%u",edge,source,map,
            room.token,unsigned(room.lord),unsigned(room.everdark),unsigned(session.lord),unsigned(session.everdark));
}
static void BeforeArenaLoad(std::uint32_t map){RepairMissingLord("arena_load",map);}
static void AfterArenaLoad(std::uint32_t map,int variation){
    abyss_native_lord::Pair session{};const bool read=abyss_native_lord::Read(session);
    abyss_lord_guard::Note(read,session);
    Log("ABYSS_NIGHTLORD_LOADED|map=%08X|variation=%d|session=%u/%u|read=%u",map,variation,unsigned(session.lord),unsigned(session.everdark),unsigned(read));
}
