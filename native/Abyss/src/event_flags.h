// fixed-size native event-bank access through Core's existing getter owner.
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include "abyss_protocol.h"
#include "abyss_flag_api.h"
class FlagReader {
public:
    static constexpr int kBeaconFirst=abyss::kBeaconFirst,kBeaconCount=abyss::kBeaconCount;
    static constexpr uint64_t kBeaconPattern=abyss::kBeaconPattern;
    static constexpr int kDay1=abyss::kDay1Flag,kDay2=abyss::kDay2Flag,kDay3=abyss::kDay3Flag;
    static constexpr int kWon=abyss::kWonFlag,kLost=abyss::kLostFlag,kSolo=abyss::kSoloFlag;
    static constexpr int kDiscoveryGate=7002;
    bool Update(); // two bounded native tree walks and one 125-byte copy, no scanning
    bool Ready()const{return ready_.load(std::memory_order_acquire);}
    int Get(int flag)const;
    bool LocalHost()const;
    void SetLobbyAuthority(int value){partyAuthority_=value;} // 0 fallback, 1 owner, 2 guest
    bool ImportNetwork(std::uint64_t lobby,std::uint64_t owner,std::uint64_t self,std::uint32_t token,std::uint16_t sequence,const abyss::Layers& layers);
    void ClearNetwork(bool localView=false);
    bool SetDiscovery(bool enabled);
    bool SetTalk(int flag,bool on);
    bool SetLordGuard(int flag,bool on); // wrong-nightlord guard (abyss_lord_guard.h), flags 7540–7542 only
    bool SetTalent(int flag,bool on); // 夜咒 talent markers : lit built nodes, flags 7450–7481 and 7064–7095 only (v31) (common EMEVD keeps the SpEffects)
    bool SetLocal(bool mode,const abyss::Layers& layers);
    bool ReadLocal(bool& mode,abyss::Layers& layers)const;
    bool ReadNetwork(bool& mode,abyss::Layers& layers)const;
    bool ReadSession(bool network,std::uint32_t& token,std::uint16_t& sequence)const;
    void SetSession(std::uint32_t token,std::uint16_t sequence);
    bool Permit(std::uint32_t token,bool local,bool network);
    abyss_flag_abi::Snapshot Identity()const {std::lock_guard<std::mutex> l(mx_);return identity_;}
    std::string Report()const{std::lock_guard<std::mutex> l(mx_);return report_;}
    uint64_t Interruptions()const{return interruptions_.load();}
    bool AttachForTest(std::span<uint8_t> group7000,int firstBitShift,bool msb);
    void AttachNativeForTest(abyss_flag_abi::Call call){api_=call;fixture_=false;}
private:
    struct Layout {uint8_t* base=nullptr;int shift=0;bool msb=true;};
    static int ReadBit(const Layout&,int);
    static bool WriteBit(const Layout&,int,bool);
    static bool WritableGroup(const Layout&);
    static bool ReadPacket(const Layout&,bool network,abyss::LayerPacket&,int& version);
    Layout Snapshot()const{std::lock_guard<std::mutex> l(mx_);return layout_;}
    bool Coherent(bool network,abyss::LayerPacket&)const;
    int Phase(const Layout&)const;
    mutable std::mutex mx_;
    Layout layout_;
    abyss_flag_abi::Snapshot identity_{};
    std::atomic<abyss_flag_abi::Call> api_{};
    std::atomic<bool> ready_=false;
    std::atomic<int> partyAuthority_{};
    bool fixture_=false;
    std::atomic<uint64_t> interruptions_=0;
    std::uint32_t sessionToken_=0;
    std::uint16_t sessionSequence_=0;
    std::string report_="Core native event-bank pending; heap_scan=0";
};
