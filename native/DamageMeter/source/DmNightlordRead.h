#pragma once
#include "DmBossBodyRead.h"
#include "DmNightlordTrace.h"

namespace dm::nllord {
// 1.3.3.0 (69e0dc2a), 4[2] individual: 6041e0 -> 6017f0 -> 5190c0 -> 4ae080.
// 组表只用于补同号角色。它的先后、槽号、血条、启用状态都不能决定事件选谁。
class Reader {
    static constexpr unsigned kSets = 0x85, kNodeBudget = 8192, kSlotBudget = 65536;
    static constexpr U64 kUnknown = ~0ULL;
    struct Node {
        U64 left, parent, right;
        unsigned char color, nil, pad[6];
        std::uint32_t key, unused;
        U64 slot;
    };
    static_assert(offsetof(Node,nil) == 0x19 && offsetof(Node,key) == 0x20 && offsetof(Node,slot) == 0x28);
    struct Descriptor { U64 set, unused[2]; };
    struct Choice { U64 chr = 0, slot = 0; };
    std::array<Choice,kIds.size()> chosen_{};
    unsigned nodes_ = 0, slots_ = 0;
    Frame& out_;
    U64 base_;
    bossbody::Vec me_;
    bool meOk_ = false;

    void Unknown(std::size_t lo,std::size_t hi) noexcept {
        out_.partial = true;
        // 较早的集合无法查清时，不能把后面的同号当成 4[2] 命中。
        for (; lo < hi; ++lo) if (!chosen_[lo].chr) chosen_[lo].chr = kUnknown;
    }
    // 个体树的键唯一。把 162 次搜索共用的路径合并，每个节点只读一次。
    void Search(U64 head,U64 addr,std::size_t lo,std::size_t hi,unsigned depth) noexcept {
        if (lo >= hi || addr == head) return;
        Node node{};
        if (depth >= 32 || ++nodes_ > kNodeBudget || !native::Pointer(addr) || !native::Read(addr,node)) {
            Unknown(lo,hi); return;
        }
        if (node.nil) return;
        const auto split = static_cast<std::size_t>(std::lower_bound(kIds.data()+lo,kIds.data()+hi,node.key)-kIds.data());
        Search(head,node.left,lo,split,depth+1);
        const bool equal = split < hi && node.key == kIds[split];
        if (equal && !chosen_[split].chr && node.slot) {
            U64 chr = 0;
            if (!native::Pointer(node.slot) || !native::Read(node.slot,chr) || (chr && !native::Pointer(chr))) Unknown(split,split+1);
            else if (chr) chosen_[split] = {chr,node.slot};
        }
        Search(head,node.right,split + (equal ? 1 : 0),hi,depth+1);
    }
    void Record(std::size_t index,U64 chr,U64 slot,int pick) noexcept {
        if (out_.count == Frame::kCapacity) { out_.partial = true; return; }
        Body b; b.index = index; b.chr = chr; b.pick = pick;
        b.storedOk = native::Read(chr+0x214,b.stored);
        U64 vtable = 0, registry = 0, data = 0, state = 0;
        const bool enemy = native::Read(chr,vtable) && vtable == base_ + 0x2C18120;
        if (enemy) b.npcOk = native::Read(chr+0x70,b.npc);
        // 不用 ActorHp：事件直接从槽 0 读有符号 int32，不筛血量，也不要求血条/句柄有效。
        int hp[2]{};
        if (native::Read(chr+0x1B8,registry) && native::Pointer(registry) && native::Read(registry,data) &&
            native::Pointer(data) && native::Copy(data+0x140,hp,sizeof hp)) {
            b.hpOk = true; b.hp = hp[0]; b.maximum = hp[1];
        }
        std::uint8_t bits = 0;
        if (native::Read(chr+0x18,state) && native::Pointer(state) && native::Read(state+0xA,bits)) b.enabled = bits & 1;
        if (native::Read(chr+0x1F6,bits)) b.backread = (bits >> 6) & 1;
        bossbody::Sample pos;
        if (native::Read(chr+0x7C,pos.keyHi)) b.group = bossbody::KeyGroup(pos);
        pos.posValid = bossbody::ChrPosition(chr,pos.pos);
        pos.placeValid = native::Read(chr+0x80,pos.place);
        pos.me = me_; pos.meValid = meOk_;
        b.relOk = bossbody::Relative(pos,b.rel);
        (void)bossbody::Distance(pos,b.distance);
        U64 again = 0;
        if (!native::Read(slot,again) || again != chr || (!b.storedOk && !b.hpOk)) {
            out_.partial = true; return;
        }
        // 等同号和初始血量都判明后再问归属，调用前复核槽。
        if (enemy) b.slot = slot;
        out_.Add(b);
    }
    void Extras(U64 set) noexcept {
        int count = 0; U64 table = 0;
        if (!native::Pointer(set) || !native::Read(set+0x10,count) || count < 0 || count > 4096 ||
            (count && (!native::Read(set+0x18,table) || !native::Pointer(table)))) {
            out_.partial = true; return;
        }
        for (int j = 0; j < count; ++j) {
            if (++slots_ > kSlotBudget) { out_.partial = true; return; }
            const U64 slot = table + 16ULL*j;
            U64 chr = 0;
            if (!native::Read(slot,chr)) { out_.partial = true; return; }
            if (!chr) continue;
            std::uint32_t id = 0;
            if (!native::Pointer(chr) || !native::Read(chr+0x214,id)) { out_.partial = true; continue; }
            if (id < kIds.front() || id > kIds.back()) continue;
            const auto* it = std::lower_bound(kIds.data(),kIds.data()+kIds.size(),id);
            if (*it != id) continue;
            const auto index = static_cast<std::size_t>(it-kIds.data());
            if (out_.Find(index,chr)) continue;
            const auto selected = chosen_[index].chr;
            Record(index,chr,slot,selected == kUnknown || selected == chr ? -1 : 0);
        }
    }
public:
    Reader(Frame& out,U64 base) noexcept : out_(out),base_(base) {}
    void Run(U64 world,U64 me) noexcept {
        std::array<Descriptor,kSets> desc{};
        int count = 0;
        if (!native::Pointer(world) || !native::Read(world+0x16438,count) || count < 0 || count > int(kSets) ||
            (count && !native::Copy(world+0x16440,desc.data(),sizeof(Descriptor)*count))) {
            out_.partial = true; return;
        }
        for (int i = 0; i < count; ++i) {
            U64 head = 0, root = 0;
            const U64 set = desc[i].set;
            if (!native::Pointer(set) || !native::Read(set+0x30,head) || !native::Pointer(head) || !native::Read(head+8,root)) {
                Unknown(0,kIds.size()); break;
            }
            Search(head,root,0,kIds.size(),0);
        }
        meOk_ = native::Pointer(me) && bossbody::ChrPosition(me,me_);
        for (std::size_t i = 0; i < chosen_.size(); ++i) {
            const auto& c = chosen_[i];
            if (c.chr && c.chr != kUnknown) Record(i,c.chr,c.slot,1);
        }
        // 同一 ChrSet 重号只注册一次。并集去重后看全部槽，不能只查第二棵树。
        std::array<U64,kSets*2> sets{};
        unsigned used = 0;
        const auto scan = [&](U64 set) {
            if (!set || std::find(sets.data(),sets.data()+used,set) != sets.data()+used) return;
            sets[used++] = set;
            Extras(set);
        };
        for (int i = 0; i < count; ++i) scan(desc[i].set);
        std::array<U64,kSets> groups{};
        if (native::Read(world+0x170B8,groups)) { for (const auto set : groups) scan(set); }
        else out_.partial = true;
        int again = 0;
        if (!native::Read(world+0x16438,again) || again != count) {
            out_.partial = true;
            for (unsigned i = 0; i < out_.count; ++i) out_.bodies[i].pick = -1;
        }
    }
};
}
