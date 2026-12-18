// 能工巧匠: each crossbow or ballista shot uses one attack item from the selected quick slot.
// When the stack is empty the selector advances. A non-attack slot fires a normal bolt.

// Keep the original bolt (its own damage, its 射手大师 pellets), then the item is
//   created next to it. One item per bolt create: a spread crossbow volley row (numShoot > 1) gets the item's spread root, inside
//   its fan. When the item shot takes the last one, the next quick slot holding an attack item is selected (the game's own
//   next-slot routine 0x1401F7700 only writes +0xA0 too). Held requests (byte +0x164 0: the emitter keeps firing) get no item.
// Item damage and replication:
//  - Damage. Every hit counts the two weapons of its bullet's attack info (request +0x28 = attack info, ctor 0x14033E360 via
//    0x14033D06A; weapon 1 at info +0xE8 = request +0x110, weapon 2 at +0xF0 = +0x118; hit 0x1406686AD MOV ESI,[RBP+0xE8] /
//    0x1406686BB MOV EDI,[RBP+0xF0] -> damage 0x1406C3200) x the AtkParam's weapon corrections. A bolt's are the bolt and the
// crossbow; a thrown item's is its EquipParamGoods.refVirtualWepId. zeroed the corrections in cloned AtkParams (the
//    crossbow's attack power left out, the item's never came in: no damage). Now the item rows keep the item's own chain and
//    BeforeCreate gives any request of an item row (kRows, ours only, never a thrown item's) the item's virtual weapon as both
//    weapons; children copy the parent's request with them (0x14033CA20, +0x110 / +0x118 at 0x14033CC6B..), so every
//    explosion and tick deals the thrown item's damage. Applies to every owner: a teammate's replica of the item too.
//  - Teammates. Create sends nothing; the shot wrapper 0x14035A2F0 (BulletMan, int* out, shot params) builds the request from
//    the shot params (bullet id at +0x14, 0x14034082A), creates it and, with params +0x44 bit 3, queues the create packet
//    (0x14035A361 TEST [RBX+0x44],8 -> manager +0x80 list). So a bolt fired through the wrapper only marks the item (AfterCreate
//    -> the wrapper frame), and the wrapper hook fires the item the same way right after: params +0x14 = the item row, the
//    original wrapper once more, the id back. The item is created, queued for the teammates and taken only when it was made.
// A bolt created anywhere else gets the previous local copy (shooter's game only).
// Local copies alone cannot replicate the hit.
//  - Damage. The weapons were not the switch. A hit's attack info +0xF8 comes from the bullet's request +0x168 (0x14034AA86
//    MOVZX EAX,[RCX+0x208], bullet +0xA0 = its request); the damage chunk branches on it (0x1406C336D CMP [RDI+0xF8],R15B; JNE):
//    0 = weapon attack (weapon attack power x the AtkParam's corrections, its flat values only with isAddBaseAtk), else an
//    item attack (the AtkParam's own flat values; thrown items' AtkParams carry only those: 10030001 fire 230, 16420001 fire 326,
// 10034001 phys 116..., isAddBaseAtk 0). A bolt's request has 0, so an item fired from it hit for 0 (the bolt's
//    damage via correction 100). Item rows' requests now get +0x168 = 1 as well (any owner); children copy it
//    (0x14033CE2E), so every explosion and tick is an item attack. The virtual weapon stays (what the hit's scaling reads).
//  - Teammates. A player's TAE bullet goes 0x1404B77C0 -> shot wrapper 0x14035A460 (BulletMan, int* out, shot params,
//    int* status; the same request build and packet queue as 0x14035A2F0, 0x14035A4D3 TEST [RSI+0x44],8), never 0x14035A2F0.
//    0x1404B77C0 skips the create for a remote owner when the shot is sent (vtable +0x120), so a teammate only ever sees
//    what the shooter's game queues. That wrapper is hooked the same way now.
// A TAE shot names a BehaviorParam row, not a
//    bullet. Its params +0x08 = the behavior id, +0x14 = -1 (0x140384BFD: +0x14 is the event's bullet only when +0x08 < 0); the
//    request gets +0x00 = the behavior (0x14034081F) and the bullet is looked up from it later. So the item is fired with
//    +0x08 = -1 and +0x14 = the item row (the game's own direct-bullet form; no behavior: no ammo taken, the packet names the
//    row), both put back after. A shot whose params are neither form gets the local copy instead of nothing.
//  - Diagnostics: the first local bullets that already carry +0x168 (hand-thrown items) and where a bolt create came
//    from when neither wrapper made it.
// Scholar item scaling and consumption:
//  - Level. A Scholar's throw picks the item's level root itself (0x1403844C0: 0x1403845A8 CALL [RDX+0x178]; CMP AL,9 (hero 9),
//    goods +0xA3 bagcraftCategory != 0, level 0x14020BA90(PGD, category); 2 / 3 -> level2RefId / level3RefId, 0x140E8D620
//    +0xB8 / +0xC0). Every item row here was a copy of refId_default, so the crossbow always fired level 1. kGoods now has the
//    level-2 / level-3 copies (Bullet 9794000+, the same rules); a local card holder who counts as the Scholar (PGD +0xC7 = 9, the
//    inventory's own test 0x1401F50D8, or 学者之学识 8976120) fires the row of the category's level.
//  - Practice. A throw gives the category the goods' bagcraftCategoryXp (+0xD8; 0x140384B88 -> 0x140209490(PGD, category, xp):
//    capped at 999, the level-up notice). Goods whose +0xDA is 1 get it natively only on a hit (0x14066F040 / 0x14034E0B0, which
//    finds the goods from the bullet; ours don't carry it), so a crossbow item gives it when it is fired, for every category.
// - Using ChangeOne (0x1405FDB10) bypasses the game's consume hooks. Take the item the way the
//    throw takes it (0x1404103C5: player vtable +0x2E8 (player, &packed item, inventory index) = 0x140669AE0 -> 0x1401F12B0), so
//    the sparring grounds' infinite use (stateInfo 630), isConsume and the mod's hooks on that consume (Core 调香师的赐福's chance
//    not to take it, 道具恢复) apply. The selected slot's inventory index (+4) is checked first (0x1401F5A20(list, &packed, index),
//    Core RunRecord's ItemAt); a mismatch or missing proof takes it with ChangeOne as before (CRAFTSMAN_INDEX_ODD).
// Included by LionVolley.cpp inside its anonymous namespace before MultiShot.h (uses gameBase, resolve, Read, Usable, ModuleLog,
// originalCreate).
// nightreign.exe 9545e873:
//   local PlayerGameData = [[0x143C078D0]+8] (0x1407D1708 MOV RAX,[RIP+..]; MOV RSI,[RAX+8]; ADD RSI,0x420 -> EquipItemData);
//   EquipItemData (vftable 0x142BE4A68, ctor 0x1401F7050): +0x08 slots of 8 bytes {+0 item handle, +4 inventory index, <0 empty},
//   the first 10 the quick slots (0x1401F7AE0 next slot, mod 10; 0x1401F7B2D CMP [RBP+RAX*8+0xC],0; LEA RDX,[RBP+8]);
//   +0xA0 selected slot (0x1401F7260 MOV EAX,[RCX+0xA0]; next slot 0x1401F7700: CALL 0x1401F7AE0; MOV [RBX+0xA0],EAX).
//   0x1406A0D50(out, &slot): out+0x10 = packed item id (goods 0x40000000|id, 0x1406A16C0 BTS EAX,0x1E); out is 0x20 bytes on the
//   game's own stack (0x1401F7B3C LEA RCX,[RSP+0x30]), nothing to release (0x1406A0DD0 RET).
//   Count: 0x1401F29D0(PGD+0x1D8) list, 0x1401F5170(list,&packed) (Core CountRaw). Take one: 0x1405FDB10(0x40000000,id,-1) (Core ChangeOne).
//   Request copy at create: 0x14033E770 (reads the request only; multishot's proof).
#include "CraftsmanTable.h"
namespace craftsman {
constexpr int kCard=8972170;
constexpr uintptr_t kReqBulletId=0x04,kReqOwner=0x10,kReqOneShot=0x164,kReqWeapon1=0x110,kReqWeapon2=0x118,kShotBulletId=0x14;
constexpr uintptr_t kReqItemAttack=0x168;   // 1 = the hit is an item attack (flat AtkParam values)
constexpr uintptr_t kGameDataRva=0x3c078d0,kPgdItems=0x420,kItemsVtableRva=0x2be4a68,kSlots=0x08,kSelected=0xa0,kPgdInventory=0x1d8;
constexpr int kQuickSlots=10;
constexpr uint32_t kGoodsBits=0x40000000u;
constexpr uintptr_t kPgdProofRva=0x7d1708;constexpr uint8_t kPgdProofBytes[]={0x48,0x8b,0x05,0xc1,0x61,0x43,0x03,0x48,0x85,0xc0,0x74,0x06,
    0x48,0x8b,0x70,0x08,0xeb,0x03,0x49,0x8b,0xf5,0x48,0x81,0xc6,0x20,0x04,0x00,0x00};
constexpr uintptr_t kSelectedRva=0x1f7260;constexpr uint8_t kSelectedBytes[]={0x8b,0x81,0xa0,0x00,0x00,0x00,0xc3};
constexpr uintptr_t kSelectNextRva=0x1f7700;constexpr uint8_t kSelectNextBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x8b,0x81,0xa0,0x00,0x00,0x00,0xba,
    0x09,0x00,0x00,0x00,0x85,0xc0,0x48,0x8b,0xd9,0x0f,0x49,0xd0,0xe8,0xc2,0x03,0x00,0x00,0x89,0x83,0xa0,0x00,0x00,0x00};
