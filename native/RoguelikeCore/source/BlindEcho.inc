// Included inside ironeye_triple. The release echo (重影斩) adds to the owner's own settled HP packet: one extra share per hit,
// with no second collision query, copied hit effect or poise damage. The frame restores the packet.
inline bool Rewrite(UP hit,int adjusted,PacketPatch& save) noexcept {
 std::array<int,7> v{};
 __try{memcpy(v.data(),reinterpret_cast<const void*>(hit+0x280),sizeof v);
  if(v[0]<=0||v[0]>100000000||adjusted<0||adjusted>120000000)return false;
  for(int i:{3,4,5,6})if(v[i]<0||v[i]>100000000)return false;
  if(!save.active)save={hit,v,true};
  for(int i:{3,4,5,6})v[i]=int((std::int64_t(v[i])*adjusted+v[0]/2)/v[0]);
  v[0]=adjusted;
  memcpy(reinterpret_cast<void*>(hit+0x280),v.data(),sizeof v);
  return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline std::atomic<unsigned> echoLines{};
// `loose` holds the original when no observer frame owns this packet; the caller restores it.
inline void Echo(UP module,UP attacker,UP hit,PacketPatch& loose) noexcept {
 const UP me=LocalPlayer(),data=LocalData(),victim=Read<UP>(module+8);
 if(!hit||!me||!data||attacker!=me||!victim||victim==me||Read<U8>(data+0xC7)!=8||Read<U32>(hit+0x44,~0u)!=1)return;
 const int raw=Read<int>(hit+0x280);if(raw<=0||raw>100000000)return;
 const U32 atk=Read<U32>(hit+0x40);const int extra=::blind_sword::Bonus(me,atk,raw,GetTickCount64());
 if(!extra||!ReadVictim(module).valid)return;
 auto* frame=OwnerFrame(module,attacker,hit);
 if(Rewrite(hit,raw+extra,frame?frame->patch:loose)&&echoLines.fetch_add(1)<96)
  Log("BLIND_ECHO|id=%u|hp=%d|echo=%d|total=%d",atk,raw,extra,raw+extra);
}
