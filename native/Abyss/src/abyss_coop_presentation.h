// Presentation-only state. Never writes native depth, PARAM, flags, or inventory.
#pragma once
#include <cstdint>
#include <mutex>
namespace abyss_presentation {
struct View {
    std::uint32_t token{};
    int level{};
    bool multiplayer{};
    std::uint64_t refreshedAt{};
    int curseLevel=-1;   // a 深渊 run: its 深渊 level (-1 = 永夜)
    bool Valid(std::uint64_t now) const {
        return token && level >= 0 && level <= 99 && now >= refreshedAt && now-refreshedAt <= 15000;
    }
};
struct Departure { std::uint32_t token{}; std::uint64_t serial{},at{}; bool committed{}; };
class Runtime {
    mutable std::mutex mutex_;
    View view_{};
    Departure pending_{};
    std::uint32_t playedToken_{};
public:
    void Refresh(std::uint32_t token,int level,bool multiplayer,bool permitted,std::uint64_t now,int curseLevel=-1) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!permitted || !token || level<0 || level>99) { view_={}; return; }
        if (pending_.token && pending_.token!=token) pending_={};
        view_={token,level,multiplayer,now,curseLevel};
    }
    void Revoke() {
        std::lock_guard<std::mutex> lock(mutex_);
        view_={}; pending_={}; // Retain the spent token across transient reauthorization.
    }
    View Read(std::uint64_t now) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return view_.Valid(now)?view_:View{};
    }
    bool NativeAccepted(std::uint32_t token,std::uint64_t serial,std::uint64_t now) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!token || !serial || token==playedToken_ || pending_.token==token) return false;
        pending_={token,serial,now}; return true;
    }
    bool NativeCarry(std::uint32_t token,std::uint64_t serial,std::uint64_t now) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!token || !serial || token==playedToken_ || pending_.committed || (pending_.token && pending_.token!=token)) return false;
        // The carry is the native loading of this session token itself. Party
        // departures have no accepted callback (followers never) and wait on
        // teammates and HeroSelect far longer than the old 20 s window.
        if (!pending_.token) pending_={token,serial,now};
        pending_.committed=true;pending_.at=now;return true;
    }
    Departure Consume(std::uint64_t now) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!pending_.committed || !view_.Valid(now) || view_.token!=pending_.token ||
            pending_.token==playedToken_ || now<pending_.at) return {};
        const auto result=pending_;pending_={};playedToken_=result.token;return result;
    }
};
inline Runtime runtime;
} // namespace abyss_presentation