constexpr uintptr_t kSlotProofRva=0x1f7b2d;constexpr uint8_t kSlotProofBytes[]={0x83,0x7c,0xc5,0x0c,0x00,0x7c,0x78,0x48,0x8d,0x55,0x08,0x48,0x8d,0x14,0xc2};
constexpr uintptr_t kItemIdRva=0x6a0d50;constexpr uint8_t kItemIdBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x8b,0x02,0x48,0x8b,0xd9,0x89,0x01,0x48,0xc7,0x41,
    0x08,0x00,0x00,0x00,0x00,0xc7,0x41,0x10,0xff,0xff,0xff,0xff};
constexpr uintptr_t kGoodsBranchRva=0x6a16c0;constexpr uint8_t kGoodsBranchBytes[]={0x25,0xff,0xff,0xff,0x0f,0x0f,0xba,0xe8,0x1e,0x89,0x43,0x10};
constexpr uintptr_t kListRva=0x1f29d0;constexpr uint8_t kListBytes[]={0x48,0x8d,0x81,0xc8,0x01,0x00,0x00,0xc3};
constexpr uintptr_t kCountRva=0x1f5170;constexpr uint8_t kCountBytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x56,0x57,0x41,0x56,0x48,0x83,
    0xec,0x30,0x48,0x8b,0xf2,0x4c,0x8b,0xf1};
constexpr uintptr_t kChangeRva=0x5fdb10;constexpr uint8_t kChangeBytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x20,0x56,0x57,0x41,0x56,0x48,0x81,
    0xec,0xa0,0x00,0x00,0x00};
