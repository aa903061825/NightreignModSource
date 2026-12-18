"""Build the event input contract and independently execute the emitted event conditions offline."""
from __future__ import annotations
import argparse
import itertools
import struct
from pathlib import Path
from phase2_common import read_json, save_json, sha256

FORMAT={0:'B',1:'H',2:'I',3:'b',4:'h',5:'i',6:'f'}


def generate(w: Path) -> None:
    ids=read_json(w/'phase2a-ids.json')
    model=read_json(w/'run-model.json')
    allocation=read_json(w.parent/'phase1/flag-allocation.json')
    from local_inputs import EMEDF as nr
    # Resolve from the explicit task workspace, not an installation search or network lookup.
    assert nr.is_file(),str(nr)
    common=w.parent/'phase1/delta/event/common.emevd.dcx'
    previous=read_json(w.parent/'phase1/event-merge.json')
    assert sha256(common).lower()==previous['outputSha256'].lower(),'Phase1 common has drifted'
    flags=[n for lo,hi in allocation['network'] for n in range(lo,hi+1)]
    assert len(flags)==model['reservedBits']==157 and flags[0]==model['modeFlag']
    assert allocation['version']==model['versionFlag']
    for row in ids['effects']:
        if row['optionIndex']>=0:
            assert flags[1+row['optionIndex']*6]==row['firstNetworkFlag']
    result={'schemaVersion':1,'commonPath':str(common),'commonSha256':sha256(common),
       'emedfPath':str(nr),'emedfSha256':sha256(nr),'networkFlags':flags,
       'versionFlag':model['versionFlag'],'hubFlag':model['hubFlag'],
       'combatMarker':ids['combatMarker'],'sharedCombatEvent':12539000,
       'effects':ids['effects'],'blocked':ids['blocked'],
       'inputModelSha256':sha256(w/'run-model.json'),'sourceAllocationSha256':sha256(w.parent/'phase1/flag-allocation.json'),
       'gameLaunched':False,'networkUsed':False}
    save_json(w/'event-config.json',result)
    print('EVENT_CONFIG_READY events='+str(len(result['effects'])))


