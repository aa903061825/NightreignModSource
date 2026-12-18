// Exercise the initialization sequence through
// the same Ticket, Populate and live-receipt code used by the MOD callback.
{
    using abyss_opening::InspectReceipt;
    Ticket timeline;std::uint64_t epoch=0;int captured=0;
    Packet(timeline,false,0,true,false);
    Packet(timeline,true,6,true,true); // Commit a coherent tier 6 packet.
    for(int i=0;i<30;++i)timeline.Observe(false,false,0,false,false,true);
    FakeInventory inv;inv.OriginalCarry();
    Require(timeline.Take(epoch,captured)&&captured==6,"first native opening admitted");
    auto receipt=Populate(inv,captured,true);receipt.serial=epoch;
    timeline.Complete(abyss_opening::CompleteReceipt(receipt,captured));
    Require(receipt.seedCount==1&&receipt.talismanCount==(abyss_opening::kOpeningTalisman?1:0),"first native generation has every eligible item");
    // The selected playable PGD is rebuilt: previous slot/index receipts cease
    // to describe its contents. This is not another expedition or a quantity grant.
    inv=FakeInventory{};inv.OriginalCarry();
    Require(inv.Find(SeedPacked)<0&&inv.Find(TalismanPacked)<0,"second native generation starts without private loadout");
    std::uint64_t second=0;int secondTier=0;
    Require(timeline.Take(second,secondTier)&&second==epoch&&secondTier==6,"second initialization retained same departure authorization");
    receipt=Populate(inv,secondTier,false);receipt.serial=second;
    timeline.Complete(abyss_opening::CompleteReceipt(receipt,secondTier));
    Require(receipt.seedCount==1&&receipt.talismanCount==(abyss_opening::kOpeningTalisman?1:0)&&timeline.passes==2,"second generation constructed and equipped exactly one each");
    // A repeated callback without a reset must not strip/re-add the seed, create
    // another accessory, or move a player's selected quick slot.
    const auto calls=inv.constructors.size();const auto slots=inv.slots;
    Require(timeline.Take(second,secondTier),"loading reconciliation remains allowed before play");
    auto unchanged=Populate(inv,secondTier,false);
    timeline.Complete(abyss_opening::CompleteReceipt(unchanged,secondTier));
    Require(inv.constructors.size()==calls&&inv.slots==slots&&inv.seedRemovals==0,"same inventory reconciliation is idempotent, with no removals");
    // The replacement flag bank reads zero twice, then tier 6 resumes.
    Packet(timeline,false,0,false,true);
    Require(timeline.serial==epoch&&timeline.ReceiptCurrent(epoch),"zero N bank during entry cannot erase the native receipt");
    Packet(timeline,true,6,false,true);
    Require(timeline.serial==epoch&&timeline.ReceiptCurrent(epoch)&&timeline.sealed,"final playable state seals rather than rearms departure");
    auto live=InspectReceipt(inv,receipt);
    Require((live.flags&(SeedDelivered|TalismanDelivered))==(SeedDelivered|(abyss_opening::kOpeningTalisman?TalismanDelivered:0u))&&live.seedSlot>=0x20&&(!abyss_opening::kOpeningTalisman||live.talismanSlot>=0x15),"Core can adopt a final live bag/slot readback after N republishes");
    inv.items[live.seedIndex].count=0; // successful manual use, never replenished.
    auto spent=InspectReceipt(inv,receipt);
    Require(spent.seedCount==0&&!(spent.flags&SeedDelivered),"live readback cannot recycle stale constructor success after use");
    for(int i=0;i<20;++i){Packet(timeline,false,0,false,true);Packet(timeline,true,6,false,true);Require(!timeline.Take(second,secondTier),"death/day/map or N oscillation after play cannot refill seed");}
    Require(inv.constructors.size()==calls,"no gameplay-time positive inventory action");
    Packet(timeline,true,6,true,true);Require(!timeline.ReceiptCurrent(epoch),"actual return to hub retires the previous receipt");
    Require(!timeline.Take(second,secondTier),"stale hub N cannot authorize the next departure");
    Packet(timeline,false,0,true,false);Packet(timeline,true,2,true,true);
    Require(timeline.Take(second,secondTier)&&second!=epoch&&secondTier==2,"fresh subsequent expedition authorizes one new loadout");
}
// First and second tier, ordinary departures, full inventory, seeded residuals,
// changed unlocked capacity, and multiple native reconstructions, all on native
// initialization only. No test hides an addition in a poll/update fallback.
for(int rank:{0,1,2,6,64})for(int resets=1;resets<=4;++resets){
    Ticket t;Packet(t,rank>0,rank);FakeInventory inv;
    std::uint64_t serial=0;int tier=0;
    for(int pass=0;pass<resets;++pass){
        if(rank==0&&pass>0)break;
        inv=FakeInventory{};inv.OriginalCarry();inv.accessoryCapacity=pass%5;
        const auto protectedSlots=inv.slots;
        Require(t.Take(serial,tier),"each pre-play generation may reach native policy");
        const auto r=Populate(inv,tier,pass==0);t.Complete(abyss_opening::CompleteReceipt(r,tier));
        Require(inv.Find(SeedPacked)>=0?rank>=2:rank<2,"seed eligibility survives every generation");
        Require((inv.Find(TalismanPacked)>=0)==(abyss_opening::kOpeningTalisman&&rank>=1),"accessory eligibility survives every generation");
        Require(inv.slots[0x20]==protectedSlots[0x20]&&inv.slots[0x21]==protectedSlots[0x21]&&inv.slots[0x15]==protectedSlots[0x15],"all original relic goods/equipment survive every pass");
    }
    Packet(t,rank>0,rank,false,true);Require(!t.Take(serial,tier),"confirmed outside seals native loadout in all tiers");
}
{
    Ticket t;Packet(t,true,2);std::uint64_t serial=0;int tier=0;
    Require(t.Take(serial,tier),"transaction admitted");
    Packet(t,false,0,true,false);
    Require(t.serial==serial&&!t.Take(serial,tier),"concurrent observation cannot replace in-flight native transaction");
    t.Complete(false);
    Require(!t.Take(serial,tier)&&t.ReceiptCurrent(serial),"partial failure retains diagnostic receipt but never automatically replays");
}
{
    Ticket t;Packet(t,true,2);std::uint64_t serial=0;int tier=0;
    Require(t.Take(serial,tier),"pending departure init");t.Complete(true);
    Packet(t,false,0,true,false);
    Require(!t.ReceiptCurrent(serial),"explicit hub cancellation invalidates a pre-play receipt");
    Packet(t,false,0,true,false);
    Require(t.Take(serial,tier)&&tier==0,"ordinary departure after cancellation cannot inherit Abyss loadout");
    FakeInventory normal;normal.OriginalCarry();auto r=Populate(normal,tier);
    Require(normal.constructors.empty()&&!(r.flags&(SeedDelivered|TalismanDelivered)),"normal callback cannot manufacture either starting bonus");
}
{
    Ticket t;Packet(t,true,2);std::uint64_t serial=0;int tier=0;
    t.Take(serial,tier);t.Complete(true);
    t.Observe(true,true,2,true,false,true,true);
    Require(!t.ReceiptCurrent(serial)&&!t.Take(serial,tier),"terminal outcome closes loadout before the hub arrives");
}
{
    FakeInventory inv;inv.OriginalCarry();auto r=Populate(inv,2);
    const auto calls=inv.constructors.size();
    inv.items.clear();inv.slots.fill(-1);
    auto missing=abyss_opening::InspectReceipt(inv,r);
    Require(!(missing.flags&(SeedDelivered|TalismanDelivered))&&missing.seedCount==0&&missing.talismanCount==0,"historical receipt cannot claim a destroyed inventory is still populated");
    Require(inv.constructors.size()==calls,"live receipt auditing never grants anything");
}