constexpr uintptr_t kCopyRva=0x33e770;constexpr uint8_t kCopyBytes[]={0x48,0x89,0x5c,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x48,0x3b,0xca};
// attack info: request ctor puts it at +0x28; its ctor's weapon slots / ids; the hit reads both ids; the child copy keeps them.
constexpr uintptr_t kReqCtorRva=0x33d06a;constexpr uint8_t kReqCtorBytes[]={0x48,0x83,0xc1,0x28,0xe8,0xed,0x12,0x00,0x00};
constexpr uintptr_t kInfoCtorRva=0x33e481;constexpr uint8_t kInfoCtorBytes[]={0xc7,0x81,0xe4,0x00,0x00,0x00,0x10,0x00,0x00,0x00,0xc7,0x81,0xe8,0x00,0x00,
    0x00,0xff,0xff,0xff,0xff,0xc7,0x81,0xec,0x00,0x00,0x00,0x10,0x00,0x00,0x00,0x48,0xc7,0x81,0xf0,0x00,0x00,0x00,0xff,0xff,0xff,0xff};
constexpr uintptr_t kHitWeapon1Rva=0x6686ad;constexpr uint8_t kHitWeapon1Bytes[]={0x8b,0xb5,0xe8,0x00,0x00,0x00};
constexpr uintptr_t kHitWeapon2Rva=0x6686bb;constexpr uint8_t kHitWeapon2Bytes[]={0x8b,0xbd,0xf0,0x00,0x00,0x00};
constexpr uintptr_t kChildCopyRva=0x33cc6b;constexpr uint8_t kChildCopyBytes[]={0x8b,0x82,0x10,0x01,0x00,0x00,0x89,0x81,0x10,0x01,0x00,0x00,0x8b,0x82,
    0x14,0x01,0x00,0x00,0x89,0x81,0x14,0x01,0x00,0x00,0x8b,0x82,0x18,0x01,0x00,0x00,0x89,0x81,0x18,0x01,0x00,0x00};
// shot wrapper (hooked): prologue, its create call on the request built at RSP+0x120, the packet flag test, params +0x14 -> request +4.
constexpr uintptr_t kShootRva=0x35a2f0;constexpr uint8_t kShootBytes[]={0x40,0x53,0x56,0x57,0x48,0x81,0xec,0x60,0x03,0x00,0x00,0x48,0x8b,0x05};
constexpr uintptr_t kShootCreateRva=0x35a33d;constexpr uint8_t kShootCreateBytes[]={0x4c,0x8d,0x44,0x24,0x48,0x48,0x8d,0x94,0x24,0x20,0x01,0x00,0x00,
    0x48,0x8b,0xce,0xe8,0x1e,0x37,0x00,0x00};
constexpr uintptr_t kShootNetRva=0x35a35b;constexpr uint8_t kShootNetBytes[]={0x44,0x8b,0x08,0x44,0x89,0x0f,0xf6,0x43,0x44,0x08};
constexpr uintptr_t kShotIdRva=0x34082a;constexpr uint8_t kShotIdBytes[]={0x8b,0x42,0x14,0x48,0x8b,0xd9,0x89,0x41,0x04};
// params +0x08 (behavior id) -> request +0x00; a TAE event fills +0x14 = -1 when it names a behavior.
constexpr uintptr_t kShotBehavior=0x08;
constexpr uintptr_t kShotBehaviorRva=0x34081f;constexpr uint8_t kShotBehaviorBytes[]={0x8b,0x42,0x08,0x49,0x8b,0xf0,0x89,0x01};
constexpr uintptr_t kTaeFillRva=0x384bf8;constexpr uint8_t kTaeFillBytes[]={0xb8,0xff,0xff,0xff,0xff,0x83,0x79,0x08,0x00,0x7d,0x03,0x8b,0x41,0x18,
    0x89,0x42,0x14};
// item attack: the hit reads bullet +0x208 (request +0x168), the damage chunk branches on it, the child copy keeps it.
constexpr uintptr_t kHitItemRva=0x34aa86;constexpr uint8_t kHitItemBytes[]={0x0f,0xb6,0x81,0x08,0x02,0x00,0x00};
constexpr uintptr_t kDamageItemRva=0x6c336d;constexpr uint8_t kDamageItemBytes[]={0x44,0x38,0xbf,0xf8,0x00,0x00,0x00,0x0f,0x85};
constexpr uintptr_t kChildItemRva=0x33ce2e;constexpr uint8_t kChildItemBytes[]={0x0f,0xb6,0x86,0x68,0x01,0x00,0x00,0x88,0x87,0x68,0x01,0x00,0x00};
// character shot wrapper 0x14035A460 (hooked; called by 0x1404B77C0 at 0x1404B7877): prologue, its create call on the
// request at RSP+0x120 with the caller's status pointer, the packet flag test.
constexpr uintptr_t kChrShootRva=0x35a460;constexpr uint8_t kChrShootBytes[]={0x40,0x53,0x55,0x56,0x57,0x48,0x81,0xec,0x68,0x03,0x00,0x00,0x48,0x8b,0x05};
constexpr uintptr_t kChrShootCreateRva=0x35a4b1;constexpr uint8_t kChrShootCreateBytes[]={0x4c,0x8b,0xc3,0x48,0x8d,0x94,0x24,0x20,0x01,0x00,0x00,
    0x48,0x8b,0xcd,0xe8,0xac,0x35,0x00,0x00};
