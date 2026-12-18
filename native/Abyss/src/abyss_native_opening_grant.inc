    GrantRoute GrantReady(std::uint32_t token,int tier){
        if(!token||tier<1)return GrantRoute::Deferred;
        const auto state=abyss_coop::runtime.Read();
        const auto& packet=state.packet;
        if(!state.uncertain&&!state.suspended&&!state.terminal&&!state.buildMismatch&&
           packet.token==token&&packet.run&&state.party.self&&packet.Member(state.party.self)&&
           (state.fresh||state.retained)&&abyss_curse::Tier(packet.layers,packet.curse)==tier&&abyss_coop::runStore.Ready())
            return GrantRoute::Durable;
        if(packet.token||packet.run||packet.master||packet.expedition||packet.origin||
           packet.rosterCount||packet.stage!=abyss_coop::Stage::Off||state.terminal||
           state.buildMismatch||state.fresh||state.retained||state.resumed||state.successor)return GrantRoute::Deferred;
        const auto role=state.party.GetRole();
        if(role!=abyss_coop::Role::Solo&&
           (role!=abyss_coop::Role::Unknown||state.party.lobby||state.party.owner||state.party.self||state.party.count||
            std::any_of(state.party.members.begin(),state.party.members.end(),[](abyss_coop::Id member){return member!=0;})))
            return GrantRoute::Deferred;
        if(authorizeLocalOriginal&&authorizeLocalOriginal(token,tier))return GrantRoute::LocalAuthorizedOriginal;
        return GrantRoute::Deferred;
    }
    bool GrantDurable(NativeInventory& inventory,int tier,abyss_opening_abi::Receipt& result,bool firstPass,bool recovery,std::uint64_t nativeSerial=0,bool preWorld=false,GrantRoute route=GrantRoute::Durable,std::uint32_t openingToken=0){
        if(route==GrantRoute::LocalAuthorizedOriginal){
            if(recovery||!preWorld||!openingToken||!nativeSerial)return false;
            const bool sameRun=localProof_.Matches(openingToken,nativeSerial);
            if(!firstPass&&!sameRun)return false;
            const bool generationRebuild=sameRun&&localProof_.inventory!=inventory.Identity();
            bool complete=false;
            if(sameRun&&localProof_.inventory==inventory.Identity()){
                result=localProof_.receipt;
                complete=TryInspect(inventory,result)&&CompleteReceipt(result,tier);
                // Same object, rebuilt contents: the native carry wiped this run's items.
                if(!complete)complete=TryPopulate(inventory,tier,result,false)&&TryInspect(inventory,result)&&CompleteReceipt(result,tier);
            }else complete=TryPopulate(inventory,tier,result,firstPass&&!sameRun)&&TryInspect(inventory,result)&&CompleteReceipt(result,tier);
            if(complete)localProof_={openingToken,nativeSerial,inventory.Identity(),result};
            if(log)log("ABYSS_OPENING_LOCAL_GRANT|token=%u|serial=%llu|route=local_original_lease|inventory=%p|generation_rebuild=%u|complete=%u|flags=%u|seed_count=%d|talisman_count=%d|readback=1|native_carry_only=1",openingToken,static_cast<unsigned long long>(nativeSerial),reinterpret_cast<void*>(inventory.Identity()),unsigned(generationRebuild),unsigned(complete),result.flags,result.seedCount,result.talismanCount);
            return complete;
        }
        if(route!=GrantRoute::Durable)return false;
        const auto s=abyss_coop::runtime.Read();
        const auto& p=s.packet;const auto self=s.party.self;
        if(!self||!p.Member(self)||!p.run||!p.token||(openingToken&&p.token!=openingToken)||(!s.fresh&&!s.retained)||s.uncertain||s.suspended||s.terminal||
           (recovery&&(p.stage!=abyss_coop::Stage::Playing||!(s.nativeLive||s.followed))))return false;
        const bool tOld=abyss_coop::runStore.Claimed(p,self,1),sOld=abyss_coop::runStore.Claimed(p,self,2);
        const bool provisional=!recovery&&preWorld&&nativeSerial&&p.stage!=abyss_coop::Stage::Playing;
        const bool rebuild=provisional&&grantProof_.Matches(p,self,nativeSerial);
        const bool tClaim=abyss_opening::kOpeningTalisman&&tier>=1&&!tOld&&abyss_coop::runStore.Claim(p,self,1);
        const bool sClaim=tier>=abyss_opening::kOpeningSeedTier&&!sOld&&abyss_coop::runStore.Claim(p,self,2);
        const bool talisman=tClaim||(abyss_opening::kOpeningTalisman&&tier>=1&&rebuild&&grantProof_.talisman);
        const bool seed=sClaim||(tier>=abyss_opening::kOpeningSeedTier&&rebuild&&grantProof_.seed);
        // No cleanup during a rejoin or a suppressed receipt: it could remove
        // an unspent legitimately delivered seed from this very run.
        bool completed=TryPopulate(inventory,tier,result,firstPass&&!recovery&&!sOld,talisman,seed);
        if(tOld)result.flags|=abyss_opening_abi::TalismanAttempted;
        if(sOld)result.flags|=abyss_opening_abi::SeedAttempted;
        completed=completed&&TryInspect(inventory,result)&&CompleteReceipt(result,tier);
        if(talisman&&(result.flags&abyss_opening_abi::TalismanDelivered))abyss_coop::runStore.Commit(p,self,1);
        if(seed&&(result.flags&abyss_opening_abi::SeedDelivered))abyss_coop::runStore.Commit(p,self,2);
        if(completed&&provisional&&(tClaim||sClaim||rebuild)){
            grantProof_={p,self,nativeSerial,(result.flags&abyss_opening_abi::TalismanDelivered)!=0,(result.flags&abyss_opening_abi::SeedDelivered)!=0};
        }else if(!completed||!provisional)grantProof_={};
        if(log)log("ABYSS_OPENING_LEDGER|steam=%llu|slot=%d|run=%llu|token=%u|recovery=%u|talisman_claim=%u|seed_claim=%u|talisman_suppressed=%u|seed_suppressed=%u|flags=%u|durable_before_native_add=1|ambiguous_claim_never_retried=1",self,abyss_player_level::Inspect(image).slot,p.run,p.token,unsigned(recovery),unsigned(talisman),unsigned(seed),unsigned(tOld),unsigned(sOld),result.flags);
        if(log&&rebuild)log("ABYSS_OPENING_REBUILD|steam=%llu|run=%llu|token=%u|ticket=%llu|successful_same_process_initialization=1|pre_playing=1|complete=%u",self,p.run,p.token,nativeSerial,unsigned(completed));
        return completed;
    }
