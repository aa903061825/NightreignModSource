"""Build-time ownership gate for the ONE gameplay Core binary (stdlib only)."""
from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
try:
    import winreg
except ImportError:
    winreg = None

FORBIDDEN = (
    b'NightreignDebugPanel', b'NightreignDebugRuntime', b'EldenNR_Debug',
    b'NightreignJumpRewardTest', b'EldenNR_SelectJumpReward', b'DEBUG_PANEL_',
    b'DEBUG_ENEMY_', b'DEBUG_MARKER_', b'DEBUG_AFFIX_', b'DEBUG_TRAINING_',
    b'DEBUG_STORM_', b'DEBUG_RESCUE_', b'DEBUG_UNIT_', b'debug_reward::',
    b'debug_panel::', b'debug_abilities::', b'debug_affix_reward::',
)
REQUIRED = ('EldenNR_CoreServicesV1',)

def sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()

def discover_system_header_roots() -> list[Path]:
    """Locate installed Visual Studio / MSVC and Windows Kits roots (stdlib only)."""
    roots: list[Path] = []
    seen: set[str] = set()
    def add(raw: str | Path | None) -> None:
        if not raw:
            return
        try:
            p = Path(raw).resolve()
        except OSError:
            return
        if not p.is_dir():
            return
        key = p.as_posix().lower()
        if key not in seen:
            seen.add(key)
            roots.append(p)

    # 1. Visual Studio installations reported by vswhere (handles custom install drives/paths)
    for env_key in ('ProgramFiles(x86)', 'ProgramFiles'):
        base = os.environ.get(env_key)
        if not base:
            continue
        vsw = Path(base) / 'Microsoft Visual Studio' / 'Installer' / 'vswhere.exe'
        if not vsw.is_file():
            continue
        try:
            r = subprocess.run(
                [str(vsw), '-all', '-products', '*', '-property', 'installationPath'],
                capture_output=True, text=True, timeout=5, check=False,
            )
            if r.returncode == 0:
                for line in r.stdout.splitlines():
                    line = line.strip()
                    if line:
                        add(line)
        except (OSError, subprocess.SubprocessError):
            pass

    # 2. Windows Kits roots from Registry (handles custom SDK install paths)
    if winreg is not None:
        for sub in (
            r'SOFTWARE\Microsoft\Windows Kits\Installed Roots',
            r'SOFTWARE\WOW6432Node\Microsoft\Windows Kits\Installed Roots',
        ):
            try:
                with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, sub) as k:
                    for name in ('KitsRoot10', 'KitsRoot81'):
                        try:
                            val, _ = winreg.QueryValueEx(k, name)
                            add(val)
                        except OSError:
                            pass
            except OSError:
                pass

    # 3. Verified toolchain env vars (portable / custom-root builds without vswhere)
    for env_key in ('VSINSTALLDIR', 'VCINSTALLDIR', 'VCToolsInstallDir'):
        val = os.environ.get(env_key)
        if not val:
            continue
        p = Path(val)
        if (p / 'VC' / 'Tools' / 'MSVC').is_dir() or (p / 'Tools' / 'MSVC').is_dir() or (p / 'include' / 'vcruntime.h').is_file():
            add(p)
    for env_key in ('WindowsSdkDir', 'UniversalCRTSdkDir'):
        val = os.environ.get(env_key)
        if not val:
            continue
        p = Path(val)
        if (p / 'Include').is_dir() and any((p / 'Include' / child / 'ucrt').is_dir() or (p / 'Include' / child / 'um').is_dir() for child in os.listdir(p / 'Include') if (p / 'Include' / child).is_dir()):
            add(p)
    return roots

def is_system_header(path: Path, system_roots: list[Path]) -> bool:
    if any(path.is_relative_to(root) for root in system_roots):
        return True
    normalized = path.as_posix().lower()
    return '/microsoft visual studio/' in normalized or '/windows kits/' in normalized

def exports(path: Path) -> list[str]:
    data = path.read_bytes()
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    if data[:2] != b'MZ' or data[pe:pe+4] != b'PE\0\0':
        raise ValueError(f'Not PE: {path}')
    if struct.unpack_from('<H', data, pe+4)[0] != 0x8664:
        raise ValueError('Only x64 PE accepted')
    count = struct.unpack_from('<H', data, pe+6)[0]
    size_opt = struct.unpack_from('<H', data, pe+20)[0]
    opt = pe+24
    if struct.unpack_from('<H', data, opt)[0] != 0x20b:
        raise ValueError('Expected PE32+')
    sections = opt+size_opt
    def offset(rva: int) -> int:
        for n in range(count):
            row = sections+n*40
            size, va, rawsize, raw = struct.unpack_from('<IIII', data, row+8)
            if va <= rva < va+max(size,rawsize):
                return raw+rva-va
        if rva < sections:
            return rva
        raise ValueError(f'RVA outside image: {rva:x}')
    er = struct.unpack_from('<I', data, opt+112)[0]
    if not er:
        return []
    eo=offset(er)
    names_count = struct.unpack_from('<I', data, eo+24)[0]
    names = offset(struct.unpack_from('<I', data, eo+32)[0])
    result=[]
    for n in range(names_count):
        at=offset(struct.unpack_from('<I', data, names+n*4)[0])
        result.append(data[at:data.index(b'\0',at)].decode('ascii'))
    return sorted(result)

