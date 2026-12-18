# 遗物仪式 opens our page .
# The round table's relic table script t604001000 (m10 talk binder member 70) reaches its menu two ways: the table's
# action button (ActionButtonParam 6902) and the round table map's 遗物仪式 entry (LobbyMenuParam 1030 warps there and
# raises 10002703). Both run state group 2147483644, whose state 1 is the only c1_154() (opens menu 37, the native
# relic rites) and waits for that menu to close. Here state 1 raises 7434 instead and waits until Abyss takes it
# (Abyss opens the relic page and clears 7434); the rest of the script (talk cleanup, 10002703 reset) is unchanged.
# usage: py gen/build_esd.py OUT_DIR   (writes OUT_DIR/m10_00_00_00.talkesdbnd.dcx + esd-report.json)
import json, subprocess, sys
from pathlib import Path
CLI = Path(__file__).resolve().parents[3] / "tools/ESDLang/LocalCli/bin/Release/net8.0/EldenNR.EsdCli.exe"
BASE = Path(__file__).resolve().parents[1] / 'base/script/talk/m10_00_00_00.talkesdbnd.dcx'
BASE_SHA = 'df2e40bc887bfe21fc49bd2ed87c79843289e1709de72365bf4a5a7bb915b44f'
FLAG = 7434   # Abyss talk bank 7400..7449 (abyss_npc_talk.h kFlagRelicRite)
out = Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
spec = {
    'Input': str(BASE), 'ExpectedInputSha256': BASE_SHA, 'MemberId': 70,
    'MemberName': r'W:\CL\data\Target\INTERROOT_win64\script\talk\m10_00_00_00\t604001000.esd',
    'GroupId': 2147483644,
    'States': [{
        'Id': 1, 'ExpectedSha256': 'b5637a82b680a818b3b7813601292cf6cb7d262d822fd3ce960a1d90dc359710',
        'Entry': [{'Bank': 1, 'Id': 11, 'Args': [str(FLAG), '1']}],
        'Conditions': [{'Target': 2, 'Eval': f'f15({FLAG}) == 0'}],
    }],
}
req = out / 'esd-request.json'; req.write_text(json.dumps(spec, ensure_ascii=False, indent=1), encoding='utf-8')
dst = out / 'm10_00_00_00.talkesdbnd.dcx'
r = subprocess.run([str(CLI), 'patch', str(req), str(dst), str(out / 'esd-report.json')], capture_output=True, text=True, stdin=subprocess.DEVNULL)
print(r.returncode, r.stdout[-800:], r.stderr[-800:])
assert r.returncode == 0 and dst.is_file()
# readback: the patched state and nothing else in the member
d = json.loads(subprocess.run([str(CLI), 'inspect', str(dst), '70', '-'], capture_output=True, encoding='utf-8', stdin=subprocess.DEVNULL).stdout)
g = next(g for g in d['groups'] if g['id'] == 2147483644)
s = next(s for s in g['states'] if s['id'] == 1)
got = ([(c['bank'], c['id'], c['args']) for c in s['entry']], [(c['target'], c['eval']) for c in s['conditions']])
print('state 1:', got)
assert got == ([(1, 11, [str(FLAG), '1'])], [(2, f'f15({FLAG}) == 0')]), got
print('ok', d['inputSha256'][:8])
