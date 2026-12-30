// Native selftest only. Exercise the actual wire / placement / lifetime policies without a room or game process.
inline int Fixtures() {
    int checks = 0, failed = 0;
    auto check = [&](bool ok, const char* name) {
        ++checks;
        if (!ok) { ++failed; printf("BLAIDD_COOP_FAIL|%s\n",name); }
    };
    constexpr Id lobby = 77;
    const auto bytes = [](const auto& m) { return reinterpret_cast<const U8*>(&m); };
    Head h{};
    Head hello = Header(Hello,sizeof(Head),lobby,0,1000,0,0);
    check(Decode(bytes(hello),sizeof hello,lobby,true,false,h) && !Decode(bytes(hello),sizeof hello,lobby,false,true,h),"hello_owner_only");
    Ask ask{Header(Want,sizeof(Ask),lobby,900,1000,1200,1),{1,0.3F,2},{1,0,8.5F},15,2000};
    Ask read{}; memcpy(&read,bytes(ask),sizeof read);
    check(Decode(bytes(ask),sizeof ask,lobby,true,false,h) && h.seq == 1 && ValidAsk(read) &&
        read.goal.z == 8.5F && read.level == 15 && !Decode(bytes(ask),sizeof ask,lobby,false,false,h),"ask_wire_owner_only");
    check(!Decode(bytes(ask),sizeof ask-1,lobby,true,false,h) && !Decode(bytes(ask),sizeof ask,78,true,false,h),"length_room");
    read.h.version++; check(!Decode(bytes(read),sizeof read,lobby,true,false,h),"wrong_version");
    check(!C::ValidState(&ask,sizeof ask,lobby) && !C::ValidView(&ask,sizeof ask,lobby),"old_receiver_wont_spawn");
    read = ask; read.budget = 0; check(!ValidAsk(read),"expired_lease");
    read.budget = 2501; check(!ValidAsk(read),"oversized_lease");
    read = ask; read.level = 16; check(!ValidAsk(read),"level_cap");
    read = ask; read.spawn.x = NAN; check(!ValidAsk(read),"bad_float");
    read = ask; read.goal.x = 26; check(!ValidAsk(read),"range");
    read = ask; read.spawn.z = -12; check(!ValidAsk(read),"unreachable_trail");
    read = ask; read.spawn = {0,kLift,0}; read.goal = {25,0,0}; check(ValidAsk(read),"player_fallback");
    Seen seen{Header(View,sizeof(Seen),lobby,900,1000,1200,1),3,75};
    check(Decode(bytes(seen),sizeof seen,lobby,true,false,h) && !Decode(bytes(seen),sizeof seen,lobby,false,true,h),"view_owner_only");
    Snapshot m{};
    m.h = Header(State,Bytes(0),lobby,900,1000,1400,3);
    check(Decode(bytes(m),Bytes(0),lobby,false,true,h) && ValidList(m,Bytes(0)),"empty_stage");
    m.alias = 0x7e001234u; m.group = 6; m.count = Max; m.h.bytes = static_cast<std::uint16_t>(Bytes(Max));
    for (U32 i = 0; i < Max; ++i) {
        Entry& e = m.list[i]; e.caster = i+1; e.number = 10+i; e.request = 1; e.age = 700;
        e.slot = static_cast<U8>(75-i); e.level = 4; e.point = {2,3,4}; e.home = {-4,3,4};
    }
    Snapshot copy{}; memcpy(&copy,bytes(m),Bytes(Max));
    check(Decode(bytes(m),Bytes(Max),lobby,false,true,h) && ValidList(copy,Bytes(Max)) &&
        copy.list[5].number == 15 && copy.list[5].home.x == -4 && !C::ValidState(&copy,Bytes(Max),lobby),"six_casters_roundtrip");
    check(!Decode(bytes(m),Bytes(Max),lobby,false,false,h) && !Decode(bytes(m),Bytes(Max),lobby,true,false,h),"non_owner_list");
    check(!ValidList(m,Bytes(5)) && !Decode(bytes(m),Bytes(Max)-1,lobby,false,true,h),"snapshot_length");
    copy.tile = 0x22010001u; check(!ValidList(copy,Bytes(Max)),"reject_overlay_hint");
    copy.tile = 0x3c2a2620u; check(ValidList(copy,Bytes(Max)) && I::MakeMap(0x22010001u,copy.tile)==copy.tile,"join_on_fort_floor");
    copy.group = 128; check(!ValidList(copy,Bytes(Max)),"group");
    copy = m; copy.alias = 2; check(!ValidList(copy,Bytes(Max)),"alias");
    copy = m; copy.list[0].slot = 76; check(!ValidList(copy,Bytes(Max)),"slot");
    copy = m; copy.list[0].slot = 74; check(!ValidList(copy,Bytes(Max)),"slot_collision");
    copy = m; copy.list[0].caster = 2; check(!ValidList(copy,Bytes(Max)),"duplicate_caster");
    copy = m; copy.list[0].home.z = NAN; check(!ValidList(copy,Bytes(Max)),"bad_placement");
    copy = m; copy.list[0].flags = 0x80; check(!ValidList(copy,Bytes(Max)),"unknown_flags");
    Actor a{}; a.caster = 1; a.alias = m.alias; a.group = 6; a.u.number = 10; a.slot = 75;
    check(Listed(m,a) == &m.list[0],"late_join");
    ++a.u.number; check(!Listed(m,a),"reused_slot");
    const Head old = m.h; ++m.h.seq;
    check(NewState(m.h,old,990,1700) && !NewState(old,m.h,990,1700) && !NewState(old,old,990,1700),"duplicate_and_reorder");
    check(!NewState(m.h,old,1001,1700) && !NewState(m.h,old,990,8000),"prior_session_or_delayed");
    ++m.h.epoch; m.h.seq = 1;
    check(NewState(m.h,old,990,1700) && !NewState(old,m.h,990,1700),"owner_world_restart");
    const Pos me{5,7,1}, remote{-25,7,9}, spot{6,7.3F,3};
    const Pos rebuilt = From(remote,Relative(spot,me));
    check(Near(rebuilt,-24,7.3F,11,0.001F),"sender_relative_position");
    C::Frame f{}; C::Measure(f,30,0,-8,0);
    const Pos home = C::Into(f,rebuilt), at = C::Into(f,From(rebuilt,{0,0,6.5F}));
    check(!C::Off(spot,home) && Near(at,6,7.3F,9.5F,0.001F) && C::Off(at,home),"native_placement_no_double_lift");
    check(!C::Measure(f,0,0,0,0) && f.jumps && !C::Measure(f,0,0,0,0) && C::Measure(f,0,0,0,0) &&
        !C::Off(C::Into(f,rebuilt),rebuilt),"recenter");
    check(CanAsk(100,0,0) && !CanAsk(200,0,100) && !CanAsk(60099,100,0) && CanAsk(60100,100,0),"pending_and_cooldown");
    check(CanMake(Launched,100,0) && !CanMake(0,101,0) && !CanMake(0,80,61) && !CanMake(Fading,2,0) &&
        !CanMake(Dead,2,0) && !CanMake(NoPoint,0,0),"sleep_reentry_and_late_fade");
    check(Advance(30099,100,0,0,false)==Life::Active && Advance(30100,100,0,0,false)==Life::Recall,"thirty_seconds");
    check(Advance(4099,10,100,0,false)==Life::Active && Advance(4100,10,100,0,false)==Life::Recall,"death_hold");
    check(Advance(110,100,0,0,true)==Life::Recall && Advance(2909,100,0,110,true)==Life::Recall &&
        Advance(2910,100,0,110,false)==Life::Release,"disconnect_fade_then_delete");
    check(Fresh(7000,1000,SilentMs) && !Fresh(7001,1000,SilentMs) && !Fresh(999,1000,SilentMs),"owner_silence");
    alignas(16) U8 init[N::InitBytes]{};
    alignas(16) U8 player[0x740]{};
    const UP local = reinterpret_cast<UP>(player);
    for (const int value : {-1,0,0x10000001}) {
        memcpy(player+0x728,&value,sizeof value);
        int count{};
        const bool safe = PartSafe(local,count);
        Fill(init,0x3c2a2650u,spot,1.0F,safe ? local : 0);
        UP part{}; memcpy(&part,init+0xc0,sizeof part);
        check(count==value && part==(value<=0 ? local : 0) && !init[0xcc] &&
            Read<U32>(reinterpret_cast<UP>(init)+0x40)==kNpc,"part_matches_released_creator");
    }
    {   // Laid out as the creator does it: +0x68 the NpcParam row, +0x70 the character type (always 5), +0x78/+0x7c the EntityId.
        alignas(16) U8 chr[0x100]{}; const UP who = reinterpret_cast<UP>(chr);
        const auto put = [&](U32 at, auto v) { memcpy(chr+at,&v,sizeof v); };
        put(0,UP(imageBase + N::EnemyVtable)); put(0x68,U32(kNpc)); put(0x70,U32(5)); put(0x78,U32(0x7e001234u)); put(0x7c,S::High(6,75));
        check(His(who,0x7e001234u,6,75),"real_layout_is_ours");
        check(!His(who,0x7e001235u,6,75) && !His(who,0x7e001234u,6,74),"other_slot_or_alias");
        put(0x68,U32(600031710u)); check(!His(who,0x7e001234u,6,75),"sinner_in_the_slot");
        put(0x68,U32(5)); put(0x70,U32(kNpc)); check(!His(who,0x7e001234u,6,75),"row_is_not_at_70");
    }
    Peer self{}; self.ask.h.seq = 7; self.queued = 1000; Entry late{}; late.request = 7;
    check(OwnEntry(self,late,2000) && !OwnEntry(self,late,3501),"own_request_deadline");
    self.queued = 0;
    check(!OwnEntry(self,late,3600),"no_proxy_after_local_fallback");
    self.accepted = 7;
    check(OwnEntry(self,late,4000),"accepted_can_reenter");
    late.request = 6; check(!OwnEntry(self,late,4000),"other_request_rejected");
    printf("BLAIDD_COOP_SELFTEST_%s|checks=%d|failed=%d\n",failed ? "FAIL" : "PASS",checks,failed);
    return failed;
}
