#pragma once
#include <cstdint>
namespace abyss {
// Native API submission is not proof that character select or day one exists.
// A list still visible on the next render frame has not necessarily reopened.
class DepartureHandoff {
public:
    enum class End {None,CharacterSelect,ListReopened,Timeout};
    void Begin(std::uint64_t now){active_=true;submitted_=false;sawListClosed_=false;closedAt_=0;beganAt_=now;}
    void Submitted(std::uint64_t now){if(active_){submitted_=true;closedAt_=now;}}
    void Reset(){*this={};}
    bool Active()const{return active_;}
    End Observe(std::uint64_t now,bool listVisible,bool characterSelectVisible){
        if(!active_)return End::None;
        End reason=End::None;
        if(submitted_&&!listVisible)sawListClosed_=true;
        if(characterSelectVisible)reason=End::CharacterSelect;
        else if(submitted_&&sawListClosed_&&listVisible)reason=End::ListReopened;
        else if(submitted_&&now>=closedAt_&&now-closedAt_>=10000)reason=End::Timeout;
        if(reason!=End::None)Reset();
        return reason;
    }
private:
    bool active_=false,submitted_=false,sawListClosed_=false;
    std::uint64_t closedAt_=0,beganAt_=0;
};
}
