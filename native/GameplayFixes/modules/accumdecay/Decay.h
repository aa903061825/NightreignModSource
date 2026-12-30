#pragma once
#include <cstddef>
#include <cstdint>
#include <cmath>

namespace accum_decay {
// Views into the live manager. Do not retain any of these addresses between calls.
struct Row {
    unsigned char pad00[0x0c];
    float interval;
    unsigned char pad10[0x146];
    uint16_t state;
    unsigned char pad158[0x0b];
    unsigned char expiryFlags;
    unsigned char pad164[0x20];
    int delta;
};
struct Manager;
struct Slots {
    Manager* manager;
    int value[10];
    unsigned char pad30[8];
    size_t count;
};
struct Descriptor {
    Slots* slots;
    int over, overId;
    unsigned char overEdge, pad11[3];
    int under, underId;
    unsigned char underEdge, pad1d[3];
    unsigned index;
    unsigned char dedupe, pad25[3];

    bool listens() const noexcept {
        return (over >= 0 && overId >= 0) || (under >= 0 && underId >= 0);
    }
};
struct Node {
    const Row* row;
    int id;
    unsigned char pad0c[4];
    Descriptor d;
    Node* next;
    Node* prev;
    float last, duration, initial, timer;
    unsigned char pad58[16];
    unsigned flags;
    unsigned char pad6c[16];
    unsigned char life;
};
struct Manager {
    void* unknown;
    Node* head;
    void* actor;
    Slots* slots;
};
static_assert(offsetof(Row,interval)==0xc && offsetof(Row,state)==0x156 &&
              offsetof(Row,expiryFlags)==0x163 && offsetof(Row,delta)==0x184);
static_assert(offsetof(Descriptor,index)==0x20 && offsetof(Descriptor,under)==0x14 &&
              offsetof(Descriptor,dedupe)==0x24 && sizeof(Descriptor)==0x28);
static_assert(offsetof(Node,d)==0x10 && offsetof(Node,next)==0x38 && offsetof(Node,timer)==0x54 &&
              offsetof(Node,flags)==0x68 && offsetof(Node,life)==0x7c);
static_assert(offsetof(Manager,head)==8 && offsetof(Manager,slots)==0x18 &&
              offsetof(Slots,value)==8 && offsetof(Slots,count)==0x38);

// One stack frame per invocation, including nested updates. Only masks need clearing.
struct Round {
    Manager* manager;
    float dt;
    unsigned char mode;
    unsigned decided, seen;
    float next[10];   // pre-subtraction +54 for a due peer later in this pass
    int sample[10];   // first actual threshold read; result-only rows cannot seed it

    Round(Manager* m, float step, unsigned char flag) noexcept
        : manager(m), dt(step), mode(flag), decided(0), seen(0) {}
};

inline bool eligible(const Node& n, bool later, unsigned char mode) noexcept {
    // +511BE9 admits bit 1 on its first tick. +511D36 then sets the low byte to 4.
    // A pending removal later in the list is skipped by +50ADD7..+50AEA6.
    if (n.flags & 0x800c0001u) return false;
    if ((n.flags & 2) && (!later || n.timer > 0)) return false;
    if (later && (n.life & 2) && !(n.life & 4) &&
        (!(n.flags & 2) || (n.life & 1)) && (!mode || (n.row->expiryFlags & 0x80)))
        return false;
    return true;
}

inline bool precedes(const Node& a, const Node& b) noexcept {
    if (a.id != b.id) return a.id < b.id;
    // Equal IDs normally alias the same row. Do not break ties by address.
    if (a.row->interval != b.row->interval) return a.row->interval < b.row->interval;
    return a.row->delta < b.row->delta;
}

// Called only on the periodic tail jump for a negative, threshold-bearing row.
// +511D51 has added this row's interval. +511C25 has NOT subtracted dt yet.
// Never edit peers or game tables. A peer not due this round owns an unfinished
// period. A new root joins that period without charging on attachment.
inline int decide(Round& pass, Descriptor& d, int delta) noexcept {
    const unsigned i = d.index;
    if (i >= 10 || !d.slots || d.slots != pass.manager->slots || !d.listens() ||
        d.slots->manager != pass.manager || i >= d.slots->count) return delta;
    Node* const self = reinterpret_cast<Node*>(reinterpret_cast<unsigned char*>(&d) - offsetof(Node,d));
    const Row* row = self->row;
    if (!row || row->state != i + 303 || row->delta != delta || !std::isfinite(row->interval) ||
        !std::isfinite(self->timer) || !std::isfinite(pass.dt) || pass.dt < 0) return delta;
    const unsigned bit = 1u << i;
    if (pass.decided & bit) {
        self->timer = pass.next[i];
        return 0;
    }

    const Node* policy = self;
    const Node* running = nullptr;
    float remaining = 0;
    float overshoot = 0;
    bool found = false;
    unsigned peers = 0;
    unsigned limit = 65536; // corrupted cycle: abandon before touching any timer
    for (const Node* p = pass.manager->head; p; p = p->next) {
        if (!--limit) return delta;
        if (p == self) { found = true; continue; }
        if (p->d.slots != d.slots || p->d.index != i || !p->d.listens()) continue;
        const Row* other = p->row;
        if (!other || other->state != row->state || other->delta >= 0 ||
            !eligible(*p,found,pass.mode)) continue;
        if (!std::isfinite(other->interval) || !std::isfinite(p->timer)) return delta;
        ++peers;
        if (precedes(*p,*policy)) policy = p;
        // An earlier peer already passed its due test. Even if subtraction has
        // just crossed zero, that peer is due NEXT pass. Restore its pre-dt phase.
        if (!found || p->timer > 0) {
            const float t = found ? p->timer : p->timer + pass.dt;
            if (!running || precedes(*p,*running) || (!precedes(*running,*p) && t > remaining)) {
                running = p;
                remaining = t;
            }
        } else if (p->timer < overshoot) {
            overshoot = p->timer;
        }
    }
    if (!found) return delta;
    if (!eligible(*self,false,pass.mode)) return peers ? 0 : delta;

    // A just-attached lower ID can win the policy but must not erase the
    // negative residue of the running clock. Keep the actual rounded sum
    // whenever the first writer already used the elected interval.
    // Only this first writer calls the native clamping adder. Later writers
    // still run the game's cycle flags, timer subtraction, edge check and queue.
    const float period = policy->row->interval;
    const float own = period == row->interval ? self->timer :
        (self->timer - row->interval) + period;
    const float other = overshoot + period;
    const float next = running ? remaining : (own < other ? own : other);
    if (!std::isfinite(next)) return delta;
    pass.next[i] = next;
    pass.decided |= bit;
    if (peers) self->timer = next;
    return running ? 0 : policy->row->delta;
}
} // namespace accum_decay
