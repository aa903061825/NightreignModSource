"""Read a pinned one-shot TAE producer; no PARAM or animation modification."""
import json,hashlib,struct,subprocess,tempfile
from pathlib import Path

FIELDS={'kind','taePath','sha256','animationId','eventIndex','fxrId','audioEventIndex','soundId'}

def validate_profile(source):
    if set(source)!=FIELDS or source['kind']!='TAE':
        raise ValueError('Invalid TAE visual source fields')
    if not isinstance(source['taePath'],str) or not isinstance(source['sha256'],str) or len(source['sha256'])!=64:
        raise ValueError('TAE path and SHA256 required')
    for k in ('animationId','fxrId','soundId'):
        if type(source[k]) is not int or source[k]<=0: raise ValueError('Positive TAE selector required: '+k)
    for k in ('eventIndex','audioEventIndex'):
        if type(source[k]) is not int or source[k]<0: raise ValueError('Nonnegative event selector required: '+k)

def validate_events(source,document):
    if document['Input']['Sha256'].lower()!=source['sha256'].lower():
        raise ValueError('TAE typed readback source hash differs')
    animations=[a for a in document['Tae']['Animations'] if a['ID']==source['animationId']]
    if len(animations)!=1: raise ValueError('Exact TAE animation missing')
    events={e['Index']:e for e in animations[0]['Events']}
    effect=events.get(source['eventIndex']);audio=events.get(source['audioEventIndex'])
    if effect is None or effect['Type']!=96 or struct.unpack_from('<i',bytes.fromhex(effect['RawParameterHex']))[0]!=source['fxrId']:
        raise ValueError('Declared ground visual differs from the selected actual Type96 producer')
    if audio is None or audio['Type']!=129 or struct.unpack_from('<ii',bytes.fromhex(audio['RawParameterHex']))!=(5,source['soundId']):
        raise ValueError('Declared audio differs from the selected actual Wwise SFX producer')

def check_source(source):
    validate_profile(source)
    if hashlib.sha256(Path(source['taePath']).read_bytes()).hexdigest()!=source['sha256'].lower():
        raise ValueError('TAE source changed')
    root=Path(__file__).resolve().parents[2]
    tool=root/'tools/EldenNR-TaeEventDumpTool/bin/Release/net8.0/EldenNR-TaeEventDumpTool.exe'
    template=root/'tools/Smithbox-2.2.4/win-x64/Assets/TAE/TAE.Template.NR.xml'
    with tempfile.TemporaryDirectory(prefix='eldennr-tae-visual-') as d:
        report=Path(d)/'source.json'
        subprocess.run([str(tool),'tae',source['taePath'],str(template),str(report),str(source['animationId'])],check=True,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
        validate_events(source,json.loads(report.read_text(encoding='utf-8-sig')))
