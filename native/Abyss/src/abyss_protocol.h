// Permanent phase-1 allocation, committed by official ComponentReplay Reserve.
// See phase1/reservation-request.json and reservation-report.json in the task Work.
#pragma once
#include "abyss_tuning.h"
namespace abyss {
inline constexpr int kFlagMin=7000,kFlagMax=7999;
inline constexpr int kBeaconFirst=7552,kBeaconCount=40;
inline constexpr uint64_t kBeaconPattern=0xB34E961DC5ULL;
inline constexpr int kDay1Flag=7592,kDay2Flag=7593,kDay3Flag=7594,kWonFlag=7595,kLostFlag=7596;
inline constexpr int kSoloFlag=7597,kHostFlag=7598,kHubFlag=7599;
inline constexpr int kVersionFlag=7970;
inline constexpr int LocalFlag(int bit){return bit<0||bit>=kProtocolReservedBits?-1:bit<148?7152+bit:7352+(bit-148);}
inline constexpr int NetworkFlag(int bit){return bit<0||bit>=kProtocolReservedBits?-1:7813+bit;}
inline constexpr bool ProtocolAllocationValid(){
    for(int i=0;i<kProtocolReservedBits;++i){
        if(LocalFlag(i)<kFlagMin||LocalFlag(i)>kFlagMax||NetworkFlag(i)<kFlagMin||NetworkFlag(i)>kFlagMax)return false;
        if(LocalFlag(i)==NetworkFlag(i)||LocalFlag(i)==kVersionFlag||NetworkFlag(i)==kVersionFlag)return false;
    }
    return kProtocolReservedBits<=157;
}
static_assert(ProtocolAllocationValid(),"Reserve a new extension segment before increasing the protocol beyond allocated capacity");
} // namespace abyss