constexpr uintptr_t kChrShootNetRva=0x35a4cd;constexpr uint8_t kChrShootNetBytes[]={0x44,0x8b,0x08,0x44,0x89,0x0f,0xf6,0x46,0x44,0x08};
// Local player + SpEffect list: the same proofs as multishot (0x1403D4180; 0x1404C4D51 / 0x14050600F / 0x140506020 / 0x14050608B / 0x1405060D9).
constexpr uintptr_t kLocalRva=0x3d4180;
constexpr uint8_t kLocalBytes[]={0x48,0x8b,0x05,0x21,0xaf,0x83,0x03,0x48,0x85,0xc0,0x74,0x0c,0x48,0x39,0x88,0xe8,0x74,0x01,0x00};
constexpr uintptr_t kWorldRva=0x3c0f0a8,kWorldLocalPlayer=0x174e8;
constexpr uintptr_t kChrListRva=0x4c4d51;constexpr uint8_t kChrListBytes[]={0x49,0x8b,0x88,0x90,0x01,0x00,0x00};
constexpr uintptr_t kHeadRva=0x50600f;constexpr uint8_t kHeadBytes[]={0x48,0x8b,0x5b,0x08};
constexpr uintptr_t kFlagsRva=0x506020;constexpr uint8_t kFlagsBytes[]={0xf7,0x43,0x68,0x03,0x00,0x0c,0x80};
constexpr uintptr_t kNextRva=0x50608b;constexpr uint8_t kNextBytes[]={0x48,0x8b,0x5b,0x38};
constexpr uintptr_t kIdRva=0x5060d9;constexpr uint8_t kIdBytes[]={0x8b,0x48,0x08};
constexpr uintptr_t kChrEffects=0x190,kListOwner=0x10,kListHead=0x08,kNodeId=0x08,kNodeNext=0x38,kNodeFlags=0x68;
constexpr uint32_t kNodeInactive=0x800C0003u;
// Scholar item level / practice: the goods row lookup (Core's lookupBytes), the level and practice functions, the native
// throw's level pick and practice reads, the inventory's hero test.
constexpr int kScholarHero=9,kScholarCard=8976120;   // 学者之学识 (native Bagcraft for any hero)
constexpr uintptr_t kPgdHero=0xc7,kGoodsCategory=0xa3,kGoodsXp=0xd8;
constexpr uintptr_t kLookupRva=0xe8d840;constexpr uint8_t kLookupBytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18};
constexpr uintptr_t kLevelRva=0x20ba90;constexpr uint8_t kLevelBytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x20,0x57,
    0x48,0x83,0xec,0x20,0x0f,0xb6,0xda};
constexpr uintptr_t kPracticeRva=0x209490;constexpr uint8_t kPracticeBytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,
    0x57,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x40,0x0f,0xb6};
constexpr uintptr_t kLevelPickRva=0x3845bb;constexpr uint8_t kLevelPickBytes[]={0x80,0xba,0xa3,0x00,0x00,0x00,0x00};   // CMP [RDX+0xA3],0
constexpr uintptr_t kLevelCallRva=0x3845e3;constexpr uint8_t kLevelCallBytes[]={0x0f,0xb6,0x91,0xa3,0x00,0x00,0x00,0xeb,0x02,0x33,0xd2,0x48,0x8b,0xc8,
    0xe8,0x9a,0x74,0xe8,0xff};   // MOVZX EDX,[RCX+0xA3] ... CALL 0x14020BA90
constexpr uintptr_t kPracticeUseRva=0x384b88;constexpr uint8_t kPracticeUseBytes[]={0x0f,0xb7,0xb9,0xd8,0x00,0x00,0x00,0x0f,0xb6,0x91,0xa3,0x00,0x00,0x00};
constexpr uintptr_t kHeroTestRva=0x1f50d8;constexpr uint8_t kHeroTestBytes[]={0x80,0xba,0xc7,0x00,0x00,0x00,0x09};   // CMP [RDX+0xC7],9
// take: the throw's consume call (player vtable +0x2E8, r8 = the inventory index) and the inventory's item at an index.
constexpr uintptr_t kTakeVtable=0x2e8;
constexpr uintptr_t kThrowTakeRva=0x4103c5;constexpr uint8_t kThrowTakeBytes[]={0x48,0x8b,0x06,0x45,0x8b,0xc5,0x48,0x8d,0x94,0x24,0x60,0x01,0x00,0x00,
    0x48,0x8b,0xce,0xff,0x90,0xe8,0x02,0x00,0x00};
constexpr uintptr_t kItemAtRva=0x1f5a20;constexpr uint8_t kItemAtBytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x48,0x8b,0xda,0x48,0x8b,0xd1};

using ItemIdFn=void*(__fastcall*)(uint8_t*,const uint8_t*);
using ListFn=void*(__fastcall*)(void*);
using CountFn=int(__fastcall*)(void*,const uint32_t*);
using ChangeFn=void(__fastcall*)(int,int,int);
using ShootFn=int*(__fastcall*)(void*,int*,uint8_t*);
using ChrShootFn=int*(__fastcall*)(void*,int*,uint8_t*,int*);
using LookupFn=void*(__fastcall*)(void*,int);
using LevelFn=uint8_t(__fastcall*)(void*,uint8_t);
using PracticeFn=void(__fastcall*)(void*,uint8_t,uint16_t);
using ItemAtFn=void*(__fastcall*)(void*,uint32_t*,int);
using TakeFn=bool(__fastcall*)(void*,const uint32_t*,int);
bool ready=false,shootReady=false,chrShootReady=false,levelReady=false,takeReady=false;
ItemIdFn itemId=nullptr;ListFn inventoryList=nullptr;CountFn inventoryCount=nullptr;ChangeFn change=nullptr;ShootFn originalShoot=nullptr;
ChrShootFn originalChrShoot=nullptr;
LookupFn lookupGoods=nullptr;LevelFn categoryLevel=nullptr;PracticeFn practice=nullptr;ItemAtFn itemAt=nullptr;
volatile LONG copies=0,taken=0,switched=0,noItem=0,notAttack=0,empty=0,held=0,foreign=0,unmade=0,faults=0,logs=0;
volatile LONG shot=0,local=0,armed=0;   // items fired through the wrapper (sent) / created beside the bolt only / item requests given their weapon
volatile LONG chrShot=0,probes=0,froms=0;   // items fired through the character wrapper (sent) / ITEMPATH and LOCAL_FROM logs
volatile LONG level2=0,level3=0,practiced=0,gameTake=0,kept=0,indexOdd=0;   // Scholar level rows / practice given / game's consume / not taken / index mismatch

