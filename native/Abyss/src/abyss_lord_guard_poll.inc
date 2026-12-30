// Polling half of abyss_lord_guard.h (included by abyss_runtime.inc before RunPoll).
// Every 250 ms (RunPoll): tell the room which lord this arena holds, and keep flag 7540 in step with the verdict.
static void PollLordGuard(const abyss::ExpeditionObservation& o,ULONGLONG now){
    using namespace abyss_lord_guard;
    if(!o.known)return;
    if(o.hub){
        abyss_coop::runtime.SetLocalArena(false,0xFF,0,false);Note(false,{});
        for(const int f:{kWrongFlag,kHeldFirstFlag,kHeldLastFlag})if(gFlags.Get(f)==1)(void)gFlags.SetLordGuard(f,false);
        return;
    }
    const auto arena=Last();
    // Down for 30 s = can't finish the fight for the others. An unreadable HP counts as standing.
    static ULONGLONG standingAt=0;if(nr_readonly::LocalHp()!=0||!standingAt)standingAt=now;
    abyss_coop::runtime.SetLocalArena(arena.known,arena.lord.lord,arena.lord.everdark,now-standingAt<30000);
    abyss_coop::ArenaVerdict v=abyss_coop::runtime.ArenaNow();
    bool wrong=arena.known&&v.wrong&&now-v.at<30000;
#ifdef ABYSS_TEST_PROBES
    if(LordTestMode().solo){
        static ULONGLONG heldAt=0;const bool held=gFlags.Get(kHeldFirstFlag)==1||gFlags.Get(kHeldLastFlag)==1;
        if(held&&!heldAt)heldAt=now;
        const auto& room=LordTestMode().room;
        wrong=arena.known&&!(arena.lord==abyss_native_lord::Pair{room.lord,room.everdark})&&(!heldAt||now-heldAt<60000);
        v.room=room;v.right=1;v.same=1;
    }
#endif
    const int shown=gFlags.Get(kWrongFlag);
    if(shown<0||(shown==1)==wrong)return;
    const bool set=gFlags.SetLordGuard(kWrongFlag,wrong);
    static int logged=-1;if(logged==int(wrong)*2+int(set))return;logged=int(wrong)*2+int(set);
    Log("ABYSS_LORD_GUARD|edge=%s|flag_set=%u|arena=%u/%u|session_was_none=%u|room_token=%u|room_lord=%u/%u|mates_right=%u|mates_same=%u|day3=%u",
        wrong?"on":"off",unsigned(set),unsigned(arena.lord.lord),unsigned(arena.lord.everdark),unsigned(arena.none),
        v.room.token,unsigned(v.room.lord),unsigned(v.room.everdark),v.right,v.same,unsigned(o.day3));
}
