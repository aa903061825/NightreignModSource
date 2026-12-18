"""Read-only integer representability check using a real compiled HKS header."""
from pathlib import Path
import argparse, hashlib, json, struct


def audit_source(raw: bytes, compiled: bytes, policy: dict, parser=None) -> dict:
    if parser is None:
        import HksSemanticAdapter as parser
    hks=parser
    size=hks.HksCompiledParser(compiled,'auto').parse_header()['luaNumberSize']
    def value(n):
        fmt='<f' if size==4 else '<d'
        return struct.unpack(fmt,struct.pack(fmt,n))[0]
    text=raw.decode('utf-8-sig');tokens=hks.lex_hks(text)
    declarations,_=hks.parse_function_declarations(tokens,hks.validate_source_blocks(tokens))
    names=policy.get('functions'); selected=[d for d in declarations if d['parentFunctionId'] is None and (names is None or d['name'] in names)]
    if names is not None and {d['name'] for d in selected}!=set(names):raise ValueError('Missing selected function')
    ints=[t for t in tokens if t.value.isdecimal()];failures=[];count=0
    for d in selected:
        for token in ints:
            if d['start']<=token.start<d['end']:
                n=int(token.value);actual=value(n);count+=1
                if actual!=n:failures.append({'function':d['name'],'literal':n,'represented':actual})
    if policy.get('includeTopLevel', False):
        for token in ints:
            if not any(d['start']<=token.start<d['end'] for d in declarations if d['parentFunctionId'] is None):
                n=int(token.value);actual=value(n);count+=1
                if actual!=n:failures.append({'function':'<top-level>','literal':n,'represented':actual})
    domains=[]
    for domain in policy.get('offsetDomains',[]):
        base=domain['base'];lo=domain['minimum'];hi=domain['maximum']
        if lo>hi or hi-lo>100000:raise ValueError('Invalid bounded offset domain')
        actual=[value(value(base)+i) for i in range(lo,hi+1)]
        exact=actual==list(range(base+lo,base+hi+1));unique=len(actual)==len(set(actual))
        domains.append({**domain,'exact':exact,'unique':unique})
        if not exact or not unique:failures.append({'reason':'ARITHMETIC_ID_COLLISION',**domains[-1]})
    return {'schemaVersion':1,'status':'FAIL' if failures else 'PASS','scope':'NUMERIC_REPRESENTABILITY_NOT_GAMEPLAY','numberBytes':size,'sourceSha256':hashlib.sha256(raw).hexdigest(),'referenceSha256':hashlib.sha256(compiled).hexdigest(),'functions':[d['name'] for d in selected],'checkedIntegerLiterals':count,'offsetDomains':domains,'failures':failures,'gameplayVerified':False}


def audit(source: Path, reference: Path, policy: dict) -> dict:
    return {**audit_source(source.read_bytes(), reference.read_bytes(), policy),
            'source':str(source), 'reference':str(reference)}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--source',type=Path,required=True);p.add_argument('--reference',type=Path,required=True)
    p.add_argument('--policy',type=Path,required=True);p.add_argument('--report',type=Path,required=True)
    a=p.parse_args();result=audit(a.source,a.reference,json.loads(a.policy.read_text(encoding='utf-8-sig')))
    a.report.parent.mkdir(parents=True,exist_ok=True);a.report.write_text(json.dumps(result,indent=2),encoding='utf8')
    print(json.dumps({k:result[k] for k in ['status','numberBytes','checkedIntegerLiterals']}))
    return 0 if result['status']=='PASS' else 3

if __name__=='__main__':raise SystemExit(main())