template<size_t N> bool Same(uintptr_t rva,const uint8_t (&bytes)[N]) noexcept {
    return memcmp(reinterpret_cast<const void*>(gameBase+rva),bytes,N)==0;
}
// If scholar_level stays zero: Core's Scholar provider (学者之学识) rewrites this very
// CMP into JMP rel32 + NOP NOP to its own thunk outside the image (PgdHero: the same +0xC7 read, 9 also for the card holder), and
// usually before this guard runs. The site only proves the PGD hero offset (+0xC7) here, which that thunk keeps, so either form
// passes: the original bytes, or E9 rel32 90 90 jumping out of the game image.
volatile LONG heroTestPatched=0;
bool HeroTestProof() noexcept {
    if(Same(kHeroTestRva,kHeroTestBytes))return true;
    __try {
        const auto* at=reinterpret_cast<const uint8_t*>(gameBase+kHeroTestRva);
        if(at[0]!=0xe9||at[5]!=0x90||at[6]!=0x90)return false;
        const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(gameBase);
        const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(gameBase+dos->e_lfanew);
        if(dos->e_magic!=IMAGE_DOS_SIGNATURE||nt->Signature!=IMAGE_NT_SIGNATURE)return false;
        int32_t rel=0;memcpy(&rel,at+1,sizeof rel);
        const uintptr_t target=gameBase+kHeroTestRva+5+static_cast<intptr_t>(rel),end=gameBase+nt->OptionalHeader.SizeOfImage;
        if(target>=gameBase&&target<end)return false;
        InterlockedExchange(&heroTestPatched,1);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool Guard() noexcept {
    if(!(Same(kPgdProofRva,kPgdProofBytes)&&Same(kSelectedRva,kSelectedBytes)&&Same(kSelectNextRva,kSelectNextBytes)&&Same(kSlotProofRva,kSlotProofBytes)&&
         Same(kItemIdRva,kItemIdBytes)&&Same(kGoodsBranchRva,kGoodsBranchBytes)&&Same(kListRva,kListBytes)&&Same(kCountRva,kCountBytes)&&
         Same(kChangeRva,kChangeBytes)&&Same(kCopyRva,kCopyBytes)&&Same(kLocalRva,kLocalBytes)&&Same(kChrListRva,kChrListBytes)&&
         Same(kHeadRva,kHeadBytes)&&Same(kFlagsRva,kFlagsBytes)&&Same(kNextRva,kNextBytes)&&Same(kIdRva,kIdBytes)&&
         Same(kReqCtorRva,kReqCtorBytes)&&Same(kInfoCtorRva,kInfoCtorBytes)&&Same(kHitWeapon1Rva,kHitWeapon1Bytes)&&
         Same(kHitWeapon2Rva,kHitWeapon2Bytes)&&Same(kChildCopyRva,kChildCopyBytes)&&Same(kHitItemRva,kHitItemBytes)&&
         Same(kDamageItemRva,kDamageItemBytes)&&Same(kChildItemRva,kChildItemBytes)))return false;
    itemId=reinterpret_cast<ItemIdFn>(gameBase+kItemIdRva);inventoryList=reinterpret_cast<ListFn>(gameBase+kListRva);
    inventoryCount=reinterpret_cast<CountFn>(gameBase+kCountRva);change=reinterpret_cast<ChangeFn>(gameBase+kChangeRva);
    // both optional; without them level-1 rows / ChangeOne as before
    levelReady=Same(kLookupRva,kLookupBytes)&&Same(kLevelRva,kLevelBytes)&&Same(kPracticeRva,kPracticeBytes)&&Same(kLevelPickRva,kLevelPickBytes)&&
               Same(kLevelCallRva,kLevelCallBytes)&&Same(kPracticeUseRva,kPracticeUseBytes)&&HeroTestProof();
    if(levelReady){lookupGoods=reinterpret_cast<LookupFn>(gameBase+kLookupRva);categoryLevel=reinterpret_cast<LevelFn>(gameBase+kLevelRva);
                   practice=reinterpret_cast<PracticeFn>(gameBase+kPracticeRva);}
    takeReady=Same(kThrowTakeRva,kThrowTakeBytes)&&Same(kItemAtRva,kItemAtBytes);
    if(takeReady)itemAt=reinterpret_cast<ItemAtFn>(gameBase+kItemAtRva);
    return true;
}
// The wrapper hook is optional. If the bytes change or the site is occupied, item copies stay local.
bool ShootGuard() noexcept {
    return Same(kShootRva,kShootBytes)&&Same(kShootCreateRva,kShootCreateBytes)&&Same(kShootNetRva,kShootNetBytes)&&Same(kShotIdRva,kShotIdBytes)&&
           Same(kShotBehaviorRva,kShotBehaviorBytes);
}
bool ChrShootGuard() noexcept {
    return Same(kChrShootRva,kChrShootBytes)&&Same(kChrShootCreateRva,kChrShootCreateBytes)&&Same(kChrShootNetRva,kChrShootNetBytes)&&
           Same(kShotIdRva,kShotIdBytes)&&Same(kShotBehaviorRva,kShotBehaviorBytes)&&Same(kTaeFillRva,kTaeFillBytes);
}
// The shot params of a bolt the wrapper can fire again as an item: they name that bullet, or a behavior (the bullet looked up later).
bool Refireable(const uint8_t* params,int bolt) noexcept {
    const int direct=Read<int>(params,kShotBulletId);
    return direct==bolt||(direct==-1&&Read<int>(params,kShotBehavior)>=0);
}
int ShotsOf(int id) noexcept {   // 0 = not a bolt
    size_t lo=0,hi=sizeof kBolts/sizeof kBolts[0];
    while(lo<hi){const size_t mid=(lo+hi)/2;if(kBolts[mid].bullet==id)return kBolts[mid].shots;if(kBolts[mid].bullet<id)lo=mid+1;else hi=mid;}
    return 0;
}
const Goods* GoodsOf(int goods) noexcept {
    size_t lo=0,hi=sizeof kGoods/sizeof kGoods[0];
    while(lo<hi){const size_t mid=(lo+hi)/2;if(kGoods[mid].goods==goods)return &kGoods[mid];if(kGoods[mid].goods<goods)lo=mid+1;else hi=mid;}
    return nullptr;
}
int WeaponOf(int row) noexcept {   // 0 = not an item shot row
    size_t lo=0,hi=sizeof kRows/sizeof kRows[0];
    while(lo<hi){const size_t mid=(lo+hi)/2;if(kRows[mid].bullet==row)return kRows[mid].weapon;if(kRows[mid].bullet<row)lo=mid+1;else hi=mid;}
    return 0;
}
void* LocalPlayer() noexcept {
    const auto* world=*reinterpret_cast<uint8_t* const*>(gameBase+kWorldRva);
    return world?*reinterpret_cast<void* const*>(world+kWorldLocalPlayer):nullptr;
}
uint8_t* LocalData() noexcept {
    const auto* man=*reinterpret_cast<uint8_t* const*>(gameBase+kGameDataRva);
    return man?*reinterpret_cast<uint8_t* const*>(man+8):nullptr;
}
bool Holds(uint8_t* chr,int effect) noexcept {
    auto* list=Read<uint8_t*>(chr,kChrEffects);
    if(!list||Read<uint8_t*>(list,kListOwner)!=chr)return false;
    auto* node=Read<uint8_t*>(list,kListHead);
    for(unsigned i=0;node&&i<1024;++i){
        if(Read<int>(node,kNodeId)==effect&&!(Read<uint32_t>(node,kNodeFlags)&kNodeInactive))return true;
        auto* next=Read<uint8_t*>(node,kNodeNext);if(next==node)break;node=next;
    }
    return false;
}
int Count(uint8_t* data,int goods) noexcept {
    void* list=inventoryList(data+kPgdInventory);if(!list)return -1;
    const uint32_t packed=kGoodsBits|static_cast<uint32_t>(goods);
    return inventoryCount(list,&packed);
}
// The item in quick slot `slot`: 0 = empty, -1 = not an attack item of the table.
int SlotGoods(uint8_t* items,int slot) noexcept {
    if(slot<0||slot>=kQuickSlots)return 0;
    const uint8_t* entry=items+kSlots+8*static_cast<uintptr_t>(slot);
    if(Read<int>(entry,4)<0)return 0;
    alignas(16) uint8_t out[0x20]{};
    itemId(out,entry);
    const uint32_t packed=Read<uint32_t>(out,0x10);
    if((packed&0xf0000000u)!=kGoodsBits)return -1;
    const int goods=static_cast<int>(packed&0x0fffffffu);
    return GoodsOf(goods)?goods:-1;
}
void Note(const char* what,int bolt,int goods,int row,int count) noexcept {
    if(InterlockedIncrement(&logs)>64)return;
    char line[160]{};sprintf_s(line,"CRAFTSMAN_%s|bolt=%d|goods=%d|row=%d|count=%d",what,bolt,goods,row,count);ModuleLog(line);
}
// the Scholar's level of a goods' category for the local player (1: not the Scholar, no category, no proof).
struct Level {int level=1;uint8_t category=0;uint16_t xp=0;bool scholar=false;};
Level LevelOf(uint8_t* player,uint8_t* data,int goods) noexcept {
    Level lv{};
    if(!levelReady||!player||!data)return lv;
    lv.scholar=Read<uint8_t>(data,kPgdHero)==kScholarHero||Holds(player,kScholarCard);
    struct {int id=-1;uint32_t occurrence=0;uint8_t* fields=nullptr;} row;
    lookupGoods(&row,goods);
    if(!row.fields)return lv;
    lv.category=Read<uint8_t>(row.fields,kGoodsCategory);lv.xp=Read<uint16_t>(row.fields,kGoodsXp);
    if(!lv.scholar||!lv.category)return lv;
    const int n=categoryLevel(data,lv.category);
    lv.level=n>=3?3:n==2?2:1;
    return lv;
}
int RowOf(const Goods* g,int level,bool spread) noexcept {
    if(level==3)return spread?g->spread3:g->straight3;
    if(level==2)return spread?g->spread2:g->straight2;
    return spread?g->spread:g->straight;
}
// take the item from the selected slot the way the throw does (player vtable +0x2E8 -> the game's consume and its hooks).
// false = not taken here (no proof, the slot does not hold it): the caller takes it with ChangeOne.
bool TakeLikeThrow(uint8_t* player,uint8_t* data,int goods,int sel) noexcept {
    if(!takeReady||!player||!data||sel<0||sel>=kQuickSlots)return false;
    const int index=Read<int>(data+kPgdItems+kSlots+8*static_cast<uintptr_t>(sel),4);
    if(index<0)return false;
    void* list=inventoryList(data+kPgdInventory);if(!list)return false;
    const uint32_t packed=kGoodsBits|static_cast<uint32_t>(goods);
    uint32_t at[4]{0xffffffffu,0,0,0};
    itemAt(list,at,index);
    if(at[0]!=packed){InterlockedIncrement(&indexOdd);Note("INDEX_ODD",index,goods,static_cast<int>(at[0]&0x0fffffffu),static_cast<int>(at[0]>>28));return false;}
    const auto take=*reinterpret_cast<TakeFn const*>(Read<uintptr_t>(player,0)+kTakeVtable);
    uint32_t item=packed;
    take(player,&item,index);
    InterlockedIncrement(&gameTake);
    return true;
}
// The selected stack is used up: select the next quick slot holding an attack item that is still carried (none: stay).
void SelectNextAttack(uint8_t* items,uint8_t* data,int from) noexcept {
    for(int step=1;step<kQuickSlots;++step){
        const int slot=(from+step)%kQuickSlots;
        const int goods=SlotGoods(items,slot);
        if(goods<=0||Count(data,goods)<1)continue;
        *reinterpret_cast<int*>(items+kSelected)=slot;
        InterlockedIncrement(&switched);Note("SWITCH",from,goods,slot,Count(data,goods));
        return;
    }
}
// One item was made beside a bolt: take it (through the game's consume), give the Scholar's practice, select the next
// stack when it was the last.
void Took(uint8_t* player,int bolt,int goods,int row,int sel,int before,const Level& lv) noexcept {
    InterlockedIncrement(&copies);
    uint8_t* data=LocalData();
    if(!TakeLikeThrow(player,data,goods,sel))change(static_cast<int>(kGoodsBits),goods,-1);
    InterlockedIncrement(&taken);
    if(lv.level==2)InterlockedIncrement(&level2);else if(lv.level==3)InterlockedIncrement(&level3);
    if(data&&lv.scholar&&lv.category&&lv.xp&&practice){practice(data,lv.category,lv.xp);InterlockedIncrement(&practiced);}
    if(!data)return;
    const int left=Count(data,goods);
    if(left>=before)InterlockedIncrement(&kept);
    Note(left>=before?"KEPT":"SHOT",bolt,goods,row,left);
    if(left<1)SelectNextAttack(data+kPgdItems,data,sel);
}
// a bolt fired through the shot wrapper marks its item here; the wrapper hook fires it after the bolt.
struct Pending {int bolt=0,goods=0,row=0,sel=-1,before=0;uint8_t* params=nullptr;uint8_t* player=nullptr;Level lv{};};   // params: the wrapper call's shot params
thread_local Pending* frame=nullptr;   // the innermost wrapper call on this thread
thread_local bool itemShot=false;      // the wrapper is firing an item: its create is not a bolt's

bool Thrown(int id) noexcept {
    size_t lo=0,hi=sizeof kThrown/sizeof kThrown[0];
    while(lo<hi){const size_t mid=(lo+hi)/2;if(kThrown[mid]==id)return true;if(kThrown[mid]<id)lo=mid+1;else hi=mid;}
    return false;
}
// diagnostics: the first local bullets that are item attacks or a hand-thrown item's root, once per bullet id.
int probed[8]{};
void ProbeItemAttack(uint8_t* request,int id) noexcept {
    if(probes>=8||(Read<uint8_t>(request,kReqItemAttack)==0&&!Thrown(id)))return;
    for(const int seen:probed)if(seen==id)return;
    const uint64_t handle=Read<uint64_t>(request,kReqOwner);
    void* owner=Usable(handle)?resolve(handle):nullptr;
    if(!owner||owner!=LocalPlayer())return;
    const LONG n=InterlockedIncrement(&probes);if(n>8)return;
    probed[n-1]=id;
    const uint8_t* b=request+kReqOneShot;
    char line[200]{};
    sprintf_s(line,"CRAFTSMAN_ITEMPATH|id=%d|slot1=%d|w1=%d|slot2=%d|w2=%d|b164=%02x%02x%02x%02x %02x%02x%02x%02x %02x",id,
              Read<int>(request,0x10c),Read<int>(request,kReqWeapon1),Read<int>(request,0x114),Read<int>(request,kReqWeapon2),
              b[0],b[1],b[2],b[3],b[4],b[5],b[6],b[7],b[8]);
    ModuleLog(line);
}
// diagnostics: where a bolt create came from when no hooked wrapper made it (game return addresses, first 4 times).
void NoteFrom() noexcept {
    if(froms>=4||InterlockedIncrement(&froms)>4)return;
    void* stack[10]{};
    const USHORT n=RtlCaptureStackBackTrace(0,10,stack,nullptr);
    char line[240]{};
    int len=sprintf_s(line,"CRAFTSMAN_LOCAL_FROM");
    for(USHORT i=0;i<n&&len>0&&len<200;++i){
        const uintptr_t a=reinterpret_cast<uintptr_t>(stack[i]);
        if(a>=gameBase&&a-gameBase<0x10000000u)len+=sprintf_s(line+len,sizeof line-len,"|%llx",static_cast<unsigned long long>(a-gameBase));
    }
    ModuleLog(line);
}
// Called from HookCreate before the native create: an item row's request gets the item's own weapon and is an item attack
// (any owner).
void BeforeCreate(uint8_t* request) noexcept {
    if(!ready||!request)return;
    const int id=Read<int>(request,kReqBulletId);
    const int w=WeaponOf(id);
    if(w<=0){ProbeItemAttack(request,id);return;}
    *reinterpret_cast<int*>(request+kReqWeapon1)=w;*reinterpret_cast<int*>(request+kReqWeapon2)=w;
    request[kReqItemAttack]=1;
    InterlockedIncrement(&armed);
}
// Called from HookCreate after the native create made the shot. A local card holder's bolt gets one item.
void AfterCreate(void* manager,uint8_t* request,void* made) noexcept {
    if(!ready||!made||!request||itemShot)return;
    const int id=Read<int>(request,kReqBulletId);
    const int shots=ShotsOf(id);if(!shots)return;
    const uint64_t handle=Read<uint64_t>(request,kReqOwner);
    void* owner=Usable(handle)?resolve(handle):nullptr;
    if(!owner||owner!=LocalPlayer()){InterlockedIncrement(&foreign);return;}
    if(!Holds(static_cast<uint8_t*>(owner),kCard))return;
    if(Read<uint8_t>(request,kReqOneShot)==0){InterlockedIncrement(&held);return;}
    uint8_t* data=LocalData();if(!data)return;
    uint8_t* items=data+kPgdItems;
    if(Read<uintptr_t>(items,0)!=gameBase+kItemsVtableRva){if(InterlockedIncrement(&faults)==1)ModuleLog("CRAFTSMAN_OFF|item_data_vtable");ready=false;return;}
    const int sel=Read<int>(items,kSelected);
    const int goods=SlotGoods(items,sel);
    if(goods==0){InterlockedIncrement(&empty);return;}
    if(goods<0){InterlockedIncrement(&notAttack);return;}
    const int count=Count(data,goods);
    if(count<1){InterlockedIncrement(&noItem);Note("NONE",id,goods,0,count);return;}
    const Goods* g=GoodsOf(goods);
    auto* player=static_cast<uint8_t*>(owner);
    const Level lv=LevelOf(player,data,goods);
    const int row=RowOf(g,lv.level,shots>1);
    if(frame&&frame->row==0&&frame->params){
        if(Refireable(frame->params,id)){   // fired by the wrapper hook after the bolt (sent to teammates)
            frame->bolt=id;frame->goods=goods;frame->row=row;frame->sel=sel;frame->before=count;frame->player=player;frame->lv=lv;return;
        }
        Note("PARAMS_ODD",id,goods,Read<int>(frame->params,kShotBehavior),Read<int>(frame->params,kShotBulletId));
    }else if(!frame)NoteFrom();
    // created beside the bolt in this game only: the bolt's request with the item row, its weapon, an item attack, then put back
    const int w1=Read<int>(request,kReqWeapon1),w2=Read<int>(request,kReqWeapon2);
    const uint8_t itemAttack=request[kReqItemAttack];
    *reinterpret_cast<int*>(request+kReqBulletId)=row;
    *reinterpret_cast<int*>(request+kReqWeapon1)=g->weapon;*reinterpret_cast<int*>(request+kReqWeapon2)=g->weapon;
    request[kReqItemAttack]=1;
    int error=0;
    void* copy=originalCreate(manager,request,&error);
    *reinterpret_cast<int*>(request+kReqBulletId)=id;
    *reinterpret_cast<int*>(request+kReqWeapon1)=w1;*reinterpret_cast<int*>(request+kReqWeapon2)=w2;
    request[kReqItemAttack]=itemAttack;
    if(!copy){InterlockedIncrement(&unmade);Note("UNMADE",id,goods,row,count);return;}
    InterlockedIncrement(&local);
    Took(player,id,goods,row,sel,count,lv);
}
// The item after its bolt, through the wrapper that fired the bolt (status: the character wrapper's, our own int).
void FireItem(void* manager,uint8_t* params,const Pending& p,int* status) noexcept {
    if(!Refireable(params,p.bolt)){InterlockedIncrement(&unmade);Note("PARAMS_MOVED",p.bolt,p.goods,p.row,0);return;}
    // the direct-bullet form: no behavior, the item row (the bolt's own form put back after)
    const int behavior=Read<int>(params,kShotBehavior),direct=Read<int>(params,kShotBulletId);
    *reinterpret_cast<int*>(params+kShotBehavior)=-1;*reinterpret_cast<int*>(params+kShotBulletId)=p.row;
    int made=-1;
    itemShot=true;
    // the game's own path: request, create (BeforeCreate: its weapon, item attack), packet
    if(status)originalChrShoot(manager,&made,params,status);else originalShoot(manager,&made,params);
    itemShot=false;
    *reinterpret_cast<int*>(params+kShotBehavior)=behavior;*reinterpret_cast<int*>(params+kShotBulletId)=direct;
    if(made==-1){InterlockedIncrement(&unmade);Note("UNMADE",p.bolt,p.goods,p.row,0);return;}
    InterlockedIncrement(status?&chrShot:&shot);
    Took(p.player,p.bolt,p.goods,p.row,p.sel,p.before,p.lv);
}
int* __fastcall HookShoot(void* manager,int* out,uint8_t* params) {
    Pending mine{};mine.params=params;
    Pending* outer=frame;frame=&mine;
    int* result=originalShoot(manager,out,params);
    frame=outer;
    if(mine.row&&params){
        __try{FireItem(manager,params,mine,nullptr);}
        __except(EXCEPTION_EXECUTE_HANDLER){itemShot=false;InterlockedIncrement(&faults);}
    }
    return result;
}
int* __fastcall HookChrShoot(void* manager,int* out,uint8_t* params,int* status) {
    Pending mine{};mine.params=params;
    Pending* outer=frame;frame=&mine;
    int* result=originalChrShoot(manager,out,params,status);
    frame=outer;
    if(mine.row&&params){
        int itemStatus=0;
        __try{FireItem(manager,params,mine,&itemStatus);}
        __except(EXCEPTION_EXECUTE_HANDLER){itemShot=false;InterlockedIncrement(&faults);}
    }
    return result;
}
}
