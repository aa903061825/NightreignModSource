using abyss_opening::CompleteReceipt;
using abyss_opening::LiveOpeningObservation;
// Included in the native opening fixture main; uses the actual Ticket/Populate code.
for(int sessionTier=0;sessionTier<=5;++sessionTier){
    Ticket bound;std::uint64_t firstSerial=0,rebuildSerial=0;int chosen=-1;
    Require(!bound.BindSession(0,sessionTier),"zero persisted token is not opening authority");
    Require(bound.BindSession(100+sessionTier,sessionTier),"fresh session binds before native carry without render delay");
    Require(bound.Take(firstSerial,chosen)&&chosen==sessionTier,"synchronous carry lost bound session tier");
    FakeInventory first;
    auto firstReceipt=Populate(first,chosen,true);bound.Complete(CompleteReceipt(firstReceipt,chosen));
    Require((!abyss_opening::kOpeningTalisman||sessionTier<1||first.Quantity(first.Find(TalismanPacked))==1)&&(sessionTier<2||first.Quantity(first.Find(SeedPacked))==1),"first native initialization has both eligible opening items");
    // Loading returns an allocated but all-zero event bank. This is NOT a live scene.
    for(int poll=0;poll<24;++poll){
        const bool known=LiveOpeningObservation(true,false,false,false,false,false);
        Require(!known,"zero/loading bank was mistaken for a playable scene");
        bound.Observe(poll%2==0,false,0,known,false,false);
    }
    Require(!bound.sealed&&bound.authorityToken==std::uint32_t(100+sessionTier),"loading expiry prematurely retired opening permission");
    Require(bound.Take(rebuildSerial,chosen)&&firstSerial==rebuildSerial&&chosen==sessionTier,"second native initialization downgraded to tier zero");
    FakeInventory rebuilt;auto second=Populate(rebuilt,chosen,false);bound.Complete(CompleteReceipt(second,chosen));
    Require((!abyss_opening::kOpeningTalisman||sessionTier<1||rebuilt.Quantity(rebuilt.Find(TalismanPacked))==1)&&(sessionTier<2||rebuilt.Quantity(rebuilt.Find(SeedPacked))==1),"rebuilt native inventory lacks opening items");
    const auto constructors=rebuilt.constructors.size();
    Require(bound.Take(rebuildSerial,chosen),"repeated pre-play initializer was refused");
    second=Populate(rebuilt,chosen,false);bound.Complete(CompleteReceipt(second,chosen));
    Require(rebuilt.constructors.size()==constructors,"same inventory initializer duplicated opening items");
    Require(bound.BindSession(100+sessionTier,5)&&bound.tier==sessionTier,"same-token edit changed already bound tier");
    for(int poll=0;poll<2;++poll)bound.Observe(true,true,sessionTier,LiveOpeningObservation(true,false,true,true,false,false),false,true);
    Require(bound.sealed&&!bound.Take(rebuildSerial,chosen),"playable-scene initializer replenished spent items");
    bound.Reset(false);Require(!bound.Take(rebuildSerial,chosen)&&!bound.authorityToken,"explicit cancel/ordinary departure kept opening authority");
    for(int poll=0;poll<3;++poll)bound.Observe(true,true,5,true,true,false);
    Require(!bound.Take(rebuildSerial,chosen),"saved N packet alone authorized an ordinary opening");
    Require(bound.BindSession(200+sessionTier,sessionTier)&&bound.Take(rebuildSerial,chosen),"new verified token could not retry without waiting for N off");bound.Complete(true);
}
Require(!abyss_opening::LiveOpeningObservation(false,true,true,true,true,true),"unreadable scene became live");
Require(!abyss_opening::LiveOpeningObservation(true,false,false,true,false,false),"unconfirmed departure sealed native opening");
Require(abyss_opening::LiveOpeningObservation(true,true,false,false,false,false),"real hub was rejected");
