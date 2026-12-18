"""Pin the supported real image and emit the narrow native ABI used by this module."""
import argparse,hashlib,json
from pathlib import Path
import pefile

SHA='9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'
PINS=[('PhysicsFeed',0x468b80,32),('Position',0x3d0e60,27),('HookGoal',0x4470a0,32),
      ('HookHit',0x447060,32),('PhysicsCall',0x39d891,5),('VelocitySubmit',0xd977f0,19),
      ('DecodeTarget',0xaec6d0,32),('ClassifyTarget',0x448400,32)]
PINS += [('HookScan',0x4456f0,32),('OriginalRay',0xdaece0,32),('ResolveBody',0xdb1590,32),
         ('HavokIntegrate',0x1a36690,32),('GroundAdhesion',0x471360,32),('PhysicsOutput',0x469b20,32),
         ('EnvBackend',0x408030,16)]
PINS += [('TeamInfo',0x3d1b30,32),('EnemyRelation',0x52ce00,32),('FriendlyScanCall',0x445442,5),
         ('WireAttach',0x4474b0,32),('HookNetworkApply',0x448000,32),('ResolveActor',0x518f30,32),
         ('SessionPeer',0xdf0630,20),('ActorPlayerData',0x66c6f6,7)]
PINS += [('TeamScanCall',0x445428,8),('ActorAuthority',0x3d3fe0,32)]
PINS += [('RewardMap',0x1fe1d0,19)]
PINS += [('NpcIdentityFields',0x3c61c2,19)]
PINS += [('CharacterAimPoint',0x3d0e80,32),('GrappleAimHelper',0x4452e0,32),('WorldPlayerLookup',0x5197e0,0x56)]
PINS += [('ActorEncodingCall',0x4462d8,8),('EncodeTarget',0xaec590,32)]
PINS += [('UnprojectedVelocityRead',0x46d893,16),('UnprojectedVelocityStore',0x46fe08,11)]
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--game',type=Path,required=True);p.add_argument('--header',type=Path,required=True)
    p.add_argument('--report',type=Path,required=True)
    a=p.parse_args();data=a.game.read_bytes();sha=hashlib.sha256(data).hexdigest()
    if sha!=SHA:raise ValueError('Unsupported executable; no guessed offsets')
    pe=pefile.PE(data=data,fast_load=True)
    pins=[];lines=['#pragma once','#include <cstddef>','#include <cstdint>','namespace GrappleGame {',
        f'inline constexpr char Sha256[]="{SHA}";',
        f'inline constexpr std::uint32_t Timestamp=0x{pe.FILE_HEADER.TimeDateStamp:x};',
        f'inline constexpr std::size_t ImageSize={pe.OPTIONAL_HEADER.SizeOfImage};']
    for name,rva,n in PINS:
        raw=data[pe.get_offset_from_rva(rva):pe.get_offset_from_rva(rva)+n]
        lines.append(f'inline constexpr unsigned char {name}Bytes[]={{'+','.join(f'0x{x:02x}' for x in raw)+'};')
        pins.append(dict(name=name,rva=rva,bytes=raw.hex(),length=n))
    lines.append('struct Pin { std::size_t rva;const unsigned char* bytes;std::size_t length; };')
    lines.append('inline constexpr Pin Pins[]={'+','.join('{'+f'0x{x[1]:x},{x[0]}Bytes,sizeof({x[0]}Bytes)'+'}' for x in PINS)+'};')
    lines.append('}')
    a.header.parent.mkdir(parents=True,exist_ok=True)
    a.header.write_text('\n'.join(lines)+'\n',encoding='utf-8')
    assert a.header.read_text(encoding='utf-8')=='\n'.join(lines)+'\n'
    result = dict(status="SUPPORTED_NATIVE_ABI_PINNED", sha256=sha,
                  imageSize=pe.OPTIONAL_HEADER.SizeOfImage, pins=pins,
                  headerSha256=hashlib.sha256(a.header.read_bytes()).hexdigest())
    a.report.write_text(json.dumps(result, indent=2)+"\n", encoding="utf-8")
    print("SUPPORTED_NATIVE_ABI_PINNED", sha)


if __name__ == "__main__":
    main()
