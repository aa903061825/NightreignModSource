"""Extend the exact selected Core source with only Abyss reward admission/permissions.

The identity must bind the actual selected Core to its exact compiled source.
This entry never changes the content base or edits the input source tree.
The standard bundle/Build-RoguelikeCore.ps1 performs the actual compilation.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def load(path: Path):
    return json.loads(path.read_text(encoding='utf-8-sig'))

def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()

def once(path: Path, before: bytes, after: bytes) -> None:
    data = path.read_bytes()
    if data.count(before) != 1:
        raise ValueError(f'Expected one unchanged base fragment: {path.name}: {before!r}')
    path.write_bytes(data.replace(before, after))

def prepare(identity_file: Path, ids_file: Path, output: Path, report_file: Path, red_reward_tests: bool = False) -> None:
    identity, ids = load(identity_file), load(ids_file)
    source = Path(identity['sourceDirectory']).resolve()
    original_report = load(Path(identity['sourceBuildReport']))
    if original_report['dllSha256'].lower() != identity['nativeSha256'].lower():
        raise ValueError('Selected source is not the recorded frozen Core binary')
    if original_report.get('fiaExclusiveBeastRewards', False) != identity['fiaExclusiveBeastRewards']:
        raise ValueError('Core compile-time feature mismatch')
    output = output.resolve()
    if output == source or output.is_relative_to(source) or output.exists():
        raise ValueError('Choose a new output directory outside the source tree')
    verified = {}
    for name, expected in original_report['sourceSha256'].items():
        path = Path(name).resolve()
        if not path.is_relative_to(source):
            raise ValueError(f'Build input is outside the identified source tree: {path}')
        if digest(path) != expected.lower():
            raise ValueError(f'Frozen source changed: {path}')
        verified[str(path.relative_to(source))] = expected.lower()
    if len(verified) != identity['verifiedSourceFiles']:
        raise ValueError('Frozen source manifest count changed')
    shutil.copytree(source, output)
    target = output / 'source'
    lots = ids['lots']
    # the day-end reward is a purple orb; the native day-end lot 6110012 is no longer claimed.
    allowed = sorted({lots[k] for k in ('purple', 'levelUp', 'redSmall', 'redLarge')} | ({lots['redChoice']} if 'redChoice' in lots else set()))
    choice_lots = sorted(lots[key] for key in ('purple','levelUp','redChoice') if key in lots.get('choiceRows',{}))
    policy = '''// Generated from the supplied PARAM IDs.
#pragma once
#include <array>
#include <cstdint>
namespace abyss_core_policy {
inline constexpr std::uint32_t Purple = %du, LevelUp = %du, DayEnd = Purple;
// Difficulty-level gates (abyss_tuning.h kDifficultyRewards): Lv1 red-enemy orb, Lv3 seed scarab.
inline constexpr std::uint32_t RedMinimumTier = 1u, SeedScarabTier = 3u;
inline constexpr bool RedRewardTests = %s;
inline constexpr std::uint32_t RedChoice = %du;
inline constexpr std::uint32_t RedMarkerGoods = %du;
inline constexpr std::array<std::uint32_t, %d> Lots = {%s};
constexpr bool Allowed(std::uint32_t lot) noexcept {
    for (const auto value : Lots) if (value == lot) return true;
    return false;
}
constexpr bool PairAllowed(std::uint32_t lot, std::uint32_t reason) noexcept {
    return (reason == 1 && lot == Purple) || ((reason == 2 || reason == 3) && lot == DayEnd) ||
           (reason == 4 && lot == LevelUp) || (reason == 5 && lot == Purple);
}
constexpr std::uint32_t ChoiceCount(std::uint32_t lot) noexcept {
    return %s ? 3u : 0u;
}
} // namespace abyss_core_policy
''' % (lots['purple'], lots['levelUp'], 'true' if red_reward_tests else 'false', lots.get('redChoice',0), lots.get('redMarkerGoods',0), len(allowed), ','.join(str(n)+'u' for n in allowed), ' || '.join(f'lot == {n}u' for n in choice_lots) or 'false')
    (target / 'AbyssRewardPolicy.generated.h').write_text(policy, encoding='utf-8', newline='\n')
    # This legacy port writes into the new Core tree only. The current sources already contain the policy.
    for name in ('AbyssSeedScarab.h', 'AbyssRewardQueue.h', 'AbyssRewardBridge.h', 'AbyssRunContext.h', 'AbyssSeedBridge.h', 'AbyssOpeningReceipt.h', 'AbyssSeedQuantity.h', 'AbyssSeedGate.inc', 'AbyssTalismanQuantity.h', 'AbyssTalismanBridge.h', 'AbyssTalismanPacket.h', 'AbyssTalismanReward.h', 'AbyssRedRewardChoice.h', 'AbyssCoreHealth.h', 'AbyssCoreInstallDiagnostics.h', 'AbyssCoreInstallTransaction.h', 'AbyssCoreInstallLoop.inc', 'AbyssFlagBridge.h', 'AbyssFeatureGate.h'):
        shutil.copyfile(ROOT / 'core' / name, target / name)
    shutil.copyfile(ROOT / 'src/abyss_flag_api.h', target / 'abyss_flag_api.h')
    shutil.copyfile(ROOT / 'src/gen/nr/abyss_red_v11_contract.h', target / 'abyss_red_v11_contract.h')
    shutil.copyfile(ROOT / 'src/abyss_reward_api.h', target / 'abyss_reward_api.h')
    shutil.copyfile(ROOT / 'src/abyss_talisman.h', target / 'abyss_talisman.h')
    shutil.copyfile(ROOT / 'src/abyss_opening_abi.h', target / 'abyss_opening_abi.h')
    shutil.copyfile(ROOT / 'src/gen/nr/abyss_golden_seed.h', target / 'abyss_golden_seed.h')
    kinds = target / 'LocalRewardKinds.h'
    once(kinds, b'#pragma once\r\n', b'#pragma once\r\n#include "AbyssRewardPolicy.generated.h"\r\n#include "AbyssFeatureGate.h"\r\ninline bool IsAbyssRewardLot(std::uint32_t lot) noexcept {return abyss_feature::Enabled()&&abyss_core_policy::Allowed(lot);}\r\n')
    once(kinds,
         b'return IsLocalRewardLot(lot)||debug_reward::Valid(lot);',
         b'return IsLocalRewardLot(lot)||IsAbyssRewardLot(lot)||debug_reward::Valid(lot);')
    once(kinds,
         b'return IsLocalRewardLot(lot)||(explicitDebug&&debug_reward::Valid(lot));',
         b'return IsLocalRewardLot(lot)||IsAbyssRewardLot(lot)||(explicitDebug&&debug_reward::Valid(lot));')
    menu = target / 'PrivateRewardMenu.h'
    once(menu,
         b'!IsLocalRewardLot(packetLot)&&!debug_reward::ValidPacket(packetLot)',
         b'!IsLocalRewardLot(packetLot)&&!IsAbyssRewardLot(packetLot)&&!debug_reward::ValidPacket(packetLot)')
    insertion = target / 'PrivateRewardRuntime.h'
    once(insertion, b'#include "DebugAffixReward.h"',
         b'#include "DebugAffixReward.h"\r\n#include "AbyssTalismanPacket.h"')
    once(insertion, b' const int abilityRewrite=debug_ability_reward::Rewrite(m,p);',
         b' const int talismanRewrite=abyss_talisman_reward::Rewrite(m,p);\r\n'
         b' if(talismanRewrite<=0){if(talismanRewrite<0)++privateInsert.rejected;return;}\r\n'
         b' const int abilityRewrite=debug_ability_reward::Rewrite(m,p);')
    grouping = target / 'PrivateRewardGrouping.h'
    once(grouping, b'#include "PrivateRewardGroupingAbi.generated.h"',
         b'#include "PrivateRewardGroupingAbi.generated.h"\r\n#include "AbyssRedRewardChoice.h"\r\n'
         b'static_assert(abyss_red_choice::MarkerGoods==abyss_core_policy::RedMarkerGoods,"reserved marker identity changed");')
    once(grouping, b'  Fn<NativeGroupFn>(private_group_abi::functionRva)(manager,head,added);',
         b'  if(TryReceiveAbyssRedRewardChoice(m,n))return;\r\n'
         b'  Fn<NativeGroupFn>(private_group_abi::functionRva)(manager,head,added);')
    once(menu, b' if(originalGroupQuery(manager,id))return true;\r\n'
         b' const UP selected=Fn<UP(__fastcall*)(void*,U32)>(private_menu_abi::lookupRva)(manager,id);',
         b' const UP selected=Fn<UP(__fastcall*)(void*,U32)>(private_menu_abi::lookupRva)(manager,id);\r\n'
         b' if(abyss_red_choice::IsMarkerIdentityRecord(selected))return false;\r\n'
         b' if(originalGroupQuery(manager,id))return true;')
    once(menu, b' if(!IsPrivateSelectableGroup(reinterpret_cast<UP>(manager),selected))return originalGroupCollect(manager,id,collection);',
         b' if(abyss_red_choice::IsMarkerIdentityRecord(selected))return false;\r\n'
         b' if(!IsPrivateSelectableGroup(reinterpret_cast<UP>(manager),selected))return originalGroupCollect(manager,id,collection);')
    forge = target / 'LocalRewardForge.cpp'
    flags = target / 'RewardEligibility.h'
    once(flags, b'U32 __fastcall RewardEligibilityFlagHook(void* manager,U32 flag) {',
         b'U32 __fastcall RewardEligibilityFlagHook(void* manager,U32 flag) {\r\n'
         b' abyss_core_flags::Observe(manager);\r\n'
         b' if(!abyss_core_flags::PermitRead(manager,flag))return 0u;\r\n'
         b' int remote=-1;if(abyss_core_flags::RemoteRead(reinterpret_cast<UP>(manager),flag,remote))return U32(remote);')
    once(forge, b'#include "RewardEligibility.h"',
         b'#include "AbyssFlagBridge.h"\r\n#include "RewardEligibility.h"')
    once(forge, b' if(!PrivateRewardGuards()){Log("INSTALL_REJECT|private_reward_insertion_ABI");return 0;}',
         b' if(!PrivateRewardGuards()){Log("INSTALL_REJECT|private_reward_insertion_ABI");return 0;}\r\n'
         b' if constexpr(abyss_core_policy::RedChoice && abyss_core_policy::RedMarkerGoods){if(!AbyssRedRewardChoiceGuards(ExactGuard,[&]{return seamless_compat::RewardFactory(nrsc);})){Log("INSTALL_REJECT|red_choice_ABI");return 0;}}')
    once(forge, b' if(!PreparePrivateMenuCopies(memory,start))return 0;',
         b' if constexpr(abyss_core_policy::RedChoice && abyss_core_policy::RedMarkerGoods){\r\n'
         b'  Code markerVisibility;markerVisibility.absolute(reinterpret_cast<UP>(&AbyssRedRewardVisibilityHook));memcpy(memory+0x6A00,markerVisibility.b.data(),markerVisibility.b.size());\r\n'
         b'  for(const auto& site:abyss_red_v11::predicate){auto patch=JumpPatch(imageBase+site.rva,site.bytes.data(),5,start+0x6A00);if(!patch.address)return 0;patch.after[0]=0xE8;patches.push_back(patch);}\r\n'
         b'  Code markerRenderer;markerRenderer.absolute(reinterpret_cast<UP>(&AbyssRedRewardRendererHook));memcpy(memory+0x6A40,markerRenderer.b.data(),markerRenderer.b.size());\r\n'
         b'  for(const auto& site:abyss_red_v11::renderer){auto patch=JumpPatch(imageBase+site.rva,site.bytes.data(),5,start+0x6A40);if(!patch.address)return 0;patch.after[0]=0xE8;patches.push_back(patch);}\r\n'
         b' }\r\n if(!PreparePrivateMenuCopies(memory,start))return 0;')
    once(forge,
         b'||!debug_reward::Valid(lot)){',
         b'||!(debug_reward::Valid(lot)||IsAbyssRewardLot(lot))){')
    once(forge, b'void RegisterDebugRewardChain(UP root,U32 count) noexcept;',
         b'void RegisterDebugRewardChain(UP root,U32 count) noexcept;\r\nbool MarkDebugRewardVisual();')
    once(forge, b' if(complete)RegisterDebugRewardChain(privateGroup.root,created);',
         b' if(complete){RegisterDebugRewardChain(privateGroup.root,created);\r\n'
         b'  if(IsAbyssRewardLot(lot)){const bool visual=MarkDebugRewardVisual();\r\n'
         b'   Log("ABYSS_NATIVE_ORB|lot=%u|choices=%u|visual=%u|native_renderer=1|no_factory_replay",lot,created,unsigned(visual));}}')
    visual = target / 'DebugRewardVisual.h'
    once(visual, b' const UP root=reinterpret_cast<UP>(record);',
         b' const UP root=reinterpret_cast<UP>(record);\n'
         b' if(abyss_red_choice::IsMarkerIdentityRecord(root))return false;')
    once(forge, b'const bool complete=accepted&&created>0&&!privateInsert.rejected&&CompletePrivateRewardGroup(created);',
         b'const U32 abyssExpected=abyss_core_policy::ChoiceCount(lot);\r\n'
         b' const bool complete=accepted&&created>0&&(!abyssExpected||created==abyssExpected)&&!privateInsert.rejected&&CompletePrivateRewardGroup(abyssExpected?abyssExpected:created);')
    once(forge, b'DWORD WINAPI Install(void*) {',
         b'#include "AbyssCoreHealth.h"\r\nDWORD WINAPI Install(void*) {\r\n abyss_core_health::InstallScope abyssInstallHealth;')
    once(forge, b'#include "ThreadEnrollment.h"',
         b'#include "ThreadEnrollment.h"\r\n#include "AbyssCoreInstallTransaction.h"')
    data = forge.read_bytes()
    begin = b' std::vector<HANDLE> threads;threads.reserve(256);'
    end = b' Log(ok?"ACTIVE|LocalRewardForge-private-choice-menu-v5|'
    if data.count(begin)!=1 or data.count(end)!=1:
        raise ValueError('Unknown Core installation transaction scope')
    first, last = data.index(begin), data.index(end)
    transaction = data[first:last]
    if hashlib.sha256(transaction).hexdigest()!='6c062d7a4c46a76e0dc588e84c385747873b985f0efe0d7ecb1c8a1b32b2658a':
        raise ValueError('Core installation transaction changed; inspect its exact source before extending')
    once(forge, transaction, b'#include "AbyssCoreInstallLoop.inc"\r\n')
    once(forge, b'INSTALL_REJECT|concurrent_change_or_unsafe_instruction_pointer|no_partial_install',
         b'INSTALL_REJECT|prepared_transaction_not_usable|inspect_exact_failure_details|no_unsafe_retry')
    module = output / 'bundle/RewardModule.cpp'
    once(module, b'if(!installed.load(std::memory_order_acquire))return false;',
         b'if(!installed.load(std::memory_order_acquire)||faulted.load(std::memory_order_acquire))return false;')
    once(forge, b'void TickReward(UP data,UP player,U32 role) {',
         b'#include "abyss_golden_seed.h"\r\n#include "AbyssSeedQuantity.h"\r\n#include "AbyssTalismanQuantity.h"\r\n#include "AbyssTalismanReward.h"\r\n#include "AbyssRewardBridge.h"\r\nvoid TickReward(UP data,UP player,U32 role) {')
    once(forge, b'int main(){\r\n',
         b'int main(){\r\n if(abyss_core_health::Fixtures()!=0)return 200;\r\n if(abyss_talisman_reward::Fixtures()!=0)return 201;\r\n'
         b' auto abyssRequire=[](bool ok,const char* name){if(!ok){printf("ABYSS_RED_CHOICE_FIXTURE_FAIL|%s\\n",name);std::abort();}};\r\n'
         b' if(AbyssRedRewardChoiceFixtures(abyssRequire)<148)return 202;\r\n')
    once(forge, b'#include "DebugPanelBridge.h"\r\n',
         b'#include "DebugPanelBridge.h"\r\n#include "AbyssSeedScarab.h"\r\n')
    once(forge, b' TickReward(data,player,role);\r\n',
         b' TickReward(data,player,role);\r\n TickAbyssRewards(data,player,role);\r\n')
    once(forge, b'Code StoneGate(UP consume,UP skip,bool notify) {',
         b'#include "AbyssSeedGate.inc"\r\nCode StoneGate(UP consume,UP skip,bool notify) {')
    once(forge, b' c.bytes({0x40,0x38,0x71,0x48});auto no=c.jcc(0x8D);',
         b' if(notify)AppendAbyssSeedGate(c,skip);\r\n c.bytes({0x40,0x38,0x71,0x48});auto no=c.jcc(0x8D);')
    once(forge, b'const U32 ids[]={PackedStone,0x40002775',
         b'const U32 ids[]={0x40000000u|abyss::kGoldenSeedGoods,abyss::kGoldenSeedGoods,(0x40000000u|abyss::kGoldenSeedGoods)+1,(0x40000000u|abyss::kGoldenSeedGoods)-1,PackedStone,0x40002775')
    once(forge, b'auto counter=fixtureNotifications.load();if(original(data.data(),id,0)!=expected',
         b'auto counter=fixtureNotifications.load();auto seedCounter=fixtureSeedNotifications.load();if(original(data.data(),id,0)!=expected')
    once(forge, b'(id==PackedStone?0:expected)',
         b'((id==PackedStone||id==(0x40000000u|abyss::kGoldenSeedGoods))?0:expected)')
    once(forge, b'fixtureNotifications.load()!=counter+(id==PackedStone?1:0))',
         b'fixtureNotifications.load()!=counter+(id==PackedStone?1:0)||fixtureSeedNotifications.load()!=seedCounter+(id==(0x40000000u|abyss::kGoldenSeedGoods)?1:0))')
    # The old fixture equates production permission with fixed-three-choice service
    # lots. Abyss has variable native choices, so do NOT reclassify those lots at
    # runtime merely to satisfy that old assumption. Adapt only the fixture's
    # expected production-permission predicate; its original file stays byte exact.
    once(forge, b'#include "SixPlayerRewardFixtures.inc"',
         b'inline bool AbyssProductionPermissionForFixture(U32 lot) noexcept {return IsLocalRewardLot(lot)||IsAbyssRewardLot(lot);}\r\n'
         b'#define IsLocalRewardLot AbyssProductionPermissionForFixture\r\n'
         b'#include "SixPlayerRewardFixtures.inc"\r\n'
         b'#undef IsLocalRewardLot')
    # The same production gate is tested OFF, then explicitly attached for Abyss fixtures.
    once(forge, b'int main(){', b'int main(){\r\n'
         b' if(abyss_feature::Enabled())return 98;\r\n'
         b' abyss_feature::Attach();\r\n')
    changed = []
    unchanged = []
    for name, expected in verified.items():
        actual = digest(output / name)
        (unchanged if actual == expected else changed).append(name)
    permitted = {'source/LocalRewardKinds.h', 'source/PrivateRewardMenu.h', 'source/LocalRewardForge.cpp', 'source/PrivateRewardRuntime.h', 'source/PrivateRewardGrouping.h', 'bundle/RewardModule.cpp', 'source/DebugRewardVisual.h', 'source/RewardEligibility.h'}
    if {Path(n).as_posix() for n in changed} != permitted:
        raise ValueError('Unexpected source modifications: ' + repr(changed))
    added = sorted(p.relative_to(output).as_posix() for p in output.rglob('*') if p.is_file() and not (source / p.relative_to(output)).exists())
    result = {
        'status': 'SOURCE_EXTENSION_READY', 'inputCoreSha256': identity['nativeSha256'],
        'sourceDirectory': str(source), 'outputSourceDirectory': str(output / 'bundle'),
        'inputSourceFilesVerified': len(verified), 'unchangedSourceFiles': len(unchanged),
        'changedOriginalFiles': changed, 'addedFiles': added, 'addedAllowedLots': allowed,
        'productionExport': 'EldenNR_AbyssRewardV1(uint32_t lot, uint32_t reason)',
        'nativeRewardPath': 'NativeDebugReward on TickImpl update thread; same F6 insertion/grouping',
        'goldenSeedGoodsHeaderSha256': digest(target / 'abyss_golden_seed.h'),
        'goldenSeedUse': 'Second exact packed-Goods branch in existing StoneGate; accepted StoneCount unchanged; successful native creation-only quantity debit',
        'goldenSeedExport': 'EldenNR_AbyssSeedV1(action, runToken), lifecycle-only receipt adoption; native carry owns opening and cleanup; manual success debit on Core update thread',
        'openingTalismanExport': 'EldenNR_AbyssTalismanV1(action, runToken); adopts native opening accessory1040 constructor/equipment readback; no ground drop or positive quantity',
        'confirmedRunContextExport': 'EldenNR_AbyssRunContextV1(action, runToken, tier); stable N heartbeat resolves unavailable native map, expires after 5s',
        'compileFeatureFiaExclusiveBeastRewards': identity['fiaExclusiveBeastRewards'],
        'redRewardTests': red_reward_tests,
        'redMarkerGoods': lots.get('redMarkerGoods',0),
        'redPersonalChoiceLot': lots.get('redChoice',0),
        'redRewardRoute': 'shared serialized hidden Goods event; exact original enemy source + confirmed local run dedup; local three-choice queue; factory on update only',
        'originalFiles': {n: {'before': h, 'after': digest(output/n)} for n,h in verified.items()},
        'newFiles': {n: digest(output/n) for n in added},
        'networkUsed': False, 'gameLaunched': False,
    }
    report_file.parent.mkdir(parents=True, exist_ok=True)
    report_file.write_text(json.dumps(result, indent=2, ensure_ascii=False), encoding='utf-8')
    print(f'CORE_SOURCE_READY original={len(verified)} unchanged={len(unchanged)} changed={len(changed)} allowed={allowed}')

if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--identity', type=Path, required=True)
    parser.add_argument('--ids', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--report', type=Path, required=True)
    parser.add_argument('--enable-red-reward-tests', action='store_true')
    args = parser.parse_args()
    prepare(args.identity, args.ids, args.output, args.report, args.enable_red_reward_tests)
