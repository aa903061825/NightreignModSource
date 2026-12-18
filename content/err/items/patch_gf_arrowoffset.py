"""Add the GF module `arrowoffset` (b3, id 11) to a GameplayFixes source tree and its Build.ps1.

Usage: py -3.11 patch_gf_arrowoffset.py <gf source dir> [<Build.ps1>]
Idempotent: a tree that already has the module is left as it is. Every edit must match exactly once, else it stops.
The module source is native/GameplayFixes/modules/arrowoffset/ArrowBehaviorOffset.cpp."""
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
MODULE = HERE.parents[1] / 'native/GameplayFixes/modules/arrowoffset/ArrowBehaviorOffset.cpp'

SOURCE_EDITS = {
    'source/HookOwnership.h': [
        ('Parry=10, ModuleCount=11 };', 'Parry=10, ArrowOffset=11, ModuleCount=12 };'),
    ],
    'source/ModuleHost.cpp': [
        ('"behavior","parry"};', '"behavior","parry","arrowoffset"};'),
    ],
    'source/GameplayFixes.cpp': [
        ('BOOL WINAPI FixEntry_parry(HINSTANCE,DWORD,LPVOID);\n',
         'BOOL WINAPI FixEntry_parry(HINSTANCE,DWORD,LPVOID);\nBOOL WINAPI FixEntry_arrowoffset(HINSTANCE,DWORD,LPVOID);\n'),
        ('    {gameplay_hooks::Parry,L"parry",FixEntry_parry}\n',
         '    {gameplay_hooks::Parry,L"parry",FixEntry_parry},\n    {gameplay_hooks::ArrowOffset,L"arrowoffset",FixEntry_arrowoffset}\n'),
        ('ATTACH_PINNED|module_count=11|', 'ATTACH_PINNED|module_count=12|'),
        ('ATTACH_COMPLETE|module_count=11"', 'ATTACH_COMPLETE|module_count=12"'),
    ],
}
BUILD_EDITS = [
    ("        @{name='parry';id=10;source='ParrySignal.cpp';flags=($common+@('/WX'))}\n",
     "        @{name='parry';id=10;source='ParrySignal.cpp';flags=($common+@('/WX'))},\n"
     "        @{name='arrowoffset';id=11;source='ArrowBehaviorOffset.cpp';flags=($common+@('/WX'))}\n"),
    ("'EffectsTests' ($common+@('/DEFFECTS_SELF_TEST'));Exe 'EffectsTests' @($obj);Run-Test 'EffectsTests'\n",
     "'EffectsTests' ($common+@('/DEFFECTS_SELF_TEST'));Exe 'EffectsTests' @($obj);Run-Test 'EffectsTests'\n"
     "    $obj=Compile-Cpp \"$g\\modules\\arrowoffset\\ArrowBehaviorOffset.cpp\" 'ArrowOffsetTests' ($common+@('/WX','/DARROWOFFSET_SELF_TEST'));Exe 'ArrowOffsetTests' @($obj);Run-Test 'ArrowOffsetTests'\n"),
    ("'charactericons','behavior','parry')){", "'charactericons','behavior','parry','arrowoffset')){"),
    ("        @{path=\"$out\\NightreignGameplayFixes.log\";text='module=parry|UNSUPPORTED_OR_OCCUPIED_ABI'},\n",
     "        @{path=\"$out\\NightreignGameplayFixes.log\";text='module=parry|UNSUPPORTED_OR_OCCUPIED_ABI'},\n"
     "        @{path=\"$out\\NightreignGameplayFixes.log\";text='module=arrowoffset|UNSUPPORTED_OR_OCCUPIED_ABI'},\n"),
]


def edit(path: Path, pairs, done_marker: str) -> None:
    raw = path.read_bytes()
    crlf = b'\r\n' in raw
    text = raw.decode('utf-8-sig' if raw.startswith(b'\xef\xbb\xbf') else 'utf-8').replace('\r\n', '\n')
    if done_marker in text:
        print('ALREADY', path)
        return
    for old, new in pairs:
        n = text.count(old)
        if n != 1:
            sys.exit(f'STOP {path}: {n} matches for {old!r}')
        text = text.replace(old, new)
    out = text.replace('\n', '\r\n') if crlf else text
    bom = b'\xef\xbb\xbf' if raw.startswith(b'\xef\xbb\xbf') else b''
    path.write_bytes(bom + out.encode('utf-8'))
    print('PATCHED', path)


def main() -> None:
    src = Path(sys.argv[1]).resolve()
    dst = src / 'modules/arrowoffset/ArrowBehaviorOffset.cpp'
    dst.parent.mkdir(exist_ok=True)
    if not dst.exists():
        shutil.copyfile(MODULE, dst)
        print('COPIED', dst)
    elif dst.read_bytes() != MODULE.read_bytes():
        sys.exit(f'STOP {dst} differs from {MODULE}')
    for rel, pairs in SOURCE_EDITS.items():
        edit(src / rel, pairs, 'arrowoffset' if rel != 'source/HookOwnership.h' else 'ArrowOffset=11')
    if len(sys.argv) > 2:
        edit(Path(sys.argv[2]).resolve(), BUILD_EDITS, "name='arrowoffset'")


if __name__ == '__main__':
    main()