def verify(w: Path) -> None:
    config=read_json(w/'event-config.json'); report=read_json(w/'event-merge.json')
    assert report['status']=='PASS' and report['phase'] in ('abyss-phase2','abyss-phase2-successor')
    assert report['sourceSha256']==config['commonSha256']
    assert report['outputSha256']==sha256(w/'delta/event/common.emevd.dcx')
    for key in ('originalInstructionsPreserved','originalEventParametersPreserved','originalOrderPreserved','stringsAndLinkedFilesPreserved'):
        assert report[key],key
    schema=read_json(Path(config['emedfPath']))
    assert sha256(Path(config['emedfPath']))==config['emedfSha256']
    definitions={(b['index'],i['index']):i for b in schema['main_classes'] for i in b['instrs']}
    def decode(i):
        data=bytes.fromhex(i['args']); definition=definitions[i['bank'],i['id']]
        values=[]; pos=0
        for a in definition['args']:
            fmt='<'+FORMAT[a['type']]; width=struct.calcsize(fmt); aligned=(pos+width-1)//width*width
            assert not any(data[pos:aligned]),'nonzero argument padding'
            values.append(struct.unpack_from(fmt,data,aligned)[0]);pos=aligned+width
        assert len(data)==(pos+3)//4*4 and not any(data[pos:]),'wrong payload width'
        return (i['bank'],i['id'],values)
    decoded={e['id']:[decode(i) for i in e['instructions']] for e in report['addedEvents']}
    assert len(decoded)==len(config['effects'])
    allowed={(2000,2),(3,0),(3,8),(4,5),(4,2),(0,0),(1000,1),(2004,8),(2004,21),(1001,0),(1000,4)}
    cases=0; instructions=0;flag_reads=set()
    for effect in config['effects']:
        event=decoded[effect['eventId']]; option=effect['optionIndex']; own=effect['id']; erosion=effect['kind']=='erosion'
        assert event[0]==(2000,2,[0])
        assert event[-1]==(1000,4,[1])
        assert event[-2]==(1001,0,[1.0 if erosion else 0.25])
        permitted_flags={config['networkFlags'][0],config['versionFlag']}
        if option>=0: permitted_flags.update(config['networkFlags'][1+option*6:1+(option+1)*6])
        else: permitted_flags.add(effect['localGateFlag'])
        for bank,op,args in event:
            assert (bank,op) in allowed,(bank,op)
            if (bank,op)==(3,0):
                assert args[2]==0 and args[3] in permitted_flags
                flag_reads.add(args[3])
            if bank==2004:
                assert args==[10000,own],'foreign target/effect mutation'
            if bank==4:
                assert args[1]==10000,'remote/NPC effect consumer'
                if op==5:assert args[2] in {own,config['combatMarker']}
            instructions+=1
        def execute(flags: dict[int,bool],hub: bool,present: bool,combat: bool,hp: float):
            groups={}; output=[]; pc=0
            def condition(g,value):
                assert g!=0,'unexpected blocking MAIN in polling consumer'
                groups[g]=(groups.get(g,g>0) and value) if g>0 else (groups.get(g,False) or value)
            while pc<len(event):
                bank,op,a=event[pc]
                if (bank,op)==(3,0):condition(a[0],flags.get(a[3],False)==bool(a[1]))
                elif (bank,op)==(3,8):condition(a[0],hub==bool(a[1]));assert a[2:]==[10,0,0,0]
                elif (bank,op)==(4,5):
                    has=present if a[2]==own else combat
                    assert a[4:]==[4,1.0];condition(a[0],has==bool(a[3]))
                elif (bank,op)==(4,2):assert a[2]==2 and a[4:]==[4,1.0];condition(a[0],hp>a[3])
                elif (bank,op)==(0,0):condition(a[0],groups[a[2]]==bool(a[1]))
                elif (bank,op)==(1000,1):
                    if groups[a[2]]==bool(a[1]):pc+=a[0]
                elif (bank,op)==(2004,8):output.append('add')
                elif (bank,op)==(2004,21):output.append('clear')
                pc+=1
            return output
        for level,mode,hub,version,present,combat,hp in itertools.product(
                range(64) if option>=0 else range(2),[False,True],[False,True],[False,True],[False,True],
                [False,True] if erosion else [False],[1.0,0.05,0.049] if erosion else [1.0]):
            flags={config['networkFlags'][0]:mode,config['versionFlag']:version}
            if option>=0:
                for bit in range(6):flags[config['networkFlags'][1+option*6+bit]]=bool((level>>bit)&1)
                selected=level==effect['layer']
            else:flags[effect['localGateFlag']]=bool(level);selected=bool(level)
            active=mode and version and not hub and selected
            if erosion:active=active and not combat and hp>0.05
            expected=(['add'] if active else ['clear']) if erosion else (['add'] if active and not present else ['clear'] if not active and present else [])
            actual=execute(flags,hub,present,combat,hp)
            assert actual==expected,(effect['eventId'],level,mode,hub,version,present,combat,hp,expected,actual)
            cases+=1
    save_json(w/'event-consumer-tests.json',{'status':'PASS','events':len(decoded),'decodedInstructions':instructions,'truthTableCases':cases,
       'targetEntity':10000,'flagReads':sorted(flag_reads),'sharedCombatMarker':config['combatMarker'],
       'allOriginalEventsAndInitializerPrefixUnchanged':True,'sameOptionExactSixBitSelection':True,
       'hostAndClientsReadOnlyNBank':True,'continuousBuffsNotRepeatedlyRemoved':True,
       'combatAndFivePercentErosionGuards':True,'reportSha256':sha256(w/'event-merge.json'),
       'gameLaunched':False,'networkUsed':False,'coopTested':False})
    print(f'EVENT_CONSUMERS_PASS events={len(decoded)} cases={cases} native_emedf_decode=true')

if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('--work',required=True,type=Path);ap.add_argument('--verify',action='store_true');a=ap.parse_args()
    (verify if a.verify else generate)(a.work.resolve())
