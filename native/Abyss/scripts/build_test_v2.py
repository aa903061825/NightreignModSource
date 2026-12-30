"""Build the DLL, preview and offline fixtures. Run each case in a fresh local directory."""
from pathlib import Path
import argparse, hashlib, json, os, subprocess, sys, tempfile

root = Path(__file__).absolute().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--work', type=Path, default=root / 'build')
parser.add_argument('--raw', type=Path, help='Parent of v300 and v303 PARAM exports')
parser.add_argument('--reference', type=Path, help='Earlier PARAM export for the two-version comparison')
parser.add_argument('--current', type=Path, help='Directory of current PARAM exports, including shop and world generation')
parser.add_argument('--curse', type=Path, help='Curse PARAM export directory')
parser.add_argument('--game', type=Path, help='Path to nightreign.exe (read as data)')
parser.add_argument('--steam', type=Path, help='Path to steam_api64.dll (mapped as data)')
parser.add_argument('--tests-only', action='store_true')
args = parser.parse_args()
work = args.work.absolute()
B = work / 'native-build/bin'
work.mkdir(parents=True, exist_ok=True)
L = Path(tempfile.mkdtemp(prefix='offline-', dir=work))
print('Logs:', L, flush=True)
raw = args.raw.resolve() if args.raw else None
v300, v303 = (raw / 'v300', raw / 'v303') if raw else (None, None)
current = args.current.resolve() if args.current else None
if args.reference:
    if raw or current is None:
        parser.error('--reference requires --current and replaces --raw')
    v300, v303 = args.reference.resolve(), current
curse = args.curse.resolve() if args.curse else None
game = args.game.resolve() if args.game else None
steam = args.steam.resolve() if args.steam else None
state = L / 'sessions'
state.mkdir()
TG = ('EldenNRAbyss,AbyssPreview,AbyssCurseParamTests,AbyssPartyRoomTests,AbyssCoopTests,AbyssLanTests,AbyssCoopBoundaryTests,AbyssCoopBridgeTests,'
      'AbyssHookChainTests,AbyssUiTests,AbyssFlagTests,AbyssCoreTests,AbyssEntryTests,AbyssSteamInputTests,AbyssBeluratTests,AbyssPhase2ParamTests,'
      'AbyssPartyUploadTests,AbyssCoopResumeTests,AbyssPowerRecordTests,AbyssNativeTableTests,AbyssPlanPointsTests,AbyssTreeTests,AbyssSoloMatchingTests,AbyssPackTests,AbyssWorldGenerationTests,AbyssLocateLockTests,AbyssCarryGreaseTests')
if not args.tests_only:
    cmd = "& ./Build-Abyss.ps1 -WorkRoot $env:ABYSS_TEST_ROOT -Targets " + TG
    subprocess.run(['pwsh', '-NoProfile', '-Command', cmd], cwd=root,
                   env=dict(os.environ, ABYSS_TEST_ROOT=str(work)), check=True)
build = json.loads((B.parent / 'build-provenance.json').read_text(encoding='utf-8-sig'))
if build['status'] != 'PASS' or build['targets'] != TG.split(','):
    raise SystemExit('Missing or incomplete build. Run again without --tests-only.')
for entry in build['outputs']:
    output = B / Path(entry['path']).name
    if hashlib.sha256(output.read_bytes()).hexdigest() != entry['sha256'].lower():
        raise SystemExit(f'Build output changed: {output}')
runs = {'native-table': ('NativeTable', current), 'worldgen': ('WorldGeneration', current),
        'locate-lock': ('LocateLock', current), 'core': ('Core', current), 'carry': ('CarryGrease',),
        'wronglord': ('CoopResume','wronglord'), 'matrix': ('CoopResume',state), 'odds': ('Entry','--odds-departure'),
        'failed-departure': ('Entry','--failed-departure'), 'plan-points': ('PlanPoints', L), 'tree': ('Tree',), 'solo-matching': ('SoloMatching', game), 'power-record': ('PowerRecord',), 'phase2-v300': ('Phase2Param', v300), 'phase2-v303': ('Phase2Param', v303), 'curse': ('CurseParam', curse),
        'party': ('PartyRoom',), 'coop': ('Coop',), 'lan': ('Lan',), 'boundary': ('CoopBoundary',), 'bridge': ('CoopBridge',),
        'hook-legacy': ('HookChain', 'legacy-first'), 'hook-abyss': ('HookChain', 'abyss-first'), 'ui': ('Ui',), 'flag': ('Flag',),
        'belurat': ('Belurat',), 'window': ('Entry', '--window-input'), 'owner-load': ('Entry', '--owner-load'),
        'lord-repeat': ('Entry', '--lord-repeat'), 'steam-input': ('SteamInput', steam), 'member-ready': ('Entry', '--member-ready', v303),
        'entry-full': ('Entry', v303), 'upload': ('PartyUpload',), 'resume-lord': ('CoopResume', 'lord'), 'resume-world': ('CoopResume', 'world'),
        'rejoin-gap': ('Entry', '--rejoin-gap', v303), 'rejoin-quit': ('Entry', '--rejoin-quit', v303), 'rejoin': ('CoopResume', 'rejoin'),
        'owner-rejoin': ('CoopResume', 'owner_rejoin', state), 'party46': ('CoopResume', 'party46'),
        'guest-suspend': ('Entry', '--guest-suspend', v303)}
if args.reference:
    runs['phase2-reference'] = runs.pop('phase2-v300')
    runs['phase2-current'] = runs.pop('phase2-v303')
results = {}
for name, (exe, *params) in runs.items():
    case = L / name
    case.mkdir()
    log = case / 'test.log'
    missing = [str(x) for x in params if x is None or (isinstance(x, Path) and x != state and not x.exists())]
    if missing:
        results[name] = 'BLOCKED'
        print(name, 'BLOCKED (missing input)', ', '.join(missing))
        continue
    env = dict(os.environ, APPDATA=str(case), LOCALAPPDATA=str(case))
    try:
        with log.open('wb') as output:
            rc = subprocess.run([B / f'Abyss{exe}Tests.exe', *params], cwd=case, env=env,
                                stdout=output, stderr=subprocess.STDOUT, timeout=300).returncode
        results[name] = 'PASS' if rc == 0 else f'FAIL ({rc})'
    except (OSError, subprocess.TimeoutExpired) as error:
        results[name] = f'FAIL ({error})'
    print(name, results[name], flush=True)
    if results[name] != 'PASS' and log.exists():
        print(log.read_text('utf-8', errors='replace')[-500:])
(L / 'results.json').write_text(json.dumps(results, indent=2), encoding='utf-8')
passed = list(results.values()).count('PASS')
blocked = list(results.values()).count('BLOCKED')
print(f'{passed}/{len(results)} PASS, {blocked} BLOCKED, {len(results)-passed-blocked} FAIL')
sys.exit(1 if passed+blocked < len(results) else 2 if blocked else 0)
