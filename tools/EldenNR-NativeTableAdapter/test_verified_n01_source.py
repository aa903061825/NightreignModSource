"""Real-image N01 receipt-chain negative regressions; never enters the game."""
from pathlib import Path
import argparse,copy,json
import extend_affinity as e
from verified_n01_profile import profile

def run(source, report, prior_source, parent, work):
    work.mkdir(parents=True,exist_ok=True)
    raw=source.read_bytes()
    f=lambda b=raw,r=report,s=prior_source,p=parent:profile(e,b,r,s,p)
    rows,ex,_,_,_=f()
    assert len(rows)==6932 and len(ex)==185
    results=[{'case':'authenticated v49 N01 receipt and 6932/185 table','status':'PASS'}]
    def reject(name,callback):
        try:callback()
        except (ValueError,KeyError,IndexError) as exc:
            results.append({'case':name,'status':'PASS','rejection':str(exc)[:350]})
        else:raise AssertionError('UNSAFE N01 derived image was admitted: '+name)
    broken=bytearray(raw)
    pe=e.pefile.PE(data=raw)
    broken[pe.get_offset_from_rva(0x1300)]^=1
    reject('unaccounted executable byte',lambda:f(bytes(broken)))
    bad=bytearray(raw)
    bad[pe.get_offset_from_rva(516096)]^=1
    reject('unaccounted table byte',lambda:f(bytes(bad)))
    evidence=e.read(report)
    for name,modify in [
        ('false typed carrier in N01 report',lambda x:x['carrierRules'][0].update(table=999)),
        ('foreign N01 carrier addition',lambda x:x['changes'][0]['after'].update(weapon=1)),
        ('invalid writable section receipt',lambda x:x['newTables']['carrier'].update(rva=1)),
        ('stale report source preimage',lambda x:x['exactByteEdits'][0].update(before='ff'*40)),
        ('missing exact receipt edit',lambda x:x['exactByteEdits'].pop()),
    ]:
        report_data=copy.deepcopy(evidence)
        modify(report_data)
        altered=work/(name.replace(' ','-')+'.json')
        altered.write_text(json.dumps(report_data,ensure_ascii=False),encoding='utf8')
        reject(name,lambda rr=altered:f(r=rr))
    for label,original in [('prior-source',prior_source),('accepted-parent',parent)]:
        data=bytearray(original.read_bytes());data[0]^=1
        path=work/(label+'-corrupted.dll');path.write_bytes(data)
        if label=='prior-source':reject('changed parent union',lambda:f(s=path))
        else:reject('changed accepted ancestor',lambda:f(p=path))
    reject('no prior report',lambda:f(r=None))
    reject('no accepted original',lambda:f(p=None))
    assert source.read_bytes()==raw
    out={'status':'PASS','cases':results,'sourceSha256':e.sha(raw),'receiptSha256':e.sha(report.read_bytes()),'priorSourceSha256':e.sha(prior_source.read_bytes()),'acceptedParentSha256':e.sha(parent.read_bytes()),'sourceUnchanged':True,'gameProcessAccessed':False}
    (work/'verification.json').write_text(json.dumps(out,ensure_ascii=False,indent=2),encoding='utf8')
    return out

if __name__=='__main__':
    p=argparse.ArgumentParser()
    for name in ('source','report','prior-source','parent','work'):p.add_argument('--'+name,type=Path,required=True)
    args=p.parse_args()
    x=run(args.source,args.report,args.prior_source,args.parent,args.work)
    print('PASS|N01VerifiedSource|Cases='+str(len(x['cases'])))
