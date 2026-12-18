"""Reject stale banks and occupied/unmapped selectors from an actual receipt."""
import argparse,copy,importlib.util,json,pathlib,sys
TOOL=pathlib.Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('music_branch_import',TOOL/'Prepare-WwiseMusicBranches.py')
module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)

def run(config,positive,work):
    work=pathlib.Path(work).resolve();project=pathlib.Path(config['project']).resolve()
    if work.exists() or not work.is_relative_to(project/'work'):raise ValueError('Use fresh task Work')
    if positive.get('status')!='PASS' or positive['sourceSha256']!=config['sourceSha256'] or positive['targetSha256']!=config['inputSha256']:raise ValueError('Positive receipt does not match exact inputs')
    work.mkdir(parents=True)
    si=module.index_nodes(module.decode(project,config['source'],work/'decode'));ti=module.index_nodes(module.decode(project,config['input'],work/'decode'))
    root=config['rootId'];children=config['children'];checks=[]
    def rejects(label,callback,wanted):
        try:callback()
        except ValueError as e:
            if wanted not in str(e):raise AssertionError((label,str(e),wanted))
            checks.append({'case':label,'rejected':True,'reason':str(e)});return
        raise AssertionError(label+' unexpectedly accepted')
    stale=copy.deepcopy(config);stale['inputSha256']='0'*64;stale['work']=str(work/'stale-input')
    rejects('stale-input',lambda:module.run(stale),'SOURCE_PIN_DIFFERS')
    assert not pathlib.Path(stale['work']).exists()
    occupied=copy.deepcopy(ti[root]);c=module.node_children(module.body(occupied)[1]);c['items'].append(children[0]);c['count']+=1;occupied['size']+=4
    rejects('occupied-target-child',lambda:module.merge_branches(si[root],occupied,children),'TARGET_CHILD_OCCUPIED')
    missing=copy.deepcopy(ti[root]);source_groups={a['group_id'] for a in module.body(si[root])[1]['arguments']}
    argument=next(a for a in module.body(missing)[1]['arguments'] if a['group_id'] in source_groups);argument['group_id']=0
    rejects('missing-source-state-argument',lambda:module.merge_branches(si[root],missing,children),'TARGET_MISSING_SOURCE_ARGUMENT')
    duplicate=copy.deepcopy(si[root]);tree=module.body(duplicate)[1]['tree'];tree['children'].append(copy.deepcopy(tree['children'][0]));tree['child_count']+=1
    rejects('duplicate-decision-key',lambda:module.merge_branches(duplicate,ti[root],children),'DUPLICATE_CHILD_KEY')
    report={'status':'PASS','sourceSha256':config['sourceSha256'],'targetSha256':config['inputSha256'],'guards':checks,'noBankOutputOnRejectedConfigurations':True}
    module.save(work/'verification.json',report);return report

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--source-config',required=True);p.add_argument('--positive-report',required=True);p.add_argument('--work',required=True);a=p.parse_args()
    print(json.dumps(run(json.loads(pathlib.Path(a.source_config).read_bytes()),json.loads(pathlib.Path(a.positive_report).read_bytes()),a.work),ensure_ascii=True))