def inspect(core: Path, source_root: Path, dependency_files: list[Path], previous: Path | None = None, system_roots: list[Path] | None = None) -> dict:
    failures=[]
    raw=core.read_bytes()
    symbols=exports(core)
    for marker in FORBIDDEN:
        if marker in raw or marker.decode().encode('utf-16-le') in raw:
            failures.append('F6 marker in runtime PE: '+marker.decode())
    for name in REQUIRED:
        if name not in symbols:
            failures.append('Missing Core gameplay-service export: '+name)
    if not dependency_files:
        failures.append('No actual compiler source-dependency reports')
    dependencies=set()
    project=source_root.resolve()
    resolved_system_roots=[Path(r).resolve() for r in (discover_system_header_roots() if system_roots is None else system_roots)]
    for path in dependency_files:
        value=json.loads(path.read_text(encoding='utf-8-sig'))['Data']
        dependencies.update([value['Source'], *value['Includes']])
    owned=[]
    for dependency in sorted(dependencies):
        p=Path(dependency).resolve()
        if any(part.lower() in ('debug-runtime','test-only') for part in p.parts) or p.name.startswith('Debug'):
            failures.append('F6 file in actual compiler dependency: '+str(p))
        if not p.is_relative_to(project):
            if not is_system_header(p, resolved_system_roots):
                failures.append('Untracked non-system compiler input outside source root: '+str(p))
            continue
        relative=p.relative_to(project).as_posix()
        owned.append(relative)
        if any(part.lower() in ('debug-runtime','test-only') for part in p.parts) or p.name.startswith('Debug'):
            failures.append('F6 file in actual Core dependency closure: '+relative)
        text=p.read_bytes()
        for marker in FORBIDDEN:
            if marker in text:
                failures.append('F6 dependency in compiled Core source: '+relative+':'+marker.decode())
    if 'source/LocalRewardForge.cpp' not in owned or 'api/CoreServicesV1.h' not in owned:
        failures.append('Actual compiler closure is missing the owned Core implementation or service boundary')
    contract_path=Path(__file__).with_name('GameplayExports.json')
    retained=json.loads(contract_path.read_text(encoding='utf-8'))['requiredGameplayExports']
    for name in retained:
        if name not in symbols:
            failures.append('Required gameplay export lost: '+name)
    if previous is not None:
        retained=[s for s in exports(previous) if not s.startswith('EldenNR_Debug')]
        for name in retained:
            if name not in symbols:
                failures.append('Previous gameplay/interop export lost: '+name)
    return {'status':'PASS' if not failures else 'FAIL','scope':'ACTUAL_RUNTIME_PE_AND_COMPILER_DEPENDENCIES_NOT_GAMEPLAY',
            'corePath':str(core),'coreSha256':sha(core),'coreLength':len(raw),'exports':symbols,
            'previousGameplayExportsPreserved':retained,'ownedCompilerInputs':owned,
            'forbiddenMarkerCount':len(FORBIDDEN),'failures':failures}

def public_layout_failures(root: Path) -> list[str]:
    """Validate a public/friend/plain runtime staging folder, not test packages."""
    failures=[]
    for p in root.rglob('*'):
        if not p.is_file():
            continue
        name=p.name.lower()
        if name in ('nightreigndebugruntime.dll','nightreigndebugpanel.dll','nightreignjumprewardtest.dll'):
            failures.append('Test DLL in distribution: '+str(p.relative_to(root)))
        if name.endswith('.dll'):
            raw=p.read_bytes()
            if b'EldenNR_DebugRuntimeStatusV1' in raw or b'NightreignDebugPanel' in raw or b'NightreignDebugPanel'.decode().encode('utf-16-le') in raw:
                failures.append('Renamed or embedded debug DLL in distribution: '+str(p.relative_to(root)))
        if name=='nighter.json':
            try:
                data=json.loads(p.read_text(encoding='utf-8-sig'))
            except (UnicodeError,json.JSONDecodeError):
                failures.append('Unreadable nighter configuration: '+str(p));continue
            def test_online_bypass(value):
                if isinstance(value,dict):
                    return any((str(k).lower()=='bypassonlinecheck' and v is not False and v is not None) or test_online_bypass(v) for k,v in value.items())
                return isinstance(value,list) and any(test_online_bypass(v) for v in value)
            if test_online_bypass(data):
                failures.append('Test-only online bypass setting in distribution: '+str(p.relative_to(root)))
            encoded=json.dumps(data,ensure_ascii=True).lower()
            if ('testing/' in encoded.replace(chr(92), '/') or
                any(token in encoded for token in ('nightreigndebug','splitdebugcandidate','debug-panel','test-only'))):
                failures.append('Test nighter configuration in distribution: '+str(p.relative_to(root)))
        if name.endswith(('.me3','.toml','.json')):
            raw=p.read_bytes().lower()
            if b'nightreigndebugruntime.dll' in raw or b'nightreigndebugpanel.dll' in raw or b'splitdebugcandidate' in raw:
                failures.append('Test DLL referenced by distribution configuration: '+str(p.relative_to(root)))
    return failures

def main() -> None:
    parser=argparse.ArgumentParser()
    parser.add_argument('--core',type=Path,required=True)
    parser.add_argument('--source-root',type=Path,required=True)
    parser.add_argument('--dependencies',type=Path,nargs='+',required=True)
    parser.add_argument('--previous-core',type=Path)
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--distribution-root',type=Path)
    args=parser.parse_args()
    result=inspect(args.core,args.source_root,args.dependencies,args.previous_core)
    if args.distribution_root is not None:
        result['distributionRoot']=str(args.distribution_root)
        result['failures'].extend(public_layout_failures(args.distribution_root))
        result['status']='FAIL' if result['failures'] else 'PASS'
    args.output.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')
    print('CORE_ISOLATION_'+result['status']+'|inputs='+str(len(result['ownedCompilerInputs']))+'|sha256='+result['coreSha256'])
    if result['failures']:
        raise SystemExit('\n'.join(result['failures']))

if __name__=='__main__':
    main()
